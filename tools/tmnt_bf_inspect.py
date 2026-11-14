#!/usr/bin/env python3
"""
Metadata-only inspector for Ubisoft Jade BigFile (.bf) headers.

No game data is extracted or committed. The tool reads only the header
and reports what public specs predict, marking everything as verified/
probable/unknown per project rules.

Based on public docs:
- panzi/bgebf — Beyond Good and Evil BF layout (BIG\\0, 68-byte header,
  offset/filename/dirname tables) — BSD, extracted from bfbs.c via hcs64.
- RetingencyPlan/le_quickbms_script_compendium — sally_bf.bms: lists TMNT
  among Jade BigFile/Bug titles using BIG/BUG + tabs, entry_info_size 0x54.
  That list is not proof that TMNT PC uses the exact same offsets/compression,
  so this inspector does not assume it.

Usage:
  python tools/tmnt_bf_inspect.py /path/to/turtles.bf [--limit 64]
  python tools/tmnt_bf_inspect.py --help
"""
from __future__ import annotations
import argparse
import struct
import sys
from pathlib import Path
import hashlib

BGEBF_MAGIC = b"BIG\x00"
# bgebf.py header layout (little-endian, 68 bytes):
# 0: magic 4, 4:0x22, 8:file_count, 12:dir_count, 16:0, 20:?, 24:0xFFFFFFFF,
# 28:?, 32:offset_table_size, 36:1, 40:0x71003FF9, 44:file_count again,
# 48:dir_count again, 52:offset_table_offset (68), 56:0xFFFFFFFF, 60:0, 64:last_index
BGEBF_HEADER_SIZE = 68

def hexdump(data: bytes, limit: int = 256) -> str:
    out = []
    for i in range(0, min(len(data), limit), 16):
        chunk = data[i:i+16]
        hexs = " ".join(f"{b:02x}" for b in chunk)
        asc = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
        out.append(f"{i:08x}  {hexs:<48} |{asc}|")
    return "\n".join(out)

def inspect(path: Path, limit: int = 64) -> dict:
    data = path.read_bytes()
    size = len(data)
    sha = hashlib.sha256(data).hexdigest()[:16] + "…"
    res: dict = {
        "file": str(path),
        "size_bytes": size,
        "sha256_prefix": sha,
        "first_bytes_hex": data[:32].hex() if size else "",
        "first_bytes_ascii": "".join(chr(b) if 32 <= b < 127 else "." for b in data[:16]) if size else "",
    }

    # Raw header dump for manual triage (never commit game data)
    res["hexdump_head"] = hexdump(data, limit=min(limit*16, 512))

    # --- DarkArshyn BIG v37 check (PoP SoT GOG) — most precise published spec
    if size >= 12 and data[:4] == BGEBF_MAGIC:
        try:
            ver, entry_cnt = struct.unpack_from("<II", data, 4)
            if ver == 37:
                res["magic_match"] = "BIG v37 (DarkArshyn/OpenJade) — PoP SoT GOG verified layout"
                # Parse DarkArshyn table arithmetic
                capacity = struct.unpack_from("<I", data, 32)[0] if size >= 36 else None
                w36 = struct.unpack_from("<I", data, 36)[0] if size >= 40 else None
                idx_off = struct.unpack_from("<I", data, 52)[0] if size >= 56 else None
                res["big_v37"] = {
                    "version": ver,
                    "entry_count": entry_cnt,
                    "capacity_at_32": capacity,
                    "word_at_36_must_be_1": w36,
                    "index_offset_at_52_must_be_68": idx_off,
                    "note": "DarkArshyn: index at 68, each 8-byte (offset+ID), payload at block+4, metadata at 68+8*Capacity (84-byte records).",
                    "ref": "docs/DARKARSHYN_STUDY.md §3 + docs/formats/BIG.md",
                }
                if w36 != 1 or idx_off != 68:
                    res["big_v37_diag"] = "w36!=1 or idx_off!=68 — not pure BIG v37, treat as variant (TMNT may differ)"
            else:
                raise ValueError(f"version {ver} != 37")
        except Exception:
            pass  # fall through to BGEBF generic
        if "big_v37" not in res:
            # Fallback to generic BGEBF-style (Beyond Good and Evil) inspection
            res["magic_match"] = "BGEBF BIG\\x00 (panzi/bgebf) — probable Jade family"
            if size >= BGEBF_HEADER_SIZE:
                try:
                    fields = struct.unpack_from("<17I", data, 0)
                    res["bgebf_header_le"] = {
                        "magic": f"{data[0:4]!r}",
                        "field_0x04_always_0x22": f"0x{fields[1]:08x} (expected 0x00000022)" if fields[1]==0x22 else f"0x{fields[1]:08x} (UNEXPECTED)",
                        "file_count": fields[2],
                        "dir_count": fields[3],
                        "field_0x10_always_0": f"0x{fields[4]:08x}",
                        "field_0x18_always_FFFFFFFF": f"0x{fields[6]:08x}",
                        "offset_table_size": fields[8],
                        "field_0x24_always_1": f"0x{fields[9]:08x}",
                        "field_0x28_always_71003FF9": f"0x{fields[10]:08x}",
                        "file_count_again": fields[11],
                        "dir_count_again": fields[12],
                        "offset_table_offset": fields[13],
                        "last_index": fields[16],
                    }
                    if fields[2] == fields[11] and fields[3] == fields[12]:
                        res["bgebf_consistency"] = "file/dir counts repeat OK"
                    else:
                        res["bgebf_consistency"] = "file/dir repeat MISMATCH — not BGEBF layout or variant"
                    ot_size = fields[8]
                    ot_off = fields[13]
                    fn_off = ot_off + ot_size * 8
                    dn_off = fn_off + ot_size * 0x54
                    res["bgebf_predicted_offsets"] = {
                        "offset_table_offset": ot_off,
                        "filename_table_offset": fn_off,
                        "dirname_table_offset": dn_off,
                        "filename_entry_size": "0x54 (84)",
                        "offset_entry_size": "8",
                        "note": "Valid only if BGEBF layout; TMNT PC variant may differ (see sally_bf.bms BIG/BUG tab logic)",
                    }
                except struct.error as e:
                    res["bgebf_error"] = str(e)
            else:
                res["bgebf_note"] = f"File too small for 68-byte BGEBF header ({size} bytes)"
    else:
        res["magic_match"] = "No BIG\\x00 at 0 — may be BUG variant, encrypted, or different Jade build (see sally_bf.bms + DarkArshyn BIG v37)"
        if size >= 4 and data[:3] == b"BIG":
            res["hint"] = "Starts with BIG prefix but not BIG\\x00 — check sally_bf.bms bigfile_parameters logic (0x24/0x2a/0x2b) and DARKARSHYN_STUDY §3"

    # sally_bf.bms note: TMNT listed there under BIG/BUG group but script
    # uses tabbed tabs/file/folder trick — do not claim TMNT PC == BGEBF.
    res["evidence_level"] = "Public header patterns only; TMNT PC not verified locally — share this JSON + hexdump_head (no game data) for triage."
    res["references"] = [
        "panzi/bgebf — BSD, header spec via bfbs.c/hcs64 (https://github.com/panzi/bgebf)",
        "RetingencyPlan/le_quickbms_script_compendium/sally_bf.bms — lists TMNT under BIG/BUG Jade family (https://github.com/RetingencyPlan/le_quickbms_script_compendium/blob/master/sally_bf.bms)",
        "docs/RESEARCH_FINDINGS.md §4.1 — QuickBMS PS2 vs PC ambiguity",
    ]
    return res

def main() -> int:
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("bf_file", type=Path, nargs="?", help="Path to .bf file (e.g. turtles.bf) — metadata only")
    p.add_argument("--limit", type=int, default=64, help="Hexdump lines/bytes limit for header (default 64*16)")
    p.add_argument("--output", type=Path, default=None, help="Write JSON report to file (default: stdout)")
    args = p.parse_args()

    if args.bf_file is None:
        p.print_help()
        print("\nExample (local, no upload):\n  python tools/tmnt_bf_inspect.py /path/to/turtles.bf\n  python tools/tmnt_bf_inspect.py /path/to/turtles.bf --output /tmp/bf_head.json")
        return 0

    if not args.bf_file.is_file():
        print(f"error: not a file: {args.bf_file}", file=sys.stderr)
        return 2

    import json
    report = inspect(args.bf_file, limit=args.limit)
    out = json.dumps(report, indent=2, ensure_ascii=False) + "\n"
    if args.output:
        args.output.write_text(out, encoding="utf-8")
        print(f"Report: {args.output.resolve()}")
    else:
        print(out)
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
