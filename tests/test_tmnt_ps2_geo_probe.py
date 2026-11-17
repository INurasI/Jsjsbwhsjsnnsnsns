from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from tmnt_ps2_geo_probe import ProbeError, parse_payload, parse_vif_program  # noqa: E402
from tmnt_ps2_geo_export import decode_vu_batches, execute_vif, triangles_from_batch  # noqa: E402


def make_payload(ref_qwc: int = 2, ret_qwc: int = 0, terminal_id: int = 6) -> bytes:
    header = bytearray(0x1C)
    struct.pack_into("<I", header, 0x18, 1)  # candidate bone count
    bone_table = bytes(72)
    element = struct.pack("<8fII", -1, -1, -1, 1, 1, 1, 1, 1, 1, 1)
    element += bytes((0,))  # local bone ID list
    vif = bytes(range(32))
    element += struct.pack("<I", 1) + struct.pack("<iI", 2, len(vif)) + vif

    # One REF (stream ID 2, byte offset zero), then the observed zero-QWC RET.
    ref_tag = ref_qwc | (3 << 28) | (2 << 56)
    ret_tag = ret_qwc | (terminal_id << 28)
    unpack_v3_16_5 = (0x69 << 24) | (5 << 16) | 0x807B
    ref_vif_codes = struct.pack("<II", 0, unpack_v3_16_5)
    program = struct.pack("<Q8sQ8s", ref_tag, ref_vif_codes, ret_tag, bytes(8)) + bytes(ret_qwc * 16)
    element += struct.pack("<I", 1) + struct.pack("<iI", 1, len(program)) + program
    element_buffer = struct.pack("<II", 0xF0CEFACE, 1) + element + struct.pack("<I", 0xDEADBEEF)
    return bytes(header) + bone_table + struct.pack("<I", 4 + len(element_buffer)) + element_buffer


class TmntPs2GeoProbeTests(unittest.TestCase):
    def test_parses_and_bounds_dma_ref(self) -> None:
        result = parse_payload(make_payload(), include_vif_program_data=True)
        dma = result["elements"][0]["dma_programs"][0]
        self.assertEqual(len(dma["_vif_program_data"]), dma["vif_bytes"])
        result = parse_payload(make_payload())
        self.assertEqual(result["bone_count_candidate"], 1)
        self.assertEqual(result["element_data_offset_candidate"], 0x1C + 72 + 4)
        self.assertEqual(result["candidate_buffer_size_offset"], 0x1C + 72)
        self.assertEqual(result["element_count"], 1)
        self.assertEqual(result["elements"][0]["bounded_dma_refs"], 1)
        dma = result["elements"][0]["dma_programs"][0]
        self.assertEqual(dma["vif_bytes"], dma["vif_commands_consumed"])
        self.assertEqual(dma["vif_command_counts"]["UNPACK_V3_16"], 1)
        self.assertEqual(dma["unpack_patterns"][0]["count"], 5)
        self.assertEqual(result["elements"][0]["triangle_count_field"], 1)
        self.assertEqual(result["trailing_bytes_after_end_marker"], 0)

    def test_recognizes_alternate_exact_size_framing_without_bone_table_guess(self) -> None:
        payload = bytearray(0x28)
        struct.pack_into("<I", payload, 0x18, 0x80C)
        struct.pack_into("<I", payload, 0x20, 16)
        struct.pack_into("<I", payload, 0x24, 0xF0CEFACE)
        payload.extend(struct.pack("<II", 0, 0xDEADBEEF))
        result = parse_payload(bytes(payload))
        self.assertEqual(result["prebuffer_layout"], "alternate_exact_size_marker_framing")
        self.assertIsNone(result["bone_count_candidate"])
        self.assertEqual(result["element_count"], 0)

    def test_accepts_exact_file_entry_wrapper(self) -> None:
        payload = make_payload()
        wrapper = struct.pack("<III", len(payload), 0xEEFFC099, 0) + payload
        self.assertEqual(parse_payload(wrapper)["payload_bytes"], len(payload))

    def test_terminal_ret_qwc_payload_is_accounted_for(self) -> None:
        dma = parse_payload(make_payload(ret_qwc=1))["elements"][0]["dma_programs"][0]
        self.assertEqual(dma["ret_tags"], 1)
        self.assertEqual(dma["ret_tags_with_nonzero_qwc"], 1)
        self.assertEqual(dma["vif_bytes"], dma["vif_commands_consumed"])
        self.assertEqual(dma["vif_bytes"], 64)

    def test_end_tag_inline_qwc_is_counted_as_vif_data(self) -> None:
        dma = parse_payload(make_payload(ret_qwc=1, terminal_id=7))["elements"][0]["dma_programs"][0]
        self.assertEqual(dma["end_tags"], 1)
        self.assertEqual(dma["vif_bytes"], dma["vif_commands_consumed"])

    def test_rejects_dma_ref_past_vif_end(self) -> None:
        with self.assertRaisesRegex(ProbeError, "exceeds VIF"):
            parse_payload(make_payload(ref_qwc=3))

    def test_vif_v4_32_candidate_is_compared_with_element_bounds(self) -> None:
        code = (0x6C << 24) | (2 << 16) | 0x8053
        vectors = struct.pack("<8f", 0, 0, 0, 1, 1, 1, 1, 1)
        result = parse_vif_program(code.to_bytes(4, "little") + vectors, 0, (0, 0, 0, 1, 1, 1, 1, 1))
        candidate = result["raw_v4_32_address_0x53_candidate"]
        self.assertEqual(candidate["records"], 2)
        self.assertEqual(candidate["within_element_bounds"], 2)
        self.assertEqual(candidate["bbox_violations"], 0)

    def test_vif_parser_sizes_masked_unpack_from_stmask_register(self) -> None:
        stmask = struct.pack("<II", 0x20 << 24, 0x51)
        unpack = struct.pack("<I", (0x79 << 24) | (2 << 16) | 0x807B)
        result = parse_vif_program(stmask + unpack + bytes(4), 0)
        self.assertEqual(result["command_counts"]["STMASK"], 1)
        self.assertEqual(result["unpack_patterns"][0]["source_bytes"], 4)
        self.assertTrue(result["unpack_patterns"][0]["masked"])

    def test_vif_parser_accounts_packed_v4_5_source_words(self) -> None:
        code = (0x6F << 24) | (5 << 16) | 0x8000
        result = parse_vif_program(struct.pack("<I", code) + bytes(12), 0)
        self.assertEqual(result["unpack_patterns"][0]["source_bytes"], 10)
        self.assertEqual(result["consumed_bytes"], 16)

    def test_vu_staging_decoder_recovers_position_uv_normal_and_loop_count(self) -> None:
        def unpack(count: int, address: int, data: bytes) -> bytes:
            code = (0x6C << 24) | (count << 16) | address
            return struct.pack("<I", code) + data

        gif_tag = 3 | (1 << 46) | (4 << 47)  # PRE set, triangle-strip PRIM
        gif = struct.pack("<Q", gif_tag) + bytes(8)
        positions = struct.pack("<12f", 0, 0, 0, 1, 1, 0, 0, 1, 0, 1, 0, 1)
        uvs = struct.pack("<12i", 0, 0, 1, 0, 512, 0, 0, 0, 0, 512, 0, 0)
        normals = struct.pack("<12i", 0, 0, 127, 0, 0, 0, 127, 0, 0, 0, 127, 0)
        program = (
            unpack(1, 2, gif)
            + unpack(3, 3, positions)
            + unpack(3, 0x43, uvs)
            + unpack(3, 0x83, normals)
            + struct.pack("<I", 0x17 << 24)
        )
        snapshots, writes = execute_vif(program)
        self.assertEqual(len(snapshots), 1)
        self.assertEqual(writes, 40)
        batch = decode_vu_batches(snapshots[0], dma_id=1, has_bones=False)[0]
        self.assertEqual(batch["nloop"], 3)
        self.assertTrue(batch["primitive_in_tag"])
        self.assertEqual(batch["primitive_type"], 4)
        self.assertEqual(batch["vertices"][0]["position"], (0.0, 0.0, 0.0))
        self.assertEqual(batch["vertices"][1]["uv"], (1.0, 0.0))
        self.assertEqual(batch["vertices"][2]["strip_flag"], 0)
        self.assertEqual(batch["vertices"][0]["normal"], (0.0, 0.0, 1.0))

    def test_gif_primitive_topologies_build_correct_triangle_indices(self) -> None:
        def batch(topology: int, flags: list[int], *, tagged: bool = True) -> dict:
            return {
                "primitive_in_tag": tagged,
                "primitive_type": topology,
                "vertices": [{"strip_flag": flag} for flag in flags],
            }

        strip = batch(4, [1, 1, 0, 0])
        self.assertEqual(triangles_from_batch(strip, 10), [(10, 11, 12), (12, 11, 13)])
        triangle_list = batch(3, [0, 0, 0, 0, 0, 0])
        self.assertEqual(triangles_from_batch(triangle_list), [(0, 1, 2), (3, 4, 5)])
        fan = batch(5, [1, 1, 0, 0])
        self.assertEqual(triangles_from_batch(fan), [(0, 1, 2), (0, 2, 3)])
        # PRE-clear tags don't carry authoritative PRIM and retain the observed
        # strip fallback rather than trusting stale PRIM bits.
        self.assertEqual(triangles_from_batch(batch(3, [1, 1, 0], tagged=False)), [(0, 1, 2)])
        with self.assertRaisesRegex(ProbeError, "not a supported triangle topology"):
            triangles_from_batch(batch(0, [0, 0, 0]))

    def test_dma_id_minus_one_color_layout_has_no_uv_or_normal_attributes(self) -> None:
        memory = bytearray(0x4000)
        struct.pack_into("<Q", memory, 32, 3)
        vertex_offset = 48
        struct.pack_into("<4f", memory, vertex_offset, 0, 0, 0, 1)
        struct.pack_into("<4f", memory, vertex_offset + 16, 1, 0, 0, 1)
        struct.pack_into("<4f", memory, vertex_offset + 32, 0, 0, 1, 1)
        color_offset = vertex_offset + 2 * 64 * 16
        for channel, value in enumerate((128, 64, 32, 255)):
            memory[color_offset + channel * 4] = value
        batch = decode_vu_batches(memory, dma_id=-1, has_bones=False)[0]
        self.assertIsNone(batch["vertices"][0]["uv"])
        self.assertIsNone(batch["vertices"][0]["normal"])
        self.assertEqual(batch["vertices"][0]["color"], (128 / 255, 64 / 255, 32 / 255, 1.0))
        self.assertEqual([v["strip_flag"] for v in batch["vertices"]], [1, 1, 0])
        self.assertEqual(triangles_from_batch(batch), [(0, 1, 2)])

    def test_dma_id_0_decodes_color_after_uv_qwords(self) -> None:
        memory = bytearray(0x4000)
        struct.pack_into("<Q", memory, 32, 1)
        vertex_offset = 48
        struct.pack_into("<4f", memory, vertex_offset, 0, 0, 0, 1)
        uv_offset = vertex_offset + 64 * 16
        struct.pack_into("<4i", memory, uv_offset, 0, 0, 1, 0)
        color_offset = uv_offset + 64 * 16
        for channel, value in enumerate((255, 128, 0, 192)):
            memory[color_offset + channel * 4] = value
        vertex = decode_vu_batches(memory, dma_id=0, has_bones=False)[0]["vertices"][0]
        self.assertEqual(vertex["uv"], (0.0, 0.0))
        self.assertEqual(vertex["color"], (1.0, 128 / 255, 0.0, 192 / 255))

    def test_dma_id_2_uses_normal_lane_restart_flags_without_uv_stream(self) -> None:
        memory = bytearray(0x4000)
        struct.pack_into("<Q", memory, 32, 3)  # PRE-clear observed strip tag
        vertex_offset = 48
        struct.pack_into("<4f", memory, vertex_offset, 0, 0, 0, 1)
        struct.pack_into("<4f", memory, vertex_offset + 16, 1, 0, 0, 1)
        struct.pack_into("<4f", memory, vertex_offset + 32, 0, 0, 1, 1)
        normal_offset = vertex_offset + 64 * 16
        for i, flag in enumerate((1, 1, 0)):
            struct.pack_into("<4i", memory, normal_offset + i * 16, 0, 0, 127, flag)
        color_offset = normal_offset + 64 * 16
        for channel, value in enumerate((32, 64, 128, 255)):
            memory[color_offset + channel * 4] = value
        batch = decode_vu_batches(memory, dma_id=2, has_bones=False)[0]
        self.assertIsNone(batch["vertices"][0]["uv"])
        self.assertEqual([v["strip_flag"] for v in batch["vertices"]], [1, 1, 0])
        self.assertEqual(batch["vertices"][2]["normal"], (0.0, 0.0, 1.0))
        self.assertEqual(batch["vertices"][0]["color"], (32 / 255, 64 / 255, 128 / 255, 1.0))

    def test_skinned_vu_record_maps_encoded_palette_offsets_and_weights(self) -> None:
        memory = bytearray(0x4000)
        struct.pack_into("<4I", memory, 32, 1, 0, 0, 0)  # GIFtag NLOOP=1
        struct.pack_into("<4i", memory, 48, 4, 8, 0, 0)  # palette slots 0 and 1
        struct.pack_into("<4f", memory, 48 + 40 * 16, 0.25, 0.75, 0, 0)
        vertex_offset = 48 + 2 * 40 * 16
        struct.pack_into("<4f", memory, vertex_offset, 1, 2, 3, 1)
        uv_offset = vertex_offset + 40 * 16
        struct.pack_into("<4i", memory, uv_offset, 512, 256, 0, 0)
        normal_offset = uv_offset + 40 * 16
        struct.pack_into("<4i", memory, normal_offset, 0, 0, 127, 0)
        batch = decode_vu_batches(memory, dma_id=1, has_bones=True, bone_palette=[7, 12])[0]
        self.assertEqual(batch["vertices"][0]["position"], (1.0, 2.0, 3.0))
        self.assertEqual(batch["vertices"][0]["bone_influences"], [
            {"palette_slot": 0, "bone_id": 7, "weight": 0.25},
            {"palette_slot": 1, "bone_id": 12, "weight": 0.75},
        ])

    def test_vif_parser_rejects_unknown_command(self) -> None:
        with self.assertRaisesRegex(ProbeError, "unhandled VIF command"):
            parse_vif_program(struct.pack("<I", 0x08000000), 0)

    def test_vif_parser_rejects_truncated_unpack_data(self) -> None:
        code = (0x69 << 24) | (5 << 16) | 0x807B
        with self.assertRaisesRegex(ProbeError, "UNPACK input"):
            parse_vif_program(struct.pack("<I", code) + bytes(4), 0)

    def test_rejects_declared_buffer_size_mismatch(self) -> None:
        payload = bytearray(make_payload())
        struct.pack_into("<I", payload, 0x1C + 72, len(payload))
        with self.assertRaisesRegex(ProbeError, "does not match remaining bytes"):
            parse_payload(bytes(payload))

    def test_rejects_missing_element_end_marker(self) -> None:
        payload = bytearray(make_payload())
        struct.pack_into("<I", payload, len(payload) - 4, 0)
        with self.assertRaisesRegex(ProbeError, "DEADBEEF"):
            parse_payload(bytes(payload))


if __name__ == "__main__":
    unittest.main()
