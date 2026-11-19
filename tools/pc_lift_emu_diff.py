#!/usr/bin/env python3
"""Differential test: lifted host C vs the guest's own x86 bytes under an emulator.

For each *straight-line, call-free, write-free* lifted function the tool
  1. rebuilds that function's guest instruction sequence from the reconstructed image (capstone),
  2. runs it in Unicorn with a given guest state, in a memory model seeded from the same mapped
     image the host harness uses, and stops when the dummy return address is reached,
  3. runs the lifted host function on the identical state via `pc_lift_testrunner`,
  4. compares returned EAX and the stack delta.

Frame convention on both sides: at function entry `[esp]` holds the return address and
`[esp+4*(i+1)]` the i-th argument — what `RECOMP_CALL` leaves behind. Reported `esp_delta` is
bytes ESP grew past its entry value (4 for a plain `ret`, since the return address is popped).

The Windows executable is never run: only the few bytes of each selected function are emulated,
with synthetic inputs, and the host side executes generated C. Mismatches are printed with their
inputs for triage. Expected known-divergent classes (entry flags read by a body whose prologue
never sets them, `ret N`, FPU/SSE) are excluded by construction rather than silently ignored.

Needs capstone + unicorn on sys.path (see --pypath) and a compiled `pc_lift_testrunner` linked
against the rebuilt spine object (see that file's header).

Usage:
  python3 tools/pc_lift_emu_diff.py --lift <recomp*.c> --image <reconstructed.exe> \
      --runner <runner> [--functions 40] [--vectors 6] [--min-insns 1] [--report report.json]

Mutation control (how to prove the check still bites). Retarget one getter's absolute address and
link that single object in front of the spine, so the duplicate symbol resolves to the mutant:

  sed -n '/^void sub_00412880/,/^}/p' <recomp*.c> > mut.c    # keep the body, add recomp_types.h
  sed -i 's/MEM32(0x824588)/MEM32(0x82458c)/' mut.c
  gcc $FLAGS -c mut.c -o mut.o
  gcc $FLAGS runner.o pe_loader.o mut.o <spine.o> -lpthread -lm -Wl,-z,muldefs -o runner_mut
  python3 tools/pc_lift_emu_diff.py ... --runner ./runner_mut   # expect mismatches, not 100%

With --no-seed the mutant passes clean, which is exactly why seeding exists.
"""

from __future__ import annotations

import argparse
import json
import random
import re
import struct
import subprocess
import sys
from pathlib import Path

SEC_VA, SEC_RAW, SEC_LEN = 0x0401000, 0x06EE000, 0x55D00AD
RSRC_VA, RSRC_RAW, RSRC_LEN = 0x059D3000, 0x006E6A00, 0x7600
HDR_LEN = 0x1000
IMAGE_BASE, IMAGE_SPAN = 0x00400000, 0x055DB000
STACK_TOP = 0x04FF0000          # inside the mapped span, so both sides can address it
SEED_START, SEED_END = 0x05400000, 0x05500000   # untouched span used for synthetic seed words
RETADDR = 0xDEAD0000            # recomp_types.h RECOMP_RETADDR

BAD_TOKENS = ("RECOMP_CALL", "RECOMP_ICALL", "RECOMP_ITAIL", "RECOMP_TRAP", "RECOMP_RET_JUMP",
              "recomp_rep_movs", "RECOMP_EH_MISS", "RECOMP_YIELD", "RECOMP_PF", "_xmm", "_mm[",
              "FS_BASE", "GS_BASE")
BAD_MNEMONICS = {"pushfd", "popfd", "pushf", "popf", "lahf", "sahf", "stc", "clc", "cmc",
                 "adc", "sbb", "cld", "std", "int", "iretd", "leave", "enter", "loop",
                 "loope", "loopne", "jmp", "call", "retf", "sysenter", "syscall", "movs",
                 "stos", "lod", "scas", "cmps"}


def lifted_functions(paths):
    """Yield (va, body) with the lift's explanatory comments stripped.

    The emitter puts `/* _st[8]/_fp_top ... */` in every function header and the original
    disassembly text in every instruction comment, so filtering has to look at code only.
    """
    for path in paths:
        text = Path(path).read_text(errors="replace")
        chunks = re.split(r"(?m)^void (sub_[0-9A-Fa-f]+)\(void\) \{", text)
        for i in range(1, len(chunks), 2):
            body = re.sub(r"/\*.*?\*/", "", chunks[i + 1], flags=re.S)
            yield int(chunks[i].split("_")[1], 16), body


def straight_line_ret(image, va, cap, max_len=48):
    """Disassemble from `va` up to the first `ret`; None if anything unmodellable shows up."""
    off = va - SEC_VA
    if off < 0 or off + 8 > len(image):
        return None
    out = []
    for ins in cap.disasm(image[off:off + max_len], va):
        if ins.mnemonic in BAD_MNEMONICS or ins.mnemonic.startswith(("rep", "set", "cmov")):
            return None
        out.append(ins)
        if ins.mnemonic in ("ret", "retn"):
            if ins.op_str.strip():
                return None                      # `ret N`: excluded, frame accounting differs
            if len(out) > 20:
                return None
            return out
        if len(out) > 20:
            return None
    return None


def select(paths, image, cap, limit, min_insns=2):
    picked, seen = [], set()
    for va, body in lifted_functions(paths):
        if va in seen:
            continue
        seen.add(va)
        if any(tok in body for tok in BAD_TOKENS) or "goto" in body:
            continue
        if re.search(r"\bMEM(8|16|32)\([^)]*\)\s*(=[^=]|\+=|-=)", body):
            continue
        if "PUSH32(esp" in body:
            continue
        ins = straight_line_ret(image, va, cap)
        if not ins or len(ins) < min_insns:
            continue
        end = ins[-1].address + ins[-1].size
        if end - va > 40:
            continue
        offs = [int(x, 16) for x in re.findall(r"esp \+ (0x[0-9A-Fa-f]+)", body)]
        offs += [int(x) for x in re.findall(r"esp \+ (\d+)", body)]
        nargs = (max(offs) // 4) if offs else 0
        if nargs > 6:
            continue
        abs_reads = [int(x, 16) for x in re.findall(r"MEM(?:8|16|32)\(0x([0-9A-Fa-f]+)\)", body)]
        picked.append({"va": va, "len": end - va, "nargs": nargs, "insns": len(ins),
                       "abs": sorted(set(abs_reads))})
        if len(picked) >= limit:
            break
    return picked


def line_for(t, idx):
    f, r = t["f"], t["regs"]
    order = [r[0], r[1], r[2], STACK_TOP, r[3], r[4], r[5], r[6]]
    seed = []
    for a, v in t["seeds"]:
        seed += [f"0x{a:08X}", f"0x{v:08X}"]
    return ",".join([f"0x{f['va']:08X}", str(idx), str(f["nargs"])] +
                    [f"0x{a & 0xFFFFFFFF:08X}" for a in t["args"]] +
                    [f"0x{v:08X}" for v in order] + seed)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--lift", required=True, nargs="+", type=Path)
    ap.add_argument("--image", required=True, type=Path)
    ap.add_argument("--runner", required=True, type=Path)
    ap.add_argument("--functions", type=int, default=40)
    ap.add_argument("--no-seed", dest="seed_mem", action="store_false",
                    help="compare on the raw image only (weak: zero-valued globals agree vacuously)")
    ap.add_argument("--min-insns", type=int, default=2,
                    help="skip one-instruction bodies: they prove only the memory read path")
    ap.add_argument("--vectors", type=int, default=6)
    ap.add_argument("--seed", type=int, default=20261115)
    ap.add_argument("--pypath", default="/tmp/tmnt-analysis-tools")
    ap.add_argument("--report", type=Path, default=None)
    ap.add_argument("--work", default="/tmp/pc_lift_emu_diff", help="scratch dir for CSVs")
    args = ap.parse_args()

    for extra in filter(None, [args.pypath]):
        if Path(extra).exists() and extra not in sys.path:
            sys.path.insert(0, extra)
    try:
        from capstone import Cs, CS_ARCH_X86, CS_MODE_32  # type: ignore
        from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE  # type: ignore
        from unicorn.x86_const import (  # type: ignore
            UC_X86_REG_EAX, UC_X86_REG_EBX, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_EBP,
            UC_X86_REG_ESI, UC_X86_REG_EDI, UC_X86_REG_ESP, UC_X86_REG_EFLAGS, UC_X86_REG_EIP)
    except Exception as exc:
        print(f"capstone and unicorn are required ({exc})", file=sys.stderr)
        return 2

    x86 = {"EAX": UC_X86_REG_EAX, "EBX": UC_X86_REG_EBX, "ECX": UC_X86_REG_ECX,
           "EDI": UC_X86_REG_EDI, "EDX": UC_X86_REG_EDX, "EBP": UC_X86_REG_EBP,
           "ESI": UC_X86_REG_ESI, "ESP": UC_X86_REG_ESP, "EFLAGS": UC_X86_REG_EFLAGS,
           "EIP": UC_X86_REG_EIP}

    full = args.image.read_bytes()
    image = {"raw": full, "sec": full[SEC_RAW:SEC_RAW + SEC_LEN], "rsrc": full[RSRC_RAW:RSRC_RAW + RSRC_LEN]}
    cap = Cs(CS_ARCH_X86, CS_MODE_32)
    picked = select(args.lift, image["sec"], cap, args.functions, args.min_insns)
    print(f"eligible straight-line read-only lifted functions: {len(picked)}")
    if not picked:
        return 1

    rng = random.Random(args.seed)

    def gptr():
        return (SEC_VA + rng.randrange(0, len(image["sec"]) - 0x4000)) & ~3

    groups = []
    for f in picked:
        vs = []
        for _ in range(args.vectors):
            regs = [gptr(), gptr(), gptr(), gptr(), gptr(), gptr(), gptr()]
            argl = [gptr() if rng.random() < 0.6 else rng.getrandbits(32) for _ in range(f["nargs"])]
            vs.append({"f": f, "args": argl, "regs": regs})
        groups.append(vs)

    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    csv_in, res_csv = work / "tests.csv", work / "results.csv"

    # ---- deterministic seeding -------------------------------------------------------
    # Functions whose whole job is "read an absolute data word" cannot be diffed on the raw
    # image: that word is 0 in .bss-like data, so both sides agree by accident. Every such
    # word is therefore pre-loaded with a unique odd value in *both* memory models, and the
    # comparison loses its meaning if we ever fail to seed it.
    seed_pool = SEED_START
    for group in groups:
        for t in group:
            seeds = []
            for a in t["f"]["abs"][:8]:
                if seed_pool + 4 > SEED_END:
                    break
                if args.seed_mem:
                    seeds.append((a, rng.randrange(1, 1 << 31) | 1))
                seed_pool += 4
            t["seeds"] = seeds


    # host side, one function at a time: a fault in one lifted body loses only that function
    host: dict[tuple[int, int], tuple[int, int]] = {}
    crashed: list[str] = []
    for group in groups:
        va = group[0]["f"]["va"]
        csv_in.write_text("\n".join(line_for(t, i) for i, t in enumerate(group)) + "\n")
        if res_csv.exists():
            res_csv.unlink()
        try:
            subprocess.run([str(args.runner), str(args.image), str(csv_in), str(res_csv)],
                           capture_output=True, text=True, timeout=120)
        except subprocess.TimeoutExpired:
            pass
        if not res_csv.exists():
            crashed.append(hex(va))
            continue
        for ln in res_csv.read_text().splitlines():
            q = ln.split(",")
            if len(q) == 4 and q[2] != "MISSING":
                host[(int(q[0], 16), int(q[1]))] = (int(q[2], 16), int(q[3], 16))

    compared = mism = 0
    why_skipped: dict[str, int] = {}
    detail = []
    for group in groups:
        for i, t in enumerate(group):
            f = t["f"]
            h = host.get((f["va"], i))
            if h is None:
                why_skipped["host-side-unavailable"] = why_skipped.get("host-side-unavailable", 0) + 1
                continue
            res, err = run_emu(Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, x86, image,
                              f, t["regs"], t["args"], t["seeds"])
            if err:
                why_skipped[err] = why_skipped.get(err, 0) + 1
                continue
            compared += 1
            eax_e, esp_e = res
            if eax_e != h[0] or esp_e != h[1]:
                mism += 1
                if len(detail) < 15:
                    detail.append({"func": hex(f["va"]), "insns": f["insns"], "test": i,
                                   "emu_eax": hex(eax_e), "lift_eax": hex(h[0]),
                                   "emu_esp_delta": esp_e, "lift_esp_delta": h[1],
                                   "regs": [hex(v) for v in t["regs"]],
                                   "args": [hex(a & 0xFFFFFFFF) for a in t["args"]]})
            print(f"\rcompared {compared}/{len(host)} mismatches {mism}", end="", file=sys.stderr)
    print(file=sys.stderr)

    summary = {
        "functions_selected": len(picked),
        "tests_generated": sum(len(g) for g in groups),
        "host_results": len(host),
        "compared": compared,
        "skipped": sum(why_skipped.values()),
        "skip_reasons": dict(sorted(why_skipped.items(), key=lambda kv: -kv[1])),
        "eax_or_esp_mismatches": mism,
        "match_rate_pct": round(100.0 * (compared - mism) / compared, 2) if compared else None,
        "functions_that_crashed_the_host": len(crashed),
        "crashed": crashed[:20],
        "seeded_words": sum(len(t["seeds"]) for g in groups for t in g),
        "seeded": args.seed_mem,
        "mismatch_sample": detail,
        "note": "straight-line read-only lifted functions vs Unicorn on the guest bytes; a "
                "translation-semantics check on individual functions, not an Android run and "
                "not a port percentage",
    }
    print(json.dumps(summary, indent=1))
    if args.report:
        args.report.write_text(json.dumps(summary, indent=2))
    return 0


def run_emu(Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, x86, image, f, regs, args_, seeds=()):
    """Execute one lifted function's guest bytes under Unicorn. (eax, esp_delta) or (None, why)."""
    va, code_len = f["va"], f["len"]
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(IMAGE_BASE, IMAGE_SPAN)
    uc.mem_write(IMAGE_BASE, image["raw"][:HDR_LEN])
    uc.mem_write(SEC_VA, image["sec"][:SEC_LEN])
    uc.mem_write(RSRC_VA, image["rsrc"][:RSRC_LEN])

    for a, v in seeds:
        uc.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))
    esp = STACK_TOP - 4 * (len(args_) + 1)
    frame = b"".join(struct.pack("<I", x & 0xFFFFFFFF) for x in [RETADDR] + list(args_))
    uc.mem_write(esp, frame)
    for name, val in (("EAX", regs[0]), ("ECX", regs[1]), ("EDX", regs[2]), ("ESP", esp),
                      ("EBX", regs[3]), ("EBP", regs[4]), ("ESI", regs[5]), ("EDI", regs[6])):
        uc.reg_write(x86[name], val & 0xFFFFFFFF)
    uc.reg_write(x86["EFLAGS"], 0x202)

    try:
        uc.emu_start(va, RETADDR, timeout=2_000_000, count=512)
    except Exception as exc:
        return None, f"emu-error:{type(exc).__name__}"
    if uc.reg_read(x86["EIP"]) != RETADDR:
        return None, "emu-did-not-return"
    delta = (uc.reg_read(x86["ESP"]) - esp) & 0xFFFFFFFF
    return (uc.reg_read(x86["EAX"]) & 0xFFFFFFFF, delta), None


if __name__ == "__main__":
    raise SystemExit(main())
