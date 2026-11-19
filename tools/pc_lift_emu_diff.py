#!/usr/bin/env python3
"""Differential test: lifted host C vs the guest's own x86 bytes under an emulator.

For each eligible lifted function the tool
  1. re-derives that function's guest instruction sequence from the reconstructed image (capstone),
  2. runs it in Unicorn inside a memory model seeded from the same mapped image the host harness
     uses, with a chosen guest register/stack state, stopping at the dummy return address,
  3. runs the lifted host function on the *identical* state via `pc_lift_testrunner`,
  4. compares the full visible guest state: EAX, every other GPR, the ESP delta, and — for
     functions that write memory — the 16-byte windows around each store target.

Machine model shared by both sides (this is what makes the comparison meaningful):
  - at entry `[esp]` is the return address and `[esp+4*(i+1)]` the i-th argument, the frame
    `RECOMP_CALL` leaves behind;
  - the stack page at esp is preloaded with STACK_PATTERN, so a body touching [esp+k] reads the
    same bytes on both sides;
  - every absolute word that is read *or compared* is pre-seeded with a unique random value on
    both sides (SEEDS). Without this, the 13 absolute getters all read 0 from the image and the
    two sides agree vacuously — a deliberately mis-translated getter passes (verified).
  - the host side runs one function per process, so its mutated stores cannot leak into another
    function's test.

Selection is deliberately narrow so a mismatch means "translation bug": no calls, no branches, no
x87/SSE, no segment overrides, no flag consumption, no `ret N`, and (for the store class) every
memory operand is an absolute constant. Anything excluded is counted and reported, not hidden.

The Windows executable is never run. This is a per-function semantics check: no call graph, no
Win32/D3D9 behaviour, not an Android run, not a port percentage.

Usage:
  python3 tools/pc_lift_emu_diff.py --lift <recomp*.c> --image <reconstructed.exe> \
      --runner <runner> [--functions 60] [--vectors 6] [--min-insns 1] [--report report.json]

Mutation controls (proof the check has signal). Retarget one getter, or widen a byte store to a
dword, then link that single object in front of the spine so the duplicate symbol resolves to it:

  sed -n '/^void sub_00412880/,/^}/p' <recomp*.c> > mut.c
  sed -i '1i #include "recomp_types.h"' mut.c
  sed -i 's/MEM32(0x824588)/MEM32(0x82458c)/' mut.c        # control 1: wrong load address
  sed -i 's/MEM8(0x1504485) = (uint8_t)(1)/MEM32(0x1504484) = 1/' mut.c   # control 2: store width
  gcc $FLAGS -c mut.c -o mut.o
  gcc $FLAGS runner.o pe_loader.o mut.o <spine.o> -lpthread -lm -Wl,-z,muldefs -o runner_mut
  python3 tools/pc_lift_emu_diff.py ... --runner ./runner_mut   # expect mismatches, not 100%

`--no-seed` makes control 1 pass clean, which is the argument for seeding.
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
STACK_PATTERN = 0xC0FFEE00      # must match STACK_PATTERN in tools/pc_lift_testrunner.c
RETADDR = 0xDEAD0000            # recomp_types.h RECOMP_RETADDR
MAX_SEEDS, MAX_DUMPS = 64, 64   # must match the runner's limits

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


def straight_line_ret(image, va, cap, max_insns=20):
    """Disassemble from `va` up to the first `ret`; None if anything unmodellable shows up."""
    off = va - SEC_VA
    if off < 0 or off + 8 > len(image):
        return None
    out = []
    for ins in cap.disasm(image[off:off + 48], va):
        if ins.mnemonic in BAD_MNEMONICS or ins.mnemonic.startswith(("rep", "set", "cmov")):
            return None
        out.append(ins)
        if ins.mnemonic in ("ret", "retn"):
            if ins.op_str.strip():
                return None                      # `ret N`: excluded, frame accounting differs
            return out if len(out) <= max_insns else None
        if len(out) > max_insns:
            return None
    return None


MEM_RE = re.compile(r"MEM(8|16|32)\(")


def _balanced(text, open_idx):
    """Return (arg_text, index_just_past_closing_paren) for a '(' at `open_idx`."""
    depth, i = 0, open_idx
    while i < len(text):
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
            if depth == 0:
                return text[open_idx + 1:i], i + 1
        i += 1
    return None, len(text)


def accesses(body):
    """Every MEM8/16/32 operand in a lifted body.

    Returns [(width_bytes, addr_expr, is_write, const_addr_or_None)]. Written by a scanner rather
    than one regex: the lift emits addresses like `MEM32(FS_BASE + (0))` and stores like
    `MEM8(0x141A71C) = (uint8_t)(0)`, which a flat pattern mis-parses in both directions — and a
    missed store silently drops the store's effect out of the comparison.
    """
    out = []
    for m in MEM_RE.finditer(body):
        arg, after = _balanced(body, m.end() - 1)
        if arg is None:
            out.append((int(m.group(1)) // 8, "<unbalanced>", True, None))
            continue
        rest = body[after:after + 24].lstrip()
        is_write = rest.startswith("=") and not rest.startswith("==") or \
            bool(re.match(r"(\+=|-=|\|=|&=|\^=|\*=|/=|%=|<<=|>>=)\s", rest))
        const = None
        c = re.fullmatch(r"0x([0-9A-Fa-f]+)", arg.strip())
        if c:
            const = int(c.group(1), 16)
        out.append((int(m.group(1)) // 8, arg.strip(), is_write, const))
    return out


def select(paths, image, cap, limit, min_insns, allow_store, max_len=40, stats=None):
    """Pick lifted bodies whose exact machine state we can reproduce on both sides.

    Rules, and why:
      - no calls/tail-jumps/traps/x87/SSE/segment/parity in the body (BAD_TOKENS): the callee or
        coprocessor would have to be modelled too;
      - no `goto`: a branch means the flags have to match as well, and those are only meaningful
        inside a body that sets them;
      - store bodies: every memory operand must be a constant absolute address or a constant
        `esp + k`. That keeps the whole footprint seedable and dumpable; register-indirect stores
        would need the pointer graph, which does not exist yet;
      - read-only bodies may dereference registers, because both sides start from the same
        register file and the same mapped image.
    """
    picked, seen = [], set()
    stats = stats if stats is not None else {}

    def no(reason):
        stats[reason] = stats.get(reason, 0) + 1
        return None

    for va, body in lifted_functions(paths):
        stats["_scanned"] = stats.get("_scanned", 0) + 1
        if va in seen:
            continue
        seen.add(va)
        if any(tok in body for tok in BAD_TOKENS) or "goto" in body:
            no('call/branch/trap/coprocessor in body')
            continue
        acc = accesses(body)
        writes = [a for a in acc if a[2]]
        if writes and not allow_store:
            no('writes guest memory (--no-store)')
            continue
        abs_touch, stk_touch, ok = [], [], True
        for _width, expr, is_write, const in acc:
            if const is not None:
                abs_touch.append((const, is_write))
                continue
            m = re.fullmatch(r"esp \+ (0x[0-9A-Fa-f]+|\d+)", expr)
            if m:
                off = int(m.group(1), 16) if m.group(1).startswith("0x") else int(m.group(1))
                if off >= 0x1000:
                    ok = False
                    break
                stk_touch.append((STACK_TOP + off, is_write))
                continue
            if writes:                     # register-indirect with stores: needs the pointer graph
                ok = False
                break
        if not ok:
            no('store through a register-indirect address')
            continue
        touch = abs_touch + stk_touch
        ins = straight_line_ret(image, va, cap, max_insns=max(2, min_insns))
        if not ins or len(ins) < min_insns:
            no('guest bytes are not straight-line to a plain ret')
            continue
        end = ins[-1].address + ins[-1].size
        if end - va > max_len:
            no('body longer than --max-bytes')
            continue
        offs = [int(x, 16) for x in re.findall(r"esp \+ (0x[0-9A-Fa-f]+)", body)]
        offs += [int(x) for x in re.findall(r"esp \+ (\d+)", body)]
        nargs = (max(offs) // 4) if offs else 0
        if nargs > 6:
            no("reads more stack arguments than the frame provides")
            continue
        read_words = {a & ~3 for a, w in touch if not w}
        wr = {a for a, w in touch if w}
        # a stack write must stay inside the page both sides preload
        if any(STACK_TOP <= a < STACK_TOP + 0x1000 for a in wr) and any(
                a & ~0xF < STACK_TOP & ~0xFFF or a & ~0xF >= (STACK_TOP & ~0xFFF) + 0x1000
                for a in wr if STACK_TOP <= a < STACK_TOP + 0x1000):
            continue
        windows = sorted({b for a in wr for b in range(a & ~0xF, (a & ~0xF) + 16, 4)})
        seeds = sorted(read_words | set(windows))
        dumps = sorted(set(windows) | {a & ~3 for a in wr})
        if len(seeds) > MAX_SEEDS or len(dumps) > MAX_DUMPS:
            no('footprint exceeds the runner seed/dump capacity')
            continue
        picked.append({"va": va, "len": end - va, "nargs": nargs, "insns": len(ins),
                       "abs": sorted({a for a, _w in touch}), "writes": len(wr),
                       "seeds": seeds, "dumps": dumps})
        if len(picked) >= limit:
            stats["limit reached (--functions)"] = stats.get("limit reached (--functions)", 0) + 1
            break
    return picked


def line_for(t, idx):
    f, r = t["f"], t["regs"]
    order = [r[0], r[1], r[2], STACK_TOP, r[3], r[4], r[5], r[6]]
    seed = [v for a, v in t["seeds"] for v in (f"0x{a:08X}", f"0x{v:08X}")]
    dump = [f"0x{a:08X}" for a in f["dumps"]]
    return ",".join([f"0x{f['va']:08X}", str(idx), str(f["nargs"])] +
                    [f"0x{a & 0xFFFFFFFF:08X}" for a in t["args"]] +
                    [f"0x{v:08X}" for v in order] +
                    [str(len(seed) // 2)] + seed + [str(len(dump))] + dump)


def run_emu(Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, x86, image, f, regs, args_, seeds):
    """Execute one lifted function's guest bytes under Unicorn.

    Returns (eax, esp_delta, [other gprs], [dump words]) or (None, why).
    """
    va = f["va"]
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    uc.mem_map(IMAGE_BASE, IMAGE_SPAN)
    uc.mem_write(IMAGE_BASE, image["raw"][:HDR_LEN])
    uc.mem_write(SEC_VA, image["sec"][:SEC_LEN])
    uc.mem_write(RSRC_VA, image["rsrc"][:RSRC_LEN])

    esp = STACK_TOP
    for off in range(0, 0x1000, 4):                       # same stack preload as the runner
        uc.mem_write(STACK_TOP & ~0xFFF | off, struct.pack("<I", (STACK_PATTERN + ((STACK_TOP & ~0xFFF | off) >> 2)) & 0xFFFFFFFF))
    frame = b"".join(struct.pack("<I", x & 0xFFFFFFFF) for x in [RETADDR] + list(args_))
    uc.mem_write(esp, frame)
    for a, v in seeds:
        uc.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))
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
    others = [uc.reg_read(x86[n]) & 0xFFFFFFFF for n in ("ECX", "EDX", "EBX", "EBP", "ESI", "EDI")]
    dumps = [struct.unpack("<I", uc.mem_read(a, 4))[0] for a in f["dumps"]]
    # flat, in the runner's column order: eax, esp_delta, ecx, edx, ebx, ebp, esi, edi, dumps...
    return (uc.reg_read(x86["EAX"]) & 0xFFFFFFFF, delta, *others, *dumps), None


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--lift", required=True, nargs="+", type=Path)
    ap.add_argument("--image", required=True, type=Path)
    ap.add_argument("--runner", required=True, type=Path)
    ap.add_argument("--functions", type=int, default=60)
    ap.add_argument("--vectors", type=int, default=6)
    ap.add_argument("--max-bytes", type=int, default=40)
    ap.add_argument("--min-insns", type=int, default=2,
                    help="skip one-instruction bodies; --min-insns 1 includes pure getters")
    ap.add_argument("--no-store", dest="store", action="store_false",
                    help="exclude lifted functions that write guest memory")
    ap.add_argument("--no-seed", dest="seed_mem", action="store_false",
                    help="compare on the raw image only (weak: zero-valued globals agree vacuously)")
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
    stats: dict[str, int] = {}
    picked = select(args.lift, image["sec"], cap, args.functions, args.min_insns, args.store,
                    args.max_bytes, stats)
    n_store = sum(1 for f in picked if f["writes"])
    print(f"eligible lifted functions: {len(picked)} ({n_store} of them write guest memory)")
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
            seeds = [(a, (rng.randrange(1, 1 << 31) | 1) if args.seed_mem else 0) for a in f["seeds"]]
            vs.append({"f": f, "args": argl, "regs": regs, "seeds": seeds})
        groups.append(vs)

    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    csv_in, res_csv = work / "tests.csv", work / "results.csv"

    # host side, one process per function: a fault or a stray store cannot leak into another test
    host: dict[tuple[int, int], tuple] = {}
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
            if len(q) >= 10 and q[2] != "MISSING":
                host[(int(q[0], 16), int(q[1]))] = tuple(int(x, 16) for x in q[2:])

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
            if res != h:
                mism += 1
                if len(detail) < 15:
                    fields = ["eax", "esp_delta"] + ["ecx", "edx", "ebx", "ebp", "esi", "edi"] + \
                             [f"dump[{hex(a)}]" for a in f["dumps"]]
                    diff = {nm: (hex(e), hex(g)) for nm, e, g in zip(fields, res, h) if e != g}
                    detail.append({"func": hex(f["va"]), "test": i, "insns": f["insns"],
                                   "writes": f["writes"], "differing": diff,
                                   "regs": [hex(v) for v in t["regs"]],
                                   "args": [hex(a & 0xFFFFFFFF) for a in t["args"]],
                                   "seeds": [hex(a) for a, _ in t["seeds"]]})
            if sys.stderr.isatty():        # keep logs small when the output is redirected
                print(f"\rcompared {compared}/{len(host)} mismatches {mism}", end="", file=sys.stderr)
    if sys.stderr.isatty():
        print(file=sys.stderr)

    summary = {
        "functions_selected": len(picked),
        "lifted_functions_scanned": stats.pop("_scanned", None),
        "excluded_by_rule": dict(sorted(stats.items(), key=lambda kv: -kv[1])),
        "functions_writing_memory": n_store,
        "tests_generated": sum(len(g) for g in groups),
        "host_results": len(host),
        "compared": compared,
        "skipped": sum(why_skipped.values()),
        "skip_reasons": dict(sorted(why_skipped.items(), key=lambda kv: -kv[1])),
        "compared_state": "eax + all 8 GPRs + esp delta + 16-byte windows around each store",
        "mismatches": mism,
        "match_rate_pct": round(100.0 * (compared - mism) / compared, 2) if compared else None,
        "functions_that_crashed_the_host": len(crashed),
        "crashed": crashed[:20],
        "seeded_words": sum(len(t["seeds"]) for g in groups for t in g),
        "seeded": args.seed_mem,
        "stores_allowed": args.store,
        "mismatch_sample": detail,
        "note": "straight-line lifted functions vs Unicorn on the guest bytes; a "
                "translation-semantics check on individual functions, not an Android run and "
                "not a port percentage",
    }
    print(json.dumps(summary, indent=1))
    if args.report:
        args.report.write_text(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
