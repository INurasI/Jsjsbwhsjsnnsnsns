#!/usr/bin/env python3
"""Translate the game's unpacked executables with AntiStatic Recomp Toolkit and record counts only.

    antistatic_translate.py --framework DIR --game DIR --builds DIR --out JSON --work DIR --python PY [--selftest]

For each build config in --builds (sorted), runs the toolkit's translator on the game's files in --game, reads the
numbers the translator prints and the category counts of its warnings, and writes one JSON report. The generated C
is kept under --work and removed at the end: it is derived from the game and is never committed or published.

The report holds numbers and category names only (hex and decimal numbers are replaced in the categories). No
addresses, instruction text, names of game functions or file contents are written.
"""
import argparse
import collections
import json
import os
import re
import shutil
import subprocess
import sys

SCHEMA = 1
TOOL = "antistatic_translate"
MAX_CATEGORIES = 20

DISCOVERY = re.compile(r"discovery: (\d+) functions, (\d+) instructions, (\d+) errors")
GENERATED = re.compile(r"generated (\d+) functions, (\d+) lines in (\d+) files, (\d+) warnings")
IMPORTS = re.compile(r"imports: (\d+) from the runtime \((\d+) distinct\), (\d+) between modules \((\d+) calls made direct\)")
EXCEPTIONS = re.compile(r"exception tables: (\d+) C\+\+ \(FuncInfo\), (\d+) SEH scope tables")
ERROR_LINE = re.compile(r"^\s*error in \S+ at \S+: (.*)$")
NO_CODE = re.compile(r"no code at this entry")


def category(line):
    """A warning line as a category: numbers replaced, so the same kind of message counts together."""
    text = re.sub(r"0x[0-9a-fA-F]+", "#", line.strip())
    text = re.sub(r"\b[0-9a-fA-F]{6,8}\b", "#", text)
    text = re.sub(r"\d+", "#", text)
    return text[:60]


def parse_log(text):
    """The numbers the translator prints. Returns a dict with the counts it found (missing lines give no key)."""
    out = {}
    m = DISCOVERY.search(text)
    if m:
        out["discovery"] = dict(zip(("functions", "instructions", "errors"), map(int, m.groups())))
    m = GENERATED.search(text)
    if m:
        out["generated"] = dict(zip(("functions", "lines", "files", "warnings"), map(int, m.groups())))
    m = IMPORTS.search(text)
    if m:
        out["imports"] = dict(zip(("from_runtime", "distinct", "between_modules", "calls_direct"), map(int, m.groups())))
    m = EXCEPTIONS.search(text)
    if m:
        out["exceptions"] = dict(zip(("cxx_tables", "seh_tables"), map(int, m.groups())))
    errors = [m.group(1) for m in (ERROR_LINE.match(line) for line in text.splitlines()) if m]
    out["error_lines"] = len(errors)
    out["error_categories"] = dict(collections.Counter(category(e) for e in errors).most_common(MAX_CATEGORIES))
    out["no_code_entries"] = sum(1 for line in text.splitlines() if NO_CODE.search(line))
    return out


def line_count(path):
    if not os.path.exists(path):
        return 0
    with open(path, errors="replace") as f:
        return sum(1 for line in f if line.strip())


def warning_counts(path):
    """Lines and category counts of gen/warnings.txt, if the translator wrote one."""
    if not os.path.exists(path):
        return {"lines": 0, "by_category": {}}
    with open(path, errors="replace") as f:
        lines = [l for l in f.read().splitlines() if l.strip()]
    cats = collections.Counter(category(l) for l in lines)
    top = dict(cats.most_common(MAX_CATEGORIES))
    return {"lines": len(lines), "by_category": top, "categories": len(cats)}


COMPILE_FLAGS = ["-std=gnu11", "-O1", "-fno-strict-aliasing", "-frounding-math", "-w", "-DCPU_FAST_MEM",
                 "-Iruntime/win32", "-Iruntime/cpu", "-Iruntime/rewrite"]


def compile_gen(framework, gen_dir, cc, work):
    """Compiles each generated C file to an object (no link: the runtime's other parts need SDL3 and the game's
    libraries). Returns counts and error categories only."""
    files = sorted(f for f in os.listdir(gen_dir) if f.endswith(".c"))
    ok = 0
    errors = collections.Counter()
    obj_dir = os.path.join(work, "obj")
    os.makedirs(obj_dir, exist_ok=True)
    for f in files:
        obj = os.path.join(obj_dir, os.path.splitext(f)[0] + ".o")
        proc = subprocess.run([cc] + COMPILE_FLAGS + ["-I" + gen_dir, "-c", os.path.join(gen_dir, f), "-o", obj],
                              capture_output=True, text=True, cwd=framework, timeout=1200)
        if proc.returncode == 0:
            ok += 1
        for line in (proc.stderr or "").splitlines():
            m = re.search(r"error: (.*)$", line)
            if m:
                errors[category(m.group(1))] += 1
    shutil.rmtree(obj_dir, ignore_errors=True)
    return {"files": len(files), "compiled": ok, "failed": len(files) - ok,
            "error_categories": dict(errors.most_common(MAX_CATEGORIES))}


WARN_LINE = re.compile(r"^([0-9a-f]{8}): ([0-9a-f]{8}) (.+?): ")


def bad_sites(framework, game, cfg_path, out_dir):
    """Where the translator met instructions it cannot decode (the warnings file): for each run of such
    instructions, the function, the first address of the run, and the instruction just before it (its
    mnemonic, whether it reads memory, and for a call or jump its target). Addresses and mnemonics only:
    no bytes, no names. The instruction before is the one that leads the decoder into the run."""
    path = os.path.join(out_dir, "warnings.txt")
    if not os.path.exists(path):
        return []
    hits = []
    with open(path, errors="replace") as f:
        for line in f:
            m = WARN_LINE.match(line)
            if m:
                hits.append((int(m.group(2), 16), int(m.group(1), 16), m.group(3)))
    if not hits:
        return []
    sys.path.insert(0, os.path.join(framework, "translator"))
    from pe import PE
    import capstone
    import importlib.util
    spec = importlib.util.spec_from_file_location("buildcfg_sites", cfg_path)
    cfg = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(cfg)
    mods = []
    for d in cfg.MODULES:
        d = dict(d)
        path_m = os.path.join(game, d["file"])
        if not os.path.exists(path_m):
            hits_dir = [f for f in os.listdir(game) if f.lower() == os.path.basename(d["file"]).lower()]
            if not hits_dir:
                continue
            path_m = os.path.join(game, hits_dir[0])
        mods.append((os.path.basename(d["file"]), PE(path_m, d.get("base"))))
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    hits.sort()
    runs = []
    for a, fn, text in hits:
        # a run: consecutive undecodable instructions of one function (each is one or two bytes here)
        if runs and runs[-1]["fn"] == fn and a - runs[-1]["last"] <= 2:
            runs[-1]["last"] = a
            continue
        runs.append({"fn": fn, "start": a, "last": a, "text": text})
    sites = []
    for r in runs:
        name, m = next(((n, mm) for n, mm in mods if mm.contains(r["start"])), (None, None))
        if m is None:
            sites.append({"module": "?", "function": "%08x" % r["fn"], "run_start": "%08x" % r["start"]})
            continue
        lo = max(m.base, r["start"] - 16)
        raw = m.bytes(lo, r["start"] - lo)
        before = None
        for ins in md.disasm(raw, lo):
            if ins.address + ins.size == r["start"]:
                before = ins
                break
        entry = {"module": name, "function": "%08x" % r["fn"], "run_start": "%08x" % r["start"],
                 "run_last": "%08x" % r["last"], "run_text": r["text"][:30]}
        if before is None:
            entry["before"] = "not decoded"
        else:
            entry["before"] = before.mnemonic
            entry["before_memory"] = "[" in before.op_str
            if before.mnemonic in ("call", "jmp") and before.op_str.startswith("0x"):
                entry["target"] = before.op_str.split()[0]
        sites.append(entry)
    return sites


IMPORT_PROTO = re.compile(r"^void (w_([A-Z0-9]+)_([A-Za-z0-9_]+))\(CPU \*c\);$", re.M)
IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


def runtime_coverage(framework, gen_dir):
    """How many of the game's imports the toolkit's runtime has a name for. An upper bound: a name counts
    as found when it appears anywhere in the runtime sources (the runtime registers its APIs in tables).
    Ordinal imports (no name) count apart. Numbers only."""
    protos = os.path.join(gen_dir, "funcs.h")
    if not os.path.exists(protos):
        return None
    with open(protos, errors="replace") as f:
        names = {}
        for full, dll, api in IMPORT_PROTO.findall(f.read()):
            names[full] = (dll, api)
    tokens = set()
    for root, _, files in os.walk(os.path.join(framework, "runtime")):
        for fn in files:
            if fn.endswith((".c", ".h")):
                with open(os.path.join(root, fn), errors="replace") as f:
                    tokens.update(IDENT.findall(f.read()))
    found = collections.Counter()
    total = collections.Counter()
    ordinal = 0
    for full, (dll, api) in names.items():
        total[dll] += 1
        if api.isdigit():
            ordinal += 1
        elif api in tokens:
            found[dll] += 1
    n = len(names)
    return {"imports": n, "by_name_in_runtime": sum(found.values()), "ordinal": ordinal,
            "not_in_runtime": n - sum(found.values()) - ordinal,
            "dlls": {d: {"imports": total[d], "by_name_in_runtime": found[d]} for d in sorted(total)}}


def run_build(framework, game, cfg, work, python, cc=None, sites_out=None):
    name = os.path.splitext(os.path.basename(cfg))[0]
    out_dir = os.path.join(work, name, "gen")
    os.makedirs(os.path.dirname(out_dir), exist_ok=True)
    cmd = [python, os.path.join(framework, "translator", "recomp.py"), game, cfg, out_dir]
    proc = subprocess.run(cmd, capture_output=True, text=True, cwd=framework)
    log = proc.stdout + proc.stderr
    record = {"build": name, "exit_status": proc.returncode}
    if proc.returncode != 0:
        # the translator's last line may name files and addresses: paths are replaced, the rest is kept
        last = (log.strip().splitlines() or [""])[-1]
        record["error"] = category(re.sub(r"\S*[/\\]\S*", "<path>", last))
    record.update(parse_log(log))
    record["warnings"] = warning_counts(os.path.join(out_dir, "warnings.txt"))
    record["rejected"] = {"lines": line_count(os.path.join(out_dir, "rejected.txt"))}
    if cc and proc.returncode == 0:
        record["compile"] = compile_gen(framework, out_dir, cc, work)
    if proc.returncode == 0:
        cov = runtime_coverage(framework, out_dir)
        if cov is not None:
            record["runtime_coverage"] = cov
    if proc.returncode == 0 and sites_out is not None:
        sites = bad_sites(framework, game, cfg, out_dir)
        record["bad_runs"] = len(sites)
        sites_out.extend(dict(build=name, **site) for site in sites)
    return record


def run_selftest(framework, python):
    """The toolkit's own check of the translator against the Unicorn CPU emulator (its cases, not the game's)."""
    proc = subprocess.run([python, os.path.join(framework, "tests", "selftest", "run.py"), "--seeds", "2"],
                          capture_output=True, text=True, cwd=framework, timeout=1500)
    tail = (proc.stdout.strip().splitlines() or [""])[-1]
    return {"exit_status": proc.returncode, "last_line": tail[:120]}


def framework_commit(framework):
    try:
        out = subprocess.run(["git", "-C", framework, "rev-parse", "HEAD"], capture_output=True, text=True, timeout=30)
        return out.stdout.strip()
    except (OSError, subprocess.SubprocessError):
        return ""


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--framework", required=True, help="a checkout of AntiStatic Recomp Toolkit")
    ap.add_argument("--game", required=True, help="the directory holding the game's files (never committed)")
    ap.add_argument("--builds", required=True, help="a directory of build configs")
    ap.add_argument("--out", required=True, help="the JSON report to write (numbers only)")
    ap.add_argument("--work", required=True, help="scratch directory, removed at the end")
    ap.add_argument("--python", default=sys.executable, help="the interpreter with capstone and unicorn")
    ap.add_argument("--selftest", action="store_true", help="also run the toolkit's self-test")
    ap.add_argument("--cc", default="", help="a C compiler: each generated file is compiled (not linked)")
    ap.add_argument("--sites", default="", help="also write the addresses of undecodable runs (no bytes) here")
    args = ap.parse_args(argv)
    # the translator runs with the toolkit's directory as its working directory: every path must be absolute
    args.framework, args.game, args.builds, args.out, args.work = (
        os.path.abspath(p) for p in (args.framework, args.game, args.builds, args.out, args.work))
    if args.sites:
        args.sites = os.path.abspath(args.sites)

    cfgs = sorted(os.path.join(args.builds, f) for f in os.listdir(args.builds)
                  if f.endswith(".py") and not f.startswith("_"))
    if not cfgs:
        sys.exit("no build configs in %s" % args.builds)
    os.makedirs(args.work, exist_ok=True)
    report = {"schema": SCHEMA, "tool": TOOL,
              "framework": {"name": "AntiStatic Recomp Toolkit", "commit": framework_commit(args.framework)},
              "builds": []}
    sites = []
    try:
        for cfg in cfgs:
            report["builds"].append(run_build(args.framework, args.game, cfg, args.work, args.python,
                                              args.cc or None, sites))
        if args.selftest:
            report["selftest"] = run_selftest(args.framework, args.python)
    finally:
        shutil.rmtree(args.work, ignore_errors=True)
    if args.sites:
        os.makedirs(os.path.dirname(os.path.abspath(args.sites)), exist_ok=True)
        with open(args.sites, "w") as f:
            f.write("# AntiStatic translation: where instructions could not be decoded (addresses and mnemonics only;\n"
                    "# no bytes, no names). Generated by tools/antistatic_translate.py.\n")
            for s_ in sites:
                f.write(" ".join("%s=%s" % (k, s_[k]) for k in sorted(s_)) + "\n")
    report["note"] = ("counts only; the generated C is derived from the game and was deleted after this report. "
                      "Packed images and the protection layer are not translated.")
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w") as f:
        json.dump(report, f, indent=2, sort_keys=True)
        f.write("\n")
    bad = [b["build"] for b in report["builds"] if b.get("exit_status") != 0]
    print("builds: %d; failed: %s" % (len(report["builds"]), ", ".join(bad) or "none"))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
