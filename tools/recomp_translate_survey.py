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
import re
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import recomp_translate_report as report_tool  # noqa: E402

SCHEMA = 1
COMPILE_TIMEOUT = 600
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


LAUNCH_APIS = frozenset((
    "CreateProcessA", "CreateProcessW", "WinExec", "ShellExecuteA", "ShellExecuteW", "LoadLibraryA", "LoadLibraryW",
    "LoadLibraryExA", "LoadLibraryExW", "GetProcAddress", "ExitProcess", "CreateThread", "CreateFileA", "CreateFileW",
))
CODE_STRINGS = ("TMNTGame.exe", "TMNT.exe", "base.dll", "local.dll", "DeviceMapper.exe")
EXECUTE = 0x20000000


def call_summary(path):
    """Calls and string references in the executable sections, by a linear disassembly.

    Calls through an import slot are counted, and named only for the game's own modules and the launch APIs in
    LAUNCH_APIS. String references count the instruction immediates that point at an occurrence of a game module
    name (ASCII or UTF-16) in the file. Counts only: no addresses, bytes or instructions are kept.
    """
    import capstone
    import lief
    from capstone import x86
    with open(path, "rb") as f:
        data = f.read()
    binary = lief.PE.parse(path)
    if binary is None:
        return {"parsed": False}
    base = binary.optional_header.imagebase
    slots = {}
    for imp in binary.imports:
        for e in imp.entries:
            if e.name:
                slots[base + e.iat_address] = (e.name, imp.name.lower())
    sections = list(binary.sections)
    # file offset -> VA for every byte of a section's raw data
    def va_of(offset):
        for sec in sections:
            if sec.offset <= offset < sec.offset + sec.size:
                return base + sec.virtual_address + (offset - sec.offset)
        return None
    targets = {}
    for name in CODE_STRINGS:
        for enc, label in ((name.encode("ascii"), "ascii"), (name.encode("utf-16le"), "utf16")):
            start = 0
            while True:
                pos = data.find(enc, start)
                if pos < 0:
                    break
                va = va_of(pos)
                if va is not None:
                    targets.setdefault(va, set()).add((name, label))
                start = pos + 1
    calls = {"through_import_slot": 0, "named": {}, "other_indirect": 0, "direct": 0}
    refs = {"immediate_hits": 0, "by_name": {}, "absolute_operand_hits": 0, "absolute_by_name": {}}
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    for sec in sections:
        if not (sec.characteristics & EXECUTE) or sec.size == 0:
            continue
        code = data[sec.offset:sec.offset + sec.size]
        for ins in md.disasm(code, base + sec.virtual_address):
            if ins.mnemonic == "call":
                for op in ins.operands:
                    if op.type == x86.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0:
                        slot = slots.get(op.mem.disp)
                        if slot is None:
                            calls["other_indirect"] += 1
                        else:
                            calls["through_import_slot"] += 1
                            if slot[1] in GAME_MODULES or slot[0] in LAUNCH_APIS:
                                calls["named"][slot[0]] = calls["named"].get(slot[0], 0) + 1
                    elif op.type == x86.X86_OP_IMM:
                        calls["direct"] += 1
                    else:
                        calls["other_indirect"] += 1
            for op in ins.operands:
                if op.type == x86.X86_OP_IMM and op.imm in targets:
                    refs["immediate_hits"] += 1
                    for name, label in targets[op.imm]:
                        key = "%s/%s" % (name.lower(), label)
                        refs["by_name"][key] = refs["by_name"].get(key, 0) + 1
                elif op.type == x86.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0 and op.mem.disp in targets:
                    # an absolute address operand, e.g. lea reg, [name] or mov reg, [name]
                    refs["absolute_operand_hits"] += 1
                    for name, label in targets[op.mem.disp]:
                        key = "%s/%s" % (name.lower(), label)
                        refs["absolute_by_name"][key] = refs["absolute_by_name"].get(key, 0) + 1
    occurrences = {"%s/%s" % (n.lower(), lab): sum(1 for v in targets.values() if (n, lab) in v)
                   for n in CODE_STRINGS for lab in ("ascii", "utf16")}
    return {"parsed": True, "calls": calls, "string_refs": refs, "string_occurrences_mapped": occurrences}


def reach_summary(path, limit=400000):
    """Recursive disassembly from the entry point over direct calls and jumps, in the executable sections.

    Follows direct calls and jumps and both sides of conditional jumps. Indirect transfers (through a register or a
    table) are not followed; they are counted. Counts only: how much code is reached, what it calls by name, and how
    many references to game-module strings sit in reached code.
    """
    import capstone
    import lief
    from capstone import x86
    from collections import deque
    with open(path, "rb") as f:
        data = f.read()
    binary = lief.PE.parse(path)
    if binary is None:
        return {"parsed": False}
    base = binary.optional_header.imagebase
    entry = base + binary.optional_header.addressof_entrypoint
    slots = {}
    for imp in binary.imports:
        for e in imp.entries:
            if e.name:
                slots[base + e.iat_address] = (e.name, imp.name.lower())
    sections = [sec for sec in binary.sections if sec.size and sec.offset]
    exec_secs = [sec for sec in sections if sec.characteristics & EXECUTE]

    def in_exec(va):
        return any(base + sec.virtual_address <= va < base + sec.virtual_address + sec.size for sec in exec_secs)

    def bytes_at(va, n=15):
        for sec in sections:
            start = base + sec.virtual_address
            if start <= va < start + sec.size:
                off = sec.offset + (va - start)
                return data[off:min(off + n, sec.offset + sec.size)]
        return b""

    targets = {}
    for name in CODE_STRINGS:
        for enc, label in ((name.encode("ascii"), "ascii"), (name.encode("utf-16le"), "utf16")):
            start = 0
            while True:
                pos = data.find(enc, start)
                if pos < 0:
                    break
                for sec in sections:
                    if sec.offset <= pos < sec.offset + sec.size:
                        targets.setdefault(base + sec.virtual_address + (pos - sec.offset), set()).add(
                            "%s/%s" % (name.lower(), label))
                        break
                start = pos + 1

    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    md.detail = True
    work = deque([entry])
    seen_starts = set()
    functions = set()
    counts = {"instructions": 0, "direct_calls": 0, "direct_jumps": 0, "indirect_calls": 0,
              "indirect_jumps": 0, "calls_through_import_slot": 0, "truncated": False}
    named = {}
    refs = {}
    stop_mnemonics = {"ret", "retf", "iret", "hlt", "ud2", "int3"}
    while work:
        start = work.popleft()
        va = start
        while va not in seen_starts and in_exec(va):
            if counts["instructions"] >= limit:
                counts["truncated"] = True
                work.clear()
                break
            raw = bytes_at(va)
            ins = next(md.disasm(raw, va, count=1), None)
            if ins is None:
                break
            seen_starts.add(va)
            counts["instructions"] += 1
            for op in ins.operands:
                if op.type == x86.X86_OP_IMM and op.imm in targets:
                    for key in targets[op.imm]:
                        refs[key] = refs.get(key, 0) + 1
                if op.type == x86.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0 and op.mem.disp in targets:
                    for key in targets[op.mem.disp]:
                        refs[key] = refs.get(key, 0) + 1
            nxt = va + ins.size
            m = ins.mnemonic
            if m == "call":
                op = ins.operands[0]
                if op.type == x86.X86_OP_IMM:
                    counts["direct_calls"] += 1
                    functions.add(op.imm)
                    work.append(op.imm)
                elif op.type == x86.X86_OP_MEM and op.mem.base == 0 and op.mem.index == 0:
                    counts["calls_through_import_slot"] += 1
                    slot = slots.get(op.mem.disp)
                    if slot and (slot[1] in GAME_MODULES or slot[0] in LAUNCH_APIS):
                        named[slot[0]] = named.get(slot[0], 0) + 1
                else:
                    counts["indirect_calls"] += 1
            elif m.startswith("j"):
                op = ins.operands[0]
                if op.type == x86.X86_OP_IMM:
                    counts["direct_jumps"] += 1
                    work.append(op.imm)
                else:
                    counts["indirect_jumps"] += 1
                if m == "jmp":
                    break
            if m in stop_mnemonics or (m == "jmp"):
                break
            va = nxt
    return {"parsed": True, "entry_in_exec": in_exec(entry), "reached": counts,
            "functions_called_directly": len(functions), "named_calls": named,
            "string_refs_in_reached_code": refs}


RUNTIME_DIRS = (os.path.join("win32", "runtime"),)
RUNTIME_SUFFIXES = (".c", ".h", ".cpp", ".m", ".mm", ".hpp")


def import_names(path):
    """(library, name) for every named import of one module. Used for the gap count only; never written out."""
    import lief
    binary = lief.PE.parse(path)
    if binary is None:
        return set()
    out = set()
    for imp in binary.imports:
        for e in imp.entries:
            if e.name:
                out.add((imp.name.lower(), e.name))
    return out


def runtime_identifiers(framework):
    """Every identifier that appears in the framework's Win32 runtime sources (a presence check, not a parse)."""
    import re
    ids = set()
    for sub in RUNTIME_DIRS:
        root = os.path.join(framework, sub)
        for dirpath, _dirs, files in os.walk(root):
            for name in files:
                if not name.endswith(RUNTIME_SUFFIXES):
                    continue
                with open(os.path.join(dirpath, name), errors="replace") as f:
                    ids.update(re.findall(r"[A-Za-z_][A-Za-z0-9_]*", f.read()))
    return ids


def runtime_gap(pairs, identifiers):
    """Counts of the unique named imports of the game modules and how many the runtime's sources name.

    A name counts as covered when it appears in the runtime sources; that is a presence check, not a proof that the
    function behaves as Windows does. Mangled C++ names (leading '?') are counted apart, because they are not
    matched by a plain identifier."""
    names = {n for _lib, n in pairs}
    mangled = {n for n in names if n.startswith("?")}
    plain = names - mangled
    covered = {n for n in plain if n in identifiers}
    by_lib = {}
    for lib, n in pairs:
        row = by_lib.setdefault(lib, {"unique": 0, "covered": 0})
        row["unique"] += 1
        if n in identifiers and not n.startswith("?"):
            row["covered"] += 1
    return {"unique_names": len(names), "plain_names": len(plain), "plain_covered": len(covered),
            "plain_not_covered": len(plain) - len(covered), "mangled_names": len(mangled),
            "by_library": dict(sorted(by_lib.items()))}


BAD_INSN = re.compile(r'bad_insn\(c, 0x([0-9a-fA-F]+)u, "([^"]*)"\)')
TERMINATORS = frozenset((0xC3, 0xC2, 0xCB, 0xCA, 0xE9, 0xEB, 0xCC, 0xC9))


def bad_insn_sites(gen):
    """(address, mnemonic) of every place the translator emitted a runtime trap instead of code."""
    out = []
    for name in sorted(os.listdir(gen)):
        if not (name.startswith("code_") and name.endswith(".c")):
            continue
        with open(os.path.join(gen, name), errors="replace") as f:
            for addr, text in BAD_INSN.findall(f.read()):
                out.append((int(addr, 16), text.split(" ", 1)[0] or "?"))
    return out


def bad_insn_census(gen):
    """Places where the translator emitted a runtime trap instead of code, by instruction mnemonic.

    The translator does not stop on an instruction it cannot translate: it writes a call that traps when reached.
    Those sites are the part of a module that is not translated. Counts only."""
    sites = bad_insn_sites(gen)
    kinds = {}
    for _va, mnemonic in sites:
        kinds[mnemonic] = kinds.get(mnemonic, 0) + 1
    return {"sites": len(sites), "by_mnemonic": dict(sorted(kinds.items(), key=lambda kv: -kv[1]))}


def classify_sites(path, sites):
    """Byte-level classes of the trap sites, read from the image at each site's address. Counts only.

    int3: after a return, a jump, or another int3 it is alignment or padding; otherwise it is an int3 inside code.
    push/pop of a segment register: counted by their opcode bytes."""
    import lief
    binary = lief.PE.parse(path)
    if binary is None:
        return {"parsed": False}
    with open(path, "rb") as f:
        data = f.read()
    base = binary.optional_header.imagebase
    secs = [sec for sec in binary.sections if sec.size and sec.offset]

    def raw(va, n):
        for sec in secs:
            start = base + sec.virtual_address
            if start <= va < start + sec.size:
                off = sec.offset + (va - start)
                return data[off:min(off + n, sec.offset + sec.size)]
        return b""

    out = {"int3": {"after_terminator": 0, "other": 0}, "by_opcode": {}, "unreadable": 0}
    for va, mnemonic in sites:
        if mnemonic == "int3":
            before = raw(va - 1, 1)
            if not before:
                out["unreadable"] += 1
            elif before[0] in TERMINATORS:
                out["int3"]["after_terminator"] += 1
            else:
                out["int3"]["other"] += 1
        elif mnemonic in ("push", "pop"):
            head = raw(va, 2)
            if not head:
                out["unreadable"] += 1
                continue
            key = ("0f%02x" % head[1]) if head[0] == 0x0F and len(head) > 1 else "%02x" % head[0]
            out["by_opcode"][key] = out["by_opcode"].get(key, 0) + 1
        else:
            key = "other:" + mnemonic
            out["by_opcode"][key] = out["by_opcode"].get(key, 0) + 1
    out["by_opcode"] = dict(sorted(out["by_opcode"].items(), key=lambda kv: -kv[1]))
    out["parsed"] = True
    return out


TAG = re.compile(r"/\*@([0-9a-fA-F]+)\*/")
FUNC_NAME = re.compile(r"^void F_([0-9a-fA-F]+)\(CPU \*c\) \{", re.M)
FUNC_START = re.compile(r"^void F_[0-9a-fA-F]+\(CPU \*c\) \{")


def _predecessor_class(raw, va):
    """Class of the instruction that ends at the trap's predecessor: jumps, calls, returns, conditionals, other."""
    import capstone as cs
    blob = raw(va, 15)
    if not blob:
        return "unreadable", 0
    md = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_32)
    ins = next(md.disasm(blob, va, 1), None)
    if ins is None:
        return "unreadable", 0
    m, ops = ins.mnemonic, ins.op_str
    if m == "jmp":
        cls = "jmp_mem" if "[" in ops else ("jmp_reg" if ops in ("eax", "ebx", "ecx", "edx", "esi", "edi", "ebp", "esp") else "jmp_direct")
    elif m == "call":
        cls = "call_mem" if "[" in ops else ("call_reg" if ops in ("eax", "ebx", "ecx", "edx", "esi", "edi") else "call_direct")
    elif m.startswith("ret"):
        cls = "ret"
    elif m.startswith("j"):
        cls = "jcc"
    else:
        cls = "other"
    return cls, ins.size


def trap_predecessors(gen, path):
    """For every trap site: what the translator emitted just before it, in the same straight-line run.

    The generated C tags each instruction with its guest address, so the previous tagged line is the instruction the
    walk came from. Counts only: the predecessor class, whether the trap sits right after it (fall-through) or was
    reached another way, and whether a run of code addresses starts at the trap (an inline jump table)."""
    import lief
    binary = lief.PE.parse(path)
    if binary is None:
        return {"parsed": False}
    with open(path, "rb") as f:
        data = f.read()
    base = binary.optional_header.imagebase
    secs = [sec for sec in binary.sections if sec.size and sec.offset]
    code_ranges = [(base + sec.virtual_address, base + sec.virtual_address + sec.virtual_size)
                   for sec in binary.sections if int(sec.characteristics) & 0x20 and sec.virtual_size]

    def raw(va, n):
        for sec in secs:
            start = base + sec.virtual_address
            if start <= va < start + sec.size:
                off = sec.offset + (va - start)
                return data[off:min(off + n, sec.offset + sec.size)]
        return b""

    def is_code_address(v):
        return any(lo <= v < hi for lo, hi in code_ranges)

    out = {"sites": 0, "adjacent": 0, "not_adjacent": 0, "table_run_at_site": 0, "function_start": 0,
           "by_predecessor": {}, "by_mnemonic": {}}
    trap_list = []
    starts = set()
    for name in sorted(os.listdir(gen)):
        if name.startswith("code_") and name.endswith(".c"):
            with open(os.path.join(gen, name), errors="replace") as f:
                starts.update(int(m, 16) for m in FUNC_NAME.findall(f.read()))
    starts = sorted(starts)
    followers = []   # (trap address, address of the instruction it follows, class of that instruction)
    for name in sorted(os.listdir(gen)):
        if not (name.startswith("code_") and name.endswith(".c")):
            continue
        prev = None
        with open(os.path.join(gen, name), errors="replace") as f:
            for line in f:
                if FUNC_START.match(line):
                    prev = None
                    continue
                bad = BAD_INSN.search(line)
                if bad:
                    trap = int(bad.group(1), 16)
                    mnem = bad.group(2).split(" ", 1)[0] or "?"
                    out["sites"] += 1
                    trap_list.append((trap, mnem))
                    if prev is None:
                        cls, size = "function_start", 0
                        out["function_start"] += 1
                    else:
                        cls, size = _predecessor_class(raw, prev)
                        adjacent = prev + size == trap
                        out["adjacent" if adjacent else "not_adjacent"] += 1
                        if adjacent and mnem == "int3":
                            followers.append((trap, prev, cls))
                    out["by_predecessor"][cls] = out["by_predecessor"].get(cls, 0) + 1
                    bucket = out["by_mnemonic"].setdefault(mnem, {})
                    bucket[cls] = bucket.get(cls, 0) + 1
                    words = 0
                    while words < 2:
                        word = raw(trap + 4 * words, 4)
                        if len(word) < 4 or not is_code_address(struct.unpack("<I", word)[0]):
                            break
                        words += 1
                    if words >= 2:
                        out["table_run_at_site"] += 1
                tag = TAG.search(line)
                if tag:
                    prev = int(tag.group(1), 16)
    out["parsed"] = True
    out["by_predecessor"] = dict(sorted(out["by_predecessor"].items(), key=lambda kv: -kv[1]))
    out["int3_after"] = _int3_followers(followers, raw, starts, code_ranges, binary, base,
                                        {a for a, _m in trap_list})
    return out


def _int3_followers(followers, raw, starts, code_ranges, binary, base, trap_addrs):
    """What an int3 that directly follows a call or a conditional jump is. Counts only.

    After a call: an import (the call goes through the import slot), a thunk (a jump through an import slot in .text),
    an internal function whose body (up to the next function start) has no ret, or one that has a ret, or an indirect
    call. After a conditional jump: the jump mnemonic."""
    import bisect
    import capstone as cs
    md = cs.Cs(cs.CS_ARCH_X86, cs.CS_MODE_32)
    iat = {}
    for imp in binary.imports:
        for entry in imp.entries:
            if entry.name:
                iat[base + entry.iat_address if entry.iat_address < base else entry.iat_address] = entry.name

    def in_code(va):
        return any(lo <= va < hi for lo, hi in code_ranges)

    out = {"after_call": {"import": {}, "thunk": {}, "internal_no_ret": 0, "internal_with_ret": 0,
                          "indirect": 0, "unknown": 0},
           "after_jcc": {}}
    for trap, prev, cls in followers:
        blob = raw(prev, 15)
        ins = next(md.disasm(blob, prev, 1), None) if blob else None
        if ins is None:
            out["after_call"]["unknown"] += 1
            continue
        if cls.startswith("call"):
            ops = ins.op_str
            if cls == "call_mem":
                m = re.search(r"\[0x([0-9a-fA-F]+)\]", ops)
                name = iat.get(int(m.group(1), 16)) if m else None
                key = name or "?"
                out["after_call"]["import"][key] = out["after_call"]["import"].get(key, 0) + 1
            elif cls == "call_direct":
                try:
                    target = int(ops, 16)
                except ValueError:
                    out["after_call"]["unknown"] += 1
                    continue
                head = raw(target, 6)
                if head[:2] == b"\xff\x25" and len(head) == 6:
                    slot = struct.unpack("<I", head[2:6])[0]
                    key = iat.get(slot, "?")
                    out["after_call"]["thunk"][key] = out["after_call"]["thunk"].get(key, 0) + 1
                else:
                    k = bisect.bisect_right(starts, target)
                    end = starts[k] if k < len(starts) else target + 0x4000
                    end = min(end, target + 0x4000)
                    body = raw(target, end - target)
                    has_ret = any(i.mnemonic.startswith("ret") for i in md.disasm(body, target)) if body else None
                    if has_ret is None:
                        out["after_call"]["unknown"] += 1
                    elif has_ret:
                        out["after_call"]["internal_with_ret"] += 1
                        # the callee's first instruction, followed through direct jumps: where does it end up?
                        here, names = target, []
                        for _hop in range(4):
                            first = next(md.disasm(raw(here, 15), here, 1), None) if raw(here, 15) else None
                            if first is None:
                                break
                            if first.mnemonic == "jmp" and not first.op_str.startswith("["):
                                try:
                                    here = int(first.op_str, 16)
                                except ValueError:
                                    break
                                continue
                            head = raw(here, 6)
                            if head[:2] == b"\xff\x25" and len(head) == 6:
                                names.append(iat.get(struct.unpack("<I", head[2:6])[0], "?"))
                            break
                        key = "thunk:" + names[0] if names else "no_thunk"
                        chain = out["after_call"].setdefault("internal_with_ret_first_jump", {})
                        chain[key] = chain.get(key, 0) + 1
                    else:
                        out["after_call"]["internal_no_ret"] += 1
            else:
                out["after_call"]["indirect"] += 1
        else:
            key = ins.mnemonic
            out["after_jcc"][key] = out["after_jcc"].get(key, 0) + 1
            if key.startswith("j") and ins.op_str.startswith("0x"):
                try:
                    target_va = int(ins.op_str, 16)
                except ValueError:
                    target_va = None
                if target_va is not None:
                    detail = out.setdefault("after_jcc_detail", {})
                    k = bisect.bisect_right(starts, trap)
                    near = k < len(starts) and starts[k] - trap <= 16
                    for name, flag in (("target_is_function_start", target_va in starts),
                                       ("target_is_trap", target_va in trap_addrs),
                                       ("trap_aligned_16", trap % 16 == 0),
                                       ("function_start_within_16", near)):
                        if flag:
                            detail[name] = detail.get(name, 0) + 1
                    detail["followers"] = detail.get("followers", 0) + 1
    out["after_jcc"] = dict(sorted(out["after_jcc"].items(), key=lambda kv: -kv[1]))
    out["after_call"]["import"] = dict(sorted(out["after_call"]["import"].items(), key=lambda kv: -kv[1]))
    out["after_call"]["thunk"] = dict(sorted(out["after_call"]["thunk"].items(), key=lambda kv: -kv[1]))
    return out


GOTO = re.compile(r"goto L_([0-9a-fA-F]+);")
CASE_GOTO = re.compile(r"case 0x[0-9a-fA-F]+u: goto L_([0-9a-fA-F]+);")


def trap_references(gen, path):
    """How the walk reached each trap site: the first branch that jumps to it, by the class of that branch.

    The generated C names every branch target as a label and tags each branch with the guest address of its
    instruction. A trap with no branch to it was reached by falling through, or it starts a function. Also counts the
    runs of consecutive trap addresses (one byte apart), which separate data mistaken for code from scattered sites."""
    import lief
    binary = lief.PE.parse(path)
    if binary is None:
        return {"parsed": False}
    with open(path, "rb") as f:
        data = f.read()
    base = binary.optional_header.imagebase
    secs = [sec for sec in binary.sections if sec.size and sec.offset]

    def raw(va, n):
        for sec in secs:
            start = base + sec.virtual_address
            if start <= va < start + sec.size:
                off = sec.offset + (va - start)
                return data[off:min(off + n, sec.offset + sec.size)]
        return b""

    files = sorted(n for n in os.listdir(gen) if n.startswith("code_") and n.endswith(".c"))
    texts = {}
    for name in files:
        with open(os.path.join(gen, name), errors="replace") as f:
            texts[name] = f.read().split("\n")
    refs = {}      # target -> class of the first branch that reaches it
    traps = []     # (address, mnemonic, file, first-line-of-function flag)
    for name in files:
        last = None
        for line in texts[name]:
            if FUNC_START.match(line):
                last = None
                continue
            bad = BAD_INSN.search(line)
            if bad:
                traps.append((int(bad.group(1), 16), bad.group(2).split(" ", 1)[0] or "?"))
            tag = TAG.search(line)
            source = int(tag.group(1), 16) if tag else last
            if "case 0x" in line:
                for target in CASE_GOTO.findall(line):
                    refs.setdefault(int(target, 16), "switch_case")
            elif "goto L_" in line and source is not None:
                cls, _size = _predecessor_class(raw, source)
                for target in GOTO.findall(line):
                    refs.setdefault(int(target, 16), cls)
            if tag:
                last = int(tag.group(1), 16)
    out = {"sites": len(traps), "referenced": 0, "unreferenced": 0, "by_first_branch": {}, "runs": {}}
    for addr, _m in traps:
        cls = refs.get(addr)
        if cls is None:
            out["unreferenced"] += 1
        else:
            out["referenced"] += 1
            out["by_first_branch"][cls] = out["by_first_branch"].get(cls, 0) + 1
    out["by_first_branch"] = dict(sorted(out["by_first_branch"].items(), key=lambda kv: -kv[1]))
    addrs = sorted(set(a for a, _m in traps))
    runs, length = [], 0
    for i, a in enumerate(addrs):
        if i and a == addrs[i - 1] + 1:
            length += 1
        else:
            if length:
                runs.append(length)
            length = 1
    if length:
        runs.append(length)
    buckets = {"1": 0, "2-4": 0, "5-16": 0, "17+": 0}
    for n in runs:
        key = "1" if n == 1 else "2-4" if n <= 4 else "5-16" if n <= 16 else "17+"
        buckets[key] += 1
    out["runs"] = {"count": len(runs), "longest": max(runs) if runs else 0, "by_length": buckets}
    # the longest runs: where they sit and which byte values they are made of (counts only, no bytes)
    spans, start, length = [], None, 0
    for i, a in enumerate(addrs):
        if i and a == addrs[i - 1] + 1:
            length += 1
        else:
            if start is not None and length >= 2:
                spans.append((start, length))
            start, length = a, 1
    if start is not None and length >= 2:
        spans.append((start, length))
    spans.sort(key=lambda t: -t[1])
    described = []
    for start, length in spans[:5]:
        histogram = {}
        for k in range(length):
            b = raw(start + k, 1)
            key = "%02x" % b[0] if b else "unreadable"
            histogram[key] = histogram.get(key, 0) + 1
        section = next((sec.name for sec in binary.sections
                        if base + sec.virtual_address <= start < base + sec.virtual_address + sec.virtual_size), "?")
        described.append({"length": length, "section": section,
                          "offset_in_section": start - base - next(
                              (sec.virtual_address for sec in binary.sections
                               if base + sec.virtual_address <= start < base + sec.virtual_address + sec.virtual_size), 0),
                          "bytes": dict(sorted(histogram.items(), key=lambda kv: -kv[1])[:6])})
    out["runs"]["longest_runs"] = described
    out["parsed"] = True
    return out


def build_objects(gen, framework, cc_cmd, ar_cmd, outdir, name):
    """Compile every generated unit to an arm64 object and pack them into one static library in outdir.

    The library and the objects are derived from the game: they stay in the runner's scratch directory and are
    deleted by the job's last step. Only counts and sizes are returned."""
    os.makedirs(outdir, exist_ok=True)
    units = sorted(f for f in os.listdir(gen) if f.endswith(".c"))
    includes = []
    for sub in ("runtime", os.path.join("win32", "runtime")):
        if os.path.isdir(os.path.join(framework, sub)):
            includes += ["-I", os.path.join(framework, sub)]
    objs = []
    failed = []
    for unit in units:
        obj = os.path.join(outdir, unit[:-2] + ".o")
        cmd = shlex.split(cc_cmd) + ["-c", "-o", obj, "-I", gen] + includes + ["-Wno-unused-label",
                                                                              os.path.join(gen, unit)]
        try:
            proc = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=COMPILE_TIMEOUT)
            ok = proc.returncode == 0 and os.path.exists(obj)
        except subprocess.TimeoutExpired:
            ok = False
        if ok:
            objs.append(obj)
        else:
            failed.append(unit)
    lib = os.path.join(outdir, "libtmnt_%s.a" % name)
    if objs:
        subprocess.run(shlex.split(ar_cmd) + ["rcs", lib] + objs, check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, timeout=COMPILE_TIMEOUT)
    return {"units": len(units), "objects_ok": len(objs), "units_failed": len(failed),
            "library_bytes": os.path.getsize(lib) if os.path.exists(lib) else 0}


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
        all_pairs = set()
        try:
            for n, name in enumerate(members):
                base = os.path.basename(name)
                exe = os.path.join(work_root, "module_%d.bin" % n)
                with z.open(infos[name]) as src, open(exe, "wb") as dst:
                    shutil.copyfileobj(src, dst)
                build = bool(args.objects_dir)
                work_n = os.path.join(work_root, "work_%d" % n)
                ns = argparse.Namespace(
                    framework=args.framework, framework_commit=args.framework_commit, exe=exe,
                    out=os.path.join(work_root, "report_%d.json" % n), work=work_n,
                    jobs=args.jobs, cc=("" if build else args.cc), keep_work=True, python=args.python)
                try:
                    rep = report_tool.build_report(ns)
                except SystemExit as exc:
                    rep = {"refused": str(exc)}
                except Exception as exc:  # one broken module must not hide the others; only the type is kept
                    rep = {"refused": "error: %s" % type(exc).__name__}
                entry = {"module": base, "bytes": infos[name].file_size}
                gen_dir = os.path.join(ns.work, "gen")
                try:
                    all_pairs.update(import_names(exe))
                except Exception as exc:
                    entry["import_names_error"] = type(exc).__name__
                try:
                    entry["links"] = link_summary(exe)
                except Exception as exc:  # recorded by type; the other modules still run
                    entry["links"] = {"error": type(exc).__name__}
                try:
                    entry["code"] = call_summary(exe)
                except Exception as exc:
                    entry["code"] = {"error": type(exc).__name__}
                try:
                    entry["reach"] = reach_summary(exe)
                except Exception as exc:
                    entry["reach"] = {"error": type(exc).__name__}
                if build and rep.get("output"):
                    gen = os.path.join(work_n, "gen")
                    try:
                        entry["bad_insn"] = bad_insn_census(gen)
                        entry["bad_insn"]["bytes"] = classify_sites(exe, bad_insn_sites(gen))
                        for key, measure in (("predecessors", trap_predecessors), ("references", trap_references)):
                            try:
                                entry["bad_insn"][key] = measure(gen, exe)
                            except Exception as exc:
                                entry["bad_insn"][key] = {"error": type(exc).__name__}
                        lname = os.path.splitext(base)[0].lower()
                        entry["build"] = build_objects(gen, args.framework, args.cc, args.ar,
                                                       os.path.join(args.objects_dir, lname), lname)
                    except Exception as exc:
                        entry["build"] = {"error": type(exc).__name__}
                for key in ("refused", "source", "framework", "translator", "output", "compile"):
                    if key in rep:
                        entry[key] = rep[key]
                if rep.get("translator", {}).get("exit_status") == 0 and os.path.isdir(gen_dir):
                    try:
                        import recomp_link_check
                        linked = recomp_link_check.check(args.framework, gen_dir, os.path.join(work_root, "link_%d" % n),
                                                         args.cc, args.jobs)
                        entry["link"] = linked
                    except SystemExit as exc:
                        entry["link"] = {"refused": str(exc)}
                    except Exception as exc:
                        entry["link"] = {"error": type(exc).__name__}
                shutil.rmtree(ns.work, ignore_errors=True)
                modules.append(entry)
                os.remove(exe)
        finally:
            shutil.rmtree(work_root, ignore_errors=True)
    doc = {
        "tool": "recomp_translate_survey",
        "schema": SCHEMA,
        "framework": {"name": "Recomp-Framework", "commit": args.framework_commit or "unknown", "license": "MIT"},
        "modules": modules,
        "runtime_gap": runtime_gap(all_pairs, runtime_identifiers(args.framework)),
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
    ap.add_argument("--objects-dir", default="", help="keep arm64 objects and one static library per module here")
    ap.add_argument("--ar", default="", help="archiver command, e.g. 'python3 -m ziglang ar'")
    args = ap.parse_args(argv[1:])
    if args.objects_dir and not (args.cc and args.ar):
        ap.error("--objects-dir needs --cc and --ar")
    return survey(args)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
