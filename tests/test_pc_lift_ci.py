"""What a clean checkout owes these tools, asserted rather than assumed.

The repository has no committed workflow, and the analysis tools cannot run in one anyway (no game
image, no built runner, no capstone or unicorn). So the honest bar is narrower than "CI runs
everything": the tests must be *discoverable*, they must not require the analysis environment, the
shell entry points must parse, and the committed reports must stay diffable on another machine.
Every test here passes with nothing installed but python3 and /bin/sh, which is exactly what makes
it worth having — it fails for a reason a fresh clone can act on.

The recursion guard is not decoration. The discovery test runs the suite in a subprocess, and the
suite contains this file, so the first version of it fork-bombed the sandbox: three levels deep was
already sixteen `python3 -m unittest` processes and the command died on a 900-second timeout with
the tests still green-looking at every level. `TMNT_CI_NESTED` is how the inner run knows to stand
down from the checks that only make sense in the outer one.

"""
from __future__ import annotations

import ast
import os
import re
import shutil
import subprocess
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
TESTS = REPO / "tests"
TOOLS = REPO / "tools"

# set in the child environment by the discovery test itself
NESTED = os.environ.get("TMNT_CI_NESTED") == "1"

# every module that exercises a PC-lift analysis tool, by the name the suite has to find
EXPECTED = [
    "test_pc_lift_anchor_audit.py",
    "test_pc_lift_hole_survey.py",
    "test_pc_lift_image_fingerprint.py",
    "test_pc_lift_report_check.py",
]
SHELL = ["pc_lift_emu_controls.sh"]


class DiscoverabilityTests(unittest.TestCase):
    @unittest.skipIf(NESTED, "this is the check that spawns the inner run; running it there recurses")
    def test_the_analysis_tool_tests_are_discovered_by_a_bare_unittest_run(self):
        # the invocation a CI job or a tired human types, from the repo root, with no environment setup:
        # if one of these modules is missing from the count, the suite is not running it, which for a
        # tests/ directory without __init__.py means a renamed or misplaced file rather than a fluke
        if not shutil.which("python3"):                      # pragma: no cover
            self.skipTest("no python3 on PATH")
        env = dict(os.environ, TMNT_CI_NESTED="1")
        cp = subprocess.run(["python3", "-m", "unittest", "discover", "-s", "tests", "-p", "test_*.py",
                             "-v"], capture_output=True, text=True, cwd=str(REPO), env=env, timeout=600)
        out = cp.stdout + cp.stderr
        self.assertEqual(cp.returncode, 0, out[-3000:])
        for name in EXPECTED:
            self.assertIn(name[:-3], out, f"{name} is not in the discovered set:\n{out[-1500:]}")
        m = re.search(r"Ran (\d+) tests", out)
        self.assertIsNotNone(m, out[-500:])
        self.assertGreaterEqual(int(m.group(1)), 80,
                                "the suite is smaller than the tools it is supposed to cover")

    def test_no_analysis_input_is_required_to_run_them(self):
        # the four files above are the contract that `python3 -m unittest` works on a machine with nothing
        # installed: capstone belongs inside a helper with a skip reason, never at module level
        for name in EXPECTED:
            src = (TESTS / name).read_text()
            tree = ast.parse(src)
            for node in tree.body:
                if isinstance(node, (ast.Import, ast.ImportFrom)):
                    mod = node.names[0].name if isinstance(node, ast.Import) else (node.module or "")
                    self.assertNotIn(mod.split(".")[0], ("capstone", "unicorn"),
                                     f"{name} imports an analysis dependency at module level, which turns "
                                     "a missing pip install into an import error instead of a skip")
            # a module-level `import capstone` would turn a missing pip install into an error; the accepted
            # shape is a try/except at module level feeding a skipUnless reason, which the top-level walk
            # above already allows (it only sees the Try node). Prose that merely mentions capstone is not
            # a dependency, so the skip-path requirement keys off the import statement, not the word.
            if re.search(r"^\s*(import capstone|from capstone import|import unicorn|from unicorn import)",
                         src, re.M):
                self.assertTrue("skipUnless" in src or "skipTest" in src,
                                f"{name} imports an analysis dependency without a skip path")

    def test_the_tool_modules_compile_and_the_line_has_not_been_deleted(self):
        for py in sorted(TOOLS.glob("pc_lift_*.py")):
            ast.parse(py.read_text(), filename=str(py))
        self.assertGreaterEqual(len(list(TOOLS.glob("pc_lift_*.py"))), 8,
                                "fewer analysis tools than the documents describe")


class ShellTests(unittest.TestCase):
    def test_the_control_driver_parses(self):
        if not shutil.which("sh"):                           # pragma: no cover
            self.skipTest("no /bin/sh on this platform")
        for name in SHELL:
            script = TOOLS / name
            self.assertTrue(script.exists(), f"{name} is gone; the docs still tell people to run it")
            cp = subprocess.run(["sh", "-n", str(script)], capture_output=True, text=True)
            self.assertEqual(cp.returncode, 0, f"{name}: {cp.stderr}")

    def test_the_control_suite_refuses_to_run_without_its_inputs(self):
        # preflight is the whole story on a machine that has none of them, so *that* branch is the one to
        # pin: non-zero exit, and the reason names files instead of being a python traceback
        if not shutil.which("sh"):                           # pragma: no cover
            self.skipTest("no /bin/sh on this platform")
        script = TOOLS / "pc_lift_emu_controls.sh"
        cp = subprocess.run(["sh", str(script), "/definitely-not-here"], capture_output=True, text=True,
                            cwd=str(REPO), env={"PATH": "/usr/bin:/bin", "HOME": "/tmp"}, timeout=120)
        self.assertNotEqual(cp.returncode, 0,
                            "the suite started without its inputs, so preflight is not guarding it")
        self.assertIn("missing:", cp.stderr, cp.stderr + cp.stdout)
        self.assertIn("Analysis environment", cp.stderr,
                      "the failure has to point at the section that explains how to rebuild the inputs")


class ArtifactShapeTests(unittest.TestCase):
    # (an "every artifact is cited by name somewhere" test was written and deleted: the status document
    # names the directory and the report checker enumerates the files, which is the same guarantee without
    # thirteen rows of prose to maintain by hand each time a control row is added)
    def test_the_shipped_reports_have_no_absolute_paths(self):
        # paired with the checker's rule for future ones: what is committed must be diffable on another
        # machine, because that is the only reason the control suite can be reproduced at all
        for path in sorted((REPO / "docs" / "artifacts").glob("*.json")):
            txt = path.read_text()
            m = re.search(r"/tmp/[A-Za-z0-9_./-]*|/home/[A-Za-z0-9_./-]*", txt)
            self.assertIsNone(m, f"{path.name} embeds a machine-specific path ({m and m.group(0)}); "
                                "scrub it the way the `command` fields already use <placeholders>")


if __name__ == "__main__":
    unittest.main()
