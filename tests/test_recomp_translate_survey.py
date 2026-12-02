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


class SiteBytesTest(unittest.TestCase):
    def test_trap_sites_are_classified_by_the_bytes_at_their_address(self):
        try:
            import lief  # noqa: F401
        except ImportError:
            self.skipTest("lief is not installed")
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "synthetic32.exe"
            _fixture.synthetic_pe32(exe)
            data = bytearray(exe.read_bytes())
            # .text at file offset 0x400 (RVA 0x1000). code+0x40: ret, int3 (padding after a terminator);
            # code+0x42: pop ds (0x1F); code+0x43: push fs (0F A0); code+0x46: nop, int3 (inside code).
            base_va = 0x400000 + 0x1000
            data[0x400 + 0x40:0x400 + 0x47] = bytes([0xC3, 0xCC, 0x1F, 0x0F, 0xA0, 0x90, 0xCC])
            exe.write_bytes(bytes(data))
            sites = [(base_va + 0x41, "int3"), (base_va + 0x42, "pop"), (base_va + 0x43, "push"),
                     (base_va + 0x46, "int3")]
            out = survey.classify_sites(str(exe), sites)
        self.assertEqual(out["int3"], {"after_terminator": 1, "other": 1}, out)
        self.assertEqual(out["by_opcode"], {"1f": 1, "0fa0": 1}, out)
        self.assertEqual(out["unreadable"], 0)


class TrapPredecessorTest(unittest.TestCase):
    def test_trap_sites_are_classified_by_what_precedes_them(self):
        try:
            import lief  # noqa: F401
            import capstone  # noqa: F401
        except ImportError:
            self.skipTest("lief and capstone are needed")
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "synthetic32.exe"
            _fixture.synthetic_pe32(exe)
            data = bytearray(exe.read_bytes())
            # .text file offset 0x400 = VA 0x401000. Each site is written to the image at its address:
            # 0x401100 jmp [eax*4+0x401100] (FF 24 85 ...), ending at 0x401107, where an inline table of two code
            #   addresses starts (site 1: pop es after a memory jump, a table run);
            # 0x401120 nop, 0x401121 int3 (site 2: fall-through after a nop);
            # 0x401130 ret, 0x401131 push es (site 3: fall-through after a ret);
            # 0x401140 int3, reached from 0x401131 by a jump, not by fall-through (site 4).
            data[0x500:0x507] = bytes([0xFF, 0x24, 0x85, 0x00, 0x11, 0x40, 0x00])
            data[0x507:0x50F] = bytes([0x00, 0x11, 0x40, 0x00, 0x04, 0x11, 0x40, 0x00])
            data[0x520:0x522] = bytes([0x90, 0xCC])
            data[0x530:0x532] = bytes([0xC3, 0x06])
            data[0x540] = 0xCC
            exe.write_bytes(bytes(data))
            gen = pathlib.Path(tmp) / "gen"
            gen.mkdir()
            trap = 'bad_insn(c, 0x%xu, "%s"); return; /*@%x*/'
            (gen / "code_0000.c").write_text("\n".join([
                "void F_401100(CPU *c) {",
                "  x(c); /*@401100*/",
                "  " + trap % (0x401107, "pop es", 0x401107),
                "}",
                "void F_401120(CPU *c) {",
                "  y(c); /*@401120*/",
                "  " + trap % (0x401121, "int3", 0x401121),
                "  w(c); /*@401130*/",
                "  " + trap % (0x401131, "push es", 0x401131),
                "  " + trap % (0x401140, "int3", 0x401140),
                "}",
            ]))
            out = survey.trap_predecessors(str(gen), str(exe))
        self.assertEqual(out["sites"], 4, out)
        self.assertEqual(out["adjacent"], 3, out)
        self.assertEqual(out["not_adjacent"], 1, out)
        self.assertEqual(out["table_run_at_site"], 1, out)
        self.assertEqual(out["function_start"], 0, out)
        self.assertEqual(out["by_predecessor"], {"other": 2, "jmp_mem": 1, "ret": 1}, out)
        self.assertEqual(out["by_mnemonic"]["int3"], {"other": 2}, out)
        self.assertEqual(out["by_mnemonic"]["pop"], {"jmp_mem": 1}, out)


class TrapReferenceTest(unittest.TestCase):
    def test_trap_sites_are_counted_by_the_first_branch_that_reaches_them(self):
        try:
            import lief  # noqa: F401
            import capstone  # noqa: F401
        except ImportError:
            self.skipTest("lief and capstone are needed")
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "synthetic32.exe"
            _fixture.synthetic_pe32(exe)
            data = bytearray(exe.read_bytes())
            data[0x500:0x507] = bytes([0xFF, 0x24, 0x85, 0x00, 0x11, 0x40, 0x00])   # jmp [table]: 0x401100
            data[0x520:0x522] = bytes([0x90, 0xCC])                                 # nop; int3 at 0x401121
            data[0x522:0x524] = bytes([0x74, 0xFD])                                 # je 0x401121 at 0x401122
            data[0x530:0x532] = bytes([0xC3, 0x06])                                 # ret; push es at 0x401131
            data[0x540] = 0xCC                                                      # int3 at 0x401140
            exe.write_bytes(bytes(data))
            gen = pathlib.Path(tmp) / "gen"
            gen.mkdir()
            trap = 'bad_insn(c, 0x%xu, "%s"); return; /*@%x*/'
            (gen / "code_0000.c").write_text("\n".join([
                "void F_401100(CPU *c) {",
                "  switch (c->eax) { case 0x401107u: goto L_401107; } /*@401100*/",
                "L_401107:;",
                "  " + trap % (0x401107, "pop es", 0x401107),
                "}",
                "void F_401120(CPU *c) {",
                "  L_401121:;",
                "  " + trap % (0x401121, "int3", 0x401121),
                "  if (c->z) goto L_401121; /*@401122*/",
                "  goto L_401131; /*@401100*/",
                "  L_401131:;",
                "  " + trap % (0x401131, "push es", 0x401131),
                "  " + trap % (0x401140, "int3", 0x401140),
                "}",
            ]))
            out = survey.trap_references(str(gen), str(exe))
        self.assertEqual(out["sites"], 4, out)
        self.assertEqual(out["referenced"], 3, out)
        self.assertEqual(out["unreferenced"], 1, out)
        self.assertEqual(out["by_first_branch"], {"switch_case": 1, "jcc": 1, "jmp_mem": 1}, out)
        self.assertEqual(out["runs"]["count"], 4, out)
        self.assertEqual(out["runs"]["by_length"]["1"], 4, out)


class TrapAfterCallTest(unittest.TestCase):
    def test_an_int3_right_after_a_call_is_classified_by_its_callee(self):
        try:
            import lief  # noqa: F401
            import capstone  # noqa: F401
        except ImportError:
            self.skipTest("lief and capstone are needed")
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "synthetic32.exe"
            _fixture.synthetic_pe32(exe)
            data = bytearray(exe.read_bytes())
            # the fixture's f1 at 0x401000 is: mov eax,42; call 0x401010 (E8 at 0x401005, 5 bytes); ret at 0x40100A.
            # Replace that ret with int3, so the trap directly follows the call. f2 at 0x401010 has a ret.
            data[0x40A] = 0xCC
            exe.write_bytes(bytes(data))
            gen = pathlib.Path(tmp) / "gen"
            gen.mkdir()
            (gen / "code_0000.c").write_text("\n".join([
                "void F_401000(CPU *c) {",
                "  mov(c); /*@401000*/",
                "  call(c); /*@401005*/",
                "  bad_insn(c, 0x40100Au, \"int3\"); return; /*@40100a*/",
                "}",
                "void F_401010(CPU *c) {",
                "  add(c); /*@401010*/",
                "  ret(c); /*@401012*/",
                "}",
            ]))
            out = survey.trap_predecessors(str(gen), str(exe))
        self.assertEqual(out["adjacent"], 1, out)
        self.assertEqual(out["int3_after"]["after_call"]["internal_with_ret"], 1, out)
        self.assertEqual(out["int3_after"]["after_call"]["internal_no_ret"], 0, out)


class BadInsnCensusTest(unittest.TestCase):
    def test_trap_sites_are_counted_by_mnemonic(self):
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        line = 'bad_insn(c, 0x%xu, "%s %s"); return; /* %s */'
        with tempfile.TemporaryDirectory() as tmp:
            gen = pathlib.Path(tmp)
            (gen / "code_0000.c").write_text("\n".join([
                line % (0x401000, "pop", "ds", "pop ds"),
                line % (0x401004, "pop", "es", "pop es"),
                line % (0x401008, "push", "fs", "push fs"),
                "void F_1(CPU *c) { /* no trap here */ }",
            ]))
            (gen / "funcs.h").write_text(line % (1, "pop", "ds", "pop ds"))  # not a code unit: not counted
            census = survey.bad_insn_census(str(gen))
        self.assertEqual(census["sites"], 3)
        self.assertEqual(census["by_mnemonic"], {"pop": 2, "push": 1})


class RuntimeGapTest(unittest.TestCase):
    def test_counts_plain_and_mangled_names_against_runtime_identifiers(self):
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        pairs = {("kernel32.dll", "CreateFileA"), ("kernel32.dll", "NotThere"), ("user32.dll", "CreateFileA"),
                 ("base.dll", "?Malloc@Allocator@ubi@@QAEPAXI@Z")}
        ids = {"CreateFileA", "other"}
        gap = survey.runtime_gap(pairs, ids)
        self.assertEqual(gap["unique_names"], 3)
        self.assertEqual(gap["plain_names"], 2)
        self.assertEqual(gap["plain_covered"], 1)
        self.assertEqual(gap["plain_not_covered"], 1)
        self.assertEqual(gap["mangled_names"], 1)
        self.assertEqual(gap["by_library"]["kernel32.dll"], {"unique": 2, "covered": 1})

    def test_runtime_identifiers_read_only_the_runtime_sources(self):
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        with tempfile.TemporaryDirectory() as tmp:
            rt = pathlib.Path(tmp) / "win32" / "runtime"
            rt.mkdir(parents=True)
            (rt / "kernel32.c").write_text("int CreateFileA(void) { return 0; }")
            (rt / "notes.txt").write_text("LoadLibraryA")
            ids = survey.runtime_identifiers(tmp)
        self.assertIn("CreateFileA", ids)
        self.assertNotIn("LoadLibraryA", ids)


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

    def test_code_refs_to_module_names_and_calls_are_counted(self):
        try:
            import lief  # noqa: F401
        except ImportError:
            self.skipTest("lief is not installed")
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "synthetic32.exe"
            _fixture.synthetic_pe32(exe)
            data = bytearray(exe.read_bytes())
            # .text starts at file offset 0x400 (RVA 0x1000, image base 0x400000). The name goes at code offset
            # 0x100, and a push imm32 of its address at code offset 0x13, where the linear sweep starts an instruction.
            name_va = 0x400000 + 0x1000 + 0x100
            data[0x400 + 0x100:0x400 + 0x100 + 10] = b"base.dll\0\0"
            data[0x400 + 0x13:0x400 + 0x18] = bytes([0x68]) + name_va.to_bytes(4, "little")
            exe.write_bytes(bytes(data))
            code = survey.call_summary(str(exe))
        self.assertTrue(code["parsed"])
        self.assertEqual(code["string_refs"]["immediate_hits"], 1, code)
        self.assertEqual(code["string_refs"]["by_name"], {"base.dll/ascii": 1}, code)
        self.assertEqual(code["string_occurrences_mapped"]["base.dll/ascii"], 1, code)
        self.assertEqual(code["calls"]["through_import_slot"], 0)
        self.assertEqual(code["string_refs"]["absolute_operand_hits"], 0, code)

    def test_recursive_reach_from_the_entry_point(self):
        try:
            import lief  # noqa: F401
        except ImportError:
            self.skipTest("lief is not installed")
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        with tempfile.TemporaryDirectory() as tmp:
            exe = pathlib.Path(tmp) / "synthetic32.exe"
            _fixture.synthetic_pe32(exe)
            reach = survey.reach_summary(str(exe))
        # entry f1 (mov, call f2, ret) and f2 (add, ret): five instructions, one direct call, no indirect transfers
        self.assertTrue(reach["parsed"])
        self.assertEqual(reach["reached"]["instructions"], 5, reach)
        self.assertEqual(reach["reached"]["direct_calls"], 1, reach)
        self.assertEqual(reach["reached"]["indirect_jumps"], 0, reach)

    def test_import_slot_calls_are_named_for_launch_apis(self):
        try:
            import lief  # noqa: F401
        except ImportError:
            self.skipTest("lief is not installed")
        import glob
        samples = glob.glob(os.path.join(os.path.dirname(os.__file__), "..", "site-packages", "setuptools",
                                         "cli-32.exe"))
        samples += glob.glob(os.path.join(sys.prefix, "lib", "python*", "site-packages", "setuptools", "cli-32.exe"))
        if not samples:
            self.skipTest("no sample PE32 with imports in this interpreter")
        sys.path.insert(0, str(REPO / "tools"))
        import recomp_translate_survey as survey
        code = survey.call_summary(samples[0])
        self.assertGreater(code["calls"]["through_import_slot"], 100)
        self.assertIn("CreateProcessA", code["calls"]["named"])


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
                self.assertIn("link", m, m)
                self.assertTrue(m["link"]["link"]["ok"], m["link"])
                self.assertEqual(m["link"]["link"]["undefined_symbols"], 0)
            text = out.read_text()
            self.assertNotIn(str(tmp), text)
            self.assertNotIn("protect", text)
            self.assertNotIn("uint32_t", text)


if __name__ == "__main__":
    unittest.main()
