"""Tests for tools/antistatic_translate.py: the parsing of the translator's printed numbers and the categories.

The end-to-end run needs ANTISTATIC_DIR (a checkout of AntiStatic Recomp Toolkit) and a Python with capstone and
unicorn; it translates a synthetic PE32 (no game bytes) and checks that the report holds counts only.
"""
import importlib.util
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parent.parent
TOOL = REPO / "tools" / "antistatic_translate.py"
_spec = importlib.util.spec_from_file_location("antistatic_translate", TOOL)
tool = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(tool)

SAMPLE_LOG = """exception tables: 3 C++ (FuncInfo), 1 SEH scope tables; 2 handler funclets, 0 places to go on at
discovery: 120 functions, 4500 instructions, 2 errors (0.4s)
  error in 00401000 at 00401010: unexpected instruction
  no code at this entry (x): a stub that stops with a message
generated 118 functions, 9000 lines in 6 files, 4 warnings (1.2s)
imports: 30 from the runtime (12 distinct), 5 between modules (7 calls made direct)
"""


class ParseTest(unittest.TestCase):
    def test_the_printed_numbers_are_read(self):
        out = tool.parse_log(SAMPLE_LOG)
        self.assertEqual(out["discovery"], {"functions": 120, "instructions": 4500, "errors": 2})
        self.assertEqual(out["generated"], {"functions": 118, "lines": 9000, "files": 6, "warnings": 4})
        self.assertEqual(out["imports"], {"from_runtime": 30, "distinct": 12, "between_modules": 5, "calls_direct": 7})
        self.assertEqual(out["exceptions"], {"cxx_tables": 3, "seh_tables": 1})
        self.assertEqual(out["error_lines"], 1)
        self.assertEqual(out["error_categories"], {"unexpected instruction": 1})
        self.assertEqual(out["no_code_entries"], 1)

    def test_a_missing_line_gives_no_key(self):
        out = tool.parse_log("nothing printed\n")
        self.assertNotIn("discovery", out)
        self.assertEqual(out["error_lines"], 0)

    def test_categories_drop_numbers_and_addresses(self):
        self.assertEqual(tool.category("  jump table at 0x401a2c: no bound found 12"),
                         tool.category("  jump table at 0x4b0f10: no bound found 7"))
        self.assertNotIn("401a2c", tool.category("  jump table at 0x401a2c: no bound found"))

    def test_warning_counts_are_counted_by_category(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "warnings.txt"
            path.write_text("\n".join(["no bound at 0x401000", "no bound at 0x402000", "unsupported xyz 3"]))
            out = tool.warning_counts(str(path))
        self.assertEqual(out["lines"], 3)
        self.assertEqual(sorted(out["by_category"].values()), [1, 2])

    def test_runtime_coverage_counts_names_ordinals_and_gaps(self):
        with tempfile.TemporaryDirectory() as tmp:
            gen = pathlib.Path(tmp) / "gen"
            gen.mkdir()
            (gen / "funcs.h").write_text("#pragma once\n"
                                         "void w_KERNEL32_CreateFileA(CPU *c);\n"
                                         "void missing_w_KERNEL32_CreateFileA(CPU *c);\n"
                                         "void w_DSOUND_11(CPU *c);\n"
                                         "void w_USER32_NoSuchApiXyz(CPU *c);\n"
                                         "void F_00401000(CPU *c);\n")
            out = tool.runtime_coverage(str(REPO), str(gen))
        self.assertEqual(out["imports"], 3)
        self.assertEqual(out["ordinal"], 1)
        self.assertEqual(out["by_name_in_runtime"] + out["ordinal"] + out["not_in_runtime"], out["imports"])
        self.assertEqual(out["dlls"]["DSOUND"]["imports"], 1)
        self.assertEqual(out["dlls"]["USER32"]["by_name_in_runtime"], 0)

    def test_missing_warnings_file_is_zero(self):
        self.assertEqual(tool.warning_counts("/nonexistent/warnings.txt")["lines"], 0)


@unittest.skipUnless(os.environ.get("ANTISTATIC_DIR"), "needs ANTISTATIC_DIR (a checkout of the toolkit)")
class EndToEndTest(unittest.TestCase):
    def test_a_synthetic_image_is_translated_and_the_report_holds_counts_only(self):
        framework = os.environ["ANTISTATIC_DIR"]
        python = os.environ.get("ANTISTATIC_PYTHON", sys.executable)
        spec = importlib.util.spec_from_file_location("fixture", REPO / "tests" / "test_recomp_translate_report.py")
        fixture = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(fixture)
        with tempfile.TemporaryDirectory() as tmp:
            game = pathlib.Path(tmp) / "game"
            builds = pathlib.Path(tmp) / "builds"
            game.mkdir()
            builds.mkdir()
            exe = game / "SYN.EXE"
            fixture.synthetic_pe32(exe)
            import hashlib
            digest = hashlib.sha256(exe.read_bytes()).hexdigest()
            (builds / "syn.py").write_text(
                "NAME = 'syn'\nMODULES = [dict(file='SYN.EXE', sha256='%s')]\n"
                "EXTRA_ENTRIES = []\nNOT_ENTRIES = []\nJUMP_TABLES = {}\n"
                "NORETURN_IMPORTS = ['ExitProcess']\n" % digest)
            out = pathlib.Path(tmp) / "report.json"
            proc = subprocess.run([sys.executable, str(TOOL), "--framework", framework, "--game", str(game),
                                   "--builds", str(builds), "--out", str(out), "--work", str(pathlib.Path(tmp) / "w"),
                                   "--python", python], capture_output=True, text=True, timeout=600)
            self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
            text = out.read_text()
            report = json.loads(text)
        build = report["builds"][0]
        self.assertEqual(build["exit_status"], 0)
        self.assertEqual(build["discovery"]["functions"], 2)
        self.assertNotIn("SYN.EXE", text)


@unittest.skipUnless(os.environ.get("ANTISTATIC_DIR"), "needs ANTISTATIC_DIR (a checkout of the toolkit)")
class RunRefsTest(unittest.TestCase):
    def test_a_direct_call_into_a_run_is_found(self):
        spec = importlib.util.spec_from_file_location("refs_tool", REPO / "tools" / "antistatic_run_refs.py")
        refs_tool = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(refs_tool)
        import capstone
        spec2 = importlib.util.spec_from_file_location("fixture", REPO / "tests" / "test_recomp_translate_report.py")
        fixture = importlib.util.module_from_spec(spec2)
        spec2.loader.exec_module(fixture)
        sys.path.insert(0, os.path.join(os.environ["ANTISTATIC_DIR"], "translator"))
        from pe import PE
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "SYN.EXE"
            fixture.synthetic_pe32(exe)
            m = PE(str(exe))
            # the fixture's second function is the call target of the first (see synthetic_pe32)
            branch, operand, word = refs_tool.refs(m, m.entry + 0x10, m.entry + 0x11, capstone)
        self.assertEqual([mn for _, mn in branch], ["call"])
        self.assertEqual(branch[0][0], m.entry + 0x05)
        self.assertEqual((operand, word), ([], []))


if __name__ == "__main__":
    unittest.main()
