#!/usr/bin/env python3
"""Read-only metadata reader for a verified-style BIG v37 layout.

This is not a universal Jade/TMNT archive decoder. TMNT PC's exact BF variant
must be confirmed against a locally supplied file. No extraction or
decompression is performed.
"""
from __future__ import annotations
import argparse
import csv
import hashlib
import json
import struct
import sys
from pathlib import Path
from typing import Any

MAGIC = b"BIG\x00"
HEADER_SIZE = 68
INDEX_ENTRY_SIZE = 8
METADATA_ENTRY_SIZE = 84
MAX_CAPACITY = 1_000_000
DEFAULT_LIMIT = 1000


def _u32(data: bytes, offset: int) -> int:
    return struct.unpack_from("<I", data, offset)[0]


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _name_field(record: bytes) -> tuple[str | None, str | None, str]:
    raw = record[20:84]
    nul = raw.find(b"\x00")
    if nul <= 0:
        return None, "name is empty or lacks NUL terminator", raw.hex()
    value = raw[:nul]
    if any(byte < 0x20 or byte > 0x7E for byte in value):
        return None, "name contains non-printable/non-ASCII bytes", raw.hex()
    return value.decode("ascii"), None, raw.hex()


def read_archive(path: Path, limit: int = DEFAULT_LIMIT) -> dict[str, Any]:
    if limit < 0:
        raise ValueError("limit must be >= 0")
    if not path.is_file():
        raise FileNotFoundError(path)

    size = path.stat().st_size
    report: dict[str, Any] = {
        "file": str(path),
        "size_bytes": size,
        "sha256": _sha256(path),
        "format": "unknown",
        "summary": {"status": "unrecognized", "entry_count": 0, "entries_reported": 0},
        "supported_for_entry_listing": False,
        "header": {},
        "entries": [],
        "diagnostics": [],
    }

    with path.open("rb") as stream:
        head = stream.read(HEADER_SIZE)
        report["header"]["hex"] = head.hex()
        if len(head) < HEADER_SIZE:
            report["summary"]["status"] = "truncated_header"
            report["diagnostics"].append(
                f"truncated header: need {HEADER_SIZE} bytes, got {len(head)}"
            )
            return report
        if head[:4] != MAGIC:
            report["summary"]["status"] = "unsupported_magic"
            report["diagnostics"].append(
                "unsupported magic; expected BIG\\x00 (BUG/other variants are not parsed)"
            )
            return report

        version = _u32(head, 4)
        entry_count = _u32(head, 8)
        capacity = _u32(head, 32)
        word_36 = _u32(head, 36)
        index_offset = _u32(head, 52)
        report["header"] = {
            "hex": head.hex(), "magic": "BIG\\x00", "version": version,
            "entry_count": entry_count, "capacity": capacity,
            "word_36": word_36, "index_offset": index_offset,
            "index_entry_size": INDEX_ENTRY_SIZE,
            "metadata_entry_size": METADATA_ENTRY_SIZE,
        }

        if version != 37:
            report["summary"]["status"] = "unsupported_version"
            report["diagnostics"].append(
                f"unsupported BIG version {version}; only observed v37 contract is parsed"
            )
            return report

        report["format"] = "BIG_v37_candidate"
        report["summary"].update({"status": "candidate", "entry_count": entry_count})
        fatal: list[str] = []
        if capacity > MAX_CAPACITY:
            fatal.append(f"capacity {capacity} exceeds safe limit {MAX_CAPACITY}")
        if entry_count > 0 and capacity == 0:
            fatal.append("non-empty index has zero capacity")
        if entry_count > capacity:
            fatal.append(f"entry_count {entry_count} exceeds capacity {capacity}")

        index_bytes = entry_count * INDEX_ENTRY_SIZE
        index_end = HEADER_SIZE + index_bytes
        metadata_base = HEADER_SIZE + capacity * INDEX_ENTRY_SIZE
        metadata_end = metadata_base + entry_count * METADATA_ENTRY_SIZE
        report["header"].update({
            "index_end": index_end,
            "metadata_base": metadata_base,
            "metadata_end": metadata_end,
        })
        if index_end > size:
            fatal.append(f"index ends at {index_end}, beyond file size {size}")
        if fatal:
            report["summary"]["status"] = "malformed_or_unsupported_layout"
            report["diagnostics"].extend(fatal)
            return report

        report["supported_for_entry_listing"] = True
        count_to_read = min(entry_count, limit)
        if count_to_read < entry_count:
            report["diagnostics"].append(
                f"entry output limited to {count_to_read} of {entry_count}; use --limit"
            )

        # Numeric entries begin at 68 for the observed v37 model. Metadata
        # is decoded only when both descriptor words match the documented layout.
        metadata_layout_ok = word_36 == 1 and index_offset == HEADER_SIZE
        if not metadata_layout_ok:
            report["diagnostics"].append(
                "metadata descriptor mismatch; numeric entries only, names omitted"
            )

        blocks: list[tuple[int, int, int]] = []
        seen_ids: set[int] = set()
        pending: list[dict[str, Any]] = []

        for index in range(count_to_read):
            stream.seek(HEADER_SIZE + index * INDEX_ENTRY_SIZE)
            raw_index = stream.read(INDEX_ENTRY_SIZE)
            if len(raw_index) != INDEX_ENTRY_SIZE:
                report["diagnostics"].append(f"index {index}: short read")
                break
            block_offset, resource_id = struct.unpack("<II", raw_index)
            entry: dict[str, Any] = {
                "index": index, "id": resource_id, "block_offset": block_offset,
                "payload_offset": None, "stored_size": None, "raw_size_meta": None,
                "metadata_words_04_10": None, "high_bit_set": None,
                "name": None, "name_raw_hex": None, "diagnostics": [],
            }
            if resource_id in seen_ids:
                entry["diagnostics"].append("duplicate resource ID")
            seen_ids.add(resource_id)

            if metadata_layout_ok and block_offset < metadata_end:
                entry["diagnostics"].append("block starts before end of metadata table")
            if block_offset + 4 > size:
                entry["diagnostics"].append("size prefix is outside file")
            else:
                stream.seek(block_offset)
                prefix = stream.read(4)
                if len(prefix) == 4:
                    stored_size = struct.unpack("<I", prefix)[0]
                    payload_offset = block_offset + 4
                    if stored_size > size - payload_offset:
                        entry["diagnostics"].append(
                            "stored payload range extends beyond end of file"
                        )
                    else:
                        entry["payload_offset"] = payload_offset
                        entry["stored_size"] = stored_size
                        blocks.append((block_offset, payload_offset + stored_size, index))
            pending.append(entry)

        blocks.sort()
        overlap_found = False
        for previous, current in zip(blocks, blocks[1:]):
            prev_start, prev_end, prev_index = previous
            cur_start, cur_end, cur_index = current
            if cur_start < prev_end:
                overlap_found = True
                report["diagnostics"].append(
                    f"overlapping blocks: entry {prev_index} [{prev_start},{prev_end}) "
                    f"and entry {cur_index} [{cur_start},{cur_end})"
                )

        blocks_overlap_metadata = any(
            block_start < metadata_end and block_end > metadata_base
            for block_start, block_end, _ in blocks
        )
        metadata_available = (
            metadata_layout_ok and metadata_end <= size
            and not overlap_found and not blocks_overlap_metadata
        )
        if metadata_layout_ok and metadata_end > size:
            report["diagnostics"].append(
                f"metadata table ends at {metadata_end}, beyond file size {size}; names omitted"
            )
        if metadata_layout_ok and overlap_found:
            report["diagnostics"].append("indexed blocks overlap; metadata is not decoded")
        if metadata_layout_ok and blocks_overlap_metadata:
            report["diagnostics"].append(
                "indexed block intersects metadata table; metadata is not decoded"
            )

        if metadata_available:
            for entry in pending:
                meta_offset = metadata_base + entry["index"] * METADATA_ENTRY_SIZE
                stream.seek(meta_offset)
                record = stream.read(METADATA_ENTRY_SIZE)
                if len(record) != METADATA_ENTRY_SIZE:
                    entry["diagnostics"].append("metadata record short read")
                    continue
                raw_size = _u32(record, 0)
                entry["raw_size_meta"] = raw_size & 0x7FFFFFFF
                entry["high_bit_set"] = bool(raw_size & 0x80000000)
                entry["metadata_words_04_10"] = [
                    _u32(record, 4), _u32(record, 8),
                    _u32(record, 12), _u32(record, 16),
                ]
                name, name_error, name_hex = _name_field(record)
                entry["name"] = name
                entry["name_raw_hex"] = name_hex
                if name_error:
                    entry["diagnostics"].append(name_error)
                if entry["stored_size"] is not None and (
                    entry["raw_size_meta"] != entry["stored_size"]
                ):
                    entry["diagnostics"].append(
                        "metadata raw size differs from stored block size"
                    )

        report["entries"] = pending
        report["summary"].update({
            "status": "parsed_candidate", "entries_reported": len(pending)
        })
        for entry in report["entries"]:
            if entry["diagnostics"]:
                report["diagnostics"].append(
                    f"entry {entry['index']}: " + "; ".join(entry["diagnostics"])
                )
    return report


def write_csv(report: dict[str, Any], output) -> None:
    fields = [
        "index", "id", "name", "block_offset", "payload_offset", "stored_size",
        "raw_size_meta", "metadata_words_04_10", "high_bit_set", "diagnostics",
    ]
    writer = csv.DictWriter(output, fieldnames=fields)
    writer.writeheader()
    for entry in report["entries"]:
        row = {key: entry.get(key) for key in fields}
        row["diagnostics"] = "; ".join(entry.get("diagnostics", []))
        writer.writerow(row)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bf_file", type=Path, help="local .bf file, e.g. turtles.bf")
    parser.add_argument("--limit", type=int, default=DEFAULT_LIMIT)
    parser.add_argument("--format", choices=("json", "csv"), default="json")
    parser.add_argument("--output", type=Path, help="output report path; stdout if omitted")
    args = parser.parse_args()
    try:
        report = read_archive(args.bf_file, args.limit)
    except (OSError, ValueError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    if args.format == "csv":
        if args.output:
            with args.output.open("w", newline="", encoding="utf-8") as stream:
                write_csv(report, stream)
        else:
            write_csv(report, sys.stdout)
    else:
        rendered = json.dumps(report, indent=2, ensure_ascii=False) + "\n"
        if args.output:
            args.output.write_text(rendered, encoding="utf-8")
        else:
            sys.stdout.write(rendered)

    if report["diagnostics"]:
        print(f"diagnostics: {len(report['diagnostics'])}", file=sys.stderr)
    return 0 if report["supported_for_entry_listing"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
