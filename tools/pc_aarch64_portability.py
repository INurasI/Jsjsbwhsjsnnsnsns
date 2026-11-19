#!/usr/bin/env python3
"""Does the lifted code compile for Android's ABI? Measure it, per translation unit.

The question this answers is narrow but load-bearing for the port plan: the lift emits portable
host C (no inline asm, no x86 intrinsics, x87 as a software `double` stack), so the *instruction
set* should not be the obstacle — the Windows API layer should be. That claim is only worth
printing once it has been tested against a real aarch64 compiler on the real generated code.

Toolchain: the `ziglang` PyPI wheel, which bundles clang plus libc headers for many targets
(`pip install --target=<dir> ziglang`). No Android NDK is needed for a compile-only comparison;
`-target aarch64-linux-gnu` is the closest thing available here to `-target
aarch64-linux-androideabi`, which additionally needs the NDK sysroot for its headers.

For each unit and each target the tool records compile status, error/warning counts and the first
few distinct diagnostics, then reports:
  * units compiled / failed per target, and units that fail on aarch64 but not x86-64 (a genuine
    ISA problem) versus the reverse,
  * the undefined-symbol sets after compilation, diffed across targets — what the platform has to
    provide — so "needs libc" and "needs x86" are not conflated,
  * counts of lifted functions whose bodies mention CPUID/inline asm/x86 intrinsics, which are the
    constructs that would *not* be portable if they existed.

Nothing is executed and no game code runs: this is a compilation study.

Usage:
  python3 tools/pc_aarch64_portability.py --spine-dir /tmp/tmnt_pc/lift_spine_v2 \
      --runtime /tmp/pcrecomp/runtime --pybin /tmp/tmnt-analysis-tools [--report out.json]
"""

from __future__ import annotations

import argparse
import collections
import concurrent.futures as cf
import json
import re
import subprocess
import sys
import tempfile
from pathlib import Path

# relative to --runtime; these are the hand-written host layer, i.e. the part that talks to the
# OS, so they are the units most likely to be platform-specific. A missing file is reported, not
# silently skipped (the first version of this tool doubled the "runtime/" prefix and quietly
# dropped all three units from the measurement).
RUNTIME_UNITS = ["win32hle/host_lite.c", "win32hle/guest_mem.c", "win32hle/pe_loader.c"]
# the generated dispatch table has no libc dependency and is needed to link a shared object
EXTRA_UNITS = ["recomp_dispatch.c"]
# constructs that would make the generated code architecture-dependent
ISA_TOKENS = {
    "inline asm": r"__asm__|asm\s+volatile|\basm\s*\(",
    "x86 intrinsics": r"_mm_|__m128|__m256|_mmx_|_mm_empty|__cpuid|_Interlocked",
    "x87 asm/long double": r"\blong double\b|__float80|finit|fSTP",
    "MSVC-only path": r"_MSC_VER",
    "lock/atomic builtin": r"__atomic_|__sync_",
}


def zig_binary(zig: str | None, pybin: str | None) -> str:
    if zig:
        return zig
    if pybin:
        p = Path(pybin) / "ziglang" / "zig"
        if p.exists():
            return str(p)
    raise SystemExit("pass --zig <path> or --pybin <dir with ziglang/>")


def units(spine_dir: Path, runtime: Path, pattern: str, big_limit_mb: float) -> list[Path]:
    out = []
    for f in sorted(spine_dir.glob(pattern)):
        if f.stat().st_size / 1e6 <= big_limit_mb:
            out.append(f)
        else:
            print(f"  note: {f.name} is {f.stat().st_size / 1e6:.1f} MB > {big_limit_mb} MB, skipped",
                  file=sys.stderr)
    for rel in RUNTIME_UNITS + EXTRA_UNITS:
        f = runtime / rel if not rel.startswith("recomp_") else spine_dir / rel
        if f.exists():
            out.append(f)
        else:
            print(f"  note: {f} not found, excluded", file=sys.stderr)
    return out


def compile_one(exe: str, src: Path, target: str, runtime: Path, extra_inc: list[str],
                work: Path) -> dict:
    obj = work / f"{src.stem}.{target.replace('-', '_')}.o"
    # -fPIC so the objects can be linked into a shared object later; without it a non-PIE link
    # works against glibc but ld.lld refuses musl, and that would be reported as a portability
    # failure when it is only a build-flag artefact.
    cmd = [exe, "cc", "-target", target, "-O0", "-fPIC", "-std=gnu11", "-DRECOMP_GENERATED_CODE",
           f"-I{runtime}/recomp32", f"-I{runtime}/win32hle", *extra_inc,
           "-c", str(src), "-o", str(obj)]
    try:
        p = subprocess.run(cmd, capture_output=True, text=True, timeout=900, cwd=str(work))
    except subprocess.TimeoutExpired:
        return {"unit": src.name, "target": target, "rc": "timeout", "errors": -1,
                "warnings": -1, "diags": [], "object": None}
    text = (p.stderr or "") + (p.stdout or "")
    errors = re.findall(r"error:", text)
    diags = []
    seen = set()
    for m in re.finditer(r"(?:error|warning): (.*)", text):
        msg = m.group(1).strip()[:160]
        if msg not in seen:
            seen.add(msg)
            diags.append(msg)
    return {"unit": src.name, "target": target, "rc": p.returncode, "errors": len(errors),
            "warnings": len(re.findall(r"warning:", text)), "diags": diags[:6],
            "object": str(obj) if obj.exists() else None}


def undefined_syms(exe: str, obj: Path) -> list[str]:
    """Undefined symbols of an object or shared library, glibc version tags stripped."""
    if not obj or not Path(obj).exists():
        return []
    p = subprocess.run(["nm", "--undefined-only", "--format=posix", str(obj)],
                       capture_output=True, text=True)
    out = set()
    for line in p.stdout.splitlines():
        f = line.split()
        if f:
            out.add(f[0].split("@")[0])
    return sorted(out)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--spine-dir", required=True, type=Path)
    ap.add_argument("--runtime", required=True, type=Path)
    ap.add_argument("--pybin", default="/tmp/tmnt-analysis-tools")
    ap.add_argument("--zig", default=None)
    ap.add_argument("--pattern", default="recomp_segment*_named*.c",
                    help="which generated units to compile (the solo-retry files are excluded by default)")
    ap.add_argument("--max-unit-mb", type=float, default=20.0)
    ap.add_argument("--targets", default="aarch64-linux-gnu,x86_64-linux-gnu")
    ap.add_argument("--jobs", type=int, default=3)
    ap.add_argument("--link", action=argparse.BooleanOptionalAction, default=True,
                    help="also link a shared object per target and diff the platform symbols needed")
    ap.add_argument("--work-dir", default="/tmp/tmnt_pc/aarch64_portability",
                    help="where the .o files go, so undefined symbols can be inspected")
    ap.add_argument("--report", type=Path, default=None)
    args = ap.parse_args()

    exe = zig_binary(args.zig, args.pybin)
    targets = [t.strip() for t in args.targets.split(",") if t.strip()]
    todo = units(args.spine_dir, args.runtime, args.pattern, args.max_unit_mb)
    print(f"units: {len(todo)}  targets: {', '.join(targets)}  zig: {exe}")

    work = Path(args.work_dir)
    work.mkdir(parents=True, exist_ok=True)
    results = []
    with cf.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futs = {pool.submit(compile_one, exe, src, tgt, args.runtime,
                           [f"-I{args.spine_dir}"], work): (src, tgt)
                for src in todo for tgt in targets}
        for fut in cf.as_completed(futs):
            src, tgt = futs[fut]
            r = fut.result()
            r["path"] = str(src)
            results.append(r)
            print(f"  {tgt:18s} {r['unit'][:44]:44s} rc={r['rc']} errors={r['errors']}", flush=True)

    by = collections.defaultdict(dict)
    for r in results:
        by[r["unit"]][r["target"]] = r

    per_target = {}
    for tgt in targets:
        rows = [by[u].get(tgt) for u in by]
        rows = [r for r in rows if r]
        per_target[tgt] = {
            "units": len(rows),
            "compiled": sum(1 for r in rows if r["rc"] == 0),
            "failed": sum(1 for r in rows if r["rc"] not in (0,)),
            "errors": sum(max(0, r["errors"]) for r in rows),
            "warnings": sum(max(0, r["warnings"]) for r in rows),
        }

    a, x = targets[0], targets[1] if len(targets) > 1 else targets[0]
    only_a_fails = sorted(u for u in by if by[u].get(a, {}).get("rc") not in (0, None)
                          and by[u].get(x, {}).get("rc") == 0)
    only_x_fails = sorted(u for u in by if by[u].get(x, {}).get("rc") not in (0, None)
                          and by[u].get(a, {}).get("rc") == 0)

    # What each target still needs from the platform. Diffing the undefined sets is the part
    # that separates "needs a libc/pthread/math provider" (true on Android too) from "needs an
    # x86 facility" (which would show up as a symbol only one target asks for).
    need: dict[str, dict[str, int]] = collections.defaultdict(collections.Counter)
    units_both = []
    for unit, per in by.items():
        rows = {t: per.get(t) for t in targets}
        if all(r and r["rc"] == 0 for r in rows.values()):
            units_both.append(unit)
            syms = {t: set(undefined_syms(exe, Path(rows[t]["object"]))) for t in targets}
            for t, ss in syms.items():
                for sname in ss:
                    need[t][sname] += 1

    # Linking a shared object per target is the second half of the measurement: compiling says the
    # instruction set is fine, linking says what the unit still demands from the platform. The
    # per-function "solo" retry objects define the same symbols as their parent part, so they are
    # excluded from the link (they are compile coverage only).
    link = {}
    if args.link:
        for tgt in targets:
            objs = [r for r in results if r["target"] == tgt and r["rc"] == 0
                    and "_solo_" not in r["unit"] and r.get("object")]
            so = work / f"spine.{tgt.replace('-', '_')}.so"
            cmd = [exe, "cc", "-target", tgt, "-shared", "-o", str(so)] + \
                  [r["object"] for r in objs] + ["-lm", "-lpthread"]
            pr = subprocess.run(cmd, capture_output=True, text=True, cwd=str(work), timeout=1800)
            undef = undefined_syms(exe, so) if so.exists() else []
            libc = [u for u in undef if not u.startswith("sub_")]
            link[tgt] = {"objects": len(objs), "rc": pr.returncode,
                         "so_bytes": so.stat().st_size if so.exists() else 0,
                         "unresolved_lifted_refs": sum(1 for u in undef if u.startswith("sub_")),
                         "platform_symbols_needed": len(libc),
                         "platform_symbols": sorted(libc),
                         "stderr_head": (pr.stderr or "")[:400]}
            print(f"  link {tgt:20s} rc={pr.returncode} objs={len(objs)} "
                  f"lifted-undef={link[tgt]['unresolved_lifted_refs']} "
                  f"platform={len(libc)}", flush=True)

    need_diff = {}
    if args.link and len(targets) > 1:
        base = set(link[targets[1]]["platform_symbols"])
        for tgt in targets:
            cur = set(link[tgt]["platform_symbols"])
            need_diff[tgt] = {"vs_" + targets[1]: sorted(cur - base),
                              "only_here_vs_" + targets[1]: sorted(cur - base),
                              "missing_vs_" + targets[1]: sorted(base - cur)}

    isa_hits = collections.Counter()
    for src in todo:
        txt = src.read_text(errors="replace")
        for label, pat in ISA_TOKENS.items():
            n = len(re.findall(pat, txt))
            if n:
                isa_hits[label] += n

    summary = {
        "units_selected": len(todo),
        "per_target": per_target,
        "units_failing_only_on": {a: only_a_fails, x: only_x_fails},
        "architecture_dependent_constructs_in_generated_code": dict(isa_hits),
        "units_clean_on_every_target": len(units_both),
        "link": link, "platform_need_diff": need_diff,
        "undefined_symbol_mentions_across_objects": {t: sum(need[t].values()) for t in targets},
        "note": "compilation study only: nothing was executed, no Windows API was provided and "
                "no game ran; compiling for aarch64 is evidence about the instruction set, not "
                "about the port",
        "diagnostics": {f"{r['unit']}|{r['target']}": r["diags"] for r in results
                        if r["rc"] != 0},
    }
    print(json.dumps(summary, indent=1))
    if args.report:
        args.report.write_text(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
