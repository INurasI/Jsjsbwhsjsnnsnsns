#!/usr/bin/env python3
"""Create a metadata-only inventory of a local TMNT (2007) PC installation.

This tool does not extract, modify, or upload game data. It records file names,
sizes and SHA-256 hashes, and reads basic PE metadata from candidate EXEs.
Python 3.9+; standard library only.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path
from typing import Any

ARCHIVES = {"turtles.bf", "sound.big", "sound.fat"}
EXECUTABLE_NAMES = {"tmnt.exe", "tmntgame.exe", "tmntlauncher.exe"}
MACHINE_NAMES = {
    0x014C: "x86",
    0x8664: "x86_64",
    0x01C0: "ARM",
    0x01C4: "ARMv7",
    0xAA64: "ARM64",
}


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def read_c_string(data: bytes, offset: int, limit: int = 512) -> str:
    if offset < 0 or offset >= len(data):
        return ""
    end = data.find(b"\0", offset, min(len(data), offset + limit))
    if end < 0:
        end = min(len(data), offset + limit)
    return data[offset:end].decode("ascii", errors="replace")


def parse_pe(path: Path) -> dict[str, Any]:
    data = path.read_bytes()
    if len(data) < 0x40 or data[:2] != b"MZ":
        return {"is_pe": False, "reason": "Missing DOS MZ header"}
    pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
    if pe_offset + 24 > len(data) or data[pe_offset:pe_offset + 4] != b"PE\0\0":
        return {"is_pe": False, "reason": "Missing or invalid PE signature"}

    coff = pe_offset + 4
    machine, section_count = struct.unpack_from("<HH", data, coff)
    optional_size = struct.unpack_from("<H", data, coff + 16)[0]
    optional = coff + 20
    if optional + optional_size > len(data) or optional_size < 2:
        return {"is_pe": False, "reason": "Truncated optional header"}

    magic = struct.unpack_from("<H", data, optional)[0]
    if magic == 0x10B:
        kind, directory_base, number_dirs_offset = "PE32", 96, 92
    elif magic == 0x20B:
        kind, directory_base, number_dirs_offset = "PE32+", 112, 108
    else:
        return {"is_pe": False, "reason": f"Unknown optional-header magic 0x{magic:04X}"}

    sections = []
    section_table = optional + optional_size
    for index in range(section_count):
        pos = section_table + index * 40
        if pos + 40 > len(data):
            break
        name = data[pos:pos + 8].split(b"\0", 1)[0].decode("ascii", errors="replace")
        virtual_size, virtual_address, raw_size, raw_pointer = struct.unpack_from("<IIII", data, pos + 8)
        sections.append({
            "name": name,
            "virtual_address": virtual_address,
            "virtual_size": virtual_size,
            "raw_size": raw_size,
            "raw_pointer": raw_pointer,
        })

    def rva_to_offset(rva: int) -> int | None:
        if rva < 0:
            return None
        for section in sections:
            start = section["virtual_address"]
            span = max(section["virtual_size"], section["raw_size"])
            if start <= rva < start + span:
                delta = rva - start
                if delta >= section["raw_size"]:
                    return None
                offset = section["raw_pointer"] + delta
                return offset if offset < len(data) else None
        # PE headers are mapped from RVA 0.
        return rva if rva < len(data) else None

    imports: list[str] = []
    try:
        number_dirs = struct.unpack_from("<I", data, optional + number_dirs_offset)[0]
        if number_dirs > 1 and optional_size >= directory_base + 16:
            import_rva, import_size = struct.unpack_from("<II", data, optional + directory_base + 8)
            import_offset = rva_to_offset(import_rva) if import_rva else None
            if import_offset is not None:
                max_descriptors = min(import_size // 20 if import_size else 4096, 4096)
                for index in range(max_descriptors):
                    pos = import_offset + index * 20
                    if pos + 20 > len(data):
                        break
                    fields = struct.unpack_from("<IIIII", data, pos)
                    if not any(fields):
                        break
                    name_offset = rva_to_offset(fields[3])
                    if name_offset is not None:
                        dll = read_c_string(data, name_offset)
                        if dll:
                            imports.append(dll)
    except (struct.error, IndexError):
        pass

    return {
        "is_pe": True,
        "machine_hex": f"0x{machine:04X}",
        "architecture": MACHINE_NAMES.get(machine, "unknown"),
        "optional_header": kind,
        "section_count": section_count,
        "sections": sections,
        "imported_dlls": sorted(set(imports), key=str.lower),
    }


def inventory(root: Path) -> dict[str, Any]:
    root = root.resolve()
    if not root.is_dir():
        raise NotADirectoryError(root)

    entries = []
    candidates = []
    for path in sorted((p for p in root.rglob("*") if p.is_file()), key=lambda p: str(p).lower()):
        rel = path.relative_to(root).as_posix()
        try:
            size = path.stat().st_size
        except OSError as exc:
            entries.append({"path": rel, "error": str(exc)})
            continue
        item: dict[str, Any] = {"path": rel, "size_bytes": size}
        lower_name = path.name.lower()
        is_archive = lower_name in ARCHIVES
        is_exe = path.suffix.lower() == ".exe" and (
            lower_name in EXECUTABLE_NAMES or "tmnt" in lower_name or "turtles" in lower_name
        )
        if is_archive or is_exe:
            try:
                item["sha256"] = sha256_file(path)
                if is_exe:
                    item["pe"] = parse_pe(path)
            except OSError as exc:
                item["metadata_error"] = str(exc)
            candidates.append(rel)
        entries.append(item)

    return {
        "schema_version": 1,
        "tool": "tmnt_inventory.py",
        "root_directory": str(root),
        "file_count": len(entries),
        "candidate_count": len(candidates),
        "candidate_files": candidates,
        "files": entries,
        "notes": [
            "Metadata only: no game data is extracted, modified, or uploaded.",
            "Archive formats are not inferred from file extensions.",
            "A PE architecture result describes the executable, not Android compatibility.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_directory", type=Path, help="Path to the local TMNT (2007) PC game folder")
    parser.add_argument("-o", "--output", type=Path, default=Path("tmnt-inventory.json"),
                        help="JSON output path (default: tmnt-inventory.json)")
    args = parser.parse_args()
    try:
        report = inventory(args.game_directory)
        args.output.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    except (OSError, NotADirectoryError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    print(f"Scanned {report['file_count']} files; found {report['candidate_count']} candidate files.")
    print(f"Report: {args.output.resolve()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
