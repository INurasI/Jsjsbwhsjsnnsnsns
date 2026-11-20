"""The anchor audit's sweep base, pinned.

The audit reconstructs each lifted body's claimed instructions by running capstone over the image bytes
and labelling them with addresses. Those addresses have to come from the same place the bytes are read
from — the body's first claimed VA. The tool used to label them from the *entry* VA the body is
registered under instead, so every body whose two disagree (73 of them in the shipped batch, counted by
the `entry VA != first claimed insn` annotation) had its whole decoded map shifted and could never come
out "anchored" whatever its bytes said. This test builds exactly that shape, with the two VAs two bytes
apart, and requires the body to be judged on its bytes.

It runs the tool as a subprocess over a 7 MB sparse fixture rather than calling a function, because the
logic under test lives in `main()`; `--sec-*` overrides do not exist on this tool, so the fixture is
laid out at the real section offsets.
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import struct

try:
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    HAVE = True
    WHY = ""
except Exception as exc:                                    # pragma: no cover - depends on the venv
    HAVE = False
    WHY = f"{type(exc).__name__}: {exc}"

SEC_VA, SEC_RAW = 0x00401000, 0x006EE000
REPO = Path(__file__).resolve().parent.parent
TOOLS = REPO / "tools"

# three 6-byte `mov r32, dword ptr [abs]` encodings, so instruction spacing is known and each
# instruction carries an address the fixture can also find by eye
INS = [bytes.fromhex("8b" + reg + struct.pack("<I", imm).hex())
       for reg, imm in zip(("05", "0d", "15"), (0x12345678, 0x23456789, 0x3456789a))]


def text_of(raw: bytes) -> str:
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = False
    ins = next(iter(md.disasm(raw, 0)))
    return f"{ins.mnemonic} {ins.op_str}"


def write_fixture(td: Path, body: str) -> tuple[Path, Path]:
    lift = td / "recomp_candidates.c"
    lift.write_text(body)
    img = td / "unpacked.exe"
    with img.open("wb") as f:
        f.truncate(SEC_RAW + 0x1000)                       # sparse: only the code region is written
        f.seek(SEC_RAW)
        f.write(b"".join(INS))                              # real bytes at SEC_VA, 6 bytes apart
    return lift, img


def run_audit(lift: Path, img: Path, report: Path) -> dict:
    env = dict(os.environ)
    if HAVE:
        # capstone is installed to a --target directory in the analysis sandbox, so the child needs it
        # on its path the same way the parent found it
        import capstone
        cap_dir = str(Path(capstone.__file__).resolve().parent.parent)
        env["PYTHONPATH"] = os.pathsep.join(x for x in (cap_dir, env.get("PYTHONPATH", "")) if x)
    cp = subprocess.run([sys.executable, str(TOOLS / "pc_lift_anchor_audit.py"),
                         "--lift", str(lift), "--image", str(img), "--report", str(report)],
                        capture_output=True, text=True, env=env, cwd=str(REPO))
    assert cp.returncode == 0, cp.stdout + cp.stderr
    return json.loads(report.read_text())


@unittest.skipUnless(HAVE, f"needs capstone for the audit itself ({WHY})")
class AnchorAuditSweepBaseTests(unittest.TestCase):
    def test_a_body_with_a_shifted_entry_va_is_still_judged_on_its_bytes(self):
        # RECOMP_ENTER names 0x401002 while the first claimed instruction is 0x401000: the shape that
        # used to shift the whole comparison. The claims below are exactly what the fixture's bytes are,
        # so the only possible verdict is "anchored".
        claims = "".join(f"    /* 0x{SEC_VA + 6 * i:08X}: {text_of(INS[i])} */;\n" for i in range(3))
        body = (f"void sub_00401000(void) {{\n    RECOMP_ENTER(0x{SEC_VA + 2:08X}u);\n\n"
                + claims + "\n    return;\n}\n")
        with tempfile.TemporaryDirectory() as td:
            tdp = Path(td)
            lift, img = write_fixture(tdp, body)
            rep = run_audit(lift, img, tdp / "audit.json")
        per = rep["per_function"]["sub_00401000"]
        self.assertEqual(per["class"], "anchored",
                         f"entry/first-claim disagreement must not decide the class: {per}")
        self.assertEqual(per["matched"], per["insns"])
        self.assertEqual(rep["classes"].get("entry VA != first claimed insn"), 1,
                         "the disagreement is still reported, it just does not corrupt the verdict")

    def test_the_report_says_which_tool_and_inputs_produced_it(self):
        # the shipped counts are pending a re-run because the *tool* changed, and the inputs are not in
        # git; a report that records the tool digest, the capstone version and the input digests is what
        # lets a later reader tell "re-measured and it moved" from "re-measured with a different image"
        body = (f"void sub_00401000(void) {{\n    RECOMP_ENTER(0x{SEC_VA:08X}u);\n\n"
                f"    /* 0x{SEC_VA:08X}: {text_of(INS[0])} */;\n\n    return;\n}}\n")
        with tempfile.TemporaryDirectory() as td:
            tdp = Path(td)
            lift, img = write_fixture(tdp, body)
            rep = run_audit(lift, img, tdp / "audit.json")
            env = rep["environment"]
            self.assertEqual(sorted(env["inputs"]), ["recomp_candidates.c", "unpacked.exe"],
                             "inputs are named by basename, so the report stays comparable across "
                             "machines; a stray path would make two identical runs look different")
            self.assertNotIn(str(tdp), json.dumps(rep))
            self.assertEqual(env["capstone"], __import__("capstone").__version__,
                             "the decoder the audit shares with the lift, recorded because a capstone "
                             "change can move these counts without any input changing")
            self.assertEqual(len(env["tool_sha256"]), 16)
            import hashlib
            self.assertEqual(env["tool_sha256"],
                             hashlib.sha256((TOOLS / "pc_lift_anchor_audit.py").read_bytes()).hexdigest()[:16],
                             "the digest must be of the file that was actually executed")

    def test_a_claim_inside_another_instruction_is_reported_as_off_sweep(self):
        # the audit's vocabulary, kept honest: a claim the linear sweep never lands on is "no such
        # instruction at that VA", which is about the sweep, not about the bytes being absent
        txt = [text_of(i) for i in INS]
        claims = (f"    /* 0x{SEC_VA:08X}: {txt[0]} */;\n"
                  f"    /* 0x{SEC_VA + 4:08X}: {txt[1]} */;\n")
        body = (f"void sub_00401000(void) {{\n    RECOMP_ENTER(0x{SEC_VA:08X}u);\n\n"
                + claims + "\n    return;\n}\n")
        with tempfile.TemporaryDirectory() as td:
            tdp = Path(td)
            lift, img = write_fixture(tdp, body)
            rep = run_audit(lift, img, tdp / "audit.json")
        per = rep["per_function"]["sub_00401000"]
        self.assertEqual(per["class"], "first-insn only")
        self.assertEqual(per["mismatch_kinds"], ["no such instruction at that VA in the section"])
        self.assertEqual(rep["first_mismatch_kind"], {"no such instruction at that VA in the section": 1})


if __name__ == "__main__":
    unittest.main()
