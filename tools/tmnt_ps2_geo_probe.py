#!/usr/bin/env python3
"""Bounded structural probe for the observed TMNT PS2 type-1 GEO payload.

This is a research aid, not a general Jade parser, VIF executor, or mesh decoder. The
header offset and 72-byte bone-record stride are hypotheses matching the
Black Gator sample and must be revalidated for other assets/versions.
Python 3.10+; standard library only.
"""
from __future__ import annotations

import argparse
import json
import math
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


def parse_vif_program(
    program: bytes,
    element_index: int,
    bounds_8f: tuple[float, ...] | None = None,
) -> dict[str, Any]:
    """Parse the VIF command/data stream assembled from one observed DMA program.

    This validates command framing and unpack input lengths; it does not apply
    unpacked words to VU memory or run a VU microprogram.
    """
    if len(program) % 4:
        raise ProbeError(f"element {element_index} assembled VIF stream is not 4-byte aligned")
    cursor = 0
    cycle_length = 1
    write_length = 1
    mask_word = 0
    opcode_counts: dict[str, int] = {}
    unpack_patterns: dict[tuple[Any, ...], dict[str, Any]] = {}
    candidate_position = {
        "vu_address": 0x53,
        "records": 0,
        "within_element_bounds": 0,
        "nonfinite_records": 0,
        "xyz_min": [float("inf")] * 3,
        "xyz_max": [float("-inf")] * 3,
    }

    def record(opcode: str) -> None:
        opcode_counts[opcode] = opcode_counts.get(opcode, 0) + 1

    while cursor < len(program):
        _need(program, cursor, 4, f"element {element_index} VIF code")
        word = _u32(program, cursor, f"element {element_index} VIF code")
        command = (word >> 24) & 0x7F
        number = (word >> 16) & 0xFF
        immediate = word & 0xFFFF
        cursor += 4

        if command == 0x00:
            record("NOP")
        elif command == 0x01:  # STCYCL
            cycle_length = immediate & 0xFF
            write_length = (immediate >> 8) & 0xFF
            record("STCYCL")
        elif command in (0x02, 0x03, 0x04, 0x05):
            record({0x02: "OFFSET", 0x03: "BASE", 0x04: "ITOP", 0x05: "STMOD"}[command])
        elif command in (0x06, 0x07):
            record({0x06: "MSKPATH3", 0x07: "MARK"}[command])
        elif command in (0x10, 0x11, 0x13, 0x14, 0x15, 0x17):
            record({0x10: "FLUSHE", 0x11: "FLUSH", 0x13: "FLUSHA", 0x14: "MSCAL", 0x15: "MSCALF", 0x17: "MSCNT"}[command])
        elif command == 0x20:  # STMASK has one following u32.
            mask_word = _u32(program, cursor, f"element {element_index} VIF STMASK data")
            cursor += 4
            record("STMASK")
        elif command in (0x30, 0x31):  # STROW / STCOL each carry four u32 values.
            _need(program, cursor, 16, f"element {element_index} VIF register data")
            cursor += 16
            record("STROW" if command == 0x30 else "STCOL")
        elif command in (0x50, 0x51):  # DIRECT / DIRECTHL carry immediate quadwords.
            direct_bytes = immediate * 16
            _need(program, cursor, direct_bytes, f"element {element_index} VIF DIRECT data")
            cursor += direct_bytes
            record("DIRECT" if command == 0x50 else "DIRECTHL")
        elif command == 0x4A:  # MPG copies 64-bit micro-instructions.
            micro_count = number or 256
            micro_bytes = micro_count * 8
            _need(program, cursor, micro_bytes, f"element {element_index} VIF MPG data")
            cursor += micro_bytes
            record("MPG")
        elif 0x60 <= command <= 0x7F:
            masked = bool(command & 0x10)
            vector_components = ((command >> 2) & 0x3) + 1
            format_code = command & 0x3
            if format_code == 0:
                component_bytes, format_name = 4, "32"
            elif format_code == 1:
                component_bytes, format_name = 2, "16"
            elif format_code == 2:
                component_bytes, format_name = 1, "8"
            else:
                if vector_components != 4:
                    raise ProbeError(f"element {element_index} has unsupported UNPACK 5-bit vector format")
                component_bytes, format_name = 2, "V4_5"
            count = number or 256
            cl = cycle_length or 256
            wl = write_length or 256
            vectors_with_input = count if wl <= cl else cl * (count // wl) + min(count % wl, cl)
            bytes_per_vector = 2 if format_code == 3 else vector_components * component_bytes
            if masked:
                if cl != wl:
                    raise ProbeError(f"element {element_index} masked UNPACK with unequal CL/WL is not implemented")
                input_bytes = 0
                for vector_index in range(count):
                    mask_column = min(vector_index % cl, 3)
                    used_components = set()
                    for output_component in range(4):
                        mask_mode = (mask_word >> (2 * (mask_column * 4 + output_component))) & 0x3
                        if mask_mode == 0 and (vector_components != 3 or output_component < 3):
                            used_components.add(output_component % vector_components)
                    if used_components:
                        input_bytes += 2 if format_code == 3 else len(used_components) * component_bytes
            else:
                input_bytes = vectors_with_input * bytes_per_vector
            data_start = cursor
            _need(program, cursor, input_bytes, f"element {element_index} UNPACK input")
            cursor = (cursor + input_bytes + 3) & ~3
            _need(program, data_start, cursor - data_start, f"element {element_index} UNPACK alignment")
            opcode = f"UNPACK_V{vector_components}_{format_name}" + ("_M" if masked else "")
            record(opcode)
            key = (opcode, count, immediate & 0x3FF, bool(immediate & 0x4000), bool(immediate & 0x8000), masked)
            item = unpack_patterns.setdefault(key, {
                "format": opcode,
                "count": count,
                "address": immediate & 0x3FF,
                "unsigned": bool(immediate & 0x4000),
                "top_relative": bool(immediate & 0x8000),
                "masked": masked,
                "commands": 0,
                "source_bytes": 0,
            })
            item["commands"] += 1
            item["source_bytes"] += input_bytes
            if opcode == "UNPACK_V4_32" and (immediate & 0x3FF) == candidate_position["vu_address"]:
                source = program[data_start:data_start + input_bytes]
                for vector in struct.iter_unpack("<4f", source):
                    xyz = vector[:3]
                    candidate_position["records"] += 1
                    if not all(math.isfinite(value) for value in xyz):
                        candidate_position["nonfinite_records"] += 1
                        continue
                    for axis, value in enumerate(xyz):
                        candidate_position["xyz_min"][axis] = min(candidate_position["xyz_min"][axis], value)
                        candidate_position["xyz_max"][axis] = max(candidate_position["xyz_max"][axis], value)
                    if bounds_8f is not None and all(
                        bounds_8f[axis] <= xyz[axis] <= bounds_8f[axis + 4] for axis in range(3)
                    ):
                        candidate_position["within_element_bounds"] += 1
        else:
            raise ProbeError(f"element {element_index} has unhandled VIF command 0x{command:02x} at 0x{cursor - 4:x}")

    position_summary = None
    if candidate_position["records"]:
        finite_records = candidate_position["records"] - candidate_position["nonfinite_records"]
        position_summary = {
            **candidate_position,
            "xyz_min": candidate_position["xyz_min"] if finite_records else None,
            "xyz_max": candidate_position["xyz_max"] if finite_records else None,
            "bbox_check_available": bounds_8f is not None,
            "bbox_violations": (
                candidate_position["records"] - candidate_position["within_element_bounds"]
                if bounds_8f is not None else None
            ),
        }

    return {
        "assembled_bytes": len(program),
        "consumed_bytes": cursor,
        "command_counts": opcode_counts,
        "unpack_patterns": list(unpack_patterns.values()),
        "raw_v4_32_address_0x53_candidate": position_summary,
    }


def parse_payload(raw: bytes, *, include_vif_program_data: bool = False) -> dict[str, Any]:
    data = unwrap_file_entry(raw)
    if len(data) < BONE_TABLE_OFFSET:
        raise ProbeError("payload is shorter than the observed GEO prefix and bone count")

    prefix_word = _u32(data, BONE_COUNT_OFFSET, "candidate pre-buffer count")
    primary_layout = False
    bone_count: int | None = None
    bone_table_end: int | None = None
    if prefix_word <= MAX_BONES:
        candidate_end = BONE_TABLE_OFFSET + prefix_word * BONE_RECORD_BYTES
        if candidate_end + 8 <= len(data):
            size_matches = _u32(data, candidate_end, "candidate element-data-buffer size") == len(data) - candidate_end
            marker_matches = _u32(data, candidate_end + 4, "candidate element-data marker") == ELEMENT_MARKER
            if size_matches and marker_matches:
                primary_layout = True
                bone_count = prefix_word
                bone_table_end = candidate_end

    if primary_layout:
        assert bone_count is not None and bone_table_end is not None
        declared_buffer_size = len(data) - bone_table_end
        element_data_offset = bone_table_end + 4
    else:
        if prefix_word <= MAX_BONES:
            candidate_end = BONE_TABLE_OFFSET + prefix_word * BONE_RECORD_BYTES
            if candidate_end + 8 <= len(data) and _u32(data, candidate_end + 4, "candidate element-data marker") == ELEMENT_MARKER:
                claimed_size = _u32(data, candidate_end, "candidate element-data-buffer size")
                raise ProbeError(
                    f"element-data-buffer size {claimed_size} does not match remaining bytes "
                    f"({len(data) - candidate_end})"
                )
        # Some small type-1 entries in this sample place the buffer-size word
        # directly in their short prefix; do not infer a bone table for them.
        alternate_offsets = []
        marker_offsets = []
        scan_end = min(0x40, len(data) - 8)
        for candidate_offset in range(BONE_TABLE_OFFSET, scan_end + 1, 4):
            if _u32(data, candidate_offset + 4, "alternate element-data marker") != ELEMENT_MARKER:
                continue
            marker_offsets.append(candidate_offset)
            if _u32(data, candidate_offset, "alternate buffer-size candidate") == len(data) - candidate_offset:
                alternate_offsets.append(candidate_offset)
        if len(alternate_offsets) != 1:
            if not alternate_offsets and len(marker_offsets) == 1:
                marker_offset = marker_offsets[0]
                claimed_size = _u32(data, marker_offset, "alternate buffer-size candidate")
                raise ProbeError(
                    f"element-data-buffer size {claimed_size} does not match remaining bytes "
                    f"({len(data) - marker_offset})"
                )
            if prefix_word > MAX_BONES:
                raise ProbeError(f"candidate pre-buffer count {prefix_word} exceeds safety limit and no unique alternate framing matched")
            raise ProbeError("no unique exact-size/element-marker framing matched the candidate GEO prefix")
        bone_table_end = alternate_offsets[0]
        declared_buffer_size = len(data) - bone_table_end
        element_data_offset = bone_table_end + 4

    cursor = element_data_offset + 4
    element_count = _count(data, cursor, MAX_ELEMENTS, "mesh element")
    cursor += 4
    elements: list[dict[str, Any]] = []

    for element_index in range(element_count):
        start = cursor
        _need(data, cursor, 40, f"element {element_index} bounds/counts")
        bounds = struct.unpack_from("<8f", data, cursor)
        if not all(math.isfinite(value) for value in bounds):
            raise ProbeError(f"element {element_index} has non-finite bound fields")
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
            ref_tag_count = 0
            ret_tag_count = 0
            end_tag_count = 0
            nonzero_ret_qwc_count = 0
            assembled_vif = bytearray()
            while cursor < program_end:
                _need(data, cursor, 16, f"element {element_index} DMA command")
                tag = struct.unpack_from("<Q", data, cursor)[0]
                qwc = tag & 0xFFFF
                tag_id = (tag >> 28) & 0x7
                address = (tag >> 32) & 0x7FFFFFFF
                extra_size = qwc * 16 if tag_id not in (0, 3, 4) else 0
                if extra_size > MAX_STREAM_BYTES:
                    raise ProbeError(f"DMA tag payload size {extra_size} exceeds safety limit")
                _need(data, cursor + 16, extra_size, f"element {element_index} DMA tag payload")
                if cursor + 16 + extra_size > program_end:
                    raise ProbeError(f"DMA tag payload exceeds declared program {program_index} end")
                inline_vif = data[cursor + 8:cursor + 16]
                extra_vif = data[cursor + 16:cursor + 16 + extra_size]
                cursor += 16 + extra_size
                command_count += 1
                assembled_vif.extend(inline_vif)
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
                    assembled_vif.extend(stream[byte_offset:byte_offset + requested])
                    total_refs += 1
                    ref_tag_count += 1
                elif tag_id == 1:  # CNT: inline quadwords then continue with the following command.
                    assembled_vif.extend(extra_vif)
                elif tag_id == 6:  # RET: serializer includes its QWC payload before returning.
                    ret_tag_count += 1
                    if qwc:
                        nonzero_ret_qwc_count += 1
                    assembled_vif.extend(extra_vif)
                elif tag_id == 7:  # END: inline quadwords are the final VIF bytes in this simple chain.
                    end_tag_count += 1
                    assembled_vif.extend(extra_vif)
                else:
                    raise ProbeError(f"unhandled or non-linear DMA tag ID {tag_id}; refusing to guess chain flow")
            if cursor != program_end:
                raise ProbeError(f"DMA program {program_index} command parsing crossed its declared end")
            vif_summary = parse_vif_program(bytes(assembled_vif), element_index, tuple(bounds))
            dma_summary = {
                "id": program_id,
                "bytes": program_size,
                "commands": command_count,
                "ref_tags": ref_tag_count,
                "ret_tags": ret_tag_count,
                "end_tags": end_tag_count,
                "ret_tags_with_nonzero_qwc": nonzero_ret_qwc_count,
                "vif_bytes": vif_summary["assembled_bytes"],
                "vif_commands_consumed": vif_summary["consumed_bytes"],
                "vif_command_counts": vif_summary["command_counts"],
                "unpack_patterns": vif_summary["unpack_patterns"],
                "raw_v4_32_address_0x53_candidate": vif_summary["raw_v4_32_address_0x53_candidate"],
            }
            if include_vif_program_data:
                dma_summary["_vif_program_data"] = bytes(assembled_vif)
            dma_summaries.append(dma_summary)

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
        "prebuffer_layout": "counted_72_byte_records" if primary_layout else "alternate_exact_size_marker_framing",
        "bone_count_candidate": bone_count,
        "uninterpreted_prefix_word_at_0x18": None if primary_layout else prefix_word,
        "bone_record_stride_candidate": BONE_RECORD_BYTES if primary_layout else None,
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
