#!/usr/bin/env python3
"""Emulate a packed 32-bit PE's start-up until its code reaches the region that the unpacker fills, and report.

    unpack_probe.py FILE --out JSON [--dump FILE] [--max-insns N] [--max-seconds S]

Runs the file's entry point in the Unicorn CPU emulator (the file is never run natively). Windows calls are answered
by stubs: each API name gets a stub address; the stub returns 0 unless it is one of the few modelled calls (module
and procedure lookup, heap and virtual memory from a bump allocator, process exit). Stops when:
  - the code enters the first section that has no raw data (the usual unpack target), which is recorded as the
    candidate original entry point; with --dump the whole image is written to FILE;
  - the process calls ExitProcess, the instruction budget or the time budget ends, or the emulator faults.

The report holds counts, API names, section names, and addresses; no bytes of the file are written, except the
optional --dump (which is the caller's own derived file and must stay out of Git).
"""
import argparse
import collections
import hashlib
import os
import json
import re
import struct
import sys
import time

import pefile
from unicorn import Uc, UcError, UC_ARCH_X86, UC_MODE_32, UC_PROT_ALL, UC_PROT_READ, UC_PROT_WRITE, UC_PROT_EXEC, \
    UC_HOOK_CODE, UC_HOOK_MEM_READ_UNMAPPED, UC_HOOK_MEM_WRITE_UNMAPPED, UC_HOOK_MEM_FETCH_UNMAPPED
from unicorn.x86_const import UC_X86_REG_EIP, UC_X86_REG_ESP, UC_X86_REG_EAX, UC_X86_REG_EBP, UC_X86_REG_GDTR, \
    UC_X86_REG_FS, UC_X86_REG_ECX, UC_X86_REG_EDX, UC_X86_REG_EBX, UC_X86_REG_ESI, UC_X86_REG_EDI, UC_X86_REG_CS, \
    UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS, UC_X86_REG_GS

API_BASE = 0x7F000000
API_SIZE = 0x00010000
HEAP_BASE = 0x20000000
HEAP_SIZE = 0x10000000
STACK_BASE = 0x00100000
STACK_SIZE = 0x00100000
MODULE_BASE = 0x7E000000
TEB_BASE = 0x70000000        # a thread environment block for fs: (the start-up code reads its fields)
PEB_BASE = 0x70001000
GDT_BASE = 0x70002000
FS_SELECTOR = 0x18           # GDT entry 3, requested privilege 0

# stdcall argument bytes of the modelled calls; other names return 0 with the argument bytes unknown (0)
ARGS = {
    "LoadLibraryA": 4, "LoadLibraryW": 4, "GetProcAddress": 8, "GetModuleHandleA": 4, "GetModuleHandleW": 4,
    "VirtualAlloc": 16, "VirtualFree": 12, "VirtualProtect": 16, "HeapAlloc": 12, "HeapFree": 12, "HeapCreate": 12,
    "GetProcessHeap": 0, "ExitProcess": 4, "GetLastError": 0, "SetLastError": 4, "GetCurrentProcess": 0,
    "GetCommandLineA": 0, "GetVersion": 0, "GetTickCount": 0, "IsDebuggerPresent": 0, "Sleep": 4,
    "GetModuleFileNameA": 12, "GetProcessWindowStation": 0, "GetUserObjectInformationA": 20,
    "InitializeCriticalSectionAndSpinCount": 8, "GetActiveWindow": 0, "GetLastActivePopup": 4, "MessageBoxA": 16, "GetVersionExA": 4,
    "EncodePointer": 4, "DecodePointer": 4, "FreeEnvironmentStringsW": 4, "FlsAlloc": 4, "FlsSetValue": 8, "FlsGetValue": 4, "FlsFree": 4,
    "SetLastError": 4, "GetLastError": 0, "DeleteFileA": 4, "DeleteFileW": 4, "CreateFileW": 28,
    "RegOpenKeyExA": 20, "RegQueryValueExA": 24, "RegCloseKey": 4, "SetCurrentDirectoryA": 4,
    "GetFileAttributesA": 4, "GetLogicalDriveStringsA": 8, "GetSystemInfo": 4, "DirectInput8Create": 20, "GetEnvironmentStrings": 0, "GetEnvironmentStringsW": 0, "FreeEnvironmentStringsA": 4,
    "TlsAlloc": 0, "TlsGetValue": 4, "TlsSetValue": 8, "GetStartupInfoA": 4,
    "GetSystemInfo": 4, "GetCurrentThreadId": 0, "GetCurrentProcessId": 0, "InitializeCriticalSection": 4,
    "EnterCriticalSection": 4, "LeaveCriticalSection": 4, "DeleteCriticalSection": 4, "UnhandledExceptionFilter": 4,
    "SetUnhandledExceptionFilter": 4, "RaiseException": 16, "GetStdHandle": 4, "CloseHandle": 4,
    "GetFileSize": 8, "ReadFile": 20, "CreateFileA": 28, "CreateFileW": 28,
    # more of kernel32 that packers and start-up code call (stdcall argument bytes, from the documented signatures)
    "CorExitProcess": 4, "GetSystemTimeAsFileTime": 4, "QueryPerformanceCounter": 4, "QueryPerformanceFrequency": 4,
    "GetSystemTime": 4, "GetLocalTime": 4, "GetFileTime": 16, "GetEnvironmentVariableA": 12,
    "GetEnvironmentStringsW": 0, "FreeEnvironmentStringsW": 4, "GetStringTypeW": 20, "MultiByteToWideChar": 24,
    "WideCharToMultiByte": 32, "LCMapStringA": 24, "LCMapStringW": 24, "GetACP": 0, "GetCPInfo": 8,
    "IsValidCodePage": 4, "SetHandleCount": 4, "GetFileType": 4, "GetModuleFileNameW": 12, "GetStartupInfoW": 4,
    "FlsAlloc": 4, "FlsGetValue": 4, "FlsSetValue": 8, "FlsFree": 4, "TlsFree": 4, "LocalAlloc": 8, "LocalFree": 4,
    "GlobalAlloc": 8, "GlobalFree": 4, "GetProcessAffinityMask": 12, "FormatMessageA": 28, "lstrlenA": 4,
    "lstrcpyA": 8, "lstrcmpA": 8, "OutputDebugStringA": 4, "DebugBreak": 0, "GetCurrentThread": 0,
    "SetThreadPriority": 8, "ReleaseMutex": 4, "WaitForSingleObject": 8, "CreateThread": 24, "CreateMutexA": 12,
    "ExitThread": 4, "TerminateProcess": 8, "FreeLibrary": 4, "LoadLibraryExA": 12, "InterlockedIncrement": 4,
    "InterlockedDecrement": 4, "InterlockedExchange": 8, "DeleteFileA": 4, "CreateEventA": 16, "SetEvent": 4,
    "ResetEvent": 4, "GetVersionExA": 4, "GetModuleHandleExA": 12, "IsProcessorFeaturePresent": 4,
    "SetUnhandledExceptionFilter": 4, "RtlUnwind": 16, "InitializeCriticalSectionAndSpinCount": 8,
    "GetCurrentProcess": 0, "SetFilePointer": 16, "WriteConsoleA": 20, "GetConsoleMode": 8,
    "HeapReAlloc": 16, "HeapSize": 12, "VirtualQuery": 12, "GetCurrentDirectoryA": 8,
}


def descriptor(base, limit, access, gran):
    """One 8-byte segment descriptor (limit_low, base_low, base_mid, access, limit_high | flags, base_high)."""
    return struct.pack("<HHBBBB", limit & 0xFFFF, base & 0xFFFF, (base >> 16) & 0xFF, access,
                       ((limit >> 16) & 0x0F) | gran, (base >> 24) & 0xFF)


def setup_fs(mu, stack_top, stack_base, image_base):
    """fs: as Windows sets it for the thread: GDT entry 3 maps the TEB; the TEB holds the exception list, the
    stack limits, the self pointer and the PEB; the PEB holds the image base."""
    mu.mem_map(TEB_BASE, 0x2000, UC_PROT_READ | UC_PROT_WRITE)
    mu.mem_map(GDT_BASE, 0x1000, UC_PROT_READ | UC_PROT_WRITE)
    teb = bytearray(0x1000)
    struct.pack_into("<I", teb, 0x00, 0xFFFFFFFF)          # exception list: end of chain
    struct.pack_into("<I", teb, 0x04, stack_top)           # stack base
    struct.pack_into("<I", teb, 0x08, stack_base)          # stack limit
    struct.pack_into("<I", teb, 0x18, TEB_BASE)            # self
    struct.pack_into("<I", teb, 0x30, PEB_BASE)            # PEB
    struct.pack_into("<I", teb, 0x34, 0x1000)              # last error and thread id area (zeroed otherwise)
    mu.mem_write(TEB_BASE, bytes(teb))
    peb = bytearray(0x1000)
    struct.pack_into("<I", peb, 0x08, image_base)          # ImageBaseAddress
    mu.mem_write(PEB_BASE, bytes(peb))
    gdt = descriptor(0, 0, 0, 0) + descriptor(0, 0xFFFFF, 0x9A, 0xC0) + descriptor(0, 0xFFFFF, 0x92, 0xC0) \
        + descriptor(TEB_BASE, 0xFFF, 0x92, 0x00)
    mu.mem_write(GDT_BASE, gdt)
    mu.reg_write(UC_X86_REG_GDTR, (0, GDT_BASE, 0x1F, 0))
    # flat code and data for the other segments (a zero selector would give them no base and no limit)
    mu.reg_write(UC_X86_REG_CS, 0x08)
    for reg in (UC_X86_REG_DS, UC_X86_REG_ES, UC_X86_REG_SS, UC_X86_REG_GS):
        mu.reg_write(reg, 0x10)
    mu.reg_write(UC_X86_REG_FS, FS_SELECTOR)


def load_export_table(filename):
    """ordinal -> (name, argument bytes) from a public export list kept beside this script (see the file headers)."""
    table = {}
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), filename)
    with open(path) as f:
        for line in f:
            if line.startswith("#") or not line.strip():
                continue
            ordinal, name, nbytes = line.split()
            table[int(ordinal)] = (name, int(nbytes))
    return table


# the DLLs whose ordinal imports the emulation models by name and argument bytes
EXPORT_TABLES = {"binkw32.dll": load_export_table("binkw32_exports.txt"),
                 "ws2_32.dll": load_export_table("ws2_32_exports.txt")}


def ordinal_label(dll, ordinal):
    """The stub name for an import by ordinal: the table's name with its argument bytes when known, else dll:#N."""
    entry = EXPORT_TABLES.get(dll, {}).get(ordinal)
    if entry is None:
        return "%s:#%d" % (dll, ordinal)
    name, nbytes = entry
    return name if "@" in name else "%s@%d" % (name, nbytes)


def read_cstr(mu, addr, limit=260):
    out = bytearray()
    for i in range(limit):
        b = mu.mem_read(addr + i, 1)[0]
        if b == 0:
            break
        out.append(b)
    return out.decode("latin-1")


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("file")
    ap.add_argument("--out", required=True)
    ap.add_argument("--dump", default="")
    ap.add_argument("--max-insns", type=int, default=20_000_000_000)
    ap.add_argument("--max-seconds", type=int, default=1200)
    ap.add_argument("--chunk", type=int, default=2_000_000)
    ap.add_argument("--mnemonic-sample", type=int, default=5_000_000)
    ap.add_argument("--trace-range", default="", help="lo:hi in hex: record the last instructions executed there")
    ap.add_argument("--continue-after-rr", action="store_true",
                    help="keep emulating after the first entry into the unpack section, up to the budget")
    args = ap.parse_args(argv)

    pe = pefile.PE(args.file)
    base = pe.OPTIONAL_HEADER.ImageBase
    size_image = (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF
    entry = base + pe.OPTIONAL_HEADER.AddressOfEntryPoint
    report = {"schema": 1, "tool": "unpack_probe", "image_base": hex(base), "size_of_image": hex(size_image),
              "entry": hex(entry), "api_calls": {}, "unknown_apis": {}, "sections": [], "stop": None}
    for s in pe.sections:
        report["sections"].append({"name": s.Name.rstrip(b"\0").decode("latin-1"), "va": hex(s.VirtualAddress),
                                   "virtual_size": s.Misc_VirtualSize, "raw_size": s.SizeOfRawData})

    mu = Uc(UC_ARCH_X86, UC_MODE_32)
    mu.mem_map(base, size_image, UC_PROT_ALL)
    mu.mem_map(STACK_BASE, STACK_SIZE, UC_PROT_READ | UC_PROT_WRITE)
    mu.mem_map(HEAP_BASE, HEAP_SIZE, UC_PROT_READ | UC_PROT_WRITE)
    mu.mem_map(API_BASE, API_SIZE, UC_PROT_READ | UC_PROT_EXEC)
    mu.mem_map(0x7D000000, 0x00010000, UC_PROT_READ | UC_PROT_WRITE)   # a small scratch page for fake modules
    mu.mem_write(base, pe.header[:0x1000])
    for s in pe.sections:
        data = s.get_data()[: s.SizeOfRawData]
        if data:
            mu.mem_write(base + s.VirtualAddress, data)
    # the API stubs: a ret at each 16-byte slot, so an unhandled call returns; the code hook does the real work
    api_names = {}
    api_addr = {}
    next_slot = [0]

    def stub_for(name):
        if name in api_addr:
            return api_addr[name]
        addr = API_BASE + 16 * next_slot[0]
        next_slot[0] += 1
        mu.mem_write(addr, b"\xc3")
        api_names[addr] = name
        api_addr[name] = addr
        return addr

    # as the Windows loader does before the entry point: each import slot holds the address of its function
    imports_filled = 0
    iat_written = {}
    for import_dll in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []) or []:
        for index, imp in enumerate(import_dll.imports):
            if imp.name:
                label = imp.name.decode("latin-1")
            else:
                # an import by ordinal: named by its DLL so the report says where it comes from
                label = ordinal_label(import_dll.dll.decode("latin-1").lower(), imp.ordinal or 0)
            slot = base + import_dll.struct.FirstThunk + 4 * index
            mu.mem_write(slot, struct.pack("<I", stub_for(label)))
            iat_written[slot] = stub_for(label)
            imports_filled += 1
    report["imports_filled"] = imports_filled

    heap_next = [HEAP_BASE + 0x1000]
    module_names = {}                      # module handle -> lower-case file name, for the modules the image loads
    fls_next = [0]
    last_error = [0]                       # the value GetLastError returns
    slot_values = {}                       # (kind, index) -> value for TlsSetValue/TlsGetValue and FlsSetValue/FlsGetValue
    module_next = [MODULE_BASE]
    proc_handles = {}

    def alloc(n):
        n = (n + 0xFFF) & ~0xFFF or 0x1000
        p = heap_next[0]
        heap_next[0] += n
        if heap_next[0] > HEAP_BASE + HEAP_SIZE:
            return 0
        return p

    # import resolution for the names the image's import table shows: the packer may resolve them itself
    stop = {"reason": None}
    rr_sections = [s for s in report["sections"] if s["raw_size"] == 0 and s["virtual_size"]]
    rr_range = None
    if rr_sections:
        s = next(x for x in pe.sections if x.Name.rstrip(b"\0").decode("latin-1") == rr_sections[0]["name"])
        rr_range = (base + s.VirtualAddress, base + s.VirtualAddress + s.Misc_VirtualSize)

    def api_hook(uc, address, size, user):
        name = api_names[address]
        esp = uc.reg_read(UC_X86_REG_ESP)
        ret = struct.unpack("<I", uc.mem_read(esp, 4))[0]
        nbytes = ARGS.get(name)
        if nbytes is None:
            # a decorated stdcall name carries its argument bytes: _BinkOpen@8 takes 8
            decorated = re.search(r"@(\d+)$", name)
            nbytes = int(decorated.group(1)) if decorated else None
        if nbytes is None:
            report["unknown_apis"][name] = report["unknown_apis"].get(name, 0) + 1
            nbytes = 0
        report["api_calls"][name] = report["api_calls"].get(name, 0) + 1
        arg = lambda i: struct.unpack("<I", uc.mem_read(esp + 4 + 4 * i, 4))[0]
        trace = report.setdefault("api_trace", [])
        tail = report.setdefault("api_trace_tail", [])
        if len(trace) >= 150:
            tail.append([name, hex(ret)])
            del tail[:-150]                                 # the last 150 calls, for the place where the run ends
        if len(trace) < 150:
            # names and return addresses only, in call order; for module and procedure lookups, the name argument
            arg_name = None
            if name in ("LoadLibraryA", "GetProcAddress") and arg(1 if name == "GetProcAddress" else 0) > 0xFFFF:
                arg_name = read_cstr(uc, arg(1 if name == "GetProcAddress" else 0), 64)
            trace.append([name, hex(ret)] + ([arg_name] if arg_name is not None else []))
        if name == "MessageBoxA":
            # the lengths of the two strings, not their text
            lens = report.setdefault("message_box_lengths", [])
            lens.append([len(read_cstr(uc, arg(1)) or ""), len(read_cstr(uc, arg(2)) or "")])
            # the start of the text: the C runtime's own message and error code (R6xxx); the program name is our placeholder
            report.setdefault("message_box_text_prefix", []).append(read_cstr(uc, arg(1), 160))
        ret_value = 0
        try:
            if name in ("LoadLibraryA", "LoadLibraryW", "GetModuleHandleA", "GetModuleHandleW"):
                ret_value = base if (name.startswith("GetModuleHandle") and arg(0) == 0) else module_next[0]
                if ret_value != base:
                    module_next[0] += 0x10000
                    if name.endswith("A") and arg(0):
                        module_names[ret_value] = read_cstr(uc, arg(0), 64).lower()
            elif name == "GetProcAddress":
                dll = module_names.get(arg(0), "")
                if arg(1) > 0xFFFF:
                    proc = read_cstr(uc, arg(1))
                else:
                    proc = ordinal_label(dll or "?", arg(1) & 0xFFFF)
                ret_value = stub_for(proc)
            elif name == "VirtualAlloc":
                ret_value = arg(0) or alloc(arg(1))
            elif name == "HeapAlloc":
                ret_value = alloc(arg(2))
            elif name == "GetProcessHeap":
                ret_value = HEAP_BASE
            elif name == "ExitProcess":
                stop["reason"] = "ExitProcess"
                uc.emu_stop()
                return
            elif name == "HeapCreate":
                ret_value = HEAP_BASE                       # a heap handle; the CRT aborts when this is 0
            elif name == "GetVersionExA":
                # OSVERSIONINFOA: size is set by the caller; report Windows XP (5.1, build 2600, VER_PLATFORM_WIN32_NT)
                uc.mem_write(arg(0) + 4, struct.pack("<IIIII", 5, 1, 2600, 2, 0))
                ret_value = 1
            elif name == "GetModuleFileNameA":
                path = b"C:\\GAME\\GAME.EXE\0"[: arg(2)] if arg(2) else b""
                if arg(2) and path:
                    uc.mem_write(arg(1), path)
                ret_value = max(len(path) - 1, 0)
            elif name == "GetActiveWindow" or name == "GetLastActivePopup":
                ret_value = 0
            elif name == "GetProcessWindowStation":
                ret_value = HEAP_BASE + 0x800               # an interactive window station handle
            elif name == "GetUserObjectInformationA":
                # USEROBJECTFLAGS: dwFlags = WSF_VISIBLE (1); the needed length is 12
                if arg(2):
                    uc.mem_write(arg(2), struct.pack("<III", 1, 0, 0))
                if arg(4):
                    uc.mem_write(arg(4), struct.pack("<I", 12))
                ret_value = 1
            elif name == "InitializeCriticalSectionAndSpinCount":
                ret_value = 1
            elif name == "MessageBoxA":
                ret_value = 1                               # IDOK; the caller decides what follows
            elif name == "GetVersion":
                ret_value = 0x0000_0005 | (0x0001 << 8)
            elif name == "TlsAlloc":
                ret_value = fls_next[0]
                fls_next[0] += 1
            elif name == "FlsAlloc":
                # index 0 is a valid index; 0xFFFFFFFF is the failure value, which the C runtime checks
                ret_value = fls_next[0]
                fls_next[0] += 1
            elif name in ("FlsSetValue", "TlsSetValue"):
                # the slot keeps the value until it is read back (the C runtime keeps its per-thread block there)
                slot_values[(name[:3], arg(0))] = arg(1)
                ret_value = 1                               # TRUE
            elif name == "FlsFree":
                ret_value = 1                               # TRUE
            elif name in ("GetEnvironmentStrings", "GetEnvironmentStringsW"):
                # an empty environment block: two terminators (ANSI) or four bytes (wide)
                block = alloc(0x1000)
                uc.mem_write(block, b"\0" * (4 if name.endswith("W") else 2))
                ret_value = block
            elif name == "GetCommandLineA":
                line = b"C:\\GAME\\GAME.EXE\0"
                block = alloc(0x1000)
                uc.mem_write(block, line)
                ret_value = block
            elif name == "WideCharToMultiByte":
                # ASCII-compatible conversion: a count of -1 means up to and including the terminator
                src, cch, dst, cb = arg(2), struct.unpack("<i", struct.pack("<I", arg(3)))[0], arg(4), arg(5)
                if cch == -1:
                    chars = []
                    for i in range(4096):
                        c = struct.unpack("<H", bytes(uc.mem_read(src + 2 * i, 2)))[0]
                        chars.append(c & 0xFF)
                        if c == 0:
                            break
                else:
                    chars = [struct.unpack("<H", bytes(uc.mem_read(src + 2 * i, 2)))[0] & 0xFF for i in range(cch)]
                out = bytes(chars)
                if cb == 0:
                    ret_value = len(out)                    # the size needed
                elif len(out) <= cb:
                    uc.mem_write(dst, out)
                    ret_value = len(out)
                else:
                    ret_value = 0                           # the buffer is too small
            elif name == "gethostname":
                # the emulated device is offline: its only host is localhost
                if arg(1) >= 10:
                    uc.mem_write(arg(0), b"localhost\0")
                ret_value = 0
            elif name == "gethostbyname@4" or name == "gethostbyname":
                # a hostent for localhost (127.0.0.1): name pointer, empty aliases, AF_INET, length 4, address list
                block = alloc(0x1000)
                host, addr_list, addr, aliases = block + 0x100, block + 0x200, block + 0x300, block + 0x400
                uc.mem_write(host, b"localhost\0")
                uc.mem_write(addr, bytes([127, 0, 0, 1]))
                uc.mem_write(aliases, struct.pack("<I", 0))
                uc.mem_write(addr_list, struct.pack("<II", addr, 0))
                uc.mem_write(block, struct.pack("<IIHHI", host, aliases, 2, 4, addr_list))
                ret_value = block
            elif name in ("inet_ntoa@4", "inet_ntoa"):
                a, b, c, d = bytes(uc.mem_read(arg(0), 4))      # in_addr, network byte order
                text = ("%d.%d.%d.%d" % (a, b, c, d)).encode() + b"\0"
                block = alloc(0x1000)
                uc.mem_write(block, text)
                ret_value = block
            elif name == "GetLogicalDriveStringsA":
                # one drive, C:\ (the length returned does not count the final terminator)
                text = b"C:\\\0\0"
                if arg(0) >= len(text):
                    uc.mem_write(arg(1), text)
                ret_value = 3
            elif name in ("RegOpenKeyExA", "RegQueryValueExA"):
                ret_value = 2                               # ERROR_FILE_NOT_FOUND: no install registry entry on the emulated device
            elif name == "RegCloseKey":
                ret_value = 0                               # ERROR_SUCCESS
            elif name == "SetCurrentDirectoryA":
                ret_value = 0                               # the directory does not exist on the emulated device
            elif name == "GetLastError":
                ret_value = last_error[0]
            elif name == "SetLastError":
                last_error[0] = arg(0)
            elif name in ("CreateFileA", "CreateFileW"):
                last_error[0] = 2                           # ERROR_FILE_NOT_FOUND: no game files on the emulated device
                ret_value = 0xFFFFFFFF                      # INVALID_HANDLE_VALUE
            elif name in ("DeleteFileA", "DeleteFileW"):
                last_error[0] = 2
                ret_value = 0
            elif name == "GetFileAttributesA":
                ret_value = 0xFFFFFFFF                      # INVALID_FILE_ATTRIBUTES: the emulated device has no game files
            elif name in ("DirectInput8Create", "DirectInput8Create@20"):
                # not modelled yet: report failure (E_FAIL) and leave the interface pointer unset, as a missing device would
                ret_value = 0x80004005
            elif name in ("EncodePointer", "DecodePointer"):
                ret_value = arg(0)                          # an identity pair: decoding an encoded value gives it back
            elif name in ("FlsGetValue", "TlsGetValue"):
                ret_value = slot_values.get((name[:3], arg(0)), 0)   # 0 until something is stored
        except UcError:
            ret_value = 0
        uc.reg_write(UC_X86_REG_EAX, ret_value & 0xFFFFFFFF)
        uc.reg_write(UC_X86_REG_ESP, esp + 4 + nbytes)
        uc.reg_write(UC_X86_REG_EIP, ret)

    mu.hook_add(UC_HOOK_CODE, api_hook, None, API_BASE, API_BASE + API_SIZE)

    # the first instructions, by mnemonic (names and counts only; no operands, no bytes)
    mnemonic_counts = collections.Counter()
    sample_budget = [args.mnemonic_sample]
    from capstone import Cs, CS_ARCH_X86, CS_MODE_32
    cs_decoder = Cs(CS_ARCH_X86, CS_MODE_32)

    def mnemonic_hook(uc, address, size, user):
        if sample_budget[0] <= 0:
            return
        sample_budget[0] -= 1
        try:
            ins = next(cs_decoder.disasm(bytes(uc.mem_read(address, 16)), address))
            mnemonic_counts[ins.mnemonic] += 1
        except Exception:
            mnemonic_counts["undecoded"] += 1
        if sample_budget[0] <= 0:
            uc.emu_stop()
            report["mnemonic_sample_stopped_at"] = hex(address)

    mnemonic_handle = mu.hook_add(UC_HOOK_CODE, mnemonic_hook, None, base, base + size_image - 1)

    # the last instructions before a fault, but only in a narrow code range around the first fault site (addresses,
    # mnemonics and two registers; no bytes). The range is set by --trace-range lo:hi (hex), default off.
    tail_ring = collections.deque(maxlen=60)
    if args.trace_range:
        trace_lo, trace_hi = (int(x, 16) for x in args.trace_range.split(":"))
        from capstone import Cs as _Cs, CS_ARCH_X86 as _A, CS_MODE_32 as _M
        trace_cs = _Cs(_A, _M)

        def trace_hook(uc, address, size, user):
            try:
                ins = next(trace_cs.disasm(bytes(uc.mem_read(address, 16)), address))
                mnem = ins.mnemonic
                # operands with every number masked: register and size names only
                ops = re.sub(r"0x[0-9a-fA-F]+|\d+", "#", ins.op_str)
                mnem = f"{mnem} {ops}"
            except Exception:
                mnem = "undecoded"
            tail_ring.append([hex(address), mnem, hex(uc.reg_read(UC_X86_REG_ECX)), hex(uc.reg_read(UC_X86_REG_EAX))])
        mu.hook_add(UC_HOOK_CODE, trace_hook, None, trace_lo, trace_hi)

    if rr_range:
        def rr_hook(uc, address, size, user):
            if args.continue_after_rr:
                report.setdefault("rr_first_entry", hex(address))
                return
            stop["reason"] = "entered_unpack_section"
            stop["eip"] = hex(address)
            uc.emu_stop()
        mu.hook_add(UC_HOOK_CODE, rr_hook, None, rr_range[0], rr_range[1] - 1)

    faults = []

    def on_fault(uc, access, address, size, value, user):
        faults.append({"access": access, "address": hex(address), "eip": hex(uc.reg_read(UC_X86_REG_EIP))})
        return False

    def fault_context(uc):
        """Registers, selectors and the faulting instruction's mnemonic (its numbers masked): for diagnosis only."""
        regs = {n: hex(uc.reg_read(r)) for n, r in (("eax", UC_X86_REG_EAX), ("ecx", UC_X86_REG_ECX),
                                                    ("edx", UC_X86_REG_EDX), ("ebx", UC_X86_REG_EBX),
                                                    ("esp", UC_X86_REG_ESP), ("ebp", UC_X86_REG_EBP),
                                                    ("esi", UC_X86_REG_ESI), ("edi", UC_X86_REG_EDI))}
        sels = {n: hex(uc.reg_read(r)) for n, r in (("cs", UC_X86_REG_CS), ("ds", UC_X86_REG_DS),
                                                    ("es", UC_X86_REG_ES), ("ss", UC_X86_REG_SS),
                                                    ("fs", UC_X86_REG_FS), ("gs", UC_X86_REG_GS))}
        eip = uc.reg_read(UC_X86_REG_EIP)
        mnem = None
        try:
            from capstone import Cs, CS_ARCH_X86, CS_MODE_32
            code = bytes(uc.mem_read(eip, 16))
            ins = next(Cs(CS_ARCH_X86, CS_MODE_32).disasm(code, eip))
            mnem = ins.mnemonic + " " + re.sub(r"0x[0-9a-fA-F]+", "#", ins.op_str)
        except Exception:
            mnem = "not decoded"
        return {"registers": regs, "selectors": sels, "instruction": mnem}

    mu.hook_add(UC_HOOK_MEM_READ_UNMAPPED | UC_HOOK_MEM_WRITE_UNMAPPED | UC_HOOK_MEM_FETCH_UNMAPPED, on_fault)

    mu.reg_write(UC_X86_REG_ESP, STACK_BASE + STACK_SIZE - 0x100)
    mu.reg_write(UC_X86_REG_EBP, STACK_BASE + STACK_SIZE - 0x100)
    setup_fs(mu, STACK_BASE + STACK_SIZE, STACK_BASE, base)
    t0 = time.time()
    executed = 0
    eip = entry
    # where the emulator spends its time: the 4 KiB pages where each chunk ends (counts; addresses only)
    hot = collections.Counter()
    try:
        while True:
            if time.time() - t0 > args.max_seconds or executed >= args.max_insns:
                stop["reason"] = stop["reason"] or "budget"
                break
            eip = int(eip) & 0xFFFFFFFF
            try:
                mu.emu_start(eip, 0, 0, count=args.chunk)
            except UcError as e:
                stop["reason"] = stop["reason"] or "fault"
                stop["error"] = str(e)[:120]
                stop["eip"] = hex(mu.reg_read(UC_X86_REG_EIP))
                stop["context"] = fault_context(mu)
                report["fault_tail"] = list(tail_ring)
                # the stack words at the fault: return addresses and argument values (emulated addresses and small
                # numbers only, no image bytes); the caller of the faulting function is among them
                esp_now = mu.reg_read(UC_X86_REG_ESP)
                words = []
                for i in range(40):
                    try:
                        words.append(hex(struct.unpack("<I", bytes(mu.mem_read(esp_now + 4 * i, 4)))[0]))
                    except UcError:
                        words.append(None)
                report["fault_stack_words"] = words
                break
            eip = mu.reg_read(UC_X86_REG_EIP)
            executed += args.chunk
            if sample_budget[0] <= 0 and mnemonic_handle is not None:
                mu.hook_del(mnemonic_handle)          # the per-instruction hook is only for the first sample
                mnemonic_handle = None
            hot[hex(eip & ~0xFFF)] += 1
            if stop["reason"]:
                break
            in_image = base <= eip < base + size_image
            in_api = API_BASE <= eip < API_BASE + API_SIZE
            if not (in_image or in_api):
                # the emulator stops without an error when execution leaves the mapped code (a return to 0, say)
                stop["reason"] = "eip_outside_image"
                stop["eip"] = hex(eip)
                break
    finally:
        report["instructions_executed_approx"] = executed
        report["chunks"] = executed // args.chunk
        report["mnemonics_first_instructions"] = dict(mnemonic_counts.most_common(60))
        report["mnemonic_sample"] = args.mnemonic_sample
        report["hot_pages_top"] = hot.most_common(12)
        report["seconds"] = round(time.time() - t0, 1)
        report["faults"] = faults[:20]
        report["fault_count"] = len(faults)
        report["stop"] = stop
        # counts and mnemonics only, measured at the moment of the stop (no bytes are written to the report)
        report["iat_slots_rewritten"] = sum(1 for slot, v in iat_written.items()
                                            if struct.unpack("<I", bytes(mu.mem_read(slot, 4)))[0] != v)
        if rr_range:
            rr_bytes = bytes(mu.mem_read(rr_range[0], rr_range[1] - rr_range[0]))
            report["rr_section_nonzero_bytes"] = sum(1 for b in rr_bytes if b)
        # where the API stub addresses sit in memory after the run: counts per region and per API name (no values)
        api_lo, api_hi = API_BASE, API_BASE + API_SIZE
        regions = [("image:" + sec.Name.rstrip(b"\0").decode("latin-1"), base + sec.VirtualAddress,
                    base + sec.VirtualAddress + max(sec.Misc_VirtualSize, sec.SizeOfRawData)) for sec in pe.sections]
        regions.append(("heap", HEAP_BASE, heap_next[0]))
        regions.append(("stack", STACK_BASE, STACK_BASE + STACK_SIZE))
        census = collections.Counter()
        by_name = collections.Counter()
        distinct = set()
        for rname, lo, hi in regions:
            try:
                blob = bytes(mu.mem_read(lo, hi - lo))
            except UcError:
                continue
            words = memoryview(blob)[: (len(blob) // 4) * 4].cast("I")
            for i, v in enumerate(words):
                if api_lo <= v < api_hi:
                    census[rname] += 1
                    distinct.add(v)
                    if v in api_names:
                        by_name[api_names[v]] += 1
        report["api_pointers_by_region"] = dict(census)
        report["api_pointers_by_name"] = dict(by_name.most_common(40))
        report["api_pointers_distinct"] = len(distinct)
        start = stop.get("eip") or report.get("rr_first_entry")
        if start:
            try:
                from capstone import Cs, CS_ARCH_X86, CS_MODE_32
                cs_stop = Cs(CS_ARCH_X86, CS_MODE_32)
                at = int(start, 16)
                code = bytes(mu.mem_read(at, 48))
                report["stop_mnemonics"] = [i.mnemonic for i in cs_stop.disasm(code, at)][:12]
            except Exception as e:
                report["stop_mnemonics"] = ["error:" + type(e).__name__]
        if (stop.get("reason") == "entered_unpack_section" or report.get("rr_first_entry")) and args.dump:
            image = bytes(mu.mem_read(base, size_image))
            with open(args.dump, "wb") as f:
                f.write(image)
            report["dump_sha256"] = hashlib.sha256(image).hexdigest()
            report["dump_bytes"] = len(image)

    with open(args.out, "w") as f:
        json.dump(report, f, indent=2, sort_keys=True)
        f.write("\n")
    print("stop: %s" % stop.get("reason"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
