"""Tests for tools/recomp_translate_survey.py.

The selection self-test always runs. The end-to-end test needs RECOMP_FRAMEWORK (a Recomp-Framework checkout) and
the capstone/lief/ziglang packages; it builds a zip of synthetic i386 images (no game bytes) under game module names
plus a protection-like module that must be left out, and checks the survey's counts and that nothing else is in the
report.
"""
import importlib.util
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest
import zipfile

REPO = pathlib.Path(__file__).resolve().parent.parent
TOOL = REPO / "tools" / "recomp_translate_survey.py"
FRAMEWORK = os.environ.get("RECOMP_FRAMEWORK", "")

_spec = importlib.util.spec_from_file_location("rts_fixture", pathlib.Path(__file__).with_name(
    "test_recomp_translate_report.py"))
_fixture = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_fixture)


class SelectionTest(unittest.TestCase):
    def test_self_test_passes(self):
        proc = subprocess.run([sys.executable, str(TOOL), "--self-test"], capture_output=True, text=True, timeout=60)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("self-test ok", proc.stdout)


class LinkSummaryTest(unittest.TestCase):
    def test_import_table_and_loader_names_are_counted(self):
        try:
            import lief  # noqa: F401
        except ImportError:
            self.skipTest("lief is not installed")
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "synthetic32.exe"
            _fixture.synthetic_pe32(exe)
            # a string the loader would use, planted in the image bytes
            exe.write_bytes(exe.read_bytes() + b"LoadLibraryA\0GetProcAddress\0base.dll\0")
            summary = survey.link_summary(str(exe))
        self.assertEqual(summary["imports"]["libraries"], 0)
        self.assertEqual(summary["imports"]["game_modules_imported"], [])
        self.assertEqual(summary["exports"], 0)
        self.assertEqual(summary["loader_name_hits"]["loadlibrarya"], 1)
        self.assertEqual(summary["loader_name_hits"]["getprocaddress"], 1)
        self.assertEqual(summary["string_hits"]["base.dll"], 1)
        self.assertNotIn("error", summary)


@unittest.skipUnless(FRAMEWORK and os.path.isfile(os.path.join(FRAMEWORK, "win32", "tools", "recomp_w32.py")),
                     "set RECOMP_FRAMEWORK to a Recomp-Framework checkout to run the survey")
class EndToEnd(unittest.TestCase):
    def test_game_modules_only_and_counts_only(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            exe = tmp / "synthetic32.exe"
            _fixture.synthetic_pe32(exe)
            archive = tmp / "archive.zip"
            d = "Teenage Mutant Ninja Turtles/"
            with zipfile.ZipFile(archive, "w") as z:
                z.write(exe, d + "TMNTGame.exe")
                z.write(exe, d + "base.dll")
                z.writestr(d + "protect.dll", b"not a game module")
                z.writestr(d + "d3dx9_24.dll", b"redistributable")
            out = tmp / "survey.json"
            # the work directory does not exist yet: the survey must create it, as CI's scratch dir may be gone
            cmd = [sys.executable, str(TOOL), "--archive", str(archive), "--framework", FRAMEWORK,
                   "--out", str(out), "--work", str(tmp / "scratch"), "--jobs", "2",
                   "--python", sys.executable, "--cc", "%s -m ziglang cc -target aarch64-linux-gnu" % sys.executable]
            proc = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            doc = json.loads(out.read_text())
            self.assertEqual([m["module"] for m in doc["modules"]], ["base.dll", "TMNTGame.exe"])  # sorted by base name
            for m in doc["modules"]:
                self.assertEqual(m["translator"]["exit_status"], 0)
                self.assertEqual(m["translator"]["functions"], 2)
                self.assertEqual(m["compile"]["ok"], m["compile"]["attempted"])
            text = out.read_text()
            self.assertNotIn(str(tmp), text)
            self.assertNotIn("protect", text)
            self.assertNotIn("uint32_t", text)


if __name__ == "__main__":
    unittest.main()
