#!/usr/bin/env python3
"""Bounded structural probe for the observed TMNT PS2 type-1 GEO payload.

This is a research aid, not a general Jade parser or a mesh/VIF decoder. The
header offset and 72-byte bone-record stride are hypotheses matching the
Black Gator sample and must be revalidated for other assets/versions.
Python 3.10+; standard library only.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from pathlib import Path
from typing import Any

FILE_ENTRY_MAGIC = 0xEEFFC099
BONE_COUNT_OFFSET = 0x18
BONE_TABLE_OFFSET = BONE_COUNT_OFFSET + 4
BONE_RECORD_BYTES = 72
ELEMENT_MARKER = 0xF0CEFACE
ELEMENTS_END = 0xDEADBEEF
MAX_BONES = 4096
MAX_ELEMENTS = 65536
MAX_STREAMS_PER_ELEMENT = 4096
MAX_STREAM_BYTES = 64 * 1024 * 1024


class ProbeError(ValueError):
    """Input bytes do not satisfy the explicitly probed structure/bounds."""


def _need(data: bytes, offset: int, size: int, what: str) -> None:
    if offset < 0 or size < 0 or offset > len(data) or size > len(data) - offset:
        raise ProbeError(f"{what} at 0x{offset:x} ({size} bytes) exceeds payload ({len(data)} bytes)")


def _u32(data: bytes, offset: int, what: str) -> int:
    _need(data, offset, 4, what)
    return struct.unpack_from("<I", data, offset)[0]


def _i32(data: bytes, offset: int, what: str) -> int:
    _need(data, offset, 4, what)
    return struct.unpack_from("<i", data, offset)[0]


def _count(data: bytes, offset: int, limit: int, what: str) -> int:
    value = _u32(data, offset, what)
    if value > limit:
        raise ProbeError(f"{what} count {value} exceeds safety limit {limit}")
    return value


def unwrap_file_entry(raw: bytes) -> bytes:
    """Accept either the raw type-1 payload or an exact 12-byte BF wrapper."""
    if len(raw) >= 12 and _u32(raw, 4, "FileEntry magic") == FILE_ENTRY_MAGIC:
        payload_size = _u32(raw, 0, "FileEntry payload size")
        if payload_size != len(raw) - 12:
            raise ProbeError("FileEntry wrapper length does not exactly match the supplied bytes")
        return raw[12:]
    return raw


def parse_payload(raw: bytes) -> dict[str, Any]:
    data = unwrap_file_entry(raw)
    if len(data) < BONE_TABLE_OFFSET:
        raise ProbeError("payload is shorter than the observed GEO prefix and bone count")

    bone_count = _count(data, BONE_COUNT_OFFSET, MAX_BONES, "candidate bone table")
    bone_table_end = BONE_TABLE_OFFSET + bone_count * BONE_RECORD_BYTES
    _need(data, BONE_TABLE_OFFSET, bone_count * BONE_RECORD_BYTES, "candidate bone table")
    declared_buffer_size = _u32(data, bone_table_end, "candidate element-data-buffer size")
    if declared_buffer_size != len(data) - bone_table_end:
        raise ProbeError(
            f"element-data-buffer size {declared_buffer_size} does not match remaining bytes "
            f"({len(data) - bone_table_end})"
        )
    element_data_offset = bone_table_end + 4
    if _u32(data, element_data_offset, "element-data marker") != ELEMENT_MARKER:
        raise ProbeError(f"expected F0CEFACE marker at 0x{element_data_offset:x}")

    cursor = element_data_offset + 4
    element_count = _count(data, cursor, MAX_ELEMENTS, "mesh element")
    cursor += 4
    elements: list[dict[str, Any]] = []

    for element_index in range(element_count):
        start = cursor
        _need(data, cursor, 40, f"element {element_index} bounds/counts")
        bounds = struct.unpack_from("<8f", data, cursor)
        cursor += 32
        triangle_count = _u32(data, cursor, f"element {element_index} triangle/count field")
        local_bone_count = _count(data, cursor + 4, MAX_BONES, f"element {element_index} local bone")
        cursor += 8
        _need(data, cursor, local_bone_count, f"element {element_index} bone IDs")
        bone_ids = list(data[cursor:cursor + local_bone_count])
        cursor += local_bone_count

        vif_count = _count(data, cursor, MAX_STREAMS_PER_ELEMENT, f"element {element_index} VIF stream")
        cursor += 4
        vif_streams: dict[int, bytes] = {}
        vif_summaries = []
        for _ in range(vif_count):
            stream_id = _i32(data, cursor, f"element {element_index} VIF ID")
            stream_size = _u32(data, cursor + 4, f"element {element_index} VIF size")
            cursor += 8
            if stream_size > MAX_STREAM_BYTES:
                raise ProbeError(f"VIF stream size {stream_size} exceeds safety limit")
            if stream_id in vif_streams:
                raise ProbeError(f"duplicate VIF stream ID {stream_id} in element {element_index}")
            _need(data, cursor, stream_size, f"element {element_index} VIF bytes")
            vif_streams[stream_id] = data[cursor:cursor + stream_size]
            vif_summaries.append({"id": stream_id, "bytes": stream_size})
            cursor += stream_size

        dma_count = _count(data, cursor, MAX_STREAMS_PER_ELEMENT, f"element {element_index} DMA program")
        cursor += 4
        dma_summaries = []
        total_refs = 0
        for program_index in range(dma_count):
            program_id = _i32(data, cursor, f"element {element_index} DMA program ID")
            program_size = _u32(data, cursor + 4, f"element {element_index} DMA program size")
            cursor += 8
            if program_size > MAX_STREAM_BYTES:
                raise ProbeError(f"DMA program size {program_size} exceeds safety limit")
            _need(data, cursor, program_size, f"element {element_index} DMA program bytes")
            if program_size % 16:
                raise ProbeError(f"DMA program {program_index} size {program_size} is not a whole 16-byte command")
            program_end = cursor + program_size
            command_count = 0
            while cursor < program_end:
                tag = struct.unpack_from("<Q", data, cursor)[0]
                qwc = tag & 0xFFFF
                tag_id = (tag >> 28) & 0x7
                address = (tag >> 32) & 0x7FFFFFFF
                cursor += 16  # 8-byte DMA tag plus the observed 8-byte command payload.
                command_count += 1
                if tag_id == 3:  # REF: references bytes in a VIF data stream.
                    stream_id = (address >> 24) & 0xFF
                    byte_offset = address & 0xFFFFFF
                    stream = vif_streams.get(stream_id)
                    requested = qwc * 16
                    if stream is None:
                        raise ProbeError(f"DMA REF names absent VIF stream {stream_id} in element {element_index}")
                    if byte_offset > len(stream) or requested > len(stream) - byte_offset:
                        raise ProbeError(
                            f"DMA REF range [{byte_offset}, {byte_offset + requested}) exceeds VIF {stream_id} "
                            f"({len(stream)} bytes) in element {element_index}"
                        )
                    total_refs += 1
                elif tag_id == 6:  # RET, the only other tag observed in this sample.
                    if qwc != 0:
                        raise ProbeError(f"unexpected non-empty DMA RET in element {element_index}")
                else:
                    raise ProbeError(f"unhandled DMA tag ID {tag_id}; refusing to guess its layout")
            if cursor != program_end:
                raise ProbeError(f"DMA program {program_index} command parsing crossed its declared end")
            dma_summaries.append({"id": program_id, "bytes": program_size, "commands": command_count})

        elements.append({
            "index": element_index,
            "offset": start,
            "triangle_count_field": triangle_count,
            "bounds_8f": list(bounds),
            "bone_ids": bone_ids,
            "vif_streams": vif_summaries,
            "dma_programs": dma_summaries,
            "bounded_dma_refs": total_refs,
            "end_offset": cursor,
        })

    if _u32(data, cursor, "element-data end marker") != ELEMENTS_END:
        raise ProbeError(f"expected DEADBEEF end marker at 0x{cursor:x}")
    cursor += 4

    return {
        "payload_bytes": len(data),
        "bone_count_candidate": bone_count,
        "bone_record_stride_candidate": BONE_RECORD_BYTES,
        "candidate_buffer_size": declared_buffer_size,
        "candidate_buffer_size_offset": bone_table_end,
        "element_data_offset_candidate": element_data_offset,
        "element_count": element_count,
        "elements": elements,
        "deadbeef_offset": cursor - 4,
        "trailing_bytes_after_end_marker": len(data) - cursor,
        "scope": "bounded structure probe only; no VIF execution, vertex/index extraction, or rendering",
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("payload", type=Path, help="raw type-1 payload or exact 12-byte FileEntry wrapper")
    args = parser.parse_args(argv)
    try:
        result = parse_payload(args.payload.read_bytes())
    except (OSError, ProbeError) as error:
        print(f"probe failed: {error}", file=sys.stderr)
        return 2
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
