#!/usr/bin/env python3
"""Structure of one 32-bit PE file, for deciding how it was packed or wrapped. Counts, names and hashes only.

    measure_pe.py FILE [--out FILE]

Prints: machine, characteristics, image base, entry point RVA, the section table (names, sizes, flags), the
number of imported DLLs and names, the overlay size (bytes after the last section), and whether a few known
wrapper signatures occur. The entry point's first 16 bytes are written as a SHA-256 only, not as bytes.
Nothing in the output is a byte of the file's code or data.
"""
import argparse
import hashlib
import json
import os
import struct
import sys

SIGNATURES = {
    "0xC0DEC0DF (SteamStub-style header)": 0xC0DEC0DF,
    "0x0000CAFE (generic)": 0x0000CAFE,
}


def measure(path):
    data = open(path, "rb").read()
    out = {"file_bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    if data[:2] != b"MZ":
        out["error"] = "not an MZ file"
        return out
    e_lfanew = struct.unpack_from("<I", data, 0x3C)[0]
    if data[e_lfanew:e_lfanew + 4] != b"PE\0\0":
        out["error"] = "no PE header"
        return out
    machine, nsec, _, _, _, opt_size, characteristics = struct.unpack_from("<HHIIIHH", data, e_lfanew + 4)
    opt = e_lfanew + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    out["pe_magic"] = hex(magic)
    out["machine"] = hex(machine)
    out["characteristics"] = hex(characteristics)
    entry_rva, = struct.unpack_from("<I", data, opt + 16)
    image_base, = struct.unpack_from("<I", data, opt + 28)
    out["image_base"] = hex(image_base)
    out["entry_rva"] = hex(entry_rva)
    dd = opt + (96 if magic == 0x10B else 112)
    n_dd = struct.unpack_from("<I", data, dd - 4)[0]
    dirs = [struct.unpack_from("<II", data, dd + 8 * i) for i in range(min(n_dd, 16))]
    out["data_directories"] = {"import": dirs[1][0] != 0 if len(dirs) > 1 else False,
                               "resource": dirs[2][0] != 0 if len(dirs) > 2 else False,
                               "tls": dirs[9][0] != 0 if len(dirs) > 9 else False,
                               "reloc": dirs[5][0] != 0 if len(dirs) > 5 else False}
    sec_at = opt + opt_size
    sections = []
    last_end = 0
    for i in range(nsec):
        off = sec_at + 40 * i
        name = data[off:off + 8].rstrip(b"\0").decode("latin-1")
        vsize, va, rsize, rptr = struct.unpack_from("<IIII", data, off + 8)
        flags, = struct.unpack_from("<I", data, off + 36)
        sections.append({"name": name, "virtual_size": vsize, "virtual_address": hex(va), "raw_size": rsize,
                         "raw_pointer": hex(rptr), "flags": hex(flags),
                         "code": bool(flags & 0x20), "exec": bool(flags & 0x20000000),
                         "write": bool(flags & 0x80000000)})
        if rptr and rsize:
            last_end = max(last_end, rptr + rsize)
    out["sections"] = sections
    out["overlay_bytes"] = max(0, len(data) - last_end) if last_end else None
    ep_sec = next((s for s in sections if int(s["virtual_address"], 16) <= entry_rva <
                   int(s["virtual_address"], 16) + max(s["virtual_size"], s["raw_size"])), None)
    out["entry_section"] = ep_sec["name"] if ep_sec else None
    # the first 16 bytes at the entry, as a hash (no bytes are written)
    if ep_sec:
        raw_off = int(ep_sec["raw_pointer"], 16) + (entry_rva - int(ep_sec["virtual_address"], 16))
        out["entry_first16_sha256"] = hashlib.sha256(data[raw_off:raw_off + 16]).hexdigest()
    # imports: DLL count and name count, read from the import directory
    imports_dlls, imports_names = 0, 0
    if dirs and dirs[1][0]:
        def rva_to_off(rva):
            for s in sections:
                va = int(s["virtual_address"], 16)
                size = max(s["virtual_size"], s["raw_size"])
                if va <= rva < va + size:
                    return int(s["raw_pointer"], 16) + (rva - va)
            return None
        off = rva_to_off(dirs[1][0])
        while off is not None and off + 20 <= len(data):
            oft, _, _, name_rva, ft = struct.unpack_from("<IIIII", data, off)
            if not (oft or name_rva or ft):
                break
            imports_dlls += 1
            table = rva_to_off(oft or ft)
            while table is not None and table + 4 <= len(data):
                v, = struct.unpack_from("<I", data, table)
                if v == 0:
                    break
                imports_names += 1
                table += 4
            off += 20
    out["imports"] = {"dlls": imports_dlls, "entries": imports_names}
    # wrapper signatures, as little-endian 32-bit words, anywhere in the file (counts only)
    out["signatures"] = {}
    for label, word in SIGNATURES.items():
        needle = struct.pack("<I", word)
        out["signatures"][label] = data.count(needle)
    return out


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("file")
    ap.add_argument("--out", default="")
    args = ap.parse_args(argv)
    result = measure(args.file)
    text = json.dumps(result, indent=2, sort_keys=True) + "\n"
    if args.out:
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        open(args.out, "w").write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
