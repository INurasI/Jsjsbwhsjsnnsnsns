#!/usr/bin/env python3
"""Decode observed TMNT PS2 GEO VIF batches into a conservative OBJ mesh.

This interprets VIF UNPACK writes into VU data memory and applies the Jade PS2
VU-output record layout used by Ray1Map's GEO_GaoVisu_PS2 implementation. It
still does not emulate the PS2 VU instruction set or infer materials/skin poses.
Only the observed DMA/VIF subset is accepted; input framing is validated by
 tmnt_ps2_geo_probe.py before any output is written.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
from pathlib import Path
from typing import Any

from tmnt_ps2_geo_probe import (
    BONE_RECORD_BYTES,
    BONE_TABLE_OFFSET,
    ProbeError,
    parse_payload,
    unwrap_file_entry,
)

VU_MEMORY_BYTES = 0x4000


def _u32(data: bytes, offset: int, what: str) -> int:
    if offset < 0 or offset + 4 > len(data):
        raise ProbeError(f"truncated {what} at 0x{offset:x}")
    return struct.unpack_from("<I", data, offset)[0]


def _source_value(data: bytes, offset: int, byte_width: int, unsigned: bool) -> int:
    raw = data[offset:offset + byte_width]
    if len(raw) != byte_width:
        raise ProbeError("UNPACK source read exceeded command data")
    return int.from_bytes(raw, "little", signed=(byte_width < 4 and not unsigned))


def execute_vif(program: bytes) -> tuple[list[bytearray], int]:
    """Apply supported VIF commands to a 16-KiB VIF1 memory image.

    The input GEO streams inspected so far use direct-mode UNPACKs. MSCNT only
    marks a batch boundary here: the game's microprogram itself is not present
    in the GEO payload, and no VU instruction execution is claimed.
    """
    memory = bytearray(VU_MEMORY_BYTES)
    cursor = 0
    cycle_length = 1
    write_length = 1
    mode = 0
    base = offset_reg = tops = 0
    double_buffer = False
    row = [0] * 4
    col = [0] * 4
    mask = 0
    snapshots: list[bytearray] = []
    pending_changes = False
    writes = 0

    def put_word(address: int, value: int) -> None:
        if address < 0 or address + 4 > len(memory):
            raise ProbeError(f"VIF write address 0x{address:x} exceeds VU memory")
        struct.pack_into("<I", memory, address, value & 0xFFFFFFFF)

    while cursor < len(program):
        if cursor + 4 > len(program):
            raise ProbeError("trailing partial VIF command")
        word = _u32(program, cursor, "VIF command")
        cursor += 4
        command = (word >> 24) & 0x7F
        number = (word >> 16) & 0xFF
        immediate = word & 0xFFFF

        if command == 0x00:  # NOP
            continue
        if command == 0x01:  # STCYCL
            cycle_length = immediate & 0xFF or 256
            write_length = (immediate >> 8) & 0xFF or 256
            continue
        if command == 0x02:  # OFFSET
            offset_reg = immediate & 0x3FF
            tops = base
            double_buffer = False
            continue
        if command == 0x03:  # BASE
            base = immediate & 0x3FF
            continue
        if command == 0x04:  # ITOP (not used in observed position layout)
            continue
        if command == 0x05:  # STMOD
            mode = immediate & 3
            continue
        if command == 0x06 or command == 0x07:  # MSKPATH3 / MARK
            continue
        if command == 0x20:  # STMASK
            mask = _u32(program, cursor, "STMASK payload")
            cursor += 4
            continue
        if command in (0x30, 0x31):  # STROW / STCOL
            if cursor + 16 > len(program):
                raise ProbeError("truncated VIF STROW/STCOL payload")
            values = list(struct.unpack_from("<4I", program, cursor))
            cursor += 16
            if command == 0x30:
                row = values
            else:
                col = values
            continue
        if command in (0x10, 0x11, 0x13, 0x14, 0x15, 0x17):
            if command in (0x14, 0x15, 0x17):
                # Ray1Map snapshots pending VU data before executing the next
                # MSCAL/F/CNT. The VU microprogram is not executed here.
                if pending_changes:
                    snapshots.append(memory.copy())
                    pending_changes = False
                if double_buffer:
                    tops, double_buffer = base, False
                else:
                    tops, double_buffer = base + offset_reg, True
            continue
        if command in (0x50, 0x51):  # DIRECT/DIRECTHL are not expected in GEO
            direct_bytes = immediate * 16
            cursor += direct_bytes
            if cursor > len(program):
                raise ProbeError("truncated VIF DIRECT payload")
            continue
        if command == 0x4A:  # MPG: no VU program is supported by this extractor
            micro_bytes = (number or 256) * 8
            cursor += micro_bytes
            if cursor > len(program):
                raise ProbeError("truncated VIF MPG payload")
            raise ProbeError("VIF MPG is outside this data-memory extractor's supported format")
        if not 0x60 <= command <= 0x7F:
            raise ProbeError(f"unsupported VIF opcode 0x{command:02x} at 0x{cursor - 4:x}")

        masked = bool(command & 0x10)
        components = ((command >> 2) & 3) + 1
        fmt = command & 3
        if fmt == 0:
            width = 4
        elif fmt == 1:
            width = 2
        elif fmt == 2:
            width = 1
        else:
            raise ProbeError("V4_5 UNPACK is not present in the observed GEO streams and is not decoded")
        count = number or 256
        cl, wl = cycle_length, write_length
        is_fill = cl < wl
        source_offset = 0
        target = (immediate & 0x3FF) + (tops if immediate & 0x8000 else 0)
        target_address = ((target << 4) & 0x3FF0)
        unsigned = bool(immediate & 0x4000)
        cl_cursor = 0
        written_this_command = 0

        for _vector_index in range(count):
            lane_cl = min(cl_cursor, 3)
            use_data = [False] * 4
            for lane in range(4):
                mask_mode = ((mask >> (lane_cl * 8 + lane * 2)) & 3) if masked else 0
                source_component = lane % components
                address = target_address + lane * 4
                if mask_mode == 0:
                    value = _source_value(program, cursor + source_offset + source_component * width, width, unsigned)
                    # VIF modes 0..3: direct, add ROW, add-and-update ROW, overwrite ROW.
                    if mode == 1:
                        value = (value + row[lane]) & 0xFFFFFFFF
                    elif mode == 2:
                        value = (value + row[lane]) & 0xFFFFFFFF
                        row[lane] = value
                    elif mode == 3:
                        row[lane] = value & 0xFFFFFFFF
                    put_word(address, value)
                    written_this_command += 1
                    if components == 1:
                        use_data[0] = True
                    elif components == 2:
                        use_data[lane % 2] = True
                    elif components == 3:
                        if lane < 3:
                            use_data[lane] = True
                    else:
                        use_data[lane] = True
                elif mask_mode == 1:
                    put_word(address, row[lane])
                elif mask_mode == 2:
                    put_word(address, col[lane_cl])
                # Mask mode 3 preserves the previous VU-memory word.
            used_bytes = sum(use_data) * width
            target_address += 16
            cl_cursor += 1
            if is_fill:
                if cl_cursor <= cl:
                    source_offset += used_bytes
                elif cl_cursor == wl:
                    cl_cursor = 0
            else:
                source_offset += used_bytes
                if cl_cursor >= wl:
                    target_address = (target_address + (cl - wl) * 16) & 0x3FF0
                    cl_cursor = 0

        input_bytes = (source_offset + 3) & ~3
        if cursor + input_bytes > len(program):
            raise ProbeError(f"UNPACK data exceeds VIF stream at 0x{cursor:x}")
        cursor += input_bytes
        writes += written_this_command
        pending_changes = True

    if pending_changes:
        snapshots.append(memory.copy())
    return snapshots, writes


def decode_vu_batches(
    memory: bytearray,
    *,
    dma_id: int,
    has_bones: bool,
    bone_palette: list[int] | None = None,
) -> list[dict[str, Any]]:
    """Read the Jade PS2 output staging layout from VU data memory."""
    if dma_id not in (-1, 0, 1, 2, 3):
        raise ProbeError(f"unsupported observed Jade PS2 DMA ID {dma_id}")
    slot_count = 40 if has_bones else 64
    gif_tag = struct.unpack_from("<Q", memory, 32)[0]
    nloop = gif_tag & 0x7FFF
    primitive_in_tag = bool((gif_tag >> 46) & 1)
    primitive_type = (gif_tag >> 47) & 7
    if nloop > slot_count:
        raise ProbeError(f"GIFtag NLOOP {nloop} exceeds the {slot_count}-slot VU record")
    offset = 48
    bone_indices = None
    bone_weights = None
    if has_bones:
        if bone_palette is None:
            raise ProbeError("skinned VU record needs its local bone palette")
        bone_indices = [struct.unpack_from("<4i", memory, offset + 16 * i) for i in range(slot_count)]
        offset += slot_count * 16
        bone_weights = [struct.unpack_from("<4f", memory, offset + 16 * i) for i in range(slot_count)]
        offset += slot_count * 16
    vertices = [struct.unpack_from("<4f", memory, offset + 16 * i) for i in range(slot_count)]
    offset += slot_count * 16
    uvs = None
    normals = None
    colors = None
    if dma_id == -1:
        # This variant has one opaque padded block before packed RGBA qwords.
        offset += slot_count * 16
    if dma_id in (0, 1, 3):
        uvs = [struct.unpack_from("<4i", memory, offset + 16 * i) for i in range(slot_count)]
        offset += slot_count * 16
    if dma_id in (1, 2):
        normals = [struct.unpack_from("<4i", memory, offset + 16 * i) for i in range(slot_count)]
        offset += slot_count * 16
    if dma_id in (-1, 0, 2):
        colors = [tuple(min(1.0, 2.0 * memory[offset + 16 * i + channel * 4] / 255.0)
                        for channel in range(4)) for i in range(slot_count)]
        offset += slot_count * 16
    elif dma_id == 3:
        offset += slot_count * 16
    if offset > len(memory):
        raise ProbeError("Jade VU record layout exceeds VU memory")

    decoded = []
    for i, vertex in enumerate(vertices[:nloop]):
        if not all(math.isfinite(v) for v in vertex):
            raise ProbeError(f"non-finite VU vertex at slot {i}")
        uv = None if uvs is None else (uvs[i][0] / 512.0, uvs[i][1] / 512.0)
        strip_flag = (uvs[i][2] if uvs is not None else normals[i][3] if normals is not None else (1 if i < 2 else 0))
        normal_raw = None if normals is None else tuple(float(x) for x in normals[i][:3])
        normal = None
        if normal_raw is not None:
            # The observed PS2 normal triplets are 8-bit signed values expanded
            # to int32; their lengths cluster tightly around 127.
            length = math.sqrt(sum(component * component for component in normal_raw))
            if length == 0 or length > 256:
                raise ProbeError(f"unexpected raw normal magnitude {length}")
            normal = tuple(component / length for component in normal_raw)
        influences = []
        if has_bones:
            assert bone_indices is not None and bone_weights is not None and bone_palette is not None
            total_weight = 0.0
            for raw_index, weight in zip(bone_indices[i][:3], bone_weights[i][:3]):
                if not math.isfinite(weight) or weight < -1e-6:
                    raise ProbeError(f"invalid bone weight {weight} at VU vertex {i}")
                if weight <= 1e-7:
                    continue
                if raw_index <= 0 or raw_index % 4:
                    raise ProbeError(f"invalid encoded bone palette offset {raw_index} at VU vertex {i}")
                palette_slot = raw_index // 4 - 1
                if palette_slot >= len(bone_palette):
                    raise ProbeError(f"bone palette slot {palette_slot} exceeds local palette length {len(bone_palette)}")
                influences.append({"palette_slot": palette_slot, "bone_id": bone_palette[palette_slot], "weight": weight})
                total_weight += weight
            if abs(total_weight - 1.0) > 0.01:
                raise ProbeError(f"bone weights sum to {total_weight:.6g}, expected approximately 1")
        decoded.append({
            "position": vertex[:3], "w": vertex[3], "uv": uv,
            "strip_flag": strip_flag, "normal_raw": normal_raw, "normal": normal,
            "color": None if colors is None else colors[i],
            "bone_influences": influences,
        })
    return [{
        "nloop": nloop, "vertices": decoded, "dma_id": dma_id, "has_bones": has_bones,
        "primitive_in_tag": primitive_in_tag, "primitive_type": primitive_type,
    }]


def triangles_from_batch(batch: dict[str, Any], vertex_start: int = 0) -> list[tuple[int, int, int]]:
    """Build source indices from an explicit GIF primitive or observed strip fallback."""
    vertices = batch["vertices"]
    topology = batch["primitive_type"] if batch["primitive_in_tag"] else 4
    if topology == 3:
        if len(vertices) % 3:
            raise ProbeError("GIF triangle-list vertex count is not divisible by three")
        return [
            (vertex_start + i, vertex_start + i + 1, vertex_start + i + 2)
            for i in range(0, len(vertices), 3)
        ]
    if topology == 4:
        triangles = []
        for i in range(2, len(vertices)):
            if vertices[i]["strip_flag"] != 0:
                continue
            first, second = (i - 1, i - 2) if i & 1 else (i - 2, i - 1)
            triangles.append((vertex_start + first, vertex_start + second, vertex_start + i))
        return triangles
    if topology == 5:
        return [
            (vertex_start, vertex_start + i - 1, vertex_start + i)
            for i in range(2, len(vertices))
            if vertices[i]["strip_flag"] == 0
        ]
    raise ProbeError(f"GIF primitive type {topology} is not a supported triangle topology")


def decode_geo(raw: bytes) -> dict[str, Any]:
    parsed = parse_payload(raw, include_vif_program_data=True)
    output_elements = []
    for element in parsed["elements"]:
        dma_programs = element["dma_programs"]
        if not dma_programs:
            raise ProbeError(f"element {element['index']} has no DMA program")
        if len(dma_programs) != 1:
            raise ProbeError(f"element {element['index']} has {len(dma_programs)} DMA programs; combine-path semantics are not implemented")
        dma = dma_programs[0]
        has_bones = len(element["bone_ids"]) >= 2
        snapshots, _write_count = execute_vif(dma["_vif_program_data"])
        if not snapshots:
            raise ProbeError(f"element {element['index']} has no VIF data-memory batch")
        batches = []
        for memory in snapshots:
            batches.extend(decode_vu_batches(
                memory,
                dma_id=dma["id"],
                has_bones=has_bones,
                bone_palette=element["bone_ids"] if has_bones else None,
            ))
        vertices: list[dict[str, Any]] = []
        triangles: list[tuple[int, int, int]] = []
        batch_summaries = []
        bounds = element["bounds_8f"]
        for batch in batches:
            batch_start = len(vertices)
            vertices.extend(batch["vertices"])
            for i, v in enumerate(batch["vertices"]):
                p = v["position"]
                if not all(bounds[a] - 1e-4 <= p[a] <= bounds[a + 4] + 1e-4 for a in range(3)):
                    raise ProbeError(f"element {element['index']} decoded vertex {i} falls outside stored bounds")
                if v["uv"] is not None and not all(math.isfinite(x) for x in v["uv"]):
                    raise ProbeError("non-finite UV in VU output")
            triangles.extend(triangles_from_batch(batch, batch_start))
            batch_summaries.append({
                "nloop": batch["nloop"], "vertex_start": batch_start,
                "vertices": len(batch["vertices"]),
                "primitive_in_tag": batch["primitive_in_tag"],
                "primitive_type": batch["primitive_type"],
            })
        output_elements.append({
            "index": element["index"],
            "bounds_8f": bounds,
            "local_bone_ids": element["bone_ids"],
            "dma_id": dma["id"],
            "has_bones": has_bones,
            "batch_summaries": batch_summaries,
            "vertices": vertices,
            "triangles": triangles,
            "triangles_count_field_unused": element["triangle_count_field"],
            "triangles_count_field_matches_strip": element["triangle_count_field"] == len(triangles),
        })
    payload = unwrap_file_entry(raw)
    bone_records = []
    bone_count = parsed.get("bone_count_candidate")
    if bone_count is not None:
        for bone_index in range(bone_count):
            record_offset = BONE_TABLE_OFFSET + bone_index * BONE_RECORD_BYTES
            stored_index = _u32(payload, record_offset, f"bone record {bone_index} index")
            matrix = struct.unpack_from("<16f", payload, record_offset + 4)
            type_flags = _u32(payload, record_offset + 68, f"bone record {bone_index} type flags")
            if not all(math.isfinite(value) for value in matrix):
                raise ProbeError(f"bone record {bone_index} has non-finite matrix values")
            bone_records.append({"record_index": bone_index, "stored_index": stored_index, "matrix16_raw": matrix, "type_flags": type_flags})
    return {"payload_bytes": parsed["payload_bytes"], "bone_records": bone_records, "elements": output_elements}


def write_obj(
    model: dict[str, Any],
    path: Path,
    *,
    duplicate_backfaces: bool = True,
    object_name: str | None = None,
) -> None:
    object_name = object_name or path.stem
    object_name = "".join(ch if ch.isalnum() or ch in "_-" else "_" for ch in object_name)
    lines = ["# Reconstructed TMNT PS2 GEO using observed Jade VIF/VU staging layout", "# One source triangle-strip face per strip step; reversed faces optionally duplicate backfaces."]
    vertex_base = 0
    uv_base = 0
    normal_base = 0
    for element in model["elements"]:
        lines.append(f"o {object_name}_element_{element['index']:02d}")
        for v in element["vertices"]:
            x, y, z = v["position"]
            lines.append(f"v {x:.9g} {y:.9g} {z:.9g}")
        has_uvs = bool(element["vertices"]) and element["vertices"][0]["uv"] is not None
        has_normals = bool(element["vertices"]) and element["vertices"][0]["normal"] is not None
        if has_uvs:
            for v in element["vertices"]:
                u, vv = v["uv"]
                lines.append(f"vt {u:.9g} {vv:.9g}")
        if has_normals:
            for v in element["vertices"]:
                nx, ny, nz = v["normal"]
                lines.append(f"vn {nx:.9g} {ny:.9g} {nz:.9g}")
        for a, b, c in element["triangles"]:
            ia, ib, ic = vertex_base + a + 1, vertex_base + b + 1, vertex_base + c + 1
            ta, tb, tc = uv_base + a + 1, uv_base + b + 1, uv_base + c + 1
            na, nb, nc = normal_base + a + 1, normal_base + b + 1, normal_base + c + 1
            if has_uvs and has_normals:
                lines.append(f"f {ia}/{ta}/{na} {ib}/{tb}/{nb} {ic}/{tc}/{nc}")
                if duplicate_backfaces:
                    lines.append(f"f {ia}/{ta}/{na} {ic}/{tc}/{nc} {ib}/{tb}/{nb}")
            elif has_uvs:
                lines.append(f"f {ia}/{ta} {ib}/{tb} {ic}/{tc}")
                if duplicate_backfaces:
                    lines.append(f"f {ia}/{ta} {ic}/{tc} {ib}/{tb}")
            elif has_normals:
                lines.append(f"f {ia}//{na} {ib}//{nb} {ic}//{nc}")
                if duplicate_backfaces:
                    lines.append(f"f {ia}//{na} {ic}//{nc} {ib}//{nb}")
            else:
                lines.append(f"f {ia} {ib} {ic}")
                if duplicate_backfaces:
                    lines.append(f"f {ia} {ic} {ib}")
        vertex_base += len(element["vertices"])
        if has_uvs:
            uv_base += len(element["vertices"])
        if has_normals:
            normal_base += len(element["vertices"])
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="raw type-1 GEO payload or exact 12-byte FileEntry wrapper")
    parser.add_argument("--obj", type=Path, required=True, help="output OBJ path")
    parser.add_argument("--report", type=Path, help="optional JSON summary path")
    parser.add_argument("--skinning-json", type=Path, help="optional sidecar with recovered per-vertex bone influences and raw bone matrices")
    parser.add_argument("--single-sided", action="store_true", help="do not add reversed backfaces")
    args = parser.parse_args()
    model = decode_geo(args.input.read_bytes())
    args.obj.parent.mkdir(parents=True, exist_ok=True)
    write_obj(model, args.obj, duplicate_backfaces=not args.single_sided, object_name=args.input.stem)
    if args.report:
        args.report.parent.mkdir(parents=True, exist_ok=True)
    summary = {
        "payload_bytes": model["payload_bytes"],
        "elements": [{
            "index": e["index"],
            "vertices": len(e["vertices"]),
            "strip_triangles": len(e["triangles"]),
            "obj_faces": len(e["triangles"]) * (1 if args.single_sided else 2),
            "batch_summaries": e["batch_summaries"],
            "bounds_8f": e["bounds_8f"],
            "local_bone_ids": e["local_bone_ids"],
            "dma_id": e["dma_id"],
            "has_bones": e["has_bones"],
            "triangles_count_field_unused": e["triangles_count_field_unused"],
            "triangles_count_field_matches_strip": e["triangles_count_field_matches_strip"],
        } for e in model["elements"]],
        "total_vertices": sum(len(e["vertices"]) for e in model["elements"]),
        "total_strip_triangles": sum(len(e["triangles"]) for e in model["elements"]),
        "note": "OBJ is reconstructed from VIF/VU staging records and strip restart flags; skinning poses/material textures are not included.",
    }
    if args.report:
        args.report.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    if args.skinning_json:
        args.skinning_json.parent.mkdir(parents=True, exist_ok=True)
        skinning = {
            "bone_table_records": model["bone_records"],
            "bone_record_matrix_semantics": "raw 16-float records; transform direction/hierarchy not inferred",
            "encoded_local_palette_index": "raw bone value / 4 - 1; raw 0 is unused when its weight is zero",
            "elements": [{
                "index": e["index"],
                "local_palette_global_bone_ids": e["local_bone_ids"],
                "vertex_influences": [v["bone_influences"] for v in e["vertices"]],
            } for e in model["elements"]],
        }
        args.skinning_json.write_text(json.dumps(skinning, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (ProbeError, OSError) as exc:
        raise SystemExit(f"error: {exc}")
