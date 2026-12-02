import struct
import unittest

from tools.tmnt_ps2_asset_workflow import FILEENTRY_MAGIC, normalize_skinning, parse_fileentry_stream


class AssetWorkflowTests(unittest.TestCase):
    def test_fileentry_index_and_duplicate_last_record_wins(self):
        record = lambda key, payload: struct.pack("<III", len(payload), FILEENTRY_MAGIC, key) + payload
        parsed = parse_fileentry_stream(record(7, b"old") + record(7, b"new") + record(9, b"x"))
        self.assertEqual(parsed, {7: b"new", 9: b"x"})

    def test_rejects_bad_magic_and_truncated_record(self):
        with self.assertRaisesRegex(ValueError, "magic"):
            parse_fileentry_stream(struct.pack("<III", 0, 0, 1))
        with self.assertRaisesRegex(ValueError, "size"):
            parse_fileentry_stream(struct.pack("<III", 4, FILEENTRY_MAGIC, 1) + b"x")

    def test_normalizes_only_matrix_checked_black_gator_skinning(self):
        nodes = [{"name": f"bone-{i}"} for i in range(33)]
        records = [{"matrix16_raw": [float(i)] * 16} for i in range(33)]
        template = {
            "bone_resource_mapping": {"bone_id_to_resource": nodes},
            "bone_table_records": records,
        }
        skeleton = {"parent_hierarchy": {"nodes": nodes}}
        decoded = {
            "bone_table_records": records,
            "elements": [{
                "local_palette_global_bone_ids": [0],
                "vertex_influences": [[{"palette_slot": 0, "bone_id": 0, "weight": 1.0}]],
            } for _ in range(6)],
        }
        result = normalize_skinning(decoded, template, skeleton)
        self.assertEqual(len(result["elements"]), 6)
        self.assertEqual(result["elements"][0]["vertices"][0][0]["weight"], 1.0)
        changed = {**decoded, "bone_table_records": [*records[:-1], {"matrix16_raw": [0.0] * 16}]}
        with self.assertRaisesRegex(ValueError, "matrices differ"):
            normalize_skinning(changed, template, skeleton)


if __name__ == "__main__":
    unittest.main()
