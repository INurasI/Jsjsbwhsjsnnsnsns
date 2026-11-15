from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from tmnt_ps2_geo_probe import ProbeError, parse_payload, parse_vif_program  # noqa: E402


def make_payload(ref_qwc: int = 2) -> bytes:
    header = bytearray(0x1C)
    struct.pack_into("<I", header, 0x18, 1)  # candidate bone count
    bone_table = bytes(72)
    element = struct.pack("<8fII", -1, -1, -1, 1, 1, 1, 1, 1, 1, 1)
    element += bytes((0,))  # local bone ID list
    vif = bytes(range(32))
    element += struct.pack("<I", 1) + struct.pack("<iI", 2, len(vif)) + vif

    # One REF (stream ID 2, byte offset zero), then the observed zero-QWC RET.
    ref_tag = ref_qwc | (3 << 28) | (2 << 56)
    ret_tag = 6 << 28
    unpack_v3_16_5 = (0x69 << 24) | (5 << 16) | 0x807B
    ref_vif_codes = struct.pack("<II", 0, unpack_v3_16_5)
    program = struct.pack("<Q8sQ8s", ref_tag, ref_vif_codes, ret_tag, bytes(8))
    element += struct.pack("<I", 1) + struct.pack("<iI", 1, len(program)) + program
    element_buffer = struct.pack("<II", 0xF0CEFACE, 1) + element + struct.pack("<I", 0xDEADBEEF)
    return bytes(header) + bone_table + struct.pack("<I", 4 + len(element_buffer)) + element_buffer


class TmntPs2GeoProbeTests(unittest.TestCase):
    def test_parses_and_bounds_dma_ref(self) -> None:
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

    def test_accepts_exact_file_entry_wrapper(self) -> None:
        payload = make_payload()
        wrapper = struct.pack("<III", len(payload), 0xEEFFC099, 0) + payload
        self.assertEqual(parse_payload(wrapper)["payload_bytes"], len(payload))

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

    def test_vif_parser_accounts_packed_v4_5_source_words(self) -> None:
        code = (0x6F << 24) | (5 << 16) | 0x8000
        result = parse_vif_program(struct.pack("<I", code) + bytes(12), 0)
        self.assertEqual(result["unpack_patterns"][0]["source_bytes"], 10)
        self.assertEqual(result["consumed_bytes"], 16)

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
