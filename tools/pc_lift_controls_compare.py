#!/usr/bin/env python3
"""Did two runs of `tools/pc_lift_emu_controls.sh` produce the same reports?

    python3 tools/pc_lift_controls_compare.py <dir-a> <dir-b> [--labels a,b,c]

The suite's whole point is that its rows are evidence, and evidence that only appears once is not
evidence: a single run cannot tell a real control effect apart from a flake in the rig. So run the
suite twice into two directories and compare the JSON reports here. The comparison is the *whole*
report, every key, not a summary subset — the report has no timing or path fields, so nothing in it
has an excuse to move between two runs of the same label. (An earlier version of this check picked 13
keys to compare, which is exactly the kind of thing that would let a changed field count slide past
 unnoticed.)

Rows whose labels differ between the directories are reported as missing rather than skipped, because
a truncated suite run looks like a short list of labels and that must not read as agreement.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

# The order tools/pc_lift_emu_controls.sh runs them in; anything else found is appended, sorted.
ORDER = ["clean", "load_addr", "store_width", "reg_clobber", "far_store", "equiv", "unseeded",
         "heap_off", "fault_move", "fault_hide", "no_fault"]


def labels_in(d: Path) -> list[str]:
    found = sorted(p.stem for p in d.glob("*.json"))
    known = [l for l in ORDER if l in found]
    return known + [l for l in found if l not in known]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("dir_a", type=Path)
    ap.add_argument("dir_b", type=Path)
    ap.add_argument("--labels", default=None, help="comma-separated subset to compare")
    args = ap.parse_args()

    a, b = Path(args.dir_a), Path(args.dir_b)
    if args.labels:
        want = [s.strip() for s in args.labels.split(",") if s.strip()]
    else:
        want = sorted(set(labels_in(a)) | set(labels_in(b)))
    if not want:
        print(f"no *.json under {a} or {b}", file=sys.stderr)
        return 2

    bad = 0
    for lab in want:
        fa, fb = a / f"{lab}.json", b / f"{lab}.json"
        if not fa.exists() or not fb.exists():
            print(f"{lab:12s} MISSING (a={fa.exists()} b={fb.exists()})")
            bad += 1
            continue
        da, db = json.loads(fa.read_text()), json.loads(fb.read_text())
        if da == db:
            print(f"{lab:12s} compared={da.get('compared'):4} mismatches={da.get('mismatches'):2} "
                  f"skipped={da.get('skipped'):3}  identical (all {len(da)} keys)")
            continue
        bad += 1
        diff_keys = sorted(k for k in set(da) | set(db) if da.get(k) != db.get(k))
        print(f"{lab:12s} DIFFERS in {len(diff_keys)} key(s): {', '.join(diff_keys)}")
        for k in diff_keys:
            print(f"     {k}: a={json.dumps(da.get(k))[:150]}")
            print(f"     {' ' * len(k)}  b={json.dumps(db.get(k))[:150]}")
    print()
    if bad:
        print(f"{bad} of {len(want)} rows differ — trust neither run; find out which one is wrong first")
        return 1
    print(f"ALL {len(want)} ROWS REPRODUCED — whole-report equality, both runs")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
