#!/usr/bin/env python3
"""Static metadata of an installed PC copy of the game (CI job mega_inspect).

Reads one file that the CI runner downloaded from the private link in the MEGA_FILE_URL secret. It prints only
metadata: byte size, SHA-256, container type, archive member names with sizes, and for a PE image the machine,
section names, and the import DLL names. It never writes the bytes anywhere and never executes the file.

Usage: tmnt_installed_inspect.py <file> [--out summary.json]
       tmnt_installed_inspect.py --self-test
"""

import hashlib
import json
import struct
import sys
import zipfile


def le16(b, o):
    return struct.unpack_from("<H", b, o)[0]


def le32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def pe_summary(data):
    """Machine, sections and import DLLs of a PE image, read with bounds checks; None when not a PE."""
    if len(data) < 0x40 or data[:2] != b"MZ":
        return None
    e_lfanew = le32(data, 0x3C)
    if e_lfanew + 24 > len(data) or data[e_lfanew:e_lfanew + 4] != b"PE\x00\x00":
        return None
    machine = le16(data, e_lfanew + 4)
    n_sections = le16(data, e_lfanew + 6)
    opt_size = le16(data, e_lfanew + 20)
    opt = e_lfanew + 24
    magic = le16(data, opt)
    dirs = opt + (96 if magic == 0x10B else 112)
    sec_table = opt + opt_size
    sections = []
    for i in range(n_sections):
        s = sec_table + 40 * i
        if s + 40 > len(data):
            break
        name = data[s:s + 8].rstrip(b"\x00").decode("ascii", "replace")
        vsize, vaddr, rawsize, rawptr = struct.unpack_from("<IIII", data, s + 8)
        sections.append((name, vaddr, vsize, rawptr, rawsize))

    def rva_to_off(rva):
        for _name, vaddr, vsize, rawptr, rawsize in sections:
            span = max(vsize, rawsize)
            if vaddr <= rva < vaddr + span:
                return rawptr + (rva - vaddr)
        return None

    dlls = []
    imp_rva = le32(data, dirs + 8) if dirs + 16 <= len(data) else 0
    imp_off = rva_to_off(imp_rva) if imp_rva else None
    if imp_off is not None:
        for i in range(4096):
            d = imp_off + 20 * i
            if d + 20 > len(data):
                break
            name_rva = le32(data, d + 12)
            if name_rva == 0:
                break
            name_off = rva_to_off(name_rva)
            if name_off is None or name_off >= len(data):
                continue
            end = data.find(b"\x00", name_off, name_off + 256)
            if end > name_off:
                dlls.append(data[name_off:end].decode("ascii", "replace"))
    return {
        "machine": hex(machine),
        "pe_class": "PE32" if magic == 0x10B else "PE32+" if magic == 0x20B else hex(magic),
        "sections": [s[0] for s in sections],
        "import_dlls": dlls,
    }


def classify(path, data):
    head = data[:8]
    if head[:2] == b"MZ":
        return "pe"
    if head[:4] == b"PK\x03\x04":
        return "zip"
    if head[:4] == b"Rar!":
        return "rar"
    if head[:4] == b"\xd0\xcf\x11\xe0":
        return "ole_cab_or_msi"
    if data[:4] == b"ISc(":
        return "installshield_cab_header"
    return "unknown"


def inspect(path):
    h = hashlib.sha256()
    size = 0
    with open(path, "rb") as f:
        head = f.read(64 * 1024)
        f.seek(0)
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            size += len(chunk)
            h.update(chunk)
    kind = classify(path, head)
    out = {"bytes": size, "sha256": h.hexdigest(), "kind": kind}
    if kind == "pe":
        with open(path, "rb") as f:
            data = f.read(min(size, 16 << 20))
        out["pe"] = pe_summary(data)
    elif kind == "zip":
        with zipfile.ZipFile(path) as z:
            members = [i for i in z.infolist() if not i.is_dir()]
            out["zip_members"] = len(members)
            out["zip_members_listed"] = [
                {"name": i.filename, "bytes": i.file_size}
                for i in members
                if i.filename.lower().endswith((".exe", ".bf", ".dll", ".cab", ".z01"))
            ][:200]
    return out


def self_test():
    failures = 0
    # A minimal PE32 with one .idata section that names one import DLL.
    pe = bytearray(0x400)
    pe[0:2] = b"MZ"
    struct.pack_into("<I", pe, 0x3C, 0x80)
    pe[0x80:0x84] = b"PE\x00\x00"
    struct.pack_into("<H", pe, 0x84, 0x14C)  # IA-32
    struct.pack_into("<H", pe, 0x86, 1)  # one section
    struct.pack_into("<H", pe, 0x94, 0xE0)  # optional header size
    opt = 0x98
    struct.pack_into("<H", pe, opt, 0x10B)  # PE32
    dirs = opt + 96
    struct.pack_into("<II", pe, dirs + 8, 0x1000, 40)  # import directory RVA, size
    sec = opt + 0xE0
    pe[sec:sec + 8] = b".idata\x00\x00"
    struct.pack_into("<IIII", pe, sec + 8, 0x100, 0x1000, 0x200, 0x200)
    d = 0x200  # the import descriptor: its name RVA points at the DLL name below
    struct.pack_into("<I", pe, d + 12, 0x1100)
    name = b"KERNEL32.dll\x00"
    pe[0x300:0x300 + len(name)] = name
    summary = pe_summary(bytes(pe))
    if not summary or summary["machine"] != "0x14c" or summary["pe_class"] != "PE32":
        failures += 1
        print("pe header misread", summary)
    # Truncated input must not raise.
    if pe_summary(bytes(pe[:0x90])) is not None:
        failures += 1
        print("truncated PE accepted")
    if classify("x", b"PK\x03\x04rest") != "zip" or classify("x", b"MZxx") != "pe":
        failures += 1
        print("classification")
    print("self-test ok" if failures == 0 else "self-test FAILED")
    return 0 if failures == 0 else 1


def main(argv):
    if "--self-test" in argv:
        return self_test()
    if not argv or argv[0].startswith("--"):
        print(__doc__)
        return 2
    path = argv[0]
    result = inspect(path)
    text = json.dumps(result, indent=2, sort_keys=True)
    print(text)
    if "--out" in argv:
        with open(argv[argv.index("--out") + 1], "w") as f:
            f.write(text + "\n")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
