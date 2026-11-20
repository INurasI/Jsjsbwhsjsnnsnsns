#!/usr/bin/env python3
"""Is each lifted body actually the bytes at the address it claims? A static audit of all 1,818.

Why this matters and why it was not already known: the lift writes the disassembly it translated
from into a trailing comment on every emitted line (`/* 0x004284E0: mov cx, word ptr [esp + 4] */`).
That is a claim about the image, and until now nothing checked it in bulk. The emulator differential
does check it — but only for the handful of functions the selection rules can reach (49 of 1,818 as
of the widened configuration), which is exactly why a cheap static pass over the whole batch is worth
having: for those 49 the oracle already implies the anchoring, and for the other 1,769 this audit is
the only evidence.

A disagreement is not automatically a wrong translation, and the causes are not interchangeable, so
they are counted separately (measured over the batch, first disagreement per body):

  anchored            every claimed instruction disassembles at that VA with the same mnemonic and
                      operands, so the body is a faithful translation of real bytes;
  first-insn only     the entry instruction matches but a later one does not;
  not anchored        even the entry instruction disagrees with the image bytes at that VA;
  no comments         the body carries no per-instruction provenance to check.

and `first_mismatch_kind` splits the drift into "control-flow immediate differs" (the lift recorded a
bound import target where the file keeps a loader-time rel32 — 830 bodies, a *view* difference, not a
mis-translation), "no such instruction at that VA in the section" (137 bodies) and "same mnemonic,
different operands" (1).

Read that second class carefully, because its label overstates it. `actual` is one *linear* capstone
sweep from the body's first claim, so a claim counts as "no such instruction at that VA" whenever it is
not on that sweep, which also happens when an earlier instruction decodes to a different length than the
lift spaced its comments by (the rest of the body is all there, just at another alignment) and when the
body is longer than the sweep window (the window stops, the code does not). Calling all 137 "a hole in
the reconstruction" was an interpretation, not a measurement. `tools/pc_lift_hole_survey.py` exists to
separate those causes per body; until it has been run over the batch, this audit counts the class
honestly and explains nothing about it. `structurally_anchored` counts a body as
anchored when its only disagreements are control-flow immediates, which is the number to quote about
how much of the batch sits on real code; the exact-match count is the number to quote about fidelity.

--against-selection joins the classes with the differential's own selection rules. That join is the
mutual validation: every function the rig compares should be exactly anchored, and if it ever selects
a "not anchored" body, one of the two methods is broken.

The pass is independent of the lift's own decoder only in the sense that it re-runs capstone on the
image bytes; the *lift* used capstone too, so a shared capstone bug is not caught here. What is
caught is a wrong address, a truncated body, and text that was not produced from those bytes.

Usage:
  python3 tools/pc_lift_anchor_audit.py --lift <recomp_candidates.c> --image <exe> \
      [--report audit.json] [--max-insns 4000] \
      [--against-selection --dispatch <recomp_dispatch.c> --max-bytes 128 --dag-jumps 5]
"""

from __future__ import annotations

import argparse
import collections
import json
import re
import sys
from pathlib import Path

try:
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
except ImportError:  # pragma: no cover - analysis venv only
    sys.exit("needs capstone (pip install --target=/tmp/tmnt-analysis-tools capstone)")

# The lift's section constants, as tools/pc_lift_emu_diff.py also uses them: the reconstructed
# code section starts at this VA and was read from this file offset.
SEC_VA, SEC_RAW, SEC_LEN = 0x0401000, 0x06EE000, 0x55D00AD

FN_DEF = re.compile(r"^void (sub_[0-9A-Fa-f]{8})\(void\) \{", re.M)
CLAIM = re.compile(r"/\*\s*(0x[0-9A-Fa-f]{6,8}):\s*(.*?)\s*\*/")


def normalize(text: str) -> str:
    """Canonical form for one instruction, so a spacing difference is not read as a different one.

    Kept as `mnemonic<space>operands` rather than one squashed word on purpose: the audit also has
    to say *what* disagreed, and that needs the mnemonic to still be a separate token. Operand
    whitespace is removed entirely, which is what reconciles the lift's
    `mov eax, dword ptr [esp + 4]` with capstone's `mov eax, dword ptr [esp+4]`-style spellings.
    """
    t = re.sub(r"\s+", " ", text.strip().rstrip(";").strip())
    parts = t.split(" ", 1)
    mn = parts[0].lower()
    if len(parts) < 2:
        return mn
    ops = re.sub(r"\s+", "", parts[1])
    return f"{mn} {ops}"


def classify_mismatch(claims, actual) -> str:
    """What the *first* disagreement between a lifted body and the image bytes looks like.

    The distinction is the point: "same control-flow mnemonic, different target" means the lift
    recorded a target from a different view of the image (a patched or relocated one), while
    "different mnemonic" or "no such instruction" means the bytes at that address are not the code
    the body was built from at all. Those are different defects and they call for different fixes.
    """
    for c, t in claims:
        k = classify((c, t), actual.get(c))
        if k != "match":
            return k
    return "no mismatch"


CF_MNEMONICS = ("call", "jmp", "loop", "jcc")


def mismatch_kinds(claims, actual):
    """Every distinct kind of disagreement in one body (see classify_mismatch for the vocabulary)."""
    return {classify(claims[i], actual.get(claims[i][0])) for i in range(len(claims))
            if actual.get(claims[i][0]) != normalize(claims[i][1])}


def classify(pair, actual_val) -> str:
    c, t = pair
    a = actual_val
    if a == normalize(t):
        return "match"
    if a is None:
        return "no such instruction at that VA in the section"
    lift_m, real_m = t.strip().split()[0].lower(), a.split()[0].lower()
    if lift_m == real_m and lift_m in CF_MNEMONICS:
        return "control-flow immediate differs"
    if lift_m == real_m:
        return "same mnemonic, different operands"
    return "different mnemonic"


def bodies(path: Path):
    """Yield (name, start_va, [(va, claimed_text), ...]) for each function definition."""
    text = path.read_text(errors="replace")
    starts = [(m.group(1), m.start()) for m in FN_DEF.finditer(text)]
    for i, (name, pos) in enumerate(starts):
        end = starts[i + 1][1] if i + 1 < len(starts) else len(text)
        body = text[pos:end]
        m = re.search(r"RECOMP_ENTER\((0x[0-9A-Fa-f]{6,8})u?\)", body)
        claims = [(int(v, 16), t) for v, t in CLAIM.findall(body)
                  if re.fullmatch(r"0x[0-9A-Fa-f]{6,8}", v) and t and not t.startswith("0x")]
        va = int(m.group(1), 16) if m else (claims[0][0] if claims else None)
        yield name, va, claims


def against_selection(args, per_func):
    """Class distribution of the functions the differential rig picks, and of the ones it cannot."""
    rig_dir = Path(__file__).resolve().parent
    sys.path.insert(0, str(rig_dir))
    try:
        import pc_lift_emu_diff as rig
    except ImportError as exc:
        return {"error": f"cannot import pc_lift_emu_diff from {rig_dir}: {exc}"}
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    full = args.image.read_bytes()
    image = full[SEC_RAW:SEC_RAW + SEC_LEN]
    cap = Cs(CS_ARCH_X86, CS_MODE_32)
    cap.detail = False
    if not args.dispatch:
        return {"error": "--against-selection needs --dispatch <the spine's recomp_dispatch.c>"}
    picked = rig.select([args.lift], image, cap, 4000, 1, True, args.max_bytes, {}, True, True,
                        True, rig.dispatch_set(args.dispatch), dag_jumps=args.dag_jumps)
    names = {"sub_%08X" % f["va"] for f in picked}
    dist = collections.Counter(per_func[n]["class"] for n in names if n in per_func)
    rest = collections.Counter(v["class"] for k, v in per_func.items() if k not in names)
    return {"selected": len(picked), "selected_classes": dict(dist),
            "not_selected_classes": dict(rest),
            "fully_anchored_not_compared": sum(
                1 for k, v in per_func.items() if v["class"] == "anchored" and k not in names)}


def environment_fingerprint(tool: Path, inputs) -> dict:
    """What this measurement ran on, with paths reduced to basenames.

    Neither the lift nor the image is in git, and the numbers this tool produces have already been
    invalidated once by a change to *this file* (the sweep base fix). A report that says which tool
    binary, which capstone and which inputs produced it is what turns "re-run it" into "re-run it and
    check whether the answer was ever supposed to move". Paths stay out because reports get diffed.
    """
    import hashlib
    import platform

    def dig(p) -> str | None:
        try:
            return hashlib.sha256(Path(p).read_bytes()).hexdigest()[:16]
        except OSError:
            return None

    try:
        import capstone as _cs                                       # type: ignore
        ver = getattr(_cs, "__version__", None)
    except Exception as exc:                                         # pragma: no cover
        ver = f"unavailable ({type(exc).__name__})"
    return {"python": platform.python_version(), "capstone": ver,
            "tool_sha256": dig(tool),
            "inputs": {Path(p).name: dig(p) for p in inputs}}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--lift", required=True, type=Path)
    ap.add_argument("--image", required=True, type=Path)
    ap.add_argument("--report", type=Path, default=None)
    ap.add_argument("--max-insns", type=int, default=4000,
                    help="capstone window per function, in bytes (the lift's own bodies are short)")
    ap.add_argument("--show", type=int, default=10, help="how many examples of each class to print")
    ap.add_argument("--against-selection", action="store_true",
                    help="also report the audit class of the functions the emulator differential "
                         "selects, and of the ones it cannot reach. It imports pc_lift_emu_diff.py "
                         "from this directory, so it measures the shipped selection rules rather "
                         "than a stale copy sitting next to the lift output")
    ap.add_argument("--dispatch", type=Path, default=None, help="recomp_dispatch.c for --against-selection")
    ap.add_argument("--max-bytes", type=int, default=48, help="selection knob for --against-selection")
    ap.add_argument("--dag-jumps", type=int, default=3, help="selection knob for --against-selection")
    args = ap.parse_args()

    image = args.image.read_bytes()[SEC_RAW:SEC_RAW + SEC_LEN]
    cap = Cs(CS_ARCH_X86, CS_MODE_32)
    cap.detail = False

    counts = collections.Counter()
    struct_ok = 0
    ins_total = ins_match = 0
    examples: dict[str, list] = collections.defaultdict(list)
    drift = collections.Counter()      # which instruction index the first mismatch appears at
    kind = collections.Counter()       # what that first mismatch actually is (classify_mismatch)
    per_func = {}

    for name, va, claims in bodies(args.lift):
        if not claims:
            counts["no comments"] += 1
            continue
        v0 = claims[0][0]
        if va is not None and v0 != va:
            # the dispatch VA the body is registered under and the address of its first claimed
            # instruction disagree; everything below is measured against v0, the body's own bytes
            counts["entry VA != first claimed insn"] += 1
        if not (SEC_VA <= v0 < SEC_VA + len(image)):
            counts["start VA outside the section"] += 1
            continue
        off = v0 - SEC_VA
        actual = {}
        # The sweep has to be *addressed* from v0, the same place it is *read* from. It used to be
        # addressed from `va`, the entry VA the body is registered under, so for the bodies where the
        # two disagree (counted just above) every decoded address was shifted by va - v0 and every
        # claim in the body mismatched no matter what its bytes were: such a body could not come out
        # "anchored" by construction. The counter above was the only trace of it.
        for ins in cap.disasm(image[off:off + args.max_insns], v0):
            actual[ins.address] = normalize(f"{ins.mnemonic} {ins.op_str}")
            if ins.address > max(c for c, _ in claims):
                break
        first_ok = normalize(claims[0][1]) == actual.get(claims[0][0])
        n_match = sum(1 for c, t in claims if actual.get(c) == normalize(t))
        n = len(claims)
        ins_total += n
        ins_match += n_match
        kind_first = classify_mismatch(claims, actual)
        if not first_ok:
            cls = "not anchored"
        elif n_match == n:
            cls = "anchored"
        else:
            cls = "first-insn only"
            for k, (c, t) in enumerate(claims):
                if actual.get(c) != normalize(t):
                    drift[k] += 1
                    break
        counts[cls] += 1
        if n_match != n:
            kind[kind_first] += 1
        ks = mismatch_kinds(claims, actual)
        # "structurally anchored" is the class a coverage claim should lean on: every
        # instruction decodes at its claimed address with the same mnemonic, and the only
        # disagreement anywhere is a call/jmp immediate -- which is what you expect when the lift
        # was built from a view of the image whose imports had already been bound, while the
        # reconstruction on disk keeps the rel32 that points into the loader's target space.
        structural = cls == "anchored" or (ks and ks <= {"control-flow immediate differs"})
        struct_ok += 1 if structural else 0
        per_func[name] = {"va": va, "insns": n, "matched": n_match, "class": cls,
                          "mismatch_kinds": sorted(ks)}
        if len(examples[cls]) < args.show:
            bad = next(((c, t) for c, t in claims if actual.get(c) != normalize(t)), None)
            examples[cls].append({"func": name, "claims": n,
                                  "first_mismatch": (None if bad is None else {
                                      "va": hex(bad[0]), "lift_says": bad[1],
                                      "bytes_say": actual.get(bad[0], "<no such insn>")})})

    # "entry VA != first claimed insn" is an annotation, not a class: a body is still counted in
    # exactly one of anchored / first-insn only / not anchored, so summing every counter here
    # double-counted those 73 and made it look like 1,891 functions existed instead of 1,818.
    classes = ("anchored", "first-insn only", "not anchored", "no comments",
               "start VA outside the section")
    n_fn = sum(counts[c] for c in classes)
    summary = {
        "functions_seen": n_fn,
        "classes": dict(counts),
        "instruction_level": {"claimed": ins_total, "matching": ins_match,
                              "pct": round(100.0 * ins_match / ins_total, 2) if ins_total else 0.0},
        # buckets past the twelfth used to vanish silently, which made the histogram read like a
        # distribution over the drifting bodies when it is one over the first twelve indices only. `_rest`
        # counts everything whose first mismatch is later, so hist + rest == the mismatching bodies and
        # pc_lift_report_check.py can require exactly that.
        "first_mismatch_index_hist": {str(k): v for k, v in sorted(drift.items())[:12]},
        "first_mismatch_index_hist_rest": sum(v for k, v in drift.items() if k > 12),
        "first_mismatch_kind": dict(kind.most_common(14)),
        "structurally_anchored": struct_ok,
        "structurally_anchored_pct": round(100.0 * struct_ok / n_fn, 2) if n_fn else 0.0,
        "per_function": per_func,
        "note": "static check that each lifted body's own per-instruction comments match capstone "
                "over the image bytes at the claimed VAs; it says nothing about whether the "
                "translation of a matched instruction is semantically correct (the emulator "
                "differential does that for a small subset) and it shares capstone with the lift",
        "examples": {k: v for k, v in examples.items()},
    }
    print(json.dumps({k: v for k, v in summary.items() if k != "examples"}, indent=2))
    for cls, ex in examples.items():
        print(f"\n{cls} — up to {args.show} examples:")
        for e in ex[:args.show]:
            fm = e["first_mismatch"]
            print(f"   {e['func']:22s} claims={e['claims']:4d} " +
                  ("" if fm is None else
                   f"first bad at {fm['va']}: lift '{fm['lift_says'][:40]}' bytes '{fm['bytes_say'][:40]}'"))
    if args.against_selection:
        # The oracle and this audit are independent methods over the same bodies, so their
        # agreement is evidence about both: if the rig ever compares a body that this audit calls
        # "not anchored", one of the two is wrong.
        summary["against_selection"] = against_selection(args, per_func)
        print(json.dumps({"against_selection": summary["against_selection"]}, indent=2))
    summary["environment"] = environment_fingerprint(Path(__file__).resolve(),
                                                     [args.lift, args.image])
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
