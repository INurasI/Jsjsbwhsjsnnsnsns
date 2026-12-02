from __future__ import annotations

import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from tmnt_ps2_animation_probe import (MAGIC, _candidate_root_translation_comparison,
                                     build_report, compare_candidate_vector_curves,
                                     decode_compressed_quaternion10, parse_list,
                                     read_records)  # noqa: E402


class TmntPs2AnimationProbeTests(unittest.TestCase):
    def test_parses_empty_candidate_track_list(self) -> None:
        payload = struct.pack("<IHH", 0xFFFFFFFF, 0, 0)
        end, parsed = parse_list(payload)
        self.assertEqual(end, len(payload))
        self.assertEqual(parsed["ref"], 0xFFFFFFFF)
        self.assertEqual(parsed["count"], 0)
        self.assertEqual(parsed["tracks"], [])

    def test_reads_fileentry_stream_and_last_duplicate_wins(self) -> None:
        first = b"first"
        second = b"last"
        stream = (struct.pack("<III", len(first), MAGIC, 0x1234) + first
                  + struct.pack("<III", len(second), MAGIC, 0x1234) + second)
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "records.bin"
            path.write_bytes(stream)
            self.assertEqual(read_records(path)[0x1234], second)

    def test_action_item_stride_and_transition_tail_account_for_record(self) -> None:
        bg_kit, rod_kit = 0x04008BE2, 0x04008C0D
        bg_action, rod_action = 0x04001000, 0x04002000
        empty_list = struct.pack("<IHH", 0xFFFFFFFF, 0, 0)

        def make_action(track_key: int, transition_pointer: int) -> bytes:
            payload = bytearray(52)
            payload[0] = 1  # item count
            payload[1] = 0xFF
            struct.pack_into("<I", payload, 2, track_key)
            struct.pack_into("<I", payload, 38, transition_pointer)
            if transition_pointer != 0:
                payload.extend(struct.pack("<II", 1, 5))  # count, gran
                payload.extend(struct.pack("<I", 7))  # one binary BAS key
                payload.extend(struct.pack("<HBB", 3, 1, 2))  # one transition value
            return bytes(payload)

        records = {
            bg_kit: struct.pack("<I", bg_action),
            rod_kit: struct.pack("<I", rod_action),
            bg_action: make_action(0x17000117, 0),
            rod_action: make_action(0x17000131, 0xFFFFFFFF),
            0x17000117: empty_list,
            0x17000131: empty_list,
        }
        report = build_report(records)
        roots = report["root_action_kits"]
        self.assertEqual(roots[0]["action_payload_size_counts"], {"52": 1})
        self.assertEqual(roots[0]["transition_array_count_counts"], {"0": 1})
        self.assertEqual(roots[1]["action_payload_size_counts"], {"68": 1})
        self.assertEqual(roots[1]["transition_array_count_counts"], {"1": 1})
        self.assertEqual(roots[1]["actions"][0]["transition_counts"], [1])
        self.assertEqual(roots[0]["gizmo0_vs_actor_root_float3_curve_comparison"]["compared_action_count"], 0)

    def test_compares_candidate_root_curves_with_linear_sampling(self) -> None:
        gizmo_curve = [(0, (1.0, 2.0, 3.0)), (5, (1.0, 4.0, 3.0)), (10, (1.0, 6.0, 3.0))]
        actor_curve = [(0, (1.0, 2.0, 2.5)), (10, (1.0, 6.0, 2.5))]
        result = compare_candidate_vector_curves(gizmo_curve, actor_curve)
        self.assertIsNotNone(result)
        assert result is not None
        self.assertEqual(result["sample_count"], 3)
        self.assertEqual(result["overlap_frame_range"], [0, 10])
        self.assertAlmostEqual(result["residual_rms"], 0.0, delta=1e-9)
        self.assertEqual(result["mean_offset"], [0.0, 0.0, 0.5])
        self.assertEqual(result["first_offset"], [0.0, 0.0, 0.5])
        self.assertEqual(result["last_offset"], [0.0, 0.0, 0.5])
        self.assertEqual(result["max_centered_axis_deviation"], [0.0, 0.0, 0.0])

    def test_reports_candidate_gizmo33_and_actor_rotation_profiles(self) -> None:
        def make_track(gizmo: int, interpolation: int, keys: list[tuple[int, bytes]]) -> bytes:
            component_size = len(keys[0][1])
            track = bytearray(struct.pack("<HHII", 0xFA00, gizmo, 0, len(keys)))
            for index, (frame_delta, value) in enumerate(keys):
                track.append(frame_delta)
                if index == 0:
                    track.extend(struct.pack("<HHH", 0x80, component_size, interpolation))
                track.extend(value)
            return bytes(track)

        def vector(x: float, y: float, z: float) -> bytes:
            return struct.pack("<3f", x, y, z)

        actor_root = make_track(0xFFFF, 1, [(0, vector(0, 0, 0)), (10, vector(0, -7, 0))])
        skeleton_root = make_track(33, 1, [(0, vector(0.065, 0, 0)), (10, vector(0.065, 0, 0))])
        identity_rotation = struct.pack("<I", 0xE0080200)
        actor_rotation = make_track(0xFFFF, 0x4010,
                                   [(0, identity_rotation), (10, identity_rotation)])
        track_list = struct.pack("<IHH", 0xFFFFFFFF, 3, 0) + actor_root + skeleton_root + actor_rotation
        result = _candidate_root_translation_comparison(
            {0x17000117: track_list},
            [{"action_key": "0x4600e0fc", "track_list_refs": ["0x17000117"]}],
        )
        extra = result["additional_candidate_pairs"]["gizmo_33_vs_0xffff"]
        self.assertEqual(extra["compared_action_count"], 1)
        self.assertEqual(extra["per_action"][0]["sample_count"], 2)
        rotation_profile = result["candidate_rotation_profiles"]["65535"]
        self.assertEqual(rotation_profile["key_count"], 2)
        self.assertEqual(rotation_profile["near_identity_key_count"], 2)

    def test_decodes_known_identity_quaternion_word(self) -> None:
        quaternion = decode_compressed_quaternion10(0xE0080200)
        self.assertAlmostEqual(quaternion[0], 0.0, delta=0.002)
        self.assertAlmostEqual(quaternion[1], 0.0, delta=0.002)
        self.assertAlmostEqual(quaternion[2], 0.0, delta=0.002)
        self.assertAlmostEqual(quaternion[3], 1.0, delta=0.002)

    def test_decodes_smallest_three_quaternion_round_trip(self) -> None:
        import math
        source = [0.23, -0.34, 0.46, 0.79]
        length = math.sqrt(sum(value * value for value in source))
        source = [value / length for value in source]
        omitted = max(range(4), key=lambda index: abs(source[index]))
        if source[omitted] < 0:
            source = [-value for value in source]
        remaining = [source[index] for index in range(4) if index != omitted]
        scale = 1.0 / math.sqrt(2.0)
        encoded = [round((value + scale) * 1023 / (2 * scale)) for value in remaining]
        word = (omitted << 30) | (encoded[0] << 20) | (encoded[1] << 10) | encoded[2]
        decoded = decode_compressed_quaternion10(word)
        self.assertGreater(abs(sum(a * b for a, b in zip(source, decoded))), 0.99999)

    def test_rejects_non_u32_quaternion_input(self) -> None:
        with self.assertRaisesRegex(ValueError, "unsigned 32-bit"):
            decode_compressed_quaternion10(-1)

    def test_rejects_bad_fileentry_magic(self) -> None:
        with tempfile.TemporaryDirectory() as temp_dir:
            path = Path(temp_dir) / "bad.bin"
            path.write_bytes(struct.pack("<III", 0, 0, 1))
            with self.assertRaisesRegex(ValueError, "invalid FileEntry"):
                read_records(path)


if __name__ == "__main__":
    unittest.main()
