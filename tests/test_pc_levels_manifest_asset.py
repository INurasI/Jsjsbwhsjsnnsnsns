"""The APK does not carry the level manifest.

The manifest is derived from the game archive (resource names, sizes, indices), and the APK is code only.
`docs/artifacts/pc_big42_levels.json` stays as the measurement record. The app picks the user's own
turtles.bf at run time and falls back to the full index when no manifest is bundled.
"""
from __future__ import annotations

import json
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
ARTIFACT = REPO / "docs" / "artifacts" / "pc_big42_levels.json"
ASSET = REPO / "app" / "src" / "main" / "assets" / "pc_big42_levels.json"


class ManifestAssetTests(unittest.TestCase):
    def setUp(self):
        if not ARTIFACT.exists():
            self.skipTest(f"{ARTIFACT.name} is committed by the pc_real_archive CI job")

    def test_the_asset_is_not_packaged(self):
        self.assertFalse(ASSET.exists(), "the level manifest is game-derived data and must not be in the APK")

    def test_the_manifest_describes_an_archive_and_lists_levels(self):
        m = json.loads(ARTIFACT.read_text())
        self.assertEqual(m["tool"], "pc_big42_levels")
        self.assertGreater(m["archive_bytes"], 0, "a manifest with no archive size cannot be matched on device")
        self.assertEqual(len(m["source_sha256"]), 64)
        self.assertGreater(m["levels_grounded"], 0)
        self.assertEqual(len(m["levels"]), m["levels_grounded"])
        self.assertEqual(len(m["refused"]), m["levels_refused"])

    def test_every_advertised_level_is_a_wow_resource_with_an_index(self):
        m = json.loads(ARTIFACT.read_text())
        for row in m["levels"]:
            self.assertIn("_wow", row["name"], row["name"])
            self.assertTrue(row["name"].endswith(".bin"), row["name"])
            self.assertGreaterEqual(row["index"], 0)
            self.assertLess(row["index"], 2000, "the archive's index is 1,855 entries; a larger index means "
                                               "the manifest and the reader disagree about what an index is")
            self.assertGreater(row["triangles"], 0, f"{row['name']} would be listed as walkable with no mesh")
        indexes = {row["index"] for row in m["levels"]} | {row["index"] for row in m["refused"]}
        self.assertEqual(len(indexes), m["levels_grounded"] + m["levels_refused"],
                         "one archive index appears twice; the picker would show one level as two")


if __name__ == "__main__":
    unittest.main()
