#!/usr/bin/env python3
"""Run the Recomp-Framework static translator on one PE image and write a counts-only report.

The translator (Recomp-Framework `tools/recomp64.py`, a third-party MIT tool) turns each guest function of a
Win64 executable into C. The C is generated from the game's own code, so it is a derived work: this script
writes it to a scratch directory, optionally compiles it to arm64 objects to prove that it is valid C, and then
deletes the scratch directory. Only counts, hashes and instruction mnemonics reach the report. No path, byte,
disassembly line, C source or error message is written, so the report can be committed without publishing any
of the game's code.

Usage:
  recomp_translate_report.py --framework DIR --exe FILE --out REPORT.json [--work DIR] [--jobs N]
                             [--cc "python3 -m ziglang cc -target aarch64-linux-gnu"] [--keep-work]
  recomp_translate_report.py --self-test

--cc is optional. When given, every generated .c file is compiled with `-c` and the outcome counted.
"""
import argparse
import ast
import hashlib
import json
import os
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile

SCHEMA = 1
COMPILE_TIMEOUT = 600


def pe_summary(path):
    """Machine and section count from the PE headers only. Returns None when the file is not a PE image."""
    with open(path, "rb") as f:
        head = f.read(4096)
    if head[:2] != b"MZ" or len(head) < 0x40:
        return None
    off = struct.unpack_from("<I", head, 0x3C)[0]
    with open(path, "rb") as f:
        f.seek(off)
        sig = f.read(4)
        if sig != b"PE\0\0":
            return None
        coff = f.read(20)
    machine, sections = struct.unpack_from("<HH", coff, 0)
    return {"machine": hex(machine), "sections": sections}


def parse_translator_output(text):
    """Pull the counters out of the translator's printed summary. Unknown lines are ignored."""
    out = {"functions": None, "pdata_functions": None, "extra_functions": None, "imports_referenced": None,
           "unsupported": {}, "dropped_mid_instruction_starts": 0, "native": None}
    m = re.search(r"^functions: (\d+) \(pdata (\d+), extra (\d+)\)", text, re.M)
    if m:
        out["functions"], out["pdata_functions"], out["extra_functions"] = map(int, m.groups())
    m = re.search(r"^translated (\d+) functions \((\d+) native\), (\d+) imports referenced", text, re.M)
    if m:
        out["functions"] = int(m.group(1))
        out["native"] = int(m.group(2))
        out["imports_referenced"] = int(m.group(3))
    m = re.search(r"^UNSUPPORTED: (\{.*\})\s*$", text, re.M)
    if m:
        try:
            value = ast.literal_eval(m.group(1))
            out["unsupported"] = {str(k): int(v) for k, v in value.items()}
        except (ValueError, SyntaxError, AttributeError):
            out["unsupported"] = {"<unreadable>": 1}
    m = re.search(r"^dropped (\d+) mid-instruction starts", text, re.M)
    if m:
        out["dropped_mid_instruction_starts"] = int(m.group(1))
    return out


def run_translator(framework, exe, gen, jobs, python):
    script = os.path.join(framework, "tools", "recomp64.py")
    proc = subprocess.run([python, script, exe, gen, "--jobs", str(jobs)],
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace")
    # stderr can carry a traceback with addresses and source lines; only the exception class name is kept.
    error_kind = None
    if proc.returncode != 0:
        last = [line for line in proc.stderr.strip().splitlines() if line.strip()]
        error_kind = last[-1].split(":", 1)[0].strip() if last else "unknown"
    return proc.returncode, proc.stdout, error_kind


def compile_units(gen, framework, cc_cmd):
    """Compile every generated .c file to an object in a scratch directory. Returns counts only."""
    units = sorted(f for f in os.listdir(gen) if f.endswith(".c"))
    obj_dir = os.path.join(gen, "_obj")
    os.makedirs(obj_dir, exist_ok=True)
    ok = 0
    failed = 0
    for name in units:
        obj = os.path.join(obj_dir, name[:-2] + ".o")
        cmd = shlex.split(cc_cmd) + ["-c", "-o", obj, "-I", gen, "-I", os.path.join(framework, "runtime"),
                                     "-Wno-unused-label", os.path.join(gen, name)]
        try:
            proc = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                  timeout=COMPILE_TIMEOUT)
            good = proc.returncode == 0 and os.path.exists(obj)
        except subprocess.TimeoutExpired:
            good = False
        if good:
            ok += 1
        else:
            failed += 1
        if os.path.exists(obj):
            os.remove(obj)
    shutil.rmtree(obj_dir, ignore_errors=True)
    return {"attempted": len(units), "ok": ok, "failed": failed}


def gen_stats(gen):
    files = [f for f in os.listdir(gen) if f.startswith("code_") and f.endswith(".c")]
    total = sum(os.path.getsize(os.path.join(gen, f)) for f in files)
    declared = 0
    funcs = os.path.join(gen, "funcs.h")
    if os.path.exists(funcs):
        with open(funcs, errors="replace") as f:
            declared = sum(1 for line in f if line.startswith("void F_"))
    tables = os.path.join(gen, "tables.c")
    return {"code_files": len(files), "code_bytes": total, "functions_declared": declared,
            "tables_present": os.path.exists(tables)}


def build_report(args):
    if not os.path.isfile(args.exe):
        raise SystemExit("exe not found")
    if not os.path.isfile(os.path.join(args.framework, "tools", "recomp64.py")):
        raise SystemExit("framework checkout has no tools/recomp64.py")
    h = hashlib.sha256()
    size = 0
    with open(args.exe, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
            size += len(chunk)
    report = {
        "tool": "recomp_translate_report",
        "schema": SCHEMA,
        "framework": {"name": "Recomp-Framework", "commit": args.framework_commit or "unknown",
                      "license": "MIT", "translator": "tools/recomp64.py"},
        "source": {"sha256": h.hexdigest(), "bytes": size, "pe": pe_summary(args.exe)},
        "note": "counts only; the generated C is derived from the game and is deleted after this report",
    }
    work = args.work or tempfile.mkdtemp(prefix="recomp-work-")
    gen = os.path.join(work, "gen")
    shutil.rmtree(gen, ignore_errors=True)
    try:
        rc, stdout, error_kind = run_translator(args.framework, args.exe, gen, args.jobs, args.python)
        parsed = parse_translator_output(stdout)
        report["translator"] = {"exit_status": rc, "error_kind": error_kind, **parsed}
        if rc == 0 and os.path.isdir(gen):
            report["output"] = gen_stats(gen)
            if args.cc:
                report["compile"] = compile_units(gen, args.framework, args.cc)
            else:
                report["compile"] = {"attempted": 0, "ok": 0, "failed": 0, "skipped": "no --cc given"}
        else:
            report["output"] = None
            report["compile"] = None
    finally:
        if not args.keep_work:
            shutil.rmtree(work, ignore_errors=True)
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w") as f:
        json.dump(report, f, indent=2, sort_keys=True)
        f.write("\n")
    return report


def self_test():
    """Parser checks on canned translator output (no game bytes, no translator run)."""
    sample = ("functions: 2 (pdata 2, extra 0)\n"
              "translated 2 functions (0 native), 0 imports referenced\n"
              "UNSUPPORTED: {'vpsadbw': 3, 'fld': 1}\n"
              "dropped 4 mid-instruction starts: 1000 1002\n")
    p = parse_translator_output(sample)
    assert p["functions"] == 2 and p["pdata_functions"] == 2 and p["extra_functions"] == 0, p
    assert p["native"] == 0 and p["imports_referenced"] == 0, p
    assert p["unsupported"] == {"vpsadbw": 3, "fld": 1}, p
    assert p["dropped_mid_instruction_starts"] == 4, p
    empty = parse_translator_output("nothing useful\n")
    assert empty["functions"] is None and empty["unsupported"] == {}, empty
    bad = parse_translator_output("UNSUPPORTED: {not python}\n")
    assert bad["unsupported"] == {"<unreadable>": 1}, bad
    print("self-test ok")
    return 0


def main(argv):
    if "--self-test" in argv:
        return self_test()
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--framework", required=True, help="checkout of Recomp-Framework")
    ap.add_argument("--framework-commit", default="", help="commit of that checkout, recorded in the report")
    ap.add_argument("--exe", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", default="")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--cc", default="", help="compiler command, e.g. 'python3 -m ziglang cc -target aarch64-linux-gnu'")
    ap.add_argument("--keep-work", action="store_true")
    ap.add_argument("--python", default=sys.executable)
    args = ap.parse_args(argv[1:])
    report = build_report(args)
    t = report.get("translator", {})
    print("translator exit: %s; functions: %s; unsupported kinds: %d" %
          (t.get("exit_status"), t.get("functions"), len(t.get("unsupported", {}))))
    if report.get("compile"):
        c = report["compile"]
        print("compile: attempted %d, ok %d, failed %d" % (c["attempted"], c["ok"], c["failed"]))
    return 0 if t.get("exit_status") == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
