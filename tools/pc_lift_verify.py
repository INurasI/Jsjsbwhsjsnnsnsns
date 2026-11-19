#!/usr/bin/env python3
"""Verify the PC static-lift research artifacts without running the game.

The script only reads local analysis files produced from the user's own PC
installation and reports measurements. Nothing here is a claim about a working
Android port: every number is a code-translation metric.

Usage:
    tools/pc_lift_verify.py [--root /tmp/tmnt_pc]
                            [--runtime /tmp/pcrecomp/runtime/recomp32]
                            [--source lifted_combined/recomp_candidates.c]
                            [--object lifted_combined/tmnt_candidate_hle_spine.o]
                            [--gcc-compile]     # slow: needs a large RAM budget
                            [--no-object]

Checks:
  lift_sets      distinct lifted function addresses per segment source and union
  boundaries     seeded-walk range overlap / outlier sizes / dedup union
  denominator    0xCC-padding candidate function starts and lifted hits
  naming         `recomp_sub_` vs `sub_` consistency inside the emitted C
  object         dispatch-table key/symbol integrity, call relocations, undefined symbols
"""

from __future__ import annotations

import argparse
import json
import re
import struct
import subprocess
import sys
from collections import Counter
from pathlib import Path

PAD_RUN = re.compile(rb"\xcc{8,}")
FIRST_BYTE_OK = {
    0x55, 0x53, 0x56, 0x57, 0x51, 0x52, 0x50, 0x83, 0x81, 0xE9, 0xEB,
    0x8B, 0xB8, 0x6A, 0xF6, 0xC3, 0x24, 0x64, 0x68,
}
DEF_RE = re.compile(r"^void (sub_[0-9A-Fa-f]+)\(void\) \{", re.M)
CALL_RE = re.compile(r"\bRECOMP_(?:CALL|ICALL|ITAIL)\(([^)]*)\)")
SEGMENT_SOURCES = [
    "lifted_postbound/recomp_segment0.c",
    "lifted_segment1/recomp_segment1.c",
    "lifted_segment3/recomp_segment3.c",
]


def read_text(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def defs_from_source(path: Path) -> set[int]:
    return {int(m.split("_")[1], 16) for m in DEF_RE.findall(read_text(path))}


def check_lift_sets(root: Path) -> dict:
    per = {}
    union: set[int] = set()
    for rel in SEGMENT_SOURCES:
        p = root / rel
        if not p.exists():
            per[rel] = None
            continue
        addrs = defs_from_source(p)
        per[rel] = len(addrs)
        union |= addrs
    out = {"per_segment_definitions": per, "distinct_union": len(union)}
    combined = root / "lifted_combined/recomp_candidates.c"
    if combined.exists():
        out["combined_definitions"] = len(defs_from_source(combined))
    return out


def check_boundaries(root: Path) -> dict:
    walk = root / "seeded_walk_result.json"
    if not walk.exists():
        return {"skipped": "seeded_walk_result.json missing"}
    data = json.loads(walk.read_text())
    rows = [(int(f["address"], 16), int(f["size"]), int(f["instruction_count"])) for f in data["functions"]]
    lo, hi = (int(x, 16) if isinstance(x, str) else int(x) for x in data["code_range"])
    span = hi - lo
    ordered = sorted((a, a + s) for a, s, _ in rows)
    union_bytes = 0
    overlaps = 0
    cur = None
    for a, b in ordered:
        if cur is None:
            cur = [a, b]
        elif a <= cur[1]:
            overlaps += 1
            cur[1] = max(cur[1], b)
        else:
            union_bytes += cur[1] - cur[0]
            cur = [a, b]
    if cur:
        union_bytes += cur[1] - cur[0]
    big = [r for r in rows if r[1] > 0x10000]
    plausible = [r for r in rows if r[1] <= 0x10000]

    def union_of(rows_):
        total = 0
        c = None
        for a, b in sorted((x, x + s) for x, s, _ in rows_):
            if c is None:
                c = [a, b]
            elif a <= c[1]:
                c[1] = max(c[1], b)
            else:
                total += c[1] - c[0]
                c = [a, b]
        if c:
            total += c[1] - c[0]
        return total

    return {
        "walked_functions": len(rows),
        "walked_instructions": sum(r[2] for r in rows),
        "slice_bytes": span,
        "overlapping_function_starts": overlaps,
        "functions_over_64kib": len(big),
        "largest_claimed_function_bytes": max((s for _, s, _ in rows), default=0),
        "union_bytes_all_ranges": union_bytes,
        "union_bytes_all_pct_of_slice": round(100.0 * union_bytes / span, 2) if span else None,
        "union_bytes_outlier_filtered": union_of(plausible),
        "union_pct_outlier_filtered": round(100.0 * union_of(plausible) / span, 2) if span else None,
    }


def check_denominator(root: Path, image: Path, va0: int, raw_off: int, raw_len: int) -> dict:
    if not image.exists():
        return {"skipped": f"{image} missing (regenerate the reconstructed image locally)"}
    with image.open("rb") as fh:
        fh.seek(raw_off)
        buf = fh.read(raw_len)
    n = len(buf)
    pad_bytes = len(re.findall(b"\xcc", buf))
    cand = []
    for m in PAD_RUN.finditer(buf):
        e = m.end()
        if e < n and buf[e] in FIRST_BYTE_OK:
            cand.append(va0 + e)
    cand_set = set(cand)
    lifted: set[int] = set()
    for rel in SEGMENT_SOURCES:
        p = root / rel
        if p.exists():
            lifted |= defs_from_source(p)
    walk = root / "seeded_walk_result.json"
    if walk.exists():
        for f in json.loads(walk.read_text())["functions"]:
            lifted.add(int(f["address"], 16))
    return {
        "section_bytes": n,
        "int3_pad_bytes": pad_bytes,
        "pad_delimited_start_candidates": len(cand_set),
        "lifted_addresses_considered": len(lifted),
        "candidates_hit_by_lifted": len(cand_set & lifted),
        "candidate_start_coverage_pct": round(100.0 * len(cand_set & lifted) / len(cand_set), 2) if cand_set else None,
        "push_ebp_mov_ebp_esp_hits": int(buf.count(b"\x55\x8b\xec")),
        "note": "padding-delimited starts are a heuristic denominator, not a function census",
    }


def check_naming(root: Path, source: Path) -> dict:
    text = read_text(source)
    defined = {m.split("_")[1].upper() for m in DEF_RE.findall(text)}
    sites = CALL_RE.findall(text)
    dynamic = 0
    static_targets: Counter[str] = Counter()
    prefixed_sites = 0
    for arg in sites:
        a = arg.strip()
        m = re.fullmatch(r"recomp_sub_([0-9A-Fa-f]{8})", a)
        if m:
            prefixed_sites += 1
            static_targets[m.group(1).upper()] += 1
        elif (m := re.fullmatch(r"sub_([0-9A-Fa-f]{8})", a)):
            static_targets[m.group(1).upper()] += 1
        else:
            dynamic += 1
    # A `recomp_sub_X` reference has no definition under that exact name; it only
    # resolves after the prefix rewrite, so it is reported separately from true gaps.
    exact = set(static_targets) & defined
    missing = sorted(t for t in static_targets if t not in defined)
    return {
        "call_sites": len(sites),
        "static_call_sites": sum(static_targets.values()),
        "dynamic_or_register_sites": dynamic,
        "distinct_static_targets": len(static_targets),
        "sites_needing_prefix_rewrite": prefixed_sites,
        "targets_resolved_after_rewrite": len(exact),
        "targets_missing_definition": len(missing),
        "sample_missing": missing[:10],
        "naming_fix_needed": bool(re.search(r"\brecomp_sub_", text)),
        "fix": "sed 's/\\brecomp_sub_/sub_/g' <source> (or pass func_names=None to the lifter)",
    }


def _section_of_symbol(obj: Path, name: str):
    sec_names = {}
    for ln in subprocess.run(["readelf", "-SW", str(obj)], capture_output=True, text=True).stdout.splitlines():
        m = re.match(r"\s+\[\s*(\d+)\]\s+(\S+)", ln)
        if m:
            sec_names[m.group(1)] = m.group(2)
    for ln in subprocess.run(["readelf", "-sW", str(obj)], capture_output=True, text=True).stdout.splitlines():
        p = ln.split()
        if len(p) >= 8 and p[-1] == name:
            return sec_names.get(p[6], p[6]), int(p[1], 16), int(p[2], 16)
    return None, None, None


def _section_bytes(obj: Path, section: str) -> dict[int, int]:
    raw: dict[int, int] = {}
    out = subprocess.run(["readelf", "-x", section, "-W", str(obj)], capture_output=True, text=True).stdout
    for ln in out.splitlines():
        m = re.match(r"\s+0x([0-9a-f]+)\s+((?:[0-9a-f]{2,8}\s+){1,4})", ln)
        if not m:
            continue
        base = int(m.group(1), 16)
        data = bytes.fromhex(m.group(2).replace(" ", ""))
        for i, b in enumerate(data):
            raw[base + i] = b
    return raw


def check_object(obj: Path) -> dict:
    if not obj.exists():
        return {"skipped": f"{obj} missing"}
    nm_u = subprocess.run(["nm", "-u", str(obj)], capture_output=True, text=True).stdout.splitlines()
    undefined = [ln.split()[-1] for ln in nm_u if ln.strip()]
    defined = subprocess.run(["nm", "--defined-only", str(obj)], capture_output=True, text=True).stdout
    lifted = len(re.findall(r"\bT sub_[0-9A-Fa-f]{8}\b", defined))
    reloc_text = subprocess.run(["objdump", "-r", str(obj)], capture_output=True, text=True).stdout
    call_relocs = len([ln for ln in reloc_text.splitlines() if "PLT32" in ln and re.search(r"\bsub_", ln)])
    sec, off, size = _section_of_symbol(obj, "recomp_dispatch_table")
    table = {
        "section": sec,
        "scanned_slots": (size // 16) if size else 0,
        "note": "scanned_slots covers the whole section; dispatch entries are the slots whose "
                "pointer word carries a sub_* relocation",
    }
    if sec and size:
        raw = _section_bytes(obj, sec)
        cur = None
        relocs: dict[int, str] = {}
        for ln in reloc_text.splitlines():
            if ln.startswith("RELOCATION RECORDS FOR ["):
                cur = ln[ln.index("[") + 1:ln.index("]")]
            p = ln.split()
            if cur == sec and len(p) >= 3 and re.fullmatch(r"[0-9a-f]+", p[0]):
                relocs.setdefault(int(p[0], 16), p[2].split("-")[0].split("+")[0])
        matched = mismatch = missing = 0
        for i in range(size // 16):
            a = off + i * 16
            key = int.from_bytes(bytes(raw.get(a + j, 0) for j in range(4)), "little")
            sym = relocs.get(a + 8)
            if sym is None:
                missing += 1
            elif sym == f"sub_{key:08X}":
                matched += 1
            else:
                mismatch += 1
        table.update(matched_key_symbol=matched, mismatched=mismatch, slots_without_reloc=missing)
    return {
        "defined_lifted_functions": lifted,
        "undefined_symbol_count": len(undefined),
        "undefined_sample": sorted(undefined)[:40],
        "call_relocations_to_lifted": call_relocs,
        "dispatch_table": table,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--root", default="/tmp/tmnt_pc", type=Path)
    ap.add_argument("--runtime", default="/tmp/pcrecomp/runtime/recomp32", type=Path)
    ap.add_argument("--source", default="lifted_combined/recomp_candidates.c", type=Path)
    ap.add_argument("--object", default="lifted_combined/tmnt_candidate_hle_spine.o", type=Path)
    ap.add_argument("--image", default="TMNTGame_static_unpacked.exe", type=Path)
    ap.add_argument("--image-va", default="0x401000")
    ap.add_argument("--image-offset", default="0x6ee000")
    ap.add_argument("--image-length", default="0x55d00ad")
    ap.add_argument("--gcc-compile", action="store_true", help="also run gcc -fsyntax-only on the source")
    ap.add_argument("--no-object", action="store_true")
    args = ap.parse_args()

    root = args.root
    report = {}
    report["lift_sets"] = check_lift_sets(root)
    report["boundaries"] = check_boundaries(root)
    report["denominator"] = check_denominator(
        root, root / args.image, int(args.image_va, 0), int(args.image_offset, 0), int(args.image_length, 0)
    )
    report["naming"] = check_naming(root, root / args.source)
    if not args.no_object:
        report["object"] = check_object(root / args.object)
    if args.gcc_compile:
        proc = subprocess.run(
            ["gcc", "-std=gnu11", "-fsyntax-only", "-DRECOMP_GENERATED_CODE",
             "-I", str(args.runtime), str(root / args.source)],
            capture_output=True, text=True,
        )
        text = proc.stderr
        report["gcc_syntax"] = {
            "errors": len(re.findall(r"error:", text)),
            "warnings": len(re.findall(r"warning:", text)),
            "implicit_declarations": len(re.findall(r"implicit declaration of function 'recomp_sub_", text)),
            "returncode": proc.returncode,
        }
    print(json.dumps(report, indent=2))
    print(
        "\nReminder: these are lift/code-translation metrics. They do not measure Android port "
        "readiness, and none of them shows a lifted function executing correctly.",
        file=sys.stderr,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
