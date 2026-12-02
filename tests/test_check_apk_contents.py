"""Tests for tools/check_apk_contents.py. They build small synthetic APK-shaped zip files and run the real checker."""
from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest
import zipfile

REPO = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import check_apk_contents as checker  # noqa: E402

GOOD = {
    "AndroidManifest.xml": b"manifest",
    "classes.dex": b"dex",
    "resources.arsc": b"arsc",
    "lib/arm64-v8a/libtmnt2007.so": b"\x7fELF",
    "META-INF/CERT.RSA": b"sig",
}


class ApkContentsTest(unittest.TestCase):
    def setUp(self):
        self._dir = tempfile.TemporaryDirectory()
        self.dir = pathlib.Path(self._dir.name)

    def tearDown(self):
        self._dir.cleanup()

    def make(self, entries, name="app.apk", tail=b""):
        path = self.dir / name
        with zipfile.ZipFile(path, "w") as zf:
            for entry, data in entries.items():
                zf.writestr(entry, data)
        if tail:
            with open(path, "ab") as handle:
                handle.write(tail)
        return path

    def test_well_formed_arm64_package_passes(self):
        ok, failures, facts = checker.check_apk(self.make(GOOD), require_signature=True)
        self.assertTrue(ok, failures)
        self.assertEqual(facts["abis"], ["arm64-v8a"])
        self.assertEqual(facts["v1_signature_files"], 1)

    def test_missing_manifest_fails(self):
        entries = {k: v for k, v in GOOD.items() if k != "AndroidManifest.xml"}
        ok, failures, _ = checker.check_apk(self.make(entries))
        self.assertFalse(ok)
        self.assertIn("missing required entry: AndroidManifest.xml", failures)

    def test_level_manifest_asset_is_refused(self):
        entries = dict(GOOD, **{"assets/pc_big42_levels.json": b"{}"})
        ok, failures, _ = checker.check_apk(self.make(entries))
        self.assertFalse(ok)
        self.assertIn("game data packaged: assets/pc_big42_levels.json", failures)

    def test_game_executable_is_refused(self):
        entries = dict(GOOD, **{"assets/TMNTGame.exe": b"MZ"})
        ok, failures, _ = checker.check_apk(self.make(entries))
        self.assertFalse(ok)
        self.assertIn("game data packaged: assets/TMNTGame.exe", failures)

    def test_extra_abi_fails(self):
        entries = dict(GOOD, **{"lib/x86_64/libtmnt2007.so": b"\x7fELF"})
        ok, failures, _ = checker.check_apk(self.make(entries))
        self.assertFalse(ok)
        self.assertIn("unexpected ABI packaged: x86_64", failures)

    def test_no_native_library_fails(self):
        entries = {k: v for k, v in GOOD.items() if not k.startswith("lib/")}
        ok, failures, _ = checker.check_apk(self.make(entries))
        self.assertFalse(ok)
        self.assertIn("no native library (lib/<abi>/*.so)", failures)

    def test_game_data_is_refused(self):
        for name in ("assets/turtles.bf", "assets/level_wow_ff0417cd.bin", "assets/Weapons.WOW"):
            with self.subTest(name=name):
                ok, failures, _ = checker.check_apk(self.make(dict(GOOD, **{name: b"x"})))
                self.assertFalse(ok)
                self.assertIn(f"game data packaged: {name}", failures)

    def test_unsigned_package_fails_only_when_signature_required(self):
        unsigned = {k: v for k, v in GOOD.items() if not k.startswith("META-INF/")}
        path = self.make(unsigned)
        ok, _, _ = checker.check_apk(path)
        self.assertTrue(ok)
        ok, failures, _ = checker.check_apk(path, require_signature=True)
        self.assertFalse(ok)
        self.assertIn("APK carries no signature", failures)

    def test_v2_signing_block_magic_is_detected(self):
        unsigned = {k: v for k, v in GOOD.items() if not k.startswith("META-INF/")}
        block = b"\x00" * 16 + b"APK Sig Block 42" + b"\x00" * 16
        ok, _, facts = checker.check_apk(self.make(unsigned, tail=block), require_signature=True)
        self.assertTrue(ok)
        self.assertTrue(facts["v2_or_later_signing_block"])

    def test_not_a_zip_fails(self):
        path = self.dir / "broken.apk"
        path.write_bytes(b"not a zip archive")
        ok, failures, _ = checker.check_apk(path)
        self.assertFalse(ok)
        self.assertTrue(failures[0].startswith("not a readable zip archive"))


if __name__ == "__main__":
    unittest.main()
