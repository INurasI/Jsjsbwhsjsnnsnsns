#!/usr/bin/env python3
"""Compile a translator output tree and link it into one Linux arm64 program with the Win32 runtime (counts only).

The translator (Recomp-Framework's win32 target, tools/recomp_w32.py) writes one image's code as C files plus
tables.c. This script compiles those files, the runtime sources that build on Linux, this repository's entry point
and platform stubs (tools/w32_portable), and links them into an ELF. The ELF is derived from the game's code: it is
written to a scratch directory and deleted, and the report keeps counts only. Undefined-symbol names are counted,
not written.

  recomp_link_check.py --framework DIR --gen DIR --report REPORT.json [--scratch DIR] [--jobs N]
                       [--cc "python3 -m ziglang cc -target aarch64-linux-gnu"]
  recomp_link_check.py --self-test
"""
import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
PORTABLE = os.path.join(HERE, "w32_portable")
SHIM = os.path.join(PORTABLE, "include", "w32_portable_shim.h")
# Runtime sources that build for Linux. cocoa32.m, mtl_render.m, d3d9_bridge.cpp, wmvcore.c (FFmpeg) and
# xaudio2_9.c (AudioToolbox) are left out: they need Apple frameworks or FFmpeg. Their symbols are stubbed or missing.
RUNTIME_C = ("rt32.c", "native32.c", "imports.c", "kernel32.c", "crt.c", "user32.c", "misc.c", "com32.c",
             "dinput8.c", "steam32.c")
CFLAGS = ["-O1", "-w"]
UNDEF = re.compile(r"undefined symbol: ([^\s]+)")


def run(cmd, cwd=None):
    proc = subprocess.run(cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                          errors="replace", timeout=900)
    return proc.returncode, proc.stdout


def compile_one(cc, src, obj, includes, extra):
    cmd = shlex.split(cc) + CFLAGS + ["-c", "-include", SHIM] + includes + extra + ["-o", obj, src]
    rc, _out = run(cmd)
    return rc == 0 and os.path.exists(obj)


def check(framework, gen, scratch, cc, jobs):
    runtime_dir = os.path.join(framework, "win32", "runtime")
    if not os.path.isdir(runtime_dir):
        raise SystemExit("framework checkout has no win32/runtime")
    gen_files = sorted(f for f in os.listdir(gen) if f.endswith(".c"))
    if not any(f.startswith("code_") for f in gen_files):
        raise SystemExit("the translator output has no code_*.c files")
    objs = os.path.join(scratch, "obj")
    os.makedirs(objs, exist_ok=True)
    gen_inc = ["-I", gen, "-I", runtime_dir, "-I", os.path.join(PORTABLE, "include")]
    jobs_list = []
    for f in gen_files:
        jobs_list.append(("gen", os.path.join(gen, f), os.path.join(objs, "gen_" + f[:-2] + ".o"), gen_inc, []))
    rt_inc = ["-I", runtime_dir, "-I", os.path.join(PORTABLE, "include")]
    for f in RUNTIME_C:
        extra = ["-Drt_game=rt_game_default"] if f == "imports.c" else []
        jobs_list.append(("runtime", os.path.join(runtime_dir, f), os.path.join(objs, "rt_" + f[:-2] + ".o"),
                          rt_inc, extra))
    for f in ("portable_main.c", "platform_stubs.c"):
        jobs_list.append(("portable", os.path.join(PORTABLE, f), os.path.join(objs, "pf_" + f[:-2] + ".o"),
                          rt_inc, []))
    results = {}
    with ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        futures = {(kind, src): pool.submit(compile_one, cc, src, obj, inc, extra)
                   for kind, src, obj, inc, extra in jobs_list}
        for key, fut in futures.items():
            results[key] = fut.result()
    counts = {}
    for kind in ("gen", "runtime", "portable"):
        keys = [k for k in results if k[0] == kind]
        counts[kind] = {"attempted": len(keys), "ok": sum(1 for k in keys if results[k])}
    link_objs = [o for (kind, _s, o, _i, _e) in jobs_list if results.get((kind, _s))]
    elf = os.path.join(scratch, "program")
    rc, out = run(shlex.split(cc) + ["-o", elf] + link_objs + ["-lpthread", "-lm", "-ldl"])
    undefined = sorted(set(UNDEF.findall(out)))
    counts["link"] = {"ok": rc == 0 and os.path.exists(elf), "undefined_symbols": len(undefined)}
    if counts["link"]["ok"]:
        with open(elf, "rb") as f:
            head = f.read(20)
        counts["link"]["elf_machine"] = hex(int.from_bytes(head[18:20], "little")) if head[:4] == b"\x7fELF" else None
        counts["link"]["binary_bytes"] = os.path.getsize(elf)
    return counts


def build_report(args):
    scratch = args.scratch or tempfile.mkdtemp(prefix="recomp-link-")
    os.makedirs(scratch, exist_ok=True)
    try:
        counts = check(args.framework, args.gen, scratch, args.cc, args.jobs)
    finally:
        if not args.keep_scratch:
            shutil.rmtree(scratch, ignore_errors=True)
    report = {"tool": "recomp_link_check", "schema": 1, "framework": os.path.basename(args.framework.rstrip("/")),
              "runtime_sources": list(RUNTIME_C), "left_out": ["cocoa32.m", "mtl_render.m", "d3d9_bridge.cpp",
                                                              "wmvcore.c", "xaudio2_9.c"],
              "result": counts,
              "note": "counts only; the program is derived from the game's code and is deleted after this report"}
    os.makedirs(os.path.dirname(os.path.abspath(args.report)), exist_ok=True)
    with open(args.report, "w") as f:
        json.dump(report, f, indent=2, sort_keys=True)
        f.write("\n")
    return report


def self_test():
    assert "imports.c" in RUNTIME_C and "xaudio2_9.c" not in RUNTIME_C
    assert os.path.exists(SHIM) and os.path.exists(os.path.join(PORTABLE, "portable_main.c"))
    assert os.path.exists(os.path.join(PORTABLE, "platform_stubs.c"))
    print("self-test ok")
    return 0


def main(argv):
    if "--self-test" in argv:
        return self_test()
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--framework", required=True)
    ap.add_argument("--gen", required=True)
    ap.add_argument("--report", required=True)
    ap.add_argument("--scratch", default="")
    ap.add_argument("--keep-scratch", action="store_true")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--cc", default="python3 -m ziglang cc -target aarch64-linux-gnu")
    args = ap.parse_args(argv[1:])
    report = build_report(args)
    r = report["result"]
    print("gen %s/%s, runtime %s/%s, portable %s/%s, link ok %s, undefined %s" % (
        r["gen"]["ok"], r["gen"]["attempted"], r["runtime"]["ok"], r["runtime"]["attempted"],
        r["portable"]["ok"], r["portable"]["attempted"], r["link"]["ok"], r["link"]["undefined_symbols"]))
    return 0 if r["link"]["ok"] else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
