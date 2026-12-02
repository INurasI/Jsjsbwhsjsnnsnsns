#!/usr/bin/env python3
"""Rebuild the partial PC lift spine reproducibly from segment C sources.

This is research tooling for the static-recompilation investigation. It does not
touch the repository's Android build, never executes the guest binary, and writes
all generated sources/objects outside the repository by default.

Pipeline (each step is reported):
  1. rename pass  - lift32 emits `RECOMP_CALL(recomp_sub_<VA>)` when the caller passes a
                    func_names map, while definitions are named `sub_<VA>`. The rename
                    normalizes references so the emitted C compiles with zero warnings.
  2. per-TU gcc   - each segment is compiled as its own translation unit; one combined
                    22 MB TU is OOM-killed in a small sandbox.
  3. dispatch     - a dispatch table over the union of lifted entry addresses.
  4. host shim    - pcrecomp's runtime/win32hle host_lite.c + guest_mem.c.
  5. partial link - `gcc -r` producing a relocatable object (NOT an executable).
  6. verify       - symbol/relocation metrics via tools/pc_lift_verify.py.

Object code here is x86-64 host code for measurement only; an Android arm64 build and a
Windows-API HLE layer are separate, unimplemented work.
"""

from __future__ import annotations

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

DEF_RE = re.compile(r"^void (sub_[0-9A-Fa-f]+)\(void\) \{", re.M)
REF_RE = re.compile(r"\brecomp_sub_([0-9A-Fa-f]{8})\b")


def run(cmd: list[str], log: Path | None = None) -> subprocess.CompletedProcess:
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if log is not None:
        log.write_text((proc.stdout or "") + "\n" + (proc.stderr or ""))
    return proc


DEF_SPLIT_RE = re.compile(r"(?m)^(?=void sub_[0-9A-Fa-f]+\(void\) \{)")


def rename_pass(sources: list[Path], out_dir: Path, max_funcs: int) -> dict:
    """Normalize call references and split oversized translation units.

    A single 22 MB lifted TU is OOM-killed by cc1 in a small sandbox, so bodies are
    grouped into chunks of at most `max_funcs` functions; each chunk repeats the
    preamble (includes + forward declarations), which keeps the C valid.
    """
    stats = {}
    for src in sources:
        text = src.read_text(errors="replace")
        refs = len(REF_RE.findall(text))
        fixed = REF_RE.sub(r"sub_\1", text)
        m = re.search(r"(?m)^void sub_[0-9A-Fa-f]+\(void\) \{", fixed)
        if m is None:
            preamble, bodies = fixed, []
        else:
            preamble = fixed[: m.start()]
            bodies = [b for b in DEF_SPLIT_RE.split(fixed[m.start():]) if b.strip()]
        n_funcs = len(bodies)
        files = []
        if n_funcs <= max_funcs:
            target = out_dir / (src.stem + "_named.c")
            target.write_text(preamble + "\n" + "\n".join(bodies))
            files.append(target)
        else:
            units = -(-n_funcs // max_funcs)
            size = -(-n_funcs // units)
            for i in range(0, units):
                part = bodies[i * size:(i + 1) * size]
                if not part:
                    continue
                target = out_dir / f"{src.stem}_named_part{i:02d}.c"
                target.write_text(preamble + "\n" + "\n".join(part))
                files.append(target)
        stats[str(src)] = {"rewritten_references": refs, "functions": n_funcs,
                           "translation_units": len(files), "outputs": [str(f) for f in files]}
    return stats


def defs_of(path: Path) -> set[str]:
    return set(DEF_RE.findall(path.read_text(errors="replace")))


def compile_tu(src: Path, obj: Path, runtime: Path, extra: list[str]) -> dict:  # noqa: C901
    cmd = ["gcc", "-std=gnu11", "-O0", "-c", f"-DRECOMP_GENERATED_CODE",
           f"-I{runtime}", *extra, str(src), "-o", str(obj)]
    proc = run(cmd, src.with_suffix(".log"))
    text = proc.stderr or ""
    return {
        "returncode": proc.returncode,
        "object": str(obj) if obj.exists() else None,
        "errors": len(re.findall(r"error:", text)),
        "warnings": len(re.findall(r"warning:", text)),
    }


def compile_units(sources: list[Path], work: Path, runtime: Path, max_funcs: int) -> tuple[list[dict], list[Path]]:
    """Compile each TU; on an OOM-sized failure, split it one-function-per-TU and retry.

    Returns (per-TU results, objects that built successfully). A TU that still fails after
    splitting is reported as `too_large_for_sandbox` and needs the scoped lifter variant of
    that single function (see the `sub_0077FB64` jump-table case).
    """
    results: list[dict] = []
    objects: list[Path] = []
    for src in sources:
        obj = src.with_suffix(".o")
        info = compile_tu(src, obj, runtime, ["--param", "ggc-min-expand=10", "--param", "ggc-min-heapsize=16384"])
        info["source"] = str(src)
        info["defined_functions"] = len(defs_of(src)) if obj.exists() else None
        if info["returncode"] == 0 and obj.exists():
            results.append(info)
            objects.append(obj)
            continue
        text = src.read_text(errors="replace")
        m = re.search(r"(?m)^void sub_[0-9A-Fa-f]+\(void\) \{", text)
        if m is None:
            info["split_retry"] = "no function definitions found"
            results.append(info)
            continue
        preamble = text[: m.start()]
        bodies = [b for b in DEF_SPLIT_RE.split(text[m.start():]) if b.strip()]
        retry = []
        for i, body in enumerate(bodies):
            name = re.match(r"void (sub_[0-9A-Fa-f]+)\(void\) \{", body)
            if not name:
                continue
            one = work / f"{src.stem}_solo_{name.group(1)}.c"
            one.write_text(preamble + "\n" + body)
            one_obj = one.with_suffix(".o")
            r = compile_tu(one, one_obj, runtime, ["--param", "ggc-min-expand=10", "--param", "ggc-min-heapsize=16384"])
            r["function"] = name.group(1)
            if r["returncode"] == 0 and one_obj.exists():
                r["status"] = "built_after_split"
                objects.append(one_obj)
            else:
                r["status"] = "too_large_for_sandbox"
            retry.append(r)
        info["split_retry"] = {"units": len(retry), "built": sum(1 for r in retry if r["status"] == "built_after_split")}
        info["split_units"] = retry
        results.append(info)
    return results, objects


def write_dispatch(paths: list[Path], out: Path) -> int:
    addrs: set[int] = set()
    for p in paths:
        for name in DEF_RE.findall(p.read_text(errors="replace")):
            addrs.add(int(name.split("_")[1], 16))
    ordered = sorted(addrs)
    lines = ["#define RECOMP_GENERATED_CODE", '#include "recomp_types.h"']
    lines += [f"void sub_{a:08X}(void);" for a in ordered]
    lines += ["", "const recomp_dispatch_entry_t recomp_dispatch_table[] = {"]
    lines += [f"    {{0x{a:08X}u, sub_{a:08X}}}," for a in ordered]
    lines += ["};", f"const uint32_t recomp_dispatch_count = {len(ordered)}u;", ""]
    out.write_text("\n".join(lines))
    return len(ordered)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--work", required=True, type=Path, help="output directory (keep outside the repo)")
    ap.add_argument("--runtime", default="/tmp/pcrecomp/runtime/recomp32", type=Path)
    ap.add_argument("--win32hle", default="/tmp/pcrecomp/runtime/win32hle", type=Path)
    ap.add_argument("--segment", action="append", required=True, type=Path, help="segment C source (repeatable)")
    ap.add_argument("--no-rename", action="store_true", help="compile segment sources as they are")
    ap.add_argument("--skip-shim", action="store_true", help="partial-link lifted objects only")
    ap.add_argument("--extra-object", action="append", default=[], type=Path,
                    help="prebuilt object to include in the partial link (e.g. a scoped-body variant)")
    ap.add_argument("--max-funcs-per-tu", dest="max_funcs_per_tu", type=int, default=200,
                    help="split a segment so cc1 stays inside the memory budget (default 200)")
    args = ap.parse_args()

    work = args.work
    work.mkdir(parents=True, exist_ok=True)
    report: dict = {}

    if args.no_rename:
        inputs = list(args.segment)
        report["rename"] = {"skipped": True}
    else:
        stats = rename_pass(args.segment, work, args.max_funcs_per_tu)
        inputs = [Path(o) for v in stats.values() for o in v["outputs"]]
        report["rename"] = stats

    tus, built = compile_units(inputs, work, args.runtime, args.max_funcs_per_tu)
    report["segments"] = tus
    if not built:
        report["fatal"] = "no segment object built"
        print(report)
        return 1

    n = write_dispatch(args.segment, work / "recomp_dispatch.c")
    disp_o = work / "recomp_dispatch.o"
    report["dispatch"] = {"entries": n, **compile_tu(work / "recomp_dispatch.c", disp_o, args.runtime, [])}

    objs = list(built) + [disp_o] + [p for p in args.extra_object if p.exists()]
    shim_names = [] if args.skip_shim else ["host_lite.c", "guest_mem.c"]
    for name in shim_names:
        src = args.win32hle / name
        if not src.exists():
            report.setdefault("shim", {})[name] = {"missing": str(src)}
            continue
        obj = work / (src.stem + ".o")
        rc = run(["gcc", "-std=gnu11", "-O0", "-c", f"-I{args.runtime}", f"-I{args.win32hle}",
                  str(src), "-o", str(obj)], work / (src.stem + ".log")).returncode
        report.setdefault("shim", {})[name] = {"returncode": rc, "object": str(obj)}
        if obj.exists():
            objs.append(obj)

    spine = work / "tmnt_lift_spine_partial.o"
    link = run(["gcc", "-r", *[str(o) for o in objs], "-o", str(spine)], work / "relink.log")
    report["partial_link"] = {"returncode": link.returncode, "object": str(spine) if spine.exists() else None,
                              "stderr_tail": (link.stderr or "").strip().splitlines()[-3:]}
    if spine.exists():
        nm_u = subprocess.run(["nm", "-u", str(spine)], capture_output=True, text=True).stdout.splitlines()
        defined = subprocess.run(["nm", "--defined-only", str(spine)], capture_output=True, text=True).stdout
        relocs = subprocess.run(["objdump", "-r", str(spine)], capture_output=True, text=True).stdout
        report["spine"] = {
            "defined_lifted_functions": len(re.findall(r"\bT sub_[0-9A-Fa-f]{8}\b", defined)),
            "undefined_symbols": len([l for l in nm_u if l.strip()]),
            "dangling_recomp_sub_refs": len([l for l in nm_u if "recomp_sub_" in l]),
            "direct_call_relocs": len([l for l in relocs.splitlines() if "PLT32" in l and "sub_" in l]),
        }
    print("NOTE: a partial relocatable object is not an executable, not arm64, and not a port; "
          "no lifted function has been observed executing.", file=sys.stderr)
    print(json.dumps(report, indent=2))
    return 0 if report["partial_link"]["object"] else 1


if __name__ == "__main__":
    sys.setrecursionlimit(10000)
    raise SystemExit(main())
