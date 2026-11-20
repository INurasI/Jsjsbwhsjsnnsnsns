#!/usr/bin/env python3
"""Why do 137 lifted bodies have claims the reconstruction "has no instruction for"?

`tools/pc_lift_anchor_audit.py` counts that class and the status doc ranks it first among the open
static work, because it is the only disagreement class that makes a byte denominator untrustworthy.
But "hole in the reconstruction" was an interpretation, not a measurement, and reading the audit's own
method shows the phrase could not be taken at face value: the audit builds its picture of a body as a
*single linear capstone sweep* from the body's first claimed address, and a claim is reported as "no
such instruction at that VA in the section" whenever it is simply **not on that sweep**. Four causes
produce exactly that and they want opposite fixes:

  re-sync        one instruction between the last good claim and the bad one decodes to a different
                 length than the lift's next-claim spacing, so the sweep walks past the claimed VA.
                 The bytes are all there; the audit's linear method is what fails. Fix the audit.
  shifted        the claim's text is at a different address than the lift claimed, reachable from the
                 same anchor: an address-attribution slip in the provenance comments, with the size of
                 the slip reported. Fix the lift's bookkeeping, not the image.
  elsewhere      the claimed instruction, and its neighbours, replay at a constant delta far away:
                 a second copy of the code, or a rebase. The image has the code, at another VA.
  absent         nothing at or around the claimed VA decodes to the claim at all. Only here is "the
                 reconstruction lacks these bytes" the right sentence.

So this script re-anchors each hole body and says which of the four it is, per body, with the
instruction that caused a re-sync (first claimed length that disagrees with capstone's, which is the
line someone would actually go and fix), plus the shape of the address set: 137 holes spread over 90 MB
and 137 holes inside one 64 KiB span are completely different amounts of work.

It never executes anything, never trusts the lift's own text, and consults only the reconstruction on
disk: "absent" means "absent from this reconstruction", not "absent from the game" — the packed original
has no bytes at this section offset at all.

Usage:
  python3 tools/pc_lift_hole_survey.py --lift <recomp_candidates.c> --image <unpacked.exe> \
      [--report survey.json] [--show 12] [--sweep 2048]
  # --sec-va/--sec-raw/--sec-len override the section constants; they exist so the unit test in
  # tests/test_pc_lift_hole_survey.py can drive every branch with a small fixture instead of 90 MB.
"""
from __future__ import annotations

import argparse
import collections
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pc_lift_anchor_audit as audit          # noqa: E402  (the parsers and the vocabulary live there)

from capstone import Cs, CS_ARCH_X86, CS_MODE_32  # noqa: E402

IMM = re.compile(r"0x([0-9A-Fa-f]{6,8})\b")


def norm(text: str) -> str:
    """The audit's canonical instruction form, so 'no match' means the same thing in both tools."""
    return audit.normalize(text)


def body_span(all_bodies):
    """name -> (first claimed VA, last claimed VA), from each body's own provenance comments."""
    out = {}
    for name, _va, claims in all_bodies:
        if claims:
            vas = [c[0] for c in claims]
            out[name] = (min(vas), max(vas))
    return out


def first_hole(claims, actual):
    """Index of the first claim that is not on the audit's sweep, and that is not a mere mismatch.

    Only `actual.get(va) is None` counts. A claim that decodes to something else is the audit's
    "different mnemonic" / "same mnemonic, different operands" class, which is a real disagreement but
    not this survey's subject, and mixing them would silently re-define the 137.
    """
    for i, (va, txt) in enumerate(claims):
        if actual.get(va) != norm(txt) and actual.get(va) is None:
            return i
    return None


def sweep(md, data: bytes, at_va: int, sec_va: int, n_bytes: int):
    """Linear decode from a file offset, as a list of (va, size, normalized text)."""
    out = []
    off = at_va - sec_va
    if off < 0 or off >= len(data):
        return out
    try:
        for ins in md.disasm(data[off:off + n_bytes], at_va):
            out.append((ins.address, ins.size, norm(f"{ins.mnemonic} {ins.op_str}")))
            if len(out) > 4000:
                break
    except Exception:
        pass                                # capstone just stops on undecodable bytes
    return out


def classify_bytes(data: bytes, off: int, n: int = 24):
    """What the reconstruction actually holds at a section offset."""
    if off < 0 or off >= len(data):
        return "outside the section window", ""
    win = data[off:off + n]
    if not len(win):
        return "past the end of the section", ""
    if not any(win):
        return "all zero", win.hex()
    if set(win) <= {0x90}:
        return "nops (0x90 filler)", win.hex()
    if set(win) <= {0xCC}:
        return "int3 padding (0xCC)", win.hex()
    if len(set(win)) <= 2:
        return "short repeated byte", win.hex()
    return "nonzero bytes the sweep did not visit", win[:12].hex()


def resync(claims, i, md, data, sec_va, sec_len, sweep_bytes):
    """Re-anchor the sweep at the last claim that *did* match and look for the claim again.

    Returns (state, detail). `state` is the classification this whole script exists to produce:
      re-synced-here   the claim is exactly where it was claimed once the sweep is re-anchored, so the
                       audit's single-pass method walked past it -- the image is fine, the comparison
                       was too crude (a body longer than the audit's window is the common way to get
                       here, which is why this state exists at all);
      shifted          the claim's text shows up elsewhere in the same sweep; `delta` says how far;
      not-in-sweep     the claim is nowhere in `sweep_bytes` from the anchor -> treat as absent.
    """
    anchor = None
    for j in range(i - 1, -1, -1):
        if j == 0 or claims[j][0] - claims[j - 1][0] > 0:
            anchor = j
            break
    if anchor is None:
        anchor = 0
    want = norm(claims[i][1])
    got = sweep(md, data, claims[anchor][0], sec_va, sweep_bytes)
    by_text = {}
    for va, size, txt in got:
        by_text.setdefault(txt, []).append((va, size))
    if want in by_text:
        vas = [v for v, _ in by_text[want]]
        if claims[i][0] in vas:
            return "re-synced-here", {"anchor_va": hex(claims[anchor][0]),
                                      "instructions_swept": len(got), "delta": 0}
        d = min(v - claims[i][0] for v in vas)
        return "shifted", {"anchor_va": hex(claims[anchor][0]), "found_at": hex(claims[i][0] + d),
                           "delta": d}
    return "not-in-sweep", {"anchor_va": hex(claims[anchor][0]), "instructions_swept": len(got)}


def length_disagreement(claims, md, data, sec_va, sec_len):
    """The first claimed instruction whose *size* disagrees with the lift's own VA spacing.

    The lift does not record instruction lengths, but consecutive claim VAs imply them. Where those
    two disagree, that is the instruction after which everything drifts -- so this is the pointer to
    the line to fix, and it is computed without reference to what the claim says the instruction does.
    """
    for k in range(len(claims) - 1):
        va, txt = claims[k]
        claimed_len = claims[k + 1][0] - va
        off = va - sec_va
        if not (0 <= off < sec_len):
            return {"index": k, "va": hex(va), "why": "outside the section window",
                    "claimed_len": claimed_len, "capstone_len": None}
        got = next(iter(md.disasm(data[off:off + 16], va)), None)
        if got is None:
            return {"index": k, "va": hex(va), "why": "does not decode at all",
                    "claimed_len": claimed_len, "capstone_len": None,
                    "text": txt[:60], "bytes": data[off:off + 8].hex()}
        if got.size != claimed_len:
            return {"index": k, "va": hex(va), "why": "size disagrees",
                    "claimed_len": claimed_len, "capstone_len": got.size,
                    "delta_total": got.size - claimed_len,
                    "text": txt[:60],
                    "capstone_text": norm(f"{got.mnemonic} {got.op_str}")[:60],
                    "bytes": data[off:off + 8].hex()}
    return None


def elsewhere(md, data, claims, i, sec_va, sec_len, max_hits=60, sweep_bytes=64):
    """Is the claimed instruction part of a *second* copy of this code somewhere in the section?

    The claim text carries absolute addresses and wide immediates, and those are byte patterns that can
    be looked for in the image. A hit is only accepted if the neighbouring claims replay at the same
    delta, which is what separates a real second copy from an unrelated instruction that mentions the
    same global. Constants that appear more than `max_hits` times are skipped: they are noise, and
    scanning 90 MB per hit is the difference between this finishing in seconds and in an hour.
    """
    want = norm(claims[i][1])
    for h in IMM.findall(claims[i][1]):
        v = int(h, 16)
        if v < 0x1000:
            continue
        pat = struct.pack("<I", v)
        n = data.count(pat)
        if not n or n > max_hits:
            continue
        start = 0
        while True:
            hit = data.find(pat, start)
            if hit < 0:
                break
            start = hit + 1
            for back in range(0, min(12, hit) + 1):
                o = hit - back
                got = next(iter(md.disasm(data[o:o + 16], 0)), None)
                if got is None or norm(f"{got.mnemonic} {got.op_str}") != want:
                    continue
                delta = (sec_va + o) - claims[i][0]
                ok = tot = 1
                for j in (i - 1, i + 1, i + 2, i + 3):
                    if not 0 <= j < len(claims):
                        continue
                    tot += 1
                    o_j = o + (claims[j][0] - claims[i][0])
                    if 0 <= o_j < sec_len:
                        g = next(iter(md.disasm(data[o_j:o_j + 16], 0)), None)
                        if g is not None and norm(f"{g.mnemonic} {g.op_str}") == norm(claims[j][1]):
                            ok += 1
                if ok >= 3:
                    return {"found_at": hex(sec_va + o), "delta": delta, "pattern_hits": n,
                            "neighbours_replay": f"{ok}/{tot}"}
    return None


def survey(lift: Path, data: bytes, sec_va: int, sec_len: int, sweep_bytes: int, show: int):
    """The whole per-body analysis, so the unit test and the CLI share one code path."""
    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = False
    all_bodies = list(audit.bodies(lift))
    spans = body_span(all_bodies)

    holes = []
    for name, ent_va, claims in all_bodies:
        if not claims:
            continue
        vset = [c[0] for c in claims]
        lo, hi = min(vset), max(vset)
        off0 = lo - sec_va
        actual = {}
        if 0 <= off0 < sec_len:
            span = min(hi - lo + 24, max(sweep_bytes, 4096))
            for va, size, txt in sweep(md, data, lo, sec_va, span):
                actual[va] = txt
                if va > hi:
                    break
        i = first_hole(claims, actual)
        if i is None:
            continue
        bad = [c[0] for j, c in enumerate(claims) if j >= i and c[0] not in actual]
        if not bad:
            continue                                  # disagreements of another class: not this survey
        fva = bad[0]
        state, detail = resync(claims, i, md, data, sec_va, sec_len, sweep_bytes)
        inside = None
        for n2, (a, b) in spans.items():
            if n2 != name and a <= fva <= b:
                inside = f"{n2} claims {hex(a)}..{hex(b)}"
                break
        holes.append({
            "func": name,
            "entry_va": hex(ent_va) if ent_va is not None else None,
            "first_bad_va": hex(fva),
            "claim_there": claims[i][1][:70],
            "bad_claims": len(bad),
            "total_claims": len(claims),
            "bad_span_bytes": (max(bad) - min(bad)) if len(bad) > 1 else 0,
            "what_is_there": classify_bytes(data, fva - sec_va)[0],
            "bytes_at_va": classify_bytes(data, fva - sec_va)[1],
            "resync_state": state,
            "resync": detail,
            "length_disagreement": length_disagreement(claims, md, data, sec_va, sec_len),
            "elsewhere": elsewhere(md, data, claims, i, sec_va, sec_len),
            "inside_another_lifted_body": inside,
            "reaches_past_section_end": hi >= sec_va + sec_len,
        })
    return holes


def summarize(holes, window: int):
    by_state = collections.Counter(h["resync_state"] for h in holes)
    why = collections.Counter()
    for h in holes:
        ld = h["length_disagreement"]
        why[ld["why"] if ld else "no length disagreement found"] += 1
    clusters = collections.Counter(int(h["first_bad_va"], 16) // window * window for h in holes)
    multi = sorted((c, va) for va, c in clusters.items() if c > 1)
    pages = collections.Counter(int(h["first_bad_va"], 16) >> 12 for h in holes)
    hot = sorted(((c, pg) for pg, c in pages.items() if c > 1), reverse=True)
    return {
        "hole_bodies": len(holes),
        "bad_instruction_claims": sum(h["bad_claims"] for h in holes),
        "resync_states": dict(by_state.most_common()),
        "what_is_at_the_claimed_va": dict(collections.Counter(
            h["what_is_there"] for h in holes).most_common()),
        "first_length_disagreement": dict(why.most_common()),
        "found_as_a_second_copy": sum(1 for h in holes if h["elsewhere"]),
        "inside_another_lifted_body": sum(1 for h in holes if h["inside_another_lifted_body"]),
        "claim_beyond_the_section_end": sum(1 for h in holes if h["reaches_past_section_end"]),
        "cluster_granularity_bytes": window,
        "distinct_cluster_addresses": len(clusters),
        "holes_in_shared_clusters": sum(c for c, _ in multi),
        "largest_clusters": [{"va": hex(va), "holes": c} for c, va in reversed(multi[-12:])],
        "distinct_4k_pages": len(pages),
        "holes_in_shared_4k_pages": sum(c for c, _ in hot),
        "busiest_4k_pages": [{"page": hex(pg << 12), "holes": c} for c, pg in hot[:10]],
        "caveats": [
            "only the reconstruction on disk is consulted, so 'absent' means absent from this image, "
            "not from the game: the packed original has no bytes at this section offset at all",
            "the audit's own comparison is a single linear sweep from the body's first claim; a claim "
            "off that sweep is what 'no such instruction' means, which is why resync_states leads",
            "the second-copy probe needs a 32-bit immediate of >= 0x1000 in the claim, so a body of "
            "pure register arithmetic cannot be tested for it and stays unexplained",
        ],
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--lift", required=True, type=Path)
    ap.add_argument("--image", required=True, type=Path)
    ap.add_argument("--report", type=Path, default=None)
    ap.add_argument("--show", type=int, default=12)
    ap.add_argument("--sweep", type=int, default=2048,
                    help="bytes of linear disassembly used to re-anchor a body's sweep")
    ap.add_argument("--window", type=int, default=64, help="address-clustering granularity in bytes")
    ap.add_argument("--sec-va", type=lambda s: int(s, 0), default=audit.SEC_VA)
    ap.add_argument("--sec-raw", type=lambda s: int(s, 0), default=audit.SEC_RAW)
    ap.add_argument("--sec-len", type=lambda s: int(s, 0), default=audit.SEC_LEN)
    args = ap.parse_args()

    whole = args.image.read_bytes()
    data = whole[args.sec_raw:args.sec_raw + args.sec_len]
    holes = survey(args.lift, data, args.sec_va, len(data), args.sweep, args.show)
    summary = summarize(holes, args.window)
    summary["tool"] = "tools/pc_lift_hole_survey.py"
    print(json.dumps(summary, indent=1))

    order = ["re-synced-here", "shifted", "not-in-sweep"]
    for want in order:
        rows = [h for h in holes if h["resync_state"].startswith(want)]
        if not rows:
            continue
        print(f"\n--- {want}: {len(rows)}")
        for h in rows[:args.show]:
            extra = ""
            if h["length_disagreement"]:
                ld = h["length_disagreement"]
                extra = (f"; first length disagreement at {ld['va']}: lift {ld['claimed_len']}B vs "
                         f"capstone {ld['capstone_len']}B [{ld['bytes']}]")
            if h["elsewhere"]:
                extra += f"; second copy at {h['elsewhere']['found_at']} (delta {h['elsewhere']['delta']:+#x})"
            print(f"  {h['func']} {h['first_bad_va']}: {h['bad_claims']}/{h['total_claims']} claims off "
                  f"the sweep, {h['what_is_there']}, `{h['claim_there']}`{extra}")

    env = audit.environment_fingerprint(Path(__file__).resolve(), [args.lift, args.image])
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps({"environment": env,
                                           "summary": summary, "holes": holes}, indent=1))
        print(f"\nreport: {args.report}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
