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
  - with --heap (default), a window of mapped guest memory is filled with pointer-shaped words on
    both sides and half the seeded values / half the arguments are pointers into it, so a body that
    dereferences a loaded pointer chases synthetic-but-mapped memory on both sides instead of
    faulting. This is what turned 4 "host-faulted-on-synthetic-state" functions into comparable
    ones; --no-heap reproduces the old behaviour.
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
import hashlib
import json
import platform
import os
import random
import re
import struct
import subprocess
import sys
import zlib
from pathlib import Path

SEC_VA, SEC_RAW, SEC_LEN = 0x0401000, 0x06EE000, 0x55D00AD
RSRC_VA, RSRC_RAW, RSRC_LEN = 0x059D3000, 0x006E6A00, 0x7600
# Where the rig looks for capstone/unicorn before falling back to "not installed".
# tests/test_pc_lift_image_fingerprint.py reads this to decide whether a test that drives
# this module can run at all, so the question and the answer stay in one place.
DEFAULT_PYPATH = "/tmp/tmnt-analysis-tools"

HDR_LEN = 0x1000
IMAGE_BASE, IMAGE_SPAN = 0x00400000, 0x055DB000
STACK_TOP = 0x04FF0000          # inside the mapped span, so both sides can address it
STACK_PATTERN = 0xC0FFEE00      # must match STACK_PATTERN in tools/pc_lift_testrunner.c
# The synthetic heap: a window of mapped guest memory filled with pointer-shaped words on BOTH
# sides, so a body that chases a loaded pointer dereferences deterministic synthetic memory
# instead of faulting. HEAP_BASE is one page above STACK_TOP, inside the mapped span, and far from
# the batch's code (0x004-0x007xxxx) and its globals (0x0141xxxx), so a store through a heap
# pointer cannot clobber the bytes under test. Must match HEAP_BASE/HEAP_BYTES in the runner.
HEAP_BASE, HEAP_BYTES = 0x05000000, 0x00040000
RETADDR = 0xDEAD0000            # recomp_types.h RECOMP_RETADDR
# EFLAGS meaning the same thing as a fresh lifted frame: g_flag_k = FK_NONE with
# g_flag_a = g_flag_b = 0 and g_flag_cf = 0, which recomp_eflags() evaluates as `cmp 0,0`
# -> ZF=1, PF=1 (parity of zero), SF=OF=CF=AF=0, plus the always-set bit 1. Anything else and
# every body that branches before its first flag-writing instruction diverges for a reason that
# is an artefact of the driver, not of the translation.
ENTRY_EFLAGS = 0x2 | 0x40 | 0x4        # reserved | ZF | PF
MAX_SEEDS, MAX_DUMPS = 64, 64   # must match the runner's limits

BAD_TOKENS = ("RECOMP_CALL", "RECOMP_ICALL", "RECOMP_ITAIL", "RECOMP_TRAP", "RECOMP_RET_JUMP",
              "recomp_rep_movs", "RECOMP_EH_MISS", "RECOMP_YIELD", "RECOMP_PF", "_xmm", "_mm[",
              "FS_BASE", "GS_BASE")
BAD_MNEMONICS = {"pushfd", "popfd", "pushf", "popf", "lahf", "sahf", "stc", "clc", "cmc",
                 "adc", "sbb", "cld", "std", "int", "iretd", "leave", "enter", "loop",
                 "loope", "loopne", "jmp", "call", "retf", "sysenter", "syscall", "movs",
                 "stos", "lod", "scas", "cmps"}


def call_targets(body):
    """Direct call targets of a lifted body, and whether any call is unresolvable.

    `RECOMP_CALL(0x00412AB0u)` is a fixed edge we can reproduce on both sides — the host through
    the dispatch table, the emulator by running the guest bytes at that address. `RECOMP_ICALL`
    and tail jumps depend on runtime memory, so a body using them is not selectable.
    """
    direct = {int(m.group(1), 16) for m in re.finditer(r"RECOMP_CALL\(0x([0-9A-Fa-f]+)u?\)", body)}
    indirect = bool(re.search(r"RECOMP_ICALL|RECOMP_ITAIL|RECOMP_RET_JUMP|RECOMP_TRAP", body))
    return direct, indirect


def lifted_set(paths):
    out = set()
    for path in paths:
        for m in re.finditer(r"(?m)^void (sub_([0-9A-Fa-f]{8}))\(void\) \{", Path(path).read_text(errors="replace")):
            out.add(int(m.group(2), 16))
    return out


def dispatch_set(dispatch_c):
    """VAs that are actually callable in the built spine (its dispatch table prototypes)."""
    if not dispatch_c:
        return None
    txt = Path(dispatch_c).read_text(errors="replace")
    return {int(m.group(1), 16) for m in re.finditer(r"^void sub_([0-9A-Fa-f]{8})\(void\);", txt, re.M)}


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


JCC = {"je", "jne", "jl", "jle", "jg", "jge", "ja", "jae", "jb", "jbe",
       "jp", "jnp", "jo", "jno", "js", "jns", "jecxz"}


def bounded_dag(image, va, cap, window=48, max_jumps=3):
    """Disassemble a function-shaped block whose every path reaches a `ret`.

    Returns the instruction list, or None when anything could leave the window or loop back.
    Back edges are rejected outright rather than run with an instruction cap: "the emulator
    stopped early" would silently shrink the comparison instead of failing it, and a silent
    shrink is how a differential test starts lying.
    """
    off = va - SEC_VA
    if off < 0 or off + 8 > len(image):
        return None
    ins = [i for i in cap.disasm(image[off:off + window], va)]
    if not ins:
        return None
    end = None
    for i in ins:
        if i.mnemonic in ("ret", "retn"):
            end = i.address + i.size
            break
    if end is None:
        return None
    addrs = {i.address for i in ins}
    jumps = 0
    for i in ins:
        if i.address >= end:
            continue
        if i.mnemonic in BAD_MNEMONICS or i.mnemonic.startswith(("rep", "set", "cmov", "f")):
            return None
        if i.mnemonic in JCC or i.mnemonic == "jmp":
            jumps += 1
            if jumps > max_jumps:
                return None
            try:
                tgt = int(i.op_str, 16)
            except ValueError:
                return None
            if not va <= tgt < end or tgt <= i.address:    # forward edge inside the window only
                return None
            continue
        fall = i.address + i.size
        if fall < end and fall not in addrs:
            return None                                    # falls into something unmodelled
    return [i for i in ins if i.address < end]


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


def select(paths, image, cap, limit, min_insns, allow_store, max_len=40, stats=None,
           allow_branches=False, memhash=False, allow_calls=False, callable_va=None,
           bodies=None, dag_jumps=3):
    """Pick lifted bodies whose exact machine state we can reproduce on both sides.

    Rules, and why:
      - no calls/tail-jumps/traps/x87/SSE/segment/parity in the body (BAD_TOKENS): the callee or
        coprocessor would have to be modelled too;
      - branches are off by default and opt-in with --branches: a branch only compares
        meaningfully if the flag state agrees too, so both sides start from ENTRY_EFLAGS and the
        body must be a bounded loop-free DAG (bounded_dag). A wrong flag model then shows up as
        different registers/memory, not as a skipped test;
      - no `goto`: a branch means the flags have to match as well, and those are only meaningful
        inside a body that sets them;
      - store bodies: every memory operand must be a constant absolute address or a constant
        `esp + k`, so the whole footprint is seedable and dumpable. Register-indirect stores are
        allowed only with --memhash, where the entire mapped image is compared and a store we
        could not name cannot slip through;
      - read-only bodies may dereference registers, because both sides start from the same
        register file and the same mapped image.
    """
    picked, seen = [], set()
    bodies = bodies or {v: b for v, b in lifted_functions(paths)}
    lifted = lifted_set(paths)
    stats = stats if stats is not None else {}

    def no(reason):
        stats[reason] = stats.get(reason, 0) + 1
        return None

    for va, body in lifted_functions(paths):
        stats["_scanned"] = stats.get("_scanned", 0) + 1
        if va in seen:
            continue
        seen.add(va)
        direct, indirect = call_targets(body)
        if indirect:
            no('indirect call or trap in body (needs runtime pointer targets)')
            continue
        if direct and not allow_calls:
            no('calls another function (--calls to try)')
            continue
        if any(tok in body for tok in BAD_TOKENS if tok != "RECOMP_CALL"):
            no('trap/coprocessor/rep string op in body')
            continue
        if direct:
            assert lifted is not None
            closed, depth = True, 0
            frontier = list(direct)
            while frontier and depth < 4:
                nxt = frontier.pop(0)
                depth += 1
                if nxt not in lifted:
                    closed = False
                    break
                c2, i2 = call_targets(bodies.get(nxt, ""))
                if i2 or (c2 - lifted):
                    closed = False
                    break
                frontier += [x for x in c2 if x != nxt]
            if not closed:
                no('call closure leaves the lifted set')
                continue
        if "goto" in body and not allow_branches:
            no('conditional branch in body (--branches to try)')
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
            if writes and not memhash:     # a write we cannot name unless memory is hashed whole
                ok = False
                break
        if not ok:
            no('store through a register-indirect address')
            continue
        touch = abs_touch + stk_touch
        if direct:
            # A body that calls a lifted callee is not bounded by the entry block: the emulator
            # simply runs the real guest bytes across the `call`, and the closure rules above are
            # what guarantee the host side reaches the same code. Shape checking the callee too
            # would only re-derive what the disassembler already sees at run time.
            ins, end = [], va
        else:
            if allow_branches and "goto" in body:
                # window and jump budget are the two knobs that decide how much branchy code is
                # reachable; both are exposed as flags because the trade is measured, not guessed
                ins = bounded_dag(image, va, cap, window=max_len + 8, max_jumps=dag_jumps)
                if not ins:
                    no('branchy body is not a bounded loop-free DAG in the window')
                    continue
            else:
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
        if callable_va is not None and va not in callable_va:
            no('in the lift source but not in the spine dispatch table')
            continue
        picked.append({"va": va, "len": end - va, "nargs": nargs, "insns": len(ins),
                       "calls": sorted(direct),
                       "abs": sorted({a for a, _w in touch}), "writes": len(wr),
                       "seeds": seeds, "dumps": dumps})
        if len(picked) >= limit:
            stats["limit reached (--functions)"] = stats.get("limit reached (--functions)", 0) + 1
            break
    return picked


def states_equal(res, h, faultcmp: bool) -> bool:
    """Compare two state tuples, tolerating the one field the host cannot know.

    With --fault-equiv the last four fields are (kind, faulting VA, access type, access size). The
    runner leaves type and size at 0 because x86-64 siginfo reports the faulting address but not
    whether the access was a read or a write or how wide it was, so a host-side 0 means "unknown"
    and is not compared. The fact of faulting and the faulting guest address are compared, because
    both sides can state those.
    """
    if len(res) != len(h):
        return False
    if not faultcmp:
        return res == h
    if res[:-4] != h[:-4]:
        return False
    if res[-4] != h[-4] or res[-3] != h[-3]:         # kind, faulting guest VA
        return False
    if h[-2] != 0 or h[-1] != 0:                     # host knew the access kind: compare it too
        return res[-2:] == h[-2:]
    return True


def line_for(t, idx):
    f, r = t["f"], t["regs"]
    order = [r[0], r[1], r[2], STACK_TOP, r[3], r[4], r[5], r[6]]
    seed = [v for a, v in t["seeds"] for v in (f"0x{a:08X}", f"0x{v:08X}")]
    dump = [f"0x{a:08X}" for a in f["dumps"]]
    return ",".join([f"0x{f['va']:08X}", str(idx), str(f["nargs"])] +
                    [f"0x{a & 0xFFFFFFFF:08X}" for a in t["args"]] +
                    [f"0x{v:08X}" for v in order] +
                    [str(len(seed) // 2)] + seed + [str(len(dump))] + dump)


def _emu_image_crc(uc):
    """CRC-32 of the whole mapped span, chunked (same function the runner uses in C)."""
    crc = 0
    for off in range(0, IMAGE_SPAN, 1 << 23):
        n = min(1 << 23, IMAGE_SPAN - off)
        crc = zlib.crc32(bytes(uc.mem_read(IMAGE_BASE + off, n)), crc)
    return crc & 0xFFFFFFFF


_HEAP_CACHE: bytes | None = None


def mapped_span_crc(image: dict) -> int:
    """CRC-32 of the emulator's mapped span, from the file, without starting an emulator.

    The mapping is `IMAGE_BASE..+IMAGE_SPAN`, zero-filled, with the PE header blob at IMAGE_BASE, the
    code section at SEC_VA and .rsrc at RSRC_VA, so the hash is a fold over those runs in address order
    and no 90 MB buffer has to exist to compute it. `_emu_image_crc` must produce the same number from
    inside Unicorn and `hashonly` in tools/pc_lift_testrunner.c from the real loader: three code paths,
    one number, and `0xD8D0B99A` is only meaningful because of that. When they stop agreeing, either
    the mapping model moved or the runner was built against different headers, and every comparison
    after that is between two different machines.
    """
    chunk = 1 << 20
    zero = bytes(chunk)
    crc = 0
    pos = 0
    for at, blob in ((0, image["raw"][:HDR_LEN]),
                     (SEC_VA - IMAGE_BASE, image["sec"][:SEC_LEN]),
                     (RSRC_VA - IMAGE_BASE, image["rsrc"][:RSRC_LEN])):
        while pos < at:                                   # the gap before this run is mapped zeroes
            n = min(chunk, at - pos)
            crc = zlib.crc32(zero[:n], crc)
            pos += n
        for off in range(0, len(blob), chunk):
            crc = zlib.crc32(blob[off:off + chunk], crc)
        pos = at + len(blob)
    while pos < IMAGE_SPAN:                               # and whatever the image does not reach
        crc = zlib.crc32(zero[:min(chunk, IMAGE_SPAN - pos)], crc)
        pos += min(chunk, IMAGE_SPAN - pos)
    return crc & 0xFFFFFFFF


def _scrub(text: str) -> str:
    """Drop absolute paths from a message that is going into a report.

    The control-suite comparator compares whole reports key by key, which is only possible because the
    reports carry no paths and no timestamps. A subprocess error string quotes the command line, so it
    has to be reduced to the part that is a fact about the failure rather than about this machine.
    """
    return re.sub(r"/[^\s]*", "<path>", text)


def image_fingerprint(args, image: dict, full: bytes) -> dict:
    """Digests of what both sides are about to execute, taken before any test is generated.

    The reconstructed image lives outside git and can be rebuilt slightly differently without a byte of
    the repository changing, so two runs over "the same" image are only comparable if the run says which
    image it saw. `runner_hashonly` is the same number computed by the runner's own PE loader in a
    separate process: it is the check that the binary about to run the tests and the driver generating
    them agree on the machine, which is the failure mode that silently ate a control row once already.
    """
    fp = {"image_bytes": len(full), "image_sha256": hashlib.sha256(full).hexdigest(),
          "driver_crc32_mapped_span": f"{mapped_span_crc(image):08X}",
          "driver_crc32_code_section": f"{zlib.crc32(image['sec']) & 0xFFFFFFFF:08X}",
          "runner_hashonly": None, "agree": None}
    if args.runner and Path(args.runner).exists():
        try:
            # no test file and no output file: hashonly maps the image, prints and exits before either
            probe = subprocess.run([str(args.runner), str(args.image), os.devnull, os.devnull,
                                    "hashonly"], capture_output=True, text=True, timeout=120)
            lines = [ln for ln in probe.stdout.split() if re.fullmatch(r"[0-9A-Fa-f]{8}", ln)]
            fp["runner_hashonly"] = lines[-1].upper() if lines else None
            if probe.returncode != 0 and not lines:
                fp["runner_probe"] = ("exit %d: %s" % (probe.returncode,
                                                        _scrub((probe.stderr or "").strip())))[:120]
        except (OSError, subprocess.SubprocessError) as exc:
            fp["runner_probe"] = _scrub(f"{type(exc).__name__}: {exc}")[:120]
    if fp["runner_hashonly"] is not None:
        fp["agree"] = fp["runner_hashonly"] == fp["driver_crc32_mapped_span"]
    return fp


def environment_fingerprint(args, cap=None) -> dict:
    """What code and what inputs this run read, with every path reduced to a basename.

    The lesson of a sandbox that came back empty is that a measurement is only as reproducible as its
    *inputs*, and none of the inputs here are in git. So each report now names them: the digest of this
    driver (two runs whose numbers differ because one side edited pc_lift_emu_diff.py are not the same
    experiment), the decoders whose spelling the report depends on, and the digest of every lift file
    that was read. Paths are deliberately absent: `pc_lift_controls_compare.py` compares whole reports
    key by key, and a `/tmp/<random>` string would make two identical runs on two machines look like
    different ones.
    """
    def dig(path) -> str | None:
        try:
            return hashlib.sha256(Path(path).read_bytes()).hexdigest()[:16]
        except OSError:
            return None

    try:
        import capstone as _cs
        cs_ver = getattr(_cs, "__version__", None)
    except Exception as exc:                              # pragma: no cover
        cs_ver = f"unavailable ({type(exc).__name__})"
    try:
        import unicorn as _uni
        uni_ver = getattr(_uni, "__version__", None)
    except Exception as exc:                              # pragma: no cover
        uni_ver = f"unavailable ({type(exc).__name__})"
    return {"python": platform.python_version(),
            "capstone": cs_ver,
            "unicorn": uni_ver,
            "driver_sha256": dig(Path(__file__).resolve()),
            "inputs": {Path(x).name: dig(x) for x in (args.lift or [])}}


def _heap_pattern() -> bytes:
    """The synthetic heap as the bytes to write it with, built once per process.

    The word at guest VA `a` holds `a & ~0x1F`, i.e. its own 32-byte-aligned address, which is in
    the window by construction: a chain of dereferences therefore stays mapped. (Filling with
    `HEAP_BASE + offset` looks equivalent and is not — the values then land just past the end of the
    mapping and every heap test faults.) Runs of 8 words share a value so a misplaced store still
    shows up in a dump window. This is exactly what heap_pattern_fill() writes in
    tools/pc_lift_testrunner.c; the two must stay in step or every heap test mismatches on state.
    """
    global _HEAP_CACHE
    if _HEAP_CACHE is None:
        w = [(HEAP_BASE + off) & ~0x1F for off in range(0, HEAP_BYTES, 4)]
        _HEAP_CACHE = struct.pack("<%dI" % len(w), *w)
    return _HEAP_CACHE


def run_emu(Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, x86, image, f, regs, args_, seeds,
             memhash=False, emu_max_insns=512, heap=False, faultcmp=False):
    """Execute one lifted function's guest bytes under Unicorn.

    Returns the state tuple the runner prints (eax, esp_delta, six GPRs, dumps[, pre-crc,
    post-crc][, fault kind, fault VA, access type, access size]) so the two sides agree on field
    order, or (None, why).
    """
    va = f["va"]
    uc = Uc(UC_ARCH_X86, UC_MODE_32)
    mem_fault = {}          # filled by the hook below; empty means "no fault"
    uc.mem_map(IMAGE_BASE, IMAGE_SPAN)
    uc.mem_write(IMAGE_BASE, image["raw"][:HDR_LEN])
    uc.mem_write(SEC_VA, image["sec"][:SEC_LEN])
    uc.mem_write(RSRC_VA, image["rsrc"][:RSRC_LEN])

    esp = STACK_TOP
    for off in range(0, 0x1000, 4):                       # same stack preload as the runner
        uc.mem_write(STACK_TOP & ~0xFFF | off, struct.pack("<I", (STACK_PATTERN + ((STACK_TOP & ~0xFFF | off) >> 2)) & 0xFFFFFFFF))
    frame = b"".join(struct.pack("<I", x & 0xFFFFFFFF) for x in [RETADDR] + list(args_))
    uc.mem_write(esp, frame)
    if heap:
        # same fill, same place in the order, as the runner's heap_pattern_fill(): before the seeds,
        # so a seed that lands in the window wins on both sides
        uc.mem_write(HEAP_BASE, _heap_pattern())
    for a, v in seeds:
        uc.mem_write(a, struct.pack("<I", v & 0xFFFFFFFF))
    for name, val in (("EAX", regs[0]), ("ECX", regs[1]), ("EDX", regs[2]), ("ESP", esp),
                      ("EBX", regs[3]), ("EBP", regs[4]), ("ESI", regs[5]), ("EDI", regs[6])):
        uc.reg_write(x86[name], val & 0xFFFFFFFF)
    uc.reg_write(x86["EFLAGS"], ENTRY_EFLAGS)

    if faultcmp:
        # A guest access to unmapped memory is a *result*, not an infrastructure failure: the host
        # side faults on the very same state, and comparing which address each side died on is what
        # turns the last skips into verdicts. Unicorn wants a hook for this; without one the fault
        # only shows up as an exception with no address.
        from unicorn.unicorn_const import (UC_HOOK_MEM_UNMAPPED, UC_HOOK_MEM_PROT, UC_MEM_READ_UNMAPPED,
                                          UC_MEM_WRITE_UNMAPPED, UC_MEM_FETCH_UNMAPPED, UC_MEM_READ_PROT,
                                          UC_MEM_WRITE_PROT, UC_MEM_FETCH_PROT)
        kinds = {UC_MEM_READ_UNMAPPED: 1, UC_MEM_READ_PROT: 1, UC_MEM_WRITE_UNMAPPED: 2,
                 UC_MEM_WRITE_PROT: 2, UC_MEM_FETCH_UNMAPPED: 3, UC_MEM_FETCH_PROT: 3}

        def _hook(uc, mem_type, address, size, value, user):
            mem_fault["type"] = kinds.get(mem_type, 0)
            mem_fault["addr"] = address & 0xFFFFFFFF
            mem_fault["size"] = size & 0xFFFFFFFF
            return False        # stop here; the registers/CRC are read after the stop

        uc.hook_add(UC_HOOK_MEM_UNMAPPED | UC_HOOK_MEM_PROT, _hook)

    pre = _emu_image_crc(uc) if memhash else None
    try:
        uc.emu_start(va, RETADDR, timeout=5_000_000, count=emu_max_insns)
    except Exception as exc:
        if faultcmp and not mem_fault:
            return None, f"emu-error:{type(exc).__name__}"
    if uc.reg_read(x86["EIP"]) != RETADDR and not mem_fault:
        return None, "emu-did-not-return"
    delta = (uc.reg_read(x86["ESP"]) - esp) & 0xFFFFFFFF
    others = [uc.reg_read(x86[n]) & 0xFFFFFFFF for n in ("ECX", "EDX", "EBX", "EBP", "ESI", "EDI")]
    dumps = [struct.unpack("<I", uc.mem_read(a, 4))[0] for a in f["dumps"]]
    post = _emu_image_crc(uc) if memhash else None
    # flat, in the runner's column order: eax, esp_delta, ecx, edx, ebx, ebp, esi, edi, dumps...,
    # then the pre/post hashes when --memhash is on
    tail = list(dumps) + ([pre, post] if memhash else [])
    if faultcmp:
        # kind / faulting VA / access type / access size, in the runner's field order. kind 0 means
        # "returned normally", so a body that faults on one side and returns on the other differs
        # here even when every register and every dumped word happens to agree. type and size are
        # what Unicorn saw; the host cannot report them on x86-64 (siginfo carries the address
        # only), so states_equal() treats the host's 0 as "unknown" rather than letting the
        # asymmetry turn into a fake finding.
        tail += [1 if mem_fault else 0, mem_fault.get("addr", 0),
                 mem_fault.get("type", 0), mem_fault.get("size", 0)]
    return (uc.reg_read(x86["EAX"]) & 0xFFFFFFFF, delta, *others, *tail), None


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--lift", required=True, nargs="+", type=Path)
    ap.add_argument("--image", required=True, type=Path)
    ap.add_argument("--runner", required=True, type=Path)
    ap.add_argument("--functions", type=int, default=60)
    ap.add_argument("--vectors", type=int, default=6)
    ap.add_argument("--max-bytes", type=int, default=40)
    ap.add_argument("--calls", action="store_true",
                    help="also test bodies whose calls all land on lifted callees (closure checked)")
    ap.add_argument("--dispatch", type=Path, default=None,
                    help="recomp_dispatch.c of the built spine; skips candidates it does not list")
    ap.add_argument("--branches", action="store_true",
                    help="also test bodies with forward-only local branches (bounded-DAG check)")
    ap.add_argument("--memhash", action="store_true",
                    help="compare a CRC-32 of the whole mapped image before and after the call "
                         "(one runner process per test, and register-indirect stores become usable)")
    ap.add_argument("--heap", action=argparse.BooleanOptionalAction, default=True,
                    help="fill a shared synthetic heap window with pointer-shaped words on both "
                         "sides and seed half the words and half the arguments with pointers into "
                         "it, so bodies that chase a loaded pointer can be compared instead of "
                         "skipped (needs a runner built with the matching HEAP_BASE/HEAP_BYTES)")
    ap.add_argument("--allow-image-mismatch", action="store_true",
                    help="run even though the runner's hashonly digest differs from the driver's. The "
                         "two are computed by different code paths over the same mapping, so a "
                         "difference means one side is not looking at the image the other is, which "
                         "invalidates every verdict in the run rather than weakening it.")
    ap.add_argument("--expect-sha256", default=None,
                    help="refuse to run on an image whose SHA-256 is not this. Lets a control suite "
                         "record once, in its header, which image its numbers belong to.")
    ap.add_argument("--fault-equiv", action=argparse.BooleanOptionalAction, default=True,
                    help="compare faults as part of the machine state. The host runner installs an "
                         "async-signal-safe handler that reports the registers, the dump windows, the "
                         "image hash and the faulting guest VA, and Unicorn reports the same through a "
                         "memory hook. Turns 'the lifted code crashed on this state' from a skip into a "
                         "verdict, and makes a fault appearing or disappearing on one side a mismatch "
                         "instead of an untested case. Needs a runner built to accept the faultcmp "
                         "argument; if it is missing the tuple lengths differ and the tests are reported "
                         "as protocol:tuple-length-mismatch rather than compared or called wrong.")
    ap.add_argument("--dag-jumps", type=int, default=3,
                    help="maximum forward jumps a branchy body may contain (bounded_dag budget); "
                         "wider than 3 lets in more functions but also longer emulation")
    ap.add_argument("--select-only", action="store_true",
                    help="stop after selection and print the per-rule rejection counters")
    ap.add_argument("--min-insns", type=int, default=2,
                    help="skip one-instruction bodies; --min-insns 1 includes pure getters")
    ap.add_argument("--no-store", dest="store", action="store_false",
                    help="exclude lifted functions that write guest memory")
    ap.add_argument("--no-seed", dest="seed_mem", action="store_false",
                    help="compare on the raw image only (weak: zero-valued globals agree vacuously)")
    ap.add_argument("--seed", type=int, default=20261115)
    ap.add_argument("--pypath", default=DEFAULT_PYPATH)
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
        print(f"  either install them where this interpreter sees them, or pass --pypath (now "
              f"\"{args.pypath}\"): python3 -m pip install --target=<dir> capstone unicorn",
              file=sys.stderr)
        return 2

    x86 = {"EAX": UC_X86_REG_EAX, "EBX": UC_X86_REG_EBX, "ECX": UC_X86_REG_ECX,
           "EDI": UC_X86_REG_EDI, "EDX": UC_X86_REG_EDX, "EBP": UC_X86_REG_EBP,
           "ESI": UC_X86_REG_ESI, "ESP": UC_X86_REG_ESP, "EFLAGS": UC_X86_REG_EFLAGS,
           "EIP": UC_X86_REG_EIP}

    full = args.image.read_bytes()
    image = {"raw": full, "sec": full[SEC_RAW:SEC_RAW + SEC_LEN], "rsrc": full[RSRC_RAW:RSRC_RAW + RSRC_LEN]}
    image_fp = image_fingerprint(args, image, full)
    if args.expect_sha256 and image_fp["image_sha256"] != args.expect_sha256.lower():
        print(json.dumps({"fatal": "the image is not the one this run was asked to use",
                          "found_sha256": image_fp["image_sha256"],
                          "expected_sha256": args.expect_sha256.lower()}, indent=1))
        return 3
    if image_fp["agree"] is False and not args.allow_image_mismatch:
        print(json.dumps({"fatal": "the runner and the driver do not agree on the image they map",
                          "runner_hashonly": image_fp["runner_hashonly"],
                          "driver_crc32_mapped_span": image_fp["driver_crc32_mapped_span"],
                          "likely_causes": ["the runner is stale: rebuild it from "
                                            "tools/pc_lift_testrunner.c next to the spine object",
                                            "--runner points at a binary built for a different image",
                                            "--image is not the file the runner was built against",
                                            "the pcrecomp runtime headers moved: the loader mapping is "
                                            "part of the protocol now",
                                            "the fold itself is wrong: mapped_span_crc is newer than the "
                                            "0xD8D0B99A recorded in docs/PC_RECOMPILATION_STATUS.md, and "
                                            "has never been compared against it on the real image, so "
                                            "check that before blaming the runner"],
                          "known_good_crc32": "D8D0B99A",
                          "override": "--allow-image-mismatch"}, indent=1))
        return 3
    cap = Cs(CS_ARCH_X86, CS_MODE_32)
    env_fp = environment_fingerprint(args, cap)
    stats: dict[str, int] = {}
    picked = select(args.lift, image["sec"], cap, args.functions, args.min_insns, args.store,
                    args.max_bytes, stats, args.branches, args.memhash, args.calls,
                    dispatch_set(args.dispatch), dag_jumps=args.dag_jumps)
    n_store = sum(1 for f in picked if f["writes"])
    print(f"eligible lifted functions: {len(picked)} ({n_store} of them write guest memory)")
    if args.select_only:
        # selection is a few seconds; running it alone is how each knob's cost/benefit gets
        # measured before committing to a full ~2-minute (or 15-minute) execution pass
        print(json.dumps({"config": " ".join(sys.argv[1:]),
                          "environment": env_fp,
                          "image_fingerprint": image_fp,
                          "functions_selected": len(picked),
                          "functions_writing_memory": n_store,
                          "insns_total": sum(f["insns"] for f in picked),
                          "bytes_total": sum(f["len"] for f in picked),
                          "scanned": stats.get("_scanned", 0),
                          "excluded_by_rule": {k: v for k, v in stats.items() if not k.startswith("_")},
                          "longest_body_bytes": max((f["len"] for f in picked), default=0)},
                         indent=2))
        if args.report:
            Path(args.report).parent.mkdir(parents=True, exist_ok=True)
            Path(args.report).write_text(json.dumps({"environment": env_fp,
                                                     "image_fingerprint": image_fp,
                                                     "functions_selected": len(picked),
                                                     "excluded_by_rule": {k: v for k, v in stats.items()
                                                                          if not k.startswith("_")}},
                                                    indent=2))
        return 0
    if not picked:
        return 1

    rng = random.Random(args.seed)

    def gptr():
        return (SEC_VA + rng.randrange(0, len(image["sec"]) - 0x4000)) & ~3

    def hptr():
        # a pointer into the shared synthetic heap. Anything dereferenced through it is mapped and
        # byte-identical on both sides, which is what makes a pointer-chasing body comparable at all
        return HEAP_BASE + (rng.randrange(0, HEAP_BYTES - 0x40) & ~3)

    def sval():
        if not args.seed_mem:
            return 0
        # Half of the seeded words are heap pointers, half are plain arbitrary odd values: a body
        # that only adds or compares the word still sees non-round data, while a body that
        # dereferences it survives on both sides instead of faulting (that fault used to be
        # reported as "host-faulted-on-synthetic-state" and the function skipped).
        return hptr() if (args.heap and rng.random() < 0.5) else (rng.randrange(1, 1 << 31) | 1)

    groups = []
    for f in picked:
        vs = []
        for _ in range(args.vectors):
            # entry registers point into the image. Making them heap pointers instead was tried and
            # measured: it moved one test from compared to skipped and gained nothing, so the
            # generator keeps gptr() here.
            regs = [gptr(), gptr(), gptr(), gptr(), gptr(), gptr(), gptr()]
            # arguments are the other way a caller pointer arrives: [esp+4] loaded and dereferenced
            argl = [hptr() if (args.heap and rng.random() < 0.5)
                    else (gptr() if rng.random() < 0.6 else rng.getrandbits(32))
                    for _ in range(f["nargs"])]
            seeds = [(a, sval()) for a in f["seeds"]]
            vs.append({"f": f, "idx": len(vs), "args": argl, "regs": regs, "seeds": seeds})
        groups.append(vs)

    work = Path(args.work)
    work.mkdir(parents=True, exist_ok=True)
    csv_in, res_csv = work / "tests.csv", work / "results.csv"

    # Host side, one process per function: a fault or a stray store cannot leak into another
    # test. With --memhash it is one process per *test*, because the host image is real memory
    # that accumulates writes across tests while every emulator starts from the fresh mapping.
    batches = [[g[i:i + 1]] for g in groups for i in range(len(g))] if args.memhash \
        else [groups[i:i + 1] for i in range(len(groups))]
    batches = [b for b in batches if b]
    host: dict[tuple[int, int], tuple] = {}
    crashed: list[str] = []
    faulted: set[str] = set()
    for batch in batches:
        group = [t for part in batch for t in part]
        va = group[0]["f"]["va"]
        csv_in.write_text("\n".join(line_for(t, i) for i, t in enumerate(group)) + "\n")
        if res_csv.exists():
            res_csv.unlink()
        cmd = [str(args.runner), str(args.image), str(csv_in), str(res_csv)]
        # free-form option words, order-insensitive on the runner side (see its main())
        cmd.append("memhash" if args.memhash else "plain")
        if args.heap:
            cmd.append("heap")
        if args.fault_equiv:
            cmd.append("faultcmp")
        rc = None
        try:
            rc = subprocess.run(cmd, capture_output=True, text=True, timeout=120).returncode
        except subprocess.TimeoutExpired:
            rc = "timeout"
        lines = res_csv.read_text().splitlines() if res_csv.exists() else []
        if not lines and rc:
            # no line at all *and* a nonzero exit: the lifted code faulted on this state, which is
            # a limit of the rig (see `crash_means` in the report), not a translation verdict
            if hex(va) not in faulted:
                crashed.append(hex(va))
            faulted.add(hex(va))
            continue
        for ln in lines:
            q = ln.split(",")
            if len(q) >= 10 and q[2] != "MISSING":
                # q[0] is the function VA and q[1] the test index; the compared state tuple is
                # everything after them, whose last four fields are the fault descriptor
                host[(va, group[int(q[1])]["idx"])] = tuple(int(x, 16) for x in q[2:])

    compared = mism = prestate_bad = 0
    fault_tally: dict[str, int] = {}      # how each side ended: both-returned / emu-only / host-only
    fault_examples: list[dict] = []       # both-faulted cases with the address each side named
    why_skipped: dict[str, int] = {}
    detail = []
    for group in groups:
        for i, t in enumerate(group):
            f = t["f"]
            h = host.get((f["va"], i))
            if h is None:
                # two different reasons, and they mean different things: the spine does not carry
                # this function at all, or the lifted code faulted on the state the driver can
                # offer (a pointer read out of guest memory is not a live heap address)
                key = "host-faulted-on-synthetic-state" if hex(f["va"]) in faulted \
                    else "not in the linked spine"
                why_skipped[key] = why_skipped.get(key, 0) + 1
                continue
            res, err = run_emu(Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_CODE, x86, image,
                               f, t["regs"], t["args"], t["seeds"], args.memhash,
                               8192 if args.calls else 512, args.heap, args.fault_equiv)
            if err:
                why_skipped[err] = why_skipped.get(err, 0) + 1
                continue
            if len(h) != len(res):
                # A rig/protocol disagreement, never a translation finding: an earlier round turned
                # exactly this into 73 fake "mismatches", so the shapes are checked before comparing.
                why_skipped["protocol:tuple-length-mismatch"] = \
                    why_skipped.get("protocol:tuple-length-mismatch", 0) + 1
                continue
            compared += 1
            # The two sides must agree *before* the call, or nothing is proven afterwards. The hash
            # sits two slots from the end when faults are not compared and six when they are, because
            # the fault descriptor is the last four fields.
            tail_off = 4 if args.fault_equiv else 0
            if args.memhash and h[-2 - tail_off] != res[-2 - tail_off]:
                prestate_bad += 1
                continue
            if args.fault_equiv:
                # how each side ended, which is the part a fault verdict is really about: "both
                # faulted at the same guest address" is the agreement that used to be a skip
                hf, ef = h[-4] == 1, res[-4] == 1
                if hf or ef:
                    key = "both-faulted" if hf == ef else ("emu-only-fault" if ef else "host-only-fault")
                    fault_tally[key] = fault_tally.get(key, 0) + 1
                    if hf and ef and h[-3] != res[-3]:
                        fault_tally["both-faulted-different-VA"] = \
                            fault_tally.get("both-faulted-different-VA", 0) + 1
                else:
                    fault_tally["both-returned"] = fault_tally.get("both-returned", 0) + 1
                if hf and ef and len(fault_examples) < 8:
                    # a couple of concrete addresses to look at, because "both sides faulted" is only
                    # worth something if the address is real and specific rather than both zero
                    fault_examples.append({"func": hex(f["va"]), "test": i,
                                           "host_fault_va": f"{h[-3]:08X}",
                                           "emu_fault_va": f"{res[-3]:08X}",
                                           "emu_access": f"{res[-2]}@{res[-1]}"})
            if not states_equal(res, h, args.fault_equiv):
                mism += 1
                if len(detail) < 15:
                    fields = ["eax", "esp_delta"] + ["ecx", "edx", "ebx", "ebp", "esi", "edi"] + \
                             [f"dump[{hex(a)}]" for a in f["dumps"]] + \
                             (["image_crc_before_call", "image_crc_after_call"] if args.memhash else []) + \
                             (["fault_kind", "fault_va", "emu_access_type", "emu_access_size"]
                              if args.fault_equiv else [])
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
        "environment": env_fp,
        "image_fingerprint": image_fp,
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
        "fault_comparison": args.fault_equiv,
        # what each side did, on every compared test: the useful part of a fault verdict is not that
        # the numbers matched but that both sides died at the same guest address
        "fault_verdicts": dict(sorted(fault_tally.items(), key=lambda kv: -kv[1])) if args.fault_equiv
                            else None,
        "fault_examples": fault_examples,
        "functions_that_crashed_the_host": len(crashed),
        "crashed": crashed[:20],
        "crash_means": "with --fault-equiv a host crash is recorded and compared, so a nonzero exit "
                       "here means the runner died somewhere the fault handler was not yet armed; the "
                       "count is the number of functions that did that",
        "seeded_words": sum(len(t["seeds"]) for g in groups for t in g),
        "seeded": args.seed_mem,
        "stores_allowed": args.store,
        "branches_allowed": args.branches,
        "memory_hash_compared": args.memhash,
        "synthetic_heap": args.heap,
        "heap_window": [hex(HEAP_BASE), hex(HEAP_BASE + HEAP_BYTES)] if args.heap else None,
        "calls_allowed": args.calls,
        "pre_state_mismatches": prestate_bad,
        "entry_eflags": hex(ENTRY_EFLAGS),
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
