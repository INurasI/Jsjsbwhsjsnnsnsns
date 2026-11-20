"""The APK's level list is the CI walk's manifest, byte for byte.

`MainActivity` filters the PC resource picker down to the levels `docs/artifacts/pc_big42_levels.json`
measured as grounded, and it reads that same JSON from `app/src/main/assets/`. Two copies of one
measurement is a drift hazard, so the copy is made by the walk job with `cp` and this test is what keeps
them equal: if someone edits either side, or writes a manifest for a different archive, the suite says so
instead of shipping an app that advertises levels nothing measured.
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

    def test_the_asset_is_a_copy_of_the_committed_artifact(self):
        self.assertTrue(ASSET.exists(), "the APK asset is missing; the level picker would fall back to the "
                                        "raw 1,855-row index without saying why")
        self.assertEqual(ASSET.read_bytes(), ARTIFACT.read_bytes(),
                         "app/src/main/assets and docs/artifacts disagree; regenerate the asset with `cp` "
                         "from the artifact the walk committed, never by hand")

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
