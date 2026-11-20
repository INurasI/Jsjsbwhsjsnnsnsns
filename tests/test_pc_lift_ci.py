"""What a clean checkout owes these tools, asserted rather than assumed.

`.github/workflows/ci.yml` exists and its `validate` job runs `python3 -m unittest discover -s tests`, so
the suite is not the thing at risk here. What is at risk is everything the workflow *cannot* see: the C++
tests in the same directory are built by hand-listed `g++` lines, so a test file that no line names is
written, passes locally, and never runs again; the analysis tools need capstone and unicorn, which CI does
not install, so a module-level import would turn a green job red for a reason no one in the repo can fix;
and the committed reports are only worth diffing if they contain no machine-specific paths. Each test here
takes one of those gaps and makes it loud.

The analysis tools themselves cannot run in CI at all — no game image, no built runner — which is why they
are covered by their own tests plus the shell preflight in tools/pc_lift_emu_controls.sh rather than by an
integration job here.

The recursion guard is not decoration. The discovery test runs the suite in a subprocess, and the suite
contains this file, so the first version of it fork-bombed the sandbox: three levels deep was already
sixteen `python3 -m unittest` processes and the command died on a 900-second timeout with the tests still
green-looking at every level. `TMNT_CI_NESTED` is how the inner run knows to stand down from the checks
that only make sense in the outer one.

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

    def test_a_child_process_dependency_needs_a_skip_path_too(self):
        # the rule above watches module-level imports, which is not where this suite's real hazard lives:
        # pc_lift_emu_diff.py needs capstone and unicorn inside the *child*, so a test file can import
        # nothing and still require the rig. That is how `validate` went red for three pushes — five
        # fingerprint tests were green in the sandbox that wrote them, because /tmp/tmnt-analysis-tools
        # exists there, and failed on a runner where it does not.
        for path in sorted(TESTS.glob("test_*.py")):
            src = path.read_text()
            if "subprocess" not in src or "pc_lift_" not in src:
                continue
            self.assertTrue(
                any(word in src for word in ("skipIf", "skipUnless", "skipTest")),
                f"{path.name} runs an analysis tool as a subprocess but has no skip path, so a checkout "
                "without capstone/unicorn turns into a failure instead of a stated skip")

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


class WorkflowCoverageTests(unittest.TestCase):
    """A test nobody runs is worse than no test: it reads like coverage.

    The `validate` job builds the native host tests one `g++` line at a time, so adding a file under
    tests/ is only half of adding a test. These checks are what made that visible — the first two were
    written for this round's two new suites and failed on them immediately.
    """

    CI = REPO / ".github" / "workflows" / "ci.yml"

    def test_the_workflow_exists(self):
        self.assertTrue(self.CI.exists(),
                        "this class asserts things about CI; if the workflow is gone or moved, they are "
                        "not being asserted anywhere and should be deleted rather than left green")

    def test_every_native_host_test_is_built_by_ci(self):
        if not self.CI.exists():
            self.skipTest("no workflow in this checkout")
        workflow = self.CI.read_text()
        sources = sorted(path.name for path in (REPO / "tests").glob("test_*.cpp"))
        self.assertGreaterEqual(len(sources), 20,
                                f"only {len(sources)} native host tests found; the glob has stopped "
                                "describing where they live")
        # mention of the source file is not enough — it appears on the g++ input line of a step that may
        # never run the binary. Both halves have to be there: `-o /tmp/<stem>` builds it, and a line that is
        # just `/tmp/<stem>` runs it.
        unrun = [name for name in sources
                 if not (re.search(rf"-o (/\S+)/{name[:-4]}\b", workflow)
                         and re.search(rf"^\s+/\S+/{name[:-4]}\s*$", workflow, re.M))]
        self.assertEqual([], unrun,
                         "these native tests exist in tests/ but CI neither builds nor runs them: "
                         + ", ".join(unrun))

    def test_the_jni_translation_unit_is_type_checked(self):
        if not self.CI.exists():
            self.skipTest("no workflow in this checkout")
        workflow = self.CI.read_text()
        # tmnt_jni.cpp is only compiled by the NDK otherwise, i.e. behind a [build-apk] tag; the host
        # stubs under tests/host_stubs give the same signature errors without a device build
        self.assertIn("-fsyntax-only app/src/main/cpp/tmnt_jni.cpp", workflow,
                      "the JNI translation unit is back to being checked only by an APK build")
        for header in ("jni.h", "android/log.h", "GLES2/gl2.h"):
            self.assertTrue((TESTS / "host_stubs" / header).exists(),
                            f"tests/host_stubs/{header} is what makes that check compile; it is gone")

    def test_the_real_archive_harness_is_built_and_its_measurement_job_exists(self):
        if not self.CI.exists():
            self.skipTest("no workflow in this checkout")
        workflow = self.CI.read_text()
        # Two guarantees, and the first is deliberately about `validate` rather than "somewhere in CI": the
        # harness is the only thing that measures the app's own bounds against the real archive, the archive
        # is not in the repository, and a tool that no push builds rots until the one job that needs it
        # spends fifteen minutes of runner time discovering the compile error after downloading 757 MB.
        # So the rule is the same pair used for the native tests — build it, then run that exact binary:
        # a `-c` compile with no run line, or a run line for a path nothing built, both fail here.
        pair = re.search(r"-o (/tmp/\S*walk_host)\b[\s\S]{0,240}?\1 --self-test", workflow)
        self.assertIsNotNone(pair, "validate does not build and run tools/tmnt_pc_big42_walk_host.cpp; the "
                                   "harness that measures the archive has to be exercised by a push that "
                                   "needs no archive at all")
        # and the pair has to name the file that is actually in the tree, or a rename on one side only is
        # caught by CI's compiler and not by anything here
        source = REPO / "tools" / "tmnt_pc_big42_walk_host.cpp"
        self.assertTrue(source.exists(), "the harness source this check is written against is gone")
        self.assertIn(source.name, workflow, "the workflow no longer builds the harness source by name")
        self.assertIn("--out docs/artifacts/pc_big42_walk_host.json", workflow,
                      "the pc_real_archive job no longer writes the report the documents would quote, so "
                      "the bounds in PC_RESOURCE_DECODING.md have no committed measurement behind them")
    def test_the_apk_publish_step_reports_its_own_failure(self):
        if not self.CI.exists():
            self.skipTest("no workflow in this checkout")
        m = re.search(r"^      - name: Publish prerelease APK.*?(?=^      - name:)",
                      self.CI.read_text(), re.M | re.S)
        self.assertIsNotNone(m, "the step that attaches the built APK to a release is gone or renamed; the "
                               "device build has no delivery path and this check would pass vacuously")
        step = m.group(0)
        # This pins a failure that already happened. The APK compiled, `:app:testDebugUnitTest` passed, the
        # release step exited 1 — and that was the whole report, because the step's text lived in a job log
        # served from a host a reader here cannot reach, and the annotations carried only another step's
        # quota complaint. Three pushes were spent finding out that nothing was wrong with the build.
        self.assertIn("::error::", step,
                      "a publish failure has to reach the annotations API; an exit code alone left the last "
                      "one undiagnosable from this side")
        self.assertIn("if ! gh release create", step,
                      "gh's own message must be captured and echoed, not lost to the shell's exit status")
        # An assertion on the string "--json assets" was written first and proved worthless on its own
        # negative control: deleting the comparison left the read in place and the test stayed green. So the
        # rule is the whole shape — read the count, compare it, make a mismatch fatal.
        check = re.search(r'\[\s*"\$assets"\s*!=\s*"(\d+)"\s*\]; then(.*?)\n\s*fi\n', step, re.S)
        self.assertIsNotNone(check,
                             "the step reads the asset count but never turns a wrong count into a failure; a "
                             "release row with no APK attached is exactly what a reader must not be told is "
                             "published")
        self.assertIn("exit 1", check.group(2),
                      "the asset-count mismatch has to stop the job, not be mentioned")
        self.assertEqual("2", check.group(1), "this job attaches an APK and its sha256, so 2 is the payload; "
                                              "if the step ever ships something else, update this and the step")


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
