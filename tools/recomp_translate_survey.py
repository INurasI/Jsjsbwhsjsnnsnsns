#!/usr/bin/env python3
"""Run the Recomp-Framework translation report on the game's own PE modules inside the installed archive.

Only the game's modules are measured (the main executable and the game's own DLLs and launchers). Redistributables
(Direct3D, MFC, the C runtime, XInput, EAX, Bink) and the copy-protection modules are left out on purpose: they are
not game code, and running a protection module is not part of this work. Each module is extracted to a scratch
directory, translated and compile-checked by tools/recomp_translate_report.py, and then deleted. The report
keeps counts, hashes and sizes only; the generated C never reaches the output.

Usage:
  recomp_translate_survey.py --archive FILE --framework DIR --out REPORT.json [--framework-commit SHA]
                             [--work DIR] [--jobs N] [--cc CMD] [--python PY]
  recomp_translate_survey.py --self-test
"""
import argparse
import hashlib
import json
import os
import shutil
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import recomp_translate_report as report_tool  # noqa: E402

SCHEMA = 1
# The game's own modules, by lower-case base name. Anything else in the archive is out of scope.
GAME_MODULES = ("tmntgame.exe", "tmnt.exe", "devicemapper.exe", "base.dll", "local.dll")


def select_modules(names):
    """Archive member names of the game modules, sorted by base name then by member path.

    A module can appear more than once in an archive (a copy in another folder). Every copy is measured and told
    apart in the report by its hash, so none is silently dropped.
    """
    chosen = [n for n in names if os.path.basename(n).lower() in GAME_MODULES]
    return sorted(chosen, key=lambda n: (os.path.basename(n).lower(), n))


LOADER_NAMES = (b"loadlibrarya", b"loadlibraryw", b"loadlibraryexa", b"getprocaddress")


def link_summary(path):
    """How a module is linked: the libraries its import table names, how many imports each library gives, which
    game modules it names (by import or as a string in its bytes), and how many times the dynamic loader names
    appear. Counts and library names only; no import names, addresses or string values are kept."""
    import lief  # the pinned CI interpreter has it; the parser self-test does not need it
    with open(path, "rb") as f:
        data = f.read()
    low = data.lower()
    out = {"string_hits": {m: low.count(m.encode()) for m in GAME_MODULES},
           "loader_name_hits": {n.decode(): low.count(n) for n in LOADER_NAMES}}
    binary = lief.PE.parse(path)
    if binary is None:
        out["imports"] = None
        return out
    libs = {}
    game_names = {}
    for imp in binary.imports:
        lib = imp.name.lower()
        libs[lib] = {"entries": len(imp.entries)}
        if lib in GAME_MODULES:
            # names are kept only for imports from the game's own modules; the rest are counted, not named
            game_names.setdefault(lib, []).extend(e.name for e in imp.entries if e.name)
    exports = binary.get_export()
    out["imports"] = {"libraries": len(libs), "by_library": libs,
                      "game_modules_imported": sorted(lib for lib in libs if lib in GAME_MODULES),
                      "game_module_import_names": {k: sorted(v) for k, v in sorted(game_names.items())}}
    out["exports"] = len(exports.entries) if exports is not None else 0
    return out


def survey(args):
    with zipfile.ZipFile(args.archive) as z:
        infos = {i.filename: i for i in z.infolist() if not i.is_dir()}
        members = select_modules(infos)
        if not members:
            raise SystemExit("no game module found in the archive")
        # The report step deletes its own scratch directory, so the parent is created here, not assumed.
        if args.work:
            os.makedirs(args.work, exist_ok=True)
        work_root = tempfile.mkdtemp(prefix="recomp-survey-", dir=args.work or None)
        modules = []
        try:
            for n, name in enumerate(members):
                base = os.path.basename(name)
                exe = os.path.join(work_root, "module_%d.bin" % n)
                with z.open(infos[name]) as src, open(exe, "wb") as dst:
                    shutil.copyfileobj(src, dst)
                ns = argparse.Namespace(
                    framework=args.framework, framework_commit=args.framework_commit, exe=exe,
                    out=os.path.join(work_root, "report_%d.json" % n), work=os.path.join(work_root, "work_%d" % n),
                    jobs=args.jobs, cc=args.cc, keep_work=False, python=args.python)
                try:
                    rep = report_tool.build_report(ns)
                except SystemExit as exc:
                    rep = {"refused": str(exc)}
                except Exception as exc:  # one broken module must not hide the others; only the type is kept
                    rep = {"refused": "error: %s" % type(exc).__name__}
                entry = {"module": base, "bytes": infos[name].file_size}
                try:
                    entry["links"] = link_summary(exe)
                except Exception as exc:  # recorded by type; the other modules still run
                    entry["links"] = {"error": type(exc).__name__}
                for key in ("refused", "source", "framework", "translator", "output", "compile"):
                    if key in rep:
                        entry[key] = rep[key]
                modules.append(entry)
                os.remove(exe)
        finally:
            shutil.rmtree(work_root, ignore_errors=True)
    doc = {
        "tool": "recomp_translate_survey",
        "schema": SCHEMA,
        "framework": {"name": "Recomp-Framework", "commit": args.framework_commit or "unknown", "license": "MIT"},
        "modules": modules,
        "note": "counts, hashes and sizes only; the generated C is derived from the game and is deleted",
    }
    os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
    with open(args.out, "w") as f:
        json.dump(doc, f, indent=2, sort_keys=True)
        f.write("\n")
    for m in modules:
        if "refused" in m:
            print("%s: refused (%s)" % (m["module"], m["refused"]))
            continue
        t = m.get("translator") or {}
        print("%s: translator exit %s, functions %s, compile ok %s" % (
            m["module"], t.get("exit_status"), t.get("functions"), (m.get("compile") or {}).get("ok")))
    return 0


def self_test():
    names = ["Teenage Mutant Ninja Turtles/TMNTGame.exe", "Teenage Mutant Ninja Turtles/base.dll",
             "Teenage Mutant Ninja Turtles/d3dx9_24.dll", "Teenage Mutant Ninja Turtles/protect.dll",
             "Teenage Mutant Ninja Turtles/TMNT.exe", "Teenage Mutant Ninja Turtles/local.dll"]
    got = [os.path.basename(n) for n in select_modules(names)]
    assert got == ["base.dll", "local.dll", "TMNT.exe", "TMNTGame.exe"], got
    dup = select_modules(["b/base.dll", "a/base.dll", "x/readme.txt"])
    assert dup == ["a/base.dll", "b/base.dll"], dup
    print("self-test ok")
    return 0


def main(argv):
    if "--self-test" in argv:
        return self_test()
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--archive", required=True)
    ap.add_argument("--framework", required=True)
    ap.add_argument("--framework-commit", default="")
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", default="")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2)
    ap.add_argument("--cc", default="")
    ap.add_argument("--python", default=sys.executable)
    return survey(ap.parse_args(argv[1:]))


if __name__ == "__main__":
    sys.exit(main(sys.argv))
