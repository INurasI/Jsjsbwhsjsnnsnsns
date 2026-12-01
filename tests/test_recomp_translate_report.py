"""Tests for tools/recomp_translate_report.py.

The parser self-test always runs. The end-to-end test needs a Recomp-Framework checkout in RECOMP_FRAMEWORK and
the capstone/lief packages in the interpreter running the tests; it translates synthetic images written here (two
functions each, no game bytes): an i386 PE32, which is the game's own format and goes to win32/tools/recomp_w32.py,
and an x86-64 PE32+ for tools/recomp64.py. It checks the counts and that the report carries no path or C source.
"""
import json
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import unittest

REPO = pathlib.Path(__file__).resolve().parent.parent
TOOL = REPO / "tools" / "recomp_translate_report.py"
FRAMEWORK = os.environ.get("RECOMP_FRAMEWORK", "")


def synthetic_pe32(path):
    """A minimal PE32 i386 image: .text with f1 (mov eax, 42; call f2; ret) and f2 (add eax, ecx; ret). No .pdata:
    the i386 translator finds functions from the entry point and call targets."""
    code = bytes([0xB8, 0x2A, 0, 0, 0, 0xE8, 0x06, 0, 0, 0, 0xC3])
    code += b"\xCC" * (0x10 - len(code))
    code += bytes([0x01, 0xC8, 0xC3])
    text_rva, base = 0x1000, 0x400000
    dos = bytearray(0x40)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x40)
    coff = struct.pack("<HHIIIHH", 0x14C, 1, 0, 0, 0, 0xE0, 0x0102)
    opt = bytearray(0xE0)
    struct.pack_into("<H", opt, 0x00, 0x10B)
    struct.pack_into("<I", opt, 0x04, 0x200)
    struct.pack_into("<I", opt, 0x10, text_rva)
    struct.pack_into("<I", opt, 0x14, text_rva)
    struct.pack_into("<I", opt, 0x18, 0x100000)
    struct.pack_into("<I", opt, 0x1C, base)
    struct.pack_into("<I", opt, 0x20, 0x1000)
    struct.pack_into("<I", opt, 0x24, 0x200)
    struct.pack_into("<HHHHHH", opt, 0x28, 4, 0, 0, 0, 4, 0)
    struct.pack_into("<I", opt, 0x38, 0x2000)
    struct.pack_into("<I", opt, 0x3C, 0x400)
    struct.pack_into("<H", opt, 0x44, 3)
    struct.pack_into("<H", opt, 0x46, 0x8160)
    struct.pack_into("<IIII", opt, 0x48, 0x100000, 0x1000, 0x100000, 0x1000)
    struct.pack_into("<I", opt, 0x5C, 16)
    text = bytearray(40)
    text[0:8] = b".text\0\0\0"
    struct.pack_into("<IIIIIIHHI", text, 8, 0x1000, text_rva, 0x200, 0x400, 0, 0, 0, 0, 0x60000020)
    out = bytearray(0x600)
    out[0:0x40] = dos
    out[0x40:0x44] = b"PE\0\0"
    out[0x44:0x44 + len(coff)] = coff
    out[0x58:0x58 + len(opt)] = opt
    out[0x58 + len(opt):0x58 + len(opt) + 40] = text
    out[0x400:0x400 + len(code)] = code
    pathlib.Path(path).write_bytes(bytes(out))


def synthetic_pe(path):
    """A minimal PE32+ x86-64 image: .text with f1 (calls f2) and f2, and .pdata with their unwind entries."""
    code = bytes([0xB8, 0x2A, 0, 0, 0, 0xE8, 0x06, 0, 0, 0, 0xC3])
    code += b"\xCC" * (0x10 - len(code))
    code += bytes([0x01, 0xC8, 0xC3])
    text_rva, pdata_rva, unwind_rva = 0x1000, 0x2000, 0x2018
    pdata = struct.pack("<III", text_rva, text_rva + 0x0B, unwind_rva)
    pdata += struct.pack("<III", text_rva + 0x10, text_rva + 0x13, unwind_rva)
    pdata += struct.pack("<BBBB", 1, 0, 0, 0)
    dos = bytearray(0x40)
    dos[0:2] = b"MZ"
    struct.pack_into("<I", dos, 0x3C, 0x40)
    coff = struct.pack("<HHIIIHH", 0x8664, 2, 0, 0, 0, 0xF0, 0x0022)
    opt = bytearray(0xF0)
    struct.pack_into("<H", opt, 0x00, 0x20B)
    struct.pack_into("<I", opt, 0x04, 0x200)
    struct.pack_into("<I", opt, 0x10, text_rva)
    struct.pack_into("<I", opt, 0x14, text_rva)
    struct.pack_into("<Q", opt, 0x18, 0x140000000)
    struct.pack_into("<I", opt, 0x20, 0x1000)
    struct.pack_into("<I", opt, 0x24, 0x200)
    struct.pack_into("<HHHHHH", opt, 0x28, 6, 0, 0, 0, 6, 0)
    struct.pack_into("<I", opt, 0x38, 0x3000)
    struct.pack_into("<I", opt, 0x3C, 0x400)
    struct.pack_into("<H", opt, 0x44, 3)
    struct.pack_into("<H", opt, 0x46, 0x8160)
    struct.pack_into("<QQQQ", opt, 0x48, 0x100000, 0x1000, 0x100000, 0x1000)
    struct.pack_into("<I", opt, 0x6C, 16)
    struct.pack_into("<II", opt, 0x70 + 3 * 8, pdata_rva, 0x1C)

    def section(name, vsize, rva, rawsize, rawptr, chars):
        s = bytearray(40)
        s[0:8] = name.ljust(8, b"\0")
        struct.pack_into("<IIIIIIHHI", s, 8, vsize, rva, rawsize, rawptr, 0, 0, 0, 0, chars)
        return s

    out = bytearray(0x800)
    out[0:0x40] = dos
    out[0x40:0x44] = b"PE\0\0"
    out[0x44:0x44 + len(coff)] = coff
    out[0x58:0x58 + len(opt)] = opt
    out[0x58 + len(opt):0x58 + len(opt) + 40] = section(b".text", 0x1000, text_rva, 0x200, 0x400, 0x60000020)
    out[0x58 + len(opt) + 40:0x58 + len(opt) + 80] = section(b".pdata", 0x1C, pdata_rva, 0x200, 0x600, 0x40000040)
    out[0x400:0x400 + len(code)] = code
    out[0x600:0x600 + len(pdata)] = pdata
    pathlib.Path(path).write_bytes(bytes(out))


class ParserSelfTest(unittest.TestCase):
    def test_self_test_passes(self):
        proc = subprocess.run([sys.executable, str(TOOL), "--self-test"], capture_output=True, text=True, timeout=60)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertIn("self-test ok", proc.stdout)


@unittest.skipUnless(FRAMEWORK and os.path.isfile(os.path.join(FRAMEWORK, "win32", "tools", "recomp_w32.py"))
                     and os.path.isfile(os.path.join(FRAMEWORK, "tools", "recomp64.py")),
                     "set RECOMP_FRAMEWORK to a Recomp-Framework checkout to run the translators")
class EndToEnd(unittest.TestCase):
    def run_report(self, tmp, exe):
        out = tmp / "report.json"
        cmd = [sys.executable, str(TOOL), "--framework", FRAMEWORK, "--exe", str(exe), "--out", str(out),
               "--work", str(tmp / "work"), "--jobs", "2",
               "--cc", "%s -m ziglang cc -target aarch64-linux-gnu" % sys.executable]
        proc = subprocess.run(cmd, capture_output=True, text=True, timeout=900)
        self.assertEqual(proc.returncode, 0, proc.stdout + proc.stderr)
        report = json.loads(out.read_text())
        # The scratch directory with the generated C is gone, and the report names no path or C source.
        self.assertFalse((tmp / "work").exists())
        text = out.read_text()
        self.assertNotIn(str(tmp), text)
        self.assertNotIn("uint32_t", text)
        self.assertNotIn("uint64_t", text)
        return report

    def test_i386_pe32_counts_and_no_source_in_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            exe = tmp / "synthetic32.exe"
            synthetic_pe32(exe)
            report = self.run_report(tmp, exe)
            self.assertEqual(report["framework"]["translator"], "win32/tools/recomp_w32.py")
            self.assertEqual(report["source"]["pe"], {"machine": "0x14c", "sections": 1})
            self.assertEqual(report["translator"]["exit_status"], 0)
            self.assertEqual(report["translator"]["functions"], 2)
            self.assertEqual(report["translator"]["unsupported"], {})
            self.assertEqual(report["output"]["functions_declared"], 2)
            self.assertEqual(report["compile"]["attempted"], 2)  # code_0000.c and tables.c
            self.assertEqual(report["compile"]["ok"], 2, report["compile"])

    def test_x64_pe32plus_counts_and_no_source_in_report(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = pathlib.Path(tmp)
            exe = tmp / "synthetic.exe"
            synthetic_pe(exe)
            report = self.run_report(tmp, exe)
            self.assertEqual(report["framework"]["translator"], "tools/recomp64.py")
            self.assertEqual(report["translator"]["functions"], 2)
            self.assertEqual(report["translator"]["pdata_functions"], 2)
            self.assertEqual(report["translator"]["unsupported"], {})
            self.assertEqual(report["source"]["pe"], {"machine": "0x8664", "sections": 2})
            self.assertNotIn("F_1400", json.dumps(report))


if __name__ == "__main__":
    unittest.main()
