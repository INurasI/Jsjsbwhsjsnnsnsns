"""Mechanism tests for `tools/pc_lift_hole_survey.py`.

The survey exists to tell four causes of an off-sweep instruction claim apart, so each branch needs a
different fixture and the fixtures here are hand-built: a 32 KiB code section plus a lift file whose
provenance comments are generated from capstone's *own* output on those bytes. Deriving the expected
text from capstone rather than writing it by hand is deliberate — a spelling difference between
capstone versions must not turn into a test failure, and it must not turn into a fake "hole" either.

Nothing here touches the game. The reconstructed image and the lift output live outside the repository
(the analysis scratch tree is documented in docs/PC_RECOMPILATION_STATUS.md) and can go missing, which
is exactly when it matters that the tool's branches are still known to work. What these tests do NOT
establish is the measurement itself: the counts over the 1,818 lifted bodies need the real image.
"""
from __future__ import annotations

import struct
import tempfile
import unittest
from pathlib import Path

try:
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    from tools import pc_lift_hole_survey as hs
    HAVE = True
    WHY = ""
except Exception as exc:                                    # pragma: no cover - depends on the venv
    HAVE = False
    WHY = f"{type(exc).__name__}: {exc}"

SEC_VA, SEC_LEN = 0x1000, 0x8000

# five `mov r32, dword ptr [abs]` encodings (8b /mod imm32), each 6 bytes and each naming a distinct
# absolute address: the address is what lets the second-copy probe locate a claim elsewhere in the
# section, and a fixed 6-byte size is what lets the fixtures talk about spacing at all.
LOADS = [bytes.fromhex("8b" + reg + struct.pack("<I", imm).hex())
         for reg, imm in zip(("05", "0d", "15", "1d", "35"),
                             (0x12345678, 0x23456789, 0x3456789a, 0x456789ab, 0x56789abc))]


def ins_text(raw: bytes) -> tuple[str, int]:
    """(normalized-as-claimed text, size) for one instruction, straight from capstone."""
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = False
    ins = next(iter(md.disasm(raw, 0)))
    return f"{ins.mnemonic} {ins.op_str}", ins.size


def section(patches) -> bytes:
    sec = bytearray(SEC_LEN)
    for va, raw in patches:
        off = va - SEC_VA
        sec[off:off + len(raw)] = raw
    return bytes(sec)


def lift_text(funcs) -> str:
    """funcs: [(function name, [(claimed VA, instruction text), ...]), ...] as the lift's own file shape."""
    out = []
    for name, claims in funcs:
        out.append(f"void {name}(void) {{\n    RECOMP_ENTER(0x{claims[0][0]:08X}u);\n\n")
        for va, txt in claims:
            out.append(f"    /* 0x{va:08X}: {txt} */;\n")
        out.append("\n    return;\n}\n\n")
    return "".join(out)


def run(patches, funcs, sweep=2048):
    with tempfile.TemporaryDirectory() as td:
        f = Path(td) / "recomp_candidates.c"
        f.write_text(lift_text(funcs))
        return hs.survey(f, section(patches), SEC_VA, SEC_LEN, sweep, 4)


@unittest.skipUnless(HAVE, f"needs capstone and the analysis modules ({WHY})")
class HoleSurveyTests(unittest.TestCase):
    def test_a_body_whose_bytes_are_where_it_says_is_not_a_hole(self):
        raws = LOADS
        texts = [ins_text(r) for r in raws]
        v0 = 0x2000
        patches = [(v0 + 6 * i, raw) for i, raw in enumerate(raws)]
        claims = [(v0 + 6 * i, texts[i][0]) for i in range(len(raws))]
        holes = run(patches, [("sub_00002000", claims)])
        self.assertEqual(holes, [], "a faithful body must not be reported as a hole")

    def test_a_shift_in_the_claim_spacing_is_reported_as_shifted_not_missing(self):
        raws = LOADS
        texts = [ins_text(r) for r in raws]
        # the bytes are 6 bytes apart; the lift's comments are 4 bytes apart, i.e. its address
        # bookkeeping slipped after the first instruction. That is a lift problem, and the survey must
        # say "shifted by +2" and name the instruction whose length disagrees.
        v0 = 0x2000
        patches = [(v0 + 6 * i, raw) for i, raw in enumerate(raws)]
        claims = [(v0 + 4 * i, texts[i][0]) for i in range(len(raws))]
        holes = run(patches, [("sub_00002000", claims)])
        self.assertEqual(len(holes), 1)
        h = holes[0]
        self.assertEqual(h["resync_state"], "shifted")
        self.assertEqual(h["resync"]["found_at"], hex(0x2006))
        self.assertEqual(h["resync"]["delta"], 2)
        ld = h["length_disagreement"]
        self.assertEqual(ld["why"], "size disagrees")
        self.assertEqual((ld["claimed_len"], ld["capstone_len"]), (4, 6))
        self.assertEqual(h["first_bad_va"], "0x2004")
        # 0x2004 lands inside the first instruction's displacement, and the 24 bytes after it are real
        # code, so the honest label is "there are bytes here, the sweep just never landed here" -- not
        # "empty". A hole claim and a slip look the same in the audit; this is where they part.
        self.assertEqual(h["what_is_there"], "nonzero bytes the sweep did not visit")

    def test_a_claim_past_the_audit_window_is_a_window_problem_not_a_missing_body(self):
        # the audit only sweeps min(body length, 4096) bytes; a longer body has perfectly good claims
        # beyond that, and reporting them as holes would be a fabrication
        raw = LOADS[0]
        n = 900                                          # 900 * 6 = 5400 bytes > the 4096-byte window
        v0 = 0x2000
        patches = [(v0 + 6 * i, raw) for i in range(n)]
        claims = [(v0 + 6 * i, ins_text(raw)[0]) for i in range(n)]
        holes = run(patches, [("sub_00002000", claims)])
        self.assertEqual(len(holes), 1)
        self.assertEqual(holes[0]["resync_state"], "re-synced-here")
        # the window ends mid-instruction, so the first unvisited claim is at most one instruction
        # short of it -- and everything before it matched, which is the whole point of the class
        self.assertGreaterEqual(int(holes[0]["first_bad_va"], 16), 0x2000 + 4096 - 6)
        self.assertLess(int(holes[0]["first_bad_va"], 16), 0x2000 + 4096)
        self.assertIsNone(holes[0]["elsewhere"], "nothing is elsewhere: it is right there, unvisited")

    def test_claims_outside_the_reconstruction_are_absent_yet_found_as_a_second_copy(self):
        raws = LOADS
        texts = [ins_text(r) for r in raws]
        # the body's real bytes live at 0x6200; the lift claims them at 0x9000, which is past the end
        # of the reconstructed section. Absent at the claimed address, present elsewhere.
        patches = [(0x6200 + 6 * i, raw) for i, raw in enumerate(raws)]
        claims = [(0x9000 + 6 * i, texts[i][0]) for i in range(len(raws))]
        # a second function whose own claim range covers 0x9000, for the overlap report
        other = [("sub_00008FF0", [(va, texts[0][0]) for va in (0x8FF0, 0x9000, 0x9010)])]
        holes = run(patches, [("sub_00009000", claims)] + other)
        mine = [h for h in holes if h["func"] == "sub_00009000"]
        self.assertEqual(len(mine), 1)
        h = mine[0]
        self.assertEqual(h["resync_state"], "not-in-sweep")
        self.assertEqual(h["what_is_there"], "outside the section window")
        self.assertTrue(h["reaches_past_section_end"])
        self.assertIsNotNone(h["elsewhere"], "the second copy at 0x6200 should be found")
        self.assertEqual(h["elsewhere"]["found_at"], "0x6200")
        self.assertEqual(h["elsewhere"]["neighbours_replay"], "4/4")
        self.assertIn("sub_00008FF0", h["inside_another_lifted_body"])

    def test_the_two_bodies_sharing_an_address_are_counted_as_a_cluster(self):
        raw = LOADS[0]
        n = 900
        v0 = 0x2000
        patches = [(v0 + 6 * i, raw) for i in range(n)]
        claims = [(v0 + 6 * i, ins_text(raw)[0]) for i in range(n)]
        holes = run(patches, [("sub_00002000", claims), ("sub_00002001", claims)])
        self.assertEqual(len(holes), 2)
        s = hs.summarize(holes, 64)
        self.assertEqual(s["hole_bodies"], 2)
        self.assertEqual(s["resync_states"], {"re-synced-here": 2})
        self.assertEqual(s["largest_clusters"][0]["holes"], 2)
        self.assertEqual(s["holes_in_shared_clusters"], 2)
        self.assertEqual(s["first_length_disagreement"], {"no length disagreement found": 2})

    def test_summary_reports_its_own_limits(self):
        # the caveats are part of the output contract: the doc keeps quoting them next to the numbers
        s = hs.summarize([], 64)
        self.assertEqual(s["hole_bodies"], 0)
        self.assertGreaterEqual(len(s["caveats"]), 3)
        self.assertTrue(any("linear sweep" in c for c in s["caveats"]))


if __name__ == "__main__":
    unittest.main()
