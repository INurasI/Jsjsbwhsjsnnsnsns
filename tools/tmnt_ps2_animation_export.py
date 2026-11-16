#!/usr/bin/env python3
"""Export candidate TMNT PS2 EVE clips as glTF animations on a bind-pose rig.

This is an offline reverse-engineering bridge, not an in-game runtime. It uses
structurally checked ACT/EVE links, a candidate smallest-three quaternion decode,
and an explicitly supplied frame rate. It preserves the raw IDs and source keys
in glTF extras so unverified mappings remain inspectable.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
from pathlib import Path
from typing import Any

from tmnt_ps2_animation_probe import (
    ROOTS,
    decode_compressed_quaternion10,
    parse_list,
    read_records,
    u32,
)
from tmnt_ps2_gltf_export import BinaryBuilder, _to_gltf_y_up_vector


class AnimationExportError(ValueError):
    pass


_SQRT_HALF = math.sqrt(0.5)
_Q_BASIS = (_SQRT_HALF, 0.0, 0.0, _SQRT_HALF)
_Q_BASIS_INVERSE = (-_SQRT_HALF, 0.0, 0.0, _SQRT_HALF)


def _quat_multiply(a: tuple[float, float, float, float],
                   b: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def source_quaternion_to_gltf(q: tuple[float, float, float, float]) -> list[float]:
    """Conjugate a source rotation into the Z-up to glTF Y-up basis."""
    converted = _quat_multiply(_quat_multiply(_Q_BASIS_INVERSE, q), _Q_BASIS)
    norm = math.sqrt(sum(value * value for value in converted))
    if not math.isfinite(norm) or norm < 1e-12:
        raise AnimationExportError("rotation quaternion has invalid length")
    return [value / norm for value in converted]


def _quat_from_column_matrix(m: list[list[float]]) -> list[float]:
    trace = m[0][0] + m[1][1] + m[2][2]
    if trace > 0.0:
        scale = math.sqrt(trace + 1.0) * 2.0
        q = [(m[2][1] - m[1][2]) / scale,
             (m[0][2] - m[2][0]) / scale,
             (m[1][0] - m[0][1]) / scale,
             scale / 4.0]
    elif m[0][0] > m[1][1] and m[0][0] > m[2][2]:
        scale = math.sqrt(max(0.0, 1.0 + m[0][0] - m[1][1] - m[2][2])) * 2.0
        q = [scale / 4.0, (m[0][1] + m[1][0]) / scale,
             (m[0][2] + m[2][0]) / scale, (m[2][1] - m[1][2]) / scale]
    elif m[1][1] > m[2][2]:
        scale = math.sqrt(max(0.0, 1.0 + m[1][1] - m[0][0] - m[2][2])) * 2.0
        q = [(m[0][1] + m[1][0]) / scale, scale / 4.0,
             (m[1][2] + m[2][1]) / scale, (m[0][2] - m[2][0]) / scale]
    else:
        scale = math.sqrt(max(0.0, 1.0 + m[2][2] - m[0][0] - m[1][1])) * 2.0
        q = [(m[0][2] + m[2][0]) / scale, (m[1][2] + m[2][1]) / scale,
             scale / 4.0, (m[1][0] - m[0][1]) / scale]
    length = math.sqrt(sum(value * value for value in q))
    if not math.isfinite(length) or length < 1e-12:
        raise AnimationExportError("bind matrix rotation cannot be decomposed")
    return [value / length for value in q]


def decompose_gltf_matrix(matrix: list[float]) -> tuple[list[float], list[float], list[float]]:
    """Convert a glTF column-major affine matrix into translation/rotation/scale."""
    if len(matrix) != 16 or not all(math.isfinite(float(x)) for x in matrix):
        raise AnimationExportError("bone node matrix must contain 16 finite values")
    rows = [[float(matrix[column * 4 + row]) for column in range(4)] for row in range(4)]
    columns = [[rows[row][column] for row in range(3)] for column in range(3)]
    scales = [math.sqrt(sum(value * value for value in column)) for column in columns]
    if any(not math.isfinite(scale) or scale < 1e-10 for scale in scales):
        raise AnimationExportError("bind matrix has a zero or invalid scale")
    rotation_matrix = [[columns[column][row] / scales[column] for column in range(3)]
                       for row in range(3)]
    # Refuse shear/non-orthogonal bases rather than silently changing a bind pose.
    for first in range(3):
        for second in range(first + 1, 3):
            dot = sum(rotation_matrix[row][first] * rotation_matrix[row][second]
                      for row in range(3))
            if abs(dot) > 1e-4:
                raise AnimationExportError("bind matrix contains unsupported shear")
    determinant = (
        rotation_matrix[0][0] * (rotation_matrix[1][1] * rotation_matrix[2][2] - rotation_matrix[1][2] * rotation_matrix[2][1])
        - rotation_matrix[0][1] * (rotation_matrix[1][0] * rotation_matrix[2][2] - rotation_matrix[1][2] * rotation_matrix[2][0])
        + rotation_matrix[0][2] * (rotation_matrix[1][0] * rotation_matrix[2][1] - rotation_matrix[1][1] * rotation_matrix[2][0])
    )
    if determinant < 0.0:
        scales[0] = -scales[0]
        for row in range(3):
            rotation_matrix[row][0] *= -1.0
    translation = [rows[row][3] for row in range(3)]
    return translation, _quat_from_column_matrix(rotation_matrix), scales


def attach_actor_motion_root(gltf: dict[str, Any], actor: str, root_node: int) -> int:
    """Add a transform parent for actor-level channels without parenting the skinned mesh."""
    scenes = gltf.get("scenes", [])
    selected_scene = int(gltf.get("scene", 0))
    nodes = gltf.get("nodes", [])
    if selected_scene < 0 or selected_scene >= len(scenes):
        raise AnimationExportError("base glTF has no valid selected scene")
    if root_node < 0 or root_node >= len(nodes):
        raise AnimationExportError("skeleton root node index is invalid")
    scene_roots = scenes[selected_scene].get("nodes", [])
    if root_node not in scene_roots:
        raise AnimationExportError("skeleton root is not a top-level node in the base scene")
    actor_node = len(nodes)
    nodes.append({"name": f"{actor}ActorMotionRoot", "children": [root_node]})
    # Keep skinned mesh nodes as scene roots: glTF validators/runtime skinning
    # treat parent transforms on skinned-mesh nodes specially.
    scenes[selected_scene]["nodes"] = [node for node in scene_roots if node != root_node] + [actor_node]
    return actor_node


def _append_accessor(builder: BinaryBuilder, values: list[float], component_type: int,
                     accessor_type: str, count: int, fmt: str) -> int:
    return builder.add_accessor(values, fmt, component_type, accessor_type, count)


def _get_list_refs(action: bytes) -> list[int]:
    if len(action) < 52:
        raise AnimationExportError("ACT_Action payload is shorter than its one-item header")
    item_count = action[0]
    if item_count == 0 or 2 + 50 * item_count > len(action):
        raise AnimationExportError("ACT_Action does not fit the observed 50-byte item layout")
    refs = []
    for item in range(item_count):
        base = 2 + 50 * item
        for slot in range(8):
            ref = u32(action, base + slot * 4)
            if ref not in (0, 0xFFFFFFFF):
                refs.append(ref)
    return refs


def _extract_channels(records: dict[int, bytes], action_key: int, fps: float,
                      joint_node_by_gizmo: dict[int, int], root_node: int,
                      actor_node: int) -> tuple[list[dict[str, Any]], list[int], int]:
    action = records[action_key]
    list_keys = _get_list_refs(action)
    channels: list[dict[str, Any]] = []
    channel_targets: set[tuple[int, str]] = set()
    max_frame = 0
    for list_key in list_keys:
        payload = records.get(list_key)
        if payload is None:
            raise AnimationExportError(f"action 0x{action_key:08x} references absent list 0x{list_key:08x}")
        end, parsed = parse_list(payload)
        if end != len(payload):
            raise AnimationExportError(f"track list 0x{list_key:08x} has unexplained trailing bytes")
        for track in parsed["tracks"]:
            gizmo = track["gizmo"]
            # 0xffff is a distinct actor/world-motion channel in the observed
            # records. Keep it separate from gizmo 33, which maps to the rig root.
            target_node = (actor_node if gizmo == 0xFFFF else
                           joint_node_by_gizmo.get(gizmo, root_node if gizmo == 33 else None))
            if target_node is None:
                continue
            elapsed_frames = 0
            rotations: list[float] = []
            rotation_times: list[float] = []
            translations: list[float] = []
            translation_times: list[float] = []
            for event in track["events"]:
                if event["event_type"] != 2:
                    raise AnimationExportError(f"unsupported event type {event['event_type']} in 0x{list_key:08x}")
                interpolation = event["interpolation_type"]
                offset = event["value_offset"]
                if interpolation == 0x4010:
                    if event["value_size"] != 4 or offset is None:
                        raise AnimationExportError("quaternion10 event has invalid payload size")
                    word = u32(payload, offset)
                    q = decode_compressed_quaternion10(word)
                    rotation_times.append(elapsed_frames / fps)
                    rotations.extend(source_quaternion_to_gltf(q))
                elif interpolation == 0x0001:
                    if event["value_size"] != 12 or offset is None:
                        raise AnimationExportError("float3 translation event has invalid payload size")
                    vector = struct.unpack_from("<3f", payload, offset)
                    if not all(math.isfinite(value) for value in vector):
                        raise AnimationExportError("translation event contains a non-finite value")
                    translation_times.append(elapsed_frames / fps)
                    translations.extend(_to_gltf_y_up_vector(list(vector)))
                else:
                    # Other event layouts have not been validated for this PS2 build.
                    raise AnimationExportError(f"unsupported interpolation type 0x{(interpolation or 0):04x}")
                elapsed_frames += event["frames_word"] & 0x7FFF
            max_frame = max(max_frame, elapsed_frames)
            for path_name, times, values, width in (
                ("rotation", rotation_times, rotations, 4),
                ("translation", translation_times, translations, 3),
            ):
                if not times:
                    continue
                if len(times) != len(set(times)) or any(b <= a for a, b in zip(times, times[1:])):
                    raise AnimationExportError(f"track 0x{gizmo:04x} has non-increasing {path_name} key times")
                target = (target_node, path_name)
                if target in channel_targets:
                    raise AnimationExportError(f"duplicate {path_name} channel for glTF node {target_node}")
                channel_targets.add(target)
                channels.append({"target_node": target_node, "path": path_name,
                                 "times": times, "values": values, "width": width,
                                 "source_gizmo": gizmo, "source_list": list_key})
    return channels, list_keys, max_frame


def export_animated_gltf(decoded_stream: Path, base_gltf_path: Path, out_path: Path,
                         fps: float = 30.0, actor: str = "BlackGator") -> tuple[int, int, Path]:
    if not math.isfinite(fps) or fps <= 0.0 or fps > 240.0:
        raise AnimationExportError("frame rate must be finite and in (0, 240]")
    if actor not in ROOTS:
        raise AnimationExportError(f"unknown actor {actor!r}; choose one of {', '.join(ROOTS)}")
    try:
        gltf = json.loads(base_gltf_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise AnimationExportError(f"cannot read base glTF: {exc}") from exc
    if not gltf.get("skins") or not gltf.get("nodes") or not gltf.get("buffers"):
        raise AnimationExportError("base glTF is missing a skin, nodes, or binary buffer")
    skin = gltf["skins"][0]
    joints = skin.get("joints", [])
    if len(joints) != 33:
        raise AnimationExportError("expected the recovered 33-node Black Gator skin")
    joint_node_by_gizmo = {index: int(node) for index, node in enumerate(joints)}
    root_node = int(skin.get("skeleton", 1))
    actor_node = attach_actor_motion_root(gltf, actor, root_node)
    for node_index in joints:
        node = gltf["nodes"][node_index]
        if "matrix" in node:
            translation, rotation, scale = decompose_gltf_matrix(node.pop("matrix"))
            node["translation"] = translation
            node["rotation"] = rotation
            node["scale"] = scale

    binary_source = base_gltf_path.parent / gltf["buffers"][0]["uri"]
    try:
        binary = bytearray(binary_source.read_bytes())
        records = read_records(decoded_stream)
    except OSError as exc:
        raise AnimationExportError(f"cannot read animation inputs: {exc}") from exc
    builder = BinaryBuilder()
    builder.data = binary
    builder.buffer_views = gltf.get("bufferViews", [])
    builder.accessors = gltf.get("accessors", [])
    animation_defs = []
    total_channels = 0
    # Each action kit must be exported only against its matching actor rig. In
    # particular, do not mix Black Gator and Black Gator Rod clips on one skin.
    for root_label, (kit_key, actor_name) in {actor: ROOTS[actor]}.items():
        kit = records.get(kit_key)
        if kit is None or len(kit) % 4:
            raise AnimationExportError(f"missing or malformed ActionKit 0x{kit_key:08x}")
        for action_key in dict.fromkeys(u32(kit, offset) for offset in range(0, len(kit), 4)):
            if action_key in (0, 0xFFFFFFFF):
                continue
            if action_key not in records:
                continue
            channels, list_keys, duration_frames = _extract_channels(
                records, action_key, fps, joint_node_by_gizmo, root_node, actor_node)
            if not channels:
                continue
            samplers = []
            gltf_channels = []
            for channel in channels:
                times = channel["times"]
                values = channel["values"]
                input_accessor = builder.add_accessor(times, "f", 5126, "SCALAR", len(times),
                                                      minimum=[min(times)], maximum=[max(times)])
                output_accessor = _append_accessor(builder, values, 5126,
                                                   "VEC4" if channel["width"] == 4 else "VEC3",
                                                   len(times), "f")
                sampler_index = len(samplers)
                samplers.append({"input": input_accessor, "output": output_accessor,
                                 "interpolation": "LINEAR"})
                gltf_channels.append({"sampler": sampler_index,
                                      "target": {"node": channel["target_node"],
                                                 "path": channel["path"]}})
            animation_defs.append({
                "name": f"{root_label}_Action_{action_key:08x}",
                "samplers": samplers,
                "channels": gltf_channels,
                "extras": {
                    "actor": actor_name,
                    "source_action_key": f"0x{action_key:08x}",
                    "source_track_list_keys": [f"0x{key:08x}" for key in list_keys],
                    "source_duration_frames": duration_frames,
                    "fps_assumption": fps,
                    "candidate_gizmo_mapping": "raw gizmo 0..32 maps by order to recovered 33 joints; gizmo 33 maps to the glTF skeleton root; 0xffff maps to a new actor-motion parent node",
                    "limitations": ["candidate quaternion decoding", "0xffff actor-root interpretation is a candidate",
                                    "frame durations treated as time deltas", "linear interpolation assumption",
                                    "not validated in TMNT runtime"]
                },
            })
            total_channels += len(channels)
    if not animation_defs:
        raise AnimationExportError("no supported action animations were found")
    gltf["animations"] = animation_defs
    gltf["asset"]["generator"] = "tmnt_ps2_gltf_export.py + tmnt_ps2_animation_export.py"
    gltf["asset"].setdefault("extras", {})["animation_status"] = "candidate EVE tracks; not yet runtime-validated"
    gltf["buffers"][0]["byteLength"] = len(builder.data)
    gltf["bufferViews"] = builder.buffer_views
    gltf["accessors"] = builder.accessors
    out_path.parent.mkdir(parents=True, exist_ok=True)
    binary_path = out_path.with_suffix(".bin")
    binary_path.write_bytes(builder.data)
    gltf["buffers"][0]["uri"] = binary_path.name
    out_path.write_text(json.dumps(gltf, indent=2) + "\n", encoding="utf-8")
    return len(animation_defs), total_channels, binary_path


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("decoded_stream", type=Path, help="decoded resource-13 FileEntry stream")
    parser.add_argument("base_gltf", type=Path, help="Black Gator bind-pose glTF with 33-node skin")
    parser.add_argument("--out", type=Path, required=True, help="output animated glTF")
    parser.add_argument("--fps", type=float, default=30.0,
                        help="assumed PS2 EVE frame rate for glTF seconds (default: 30, not established)")
    parser.add_argument("--actor", choices=sorted(ROOTS), default="BlackGator",
                        help="action kit to export onto the supplied matching rig (default: BlackGator)")
    args = parser.parse_args()
    try:
        clips, channels, binary = export_animated_gltf(
            args.decoded_stream, args.base_gltf, args.out, args.fps, args.actor)
    except (AnimationExportError, OSError, KeyError, TypeError, ValueError, struct.error) as exc:
        parser.error(str(exc))
    print(f"Wrote {args.out} and {binary}: {clips} candidate clips, {channels} channels at assumed {args.fps:g} FPS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
