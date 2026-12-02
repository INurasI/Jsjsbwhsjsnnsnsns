#!/usr/bin/env python3
"""Structurally inspect Black Gator ACT/EVE links in a decoded Jade FileEntry stream.

This is a research probe, not an animation decoder/player. Its ACT layout and EVE
serialization follow the external Ray1Map Jade/TMNT serializer as a candidate
schema and should not be generalized without validating the game build.
"""
import argparse
import bisect
import collections
import json
import math
import statistics
import struct
from pathlib import Path

MAGIC = 0xEEFFC099
ROOTS = {
    "BlackGator": (0x04008BE2, "ACT_Enemy_BlackGator.gao"),
    "BlackGator_Rod": (0x04008C0D, "ACT_Enemy_BlackGator_Rod.gao"),
}


def read_records(path):
    data = Path(path).read_bytes()
    records = {}
    pos = 0
    while pos < len(data):
        if len(data) - pos < 12:
            raise ValueError(f"truncated FileEntry header at 0x{pos:x}")
        size, magic, key = struct.unpack_from("<III", data, pos)
        if magic != MAGIC or size > len(data) - pos - 12:
            raise ValueError(f"invalid FileEntry at 0x{pos:x}: size={size}, magic=0x{magic:08x}")
        # Some decoded resources repeat keys; match the scan's last-record-wins index.
        records[key] = data[pos + 12:pos + 12 + size]
        pos += 12 + size
    return records


def u16(data, pos):
    return struct.unpack_from("<H", data, pos)[0]


def u32(data, pos):
    return struct.unpack_from("<I", data, pos)[0]


def parse_list(data, pos=0, depth=0):
    """Parse candidate EVE_ListTracks, requiring caller to check exact record end."""
    if depth > 8:
        raise ValueError("TRS recursion exceeds 8")
    begin = pos
    ref = u32(data, pos)
    pos += 4
    if ref not in (0, 0xFFFFFFFF):
        pos = parse_list(data, pos, depth + 1)[0]
    count = u16(data, pos)
    pos += 2
    version = 0
    if count >= 0x8000:
        version = count
        count = u16(data, pos)
        pos += 2
    flags = u16(data, pos)
    pos += 2
    tracks = []
    for _ in range(count):
        start = pos
        track_flags = u16(data, pos)
        gizmo = u16(data, pos + 2)
        data_length = u32(data, pos + 4)
        pos += 8
        type_key = go_key = None
        if track_flags & 0x8000:
            if (track_flags & 0x3F00) == 0:
                type_key = u32(data, pos)
                pos += 4
        else:
            go_key = u32(data, pos)
            pos += 4
        event_count = u32(data, pos)
        pos += 4
        events = []
        previous = None
        for event_index in range(event_count):
            event_start = pos
            value_offset = None
            value_size = 0
            under_256 = bool(track_flags & 0x0200)
            frame_word = data[pos] if under_256 else u16(data, pos)
            pos += 1 if under_256 else 2
            ugly = bool(frame_word & 0x8000)
            if (track_flags & 0x0800) and event_index > 0:
                if data_length > 0 and (track_flags & 0x1000) and (track_flags & 0x2000) and previous and previous["ugly"]:
                    basic, event_type, other = 0, 2, 0
                else:
                    basic, event_type, other = previous["basic"], previous["type"], previous["other"]
            else:
                word = u32(data, pos) if version >= 0x8000 else u16(data, pos)
                pos += 4 if version >= 0x8000 else 2
                basic, event_type, other = word & 0x3F, (word >> 6) & 0x1F, word >> 11
            struct_size = previous["struct_size"] if previous else None
            interp = previous["interp"] if previous else None
            if event_type == 0:
                pass
            elif event_type == 2:  # EVE interpolation key
                if basic & 0x20:
                    pos += 4
                else:
                    if event_index == 0 or not (track_flags & 0x2000):
                        struct_size = u16(data, pos)
                        pos += 2
                    elif struct_size is not None and not (previous and previous["ugly"]):
                        struct_size >>= 1
                    if event_index == 0 or not (track_flags & 0x1000):
                        interp = u16(data, pos)
                        pos += 2
                    if interp is None:
                        raise ValueError("missing interpolation type")
                    t = interp
                    rotation = bool(t & 4 or t & 0x10)
                    translation = bool(t & 1 or t & 2)
                    if rotation and (t & 0x0780):
                        raise ValueError(f"unsupported compressed rotation 0x{t:04x}")
                    if translation and (t & 0xF800):
                        raise ValueError(f"unsupported compressed translation 0x{t:04x}")
                    value_bytes = {0: 4 if t & 0x10 else (68 if t & 4 else 0), 1: 12, 2: 24, 3: 36}[t & 3]
                    value_offset = pos
                    value_size = value_bytes
                    if not value_bytes and (rotation or translation):
                        raise ValueError(f"unhandled interpolation type 0x{t:04x}")
                    pos += value_bytes
                    consumed = pos - event_start
                    if (t & 8) and struct_size and consumed < struct_size:
                        time_count = u32(data, pos)
                        pos += 4 + max(time_count * 2 - 1, 0) * 4
            elif event_type == 1:  # EVE AI-function; node semantics are not decoded
                node_count = u32(data, pos)
                pos += 4 + node_count * 8  # fixed AI_Node base record only
            elif event_type == 4:
                pos += 24
            elif event_type in (8, 12, 16, 20, 24):
                pass
            else:
                raise ValueError(f"unknown EVE event type {event_type}")
            previous = {"basic": basic, "type": event_type, "other": other,
                        "ugly": ugly, "struct_size": struct_size, "interp": interp}
            events.append({"frames_word": frame_word, "basic_flags": basic,
                           "event_type": event_type, "other_flags": other,
                           "interpolation_type": interp, "value_offset": value_offset,
                           "value_size": value_size})
        tracks.append({"flags": track_flags, "gizmo": gizmo, "data_length": data_length,
                       "type_key": type_key, "go_key": go_key, "event_count": event_count,
                       "events": events, "offset": start, "bytes": pos - start})
        if pos > len(data):
            raise ValueError("parse exceeds record")
    return pos, {"ref": ref, "count": count, "flags": flags, "version": version,
                 "tracks": tracks, "offset": begin, "end": pos, "nested": depth}


def decode_compressed_quaternion10(word):
    """Decode the observed 10:10:10:2 smallest-three quaternion candidate.

    The upper two bits select the largest-magnitude component. The remaining
    three components are unsigned 10-bit values mapped to [-1/sqrt(2), +1/sqrt(2)];
    the selected component is reconstructed as positive sqrt(1 - sum(q*q)).
    The layout has strong sample-level identity and continuity checks, but still
    needs native playback validation before it can be considered game-compatible.
    """
    if not isinstance(word, int) or word < 0 or word > 0xFFFFFFFF:
        raise ValueError("compressed quaternion word must be an unsigned 32-bit integer")
    omitted = (word >> 30) & 0x3
    scale = 1.0 / math.sqrt(2.0)
    encoded = ((word >> 20) & 0x3FF, (word >> 10) & 0x3FF, word & 0x3FF)
    values = [value * (2.0 * scale / 1023.0) - scale for value in encoded]
    squared = sum(value * value for value in values)
    if squared > 1.0 + 1e-6:
        raise ValueError("compressed quaternion components exceed unit length")
    quat = []
    component = 0
    for index in range(4):
        if index == omitted:
            quat.append(math.sqrt(max(0.0, 1.0 - squared)))
        else:
            quat.append(values[component])
            component += 1
    length = math.sqrt(sum(value * value for value in quat))
    if not math.isfinite(length) or length < 1e-12:
        raise ValueError("compressed quaternion has invalid length")
    return tuple(value / length for value in quat)


def compare_candidate_vector_curves(gizmo_curve, actor_curve):
    """Compare two candidate float3 curves using frame accumulation + linear sampling.

    This reports numerical similarity only; the input curve labels do not assert
    that either raw gizmo is actually a bone or actor transform.
    """
    if not gizmo_curve or not actor_curve:
        return None
    start = max(gizmo_curve[0][0], actor_curve[0][0])
    end = min(gizmo_curve[-1][0], actor_curve[-1][0])
    actor_frames = [point[0] for point in actor_curve]
    samples = []
    sample_frames = []
    for frame, value in gizmo_curve:
        if not start <= frame <= end:
            continue
        right = bisect.bisect_right(actor_frames, frame)
        if right == 0:
            sampled = actor_curve[0][1]
        elif right >= len(actor_curve):
            sampled = actor_curve[-1][1]
        else:
            f0, v0 = actor_curve[right - 1]
            f1, v1 = actor_curve[right]
            fraction = (frame - f0) / (f1 - f0) if f1 > f0 else 1.0
            sampled = tuple(a + (b - a) * fraction for a, b in zip(v0, v1))
        sample_frames.append(frame)
        samples.append(tuple(a - b for a, b in zip(value, sampled)))
    if not samples:
        return None
    offset = tuple(statistics.mean(row[axis] for row in samples) for axis in range(3))
    centered = [tuple(row[axis] - offset[axis] for axis in range(3)) for row in samples]
    residual_rms = math.sqrt(statistics.mean(sum(value * value for value in row) for row in centered))
    return {
        "sample_count": len(samples),
        "overlap_frame_range": [sample_frames[0], sample_frames[-1]],
        "mean_offset": list(offset),
        "first_offset": list(samples[0]),
        "last_offset": list(samples[-1]),
        "max_centered_axis_deviation": [max(abs(row[axis]) for row in centered) for axis in range(3)],
        "residual_rms": residual_rms,
    }


def _candidate_root_translation_comparison(records, actions):
    gizmos = (0, 33, 0xFFFF)
    pairs = (("gizmo_0_vs_0xffff", 0, 0xFFFF),
             ("gizmo_33_vs_0xffff", 33, 0xFFFF),
             ("gizmo_0_vs_33", 0, 33))
    pair_results = {name: [] for name, _, _ in pairs}
    ambiguous = collections.Counter()
    rotation_stats = {gizmo: {"actions_with_keys": 0, "track_count": 0,
                              "key_count": 0, "near_identity_key_count": 0,
                              "maximum_angle_from_identity_degrees": 0.0}
                      for gizmo in gizmos}

    for action in actions:
        by_gizmo = {gizmo: [] for gizmo in gizmos}
        action_rotations = {gizmo: [] for gizmo in gizmos}
        seen_rotation_tracks = collections.Counter()
        list_keys = list(dict.fromkeys(int(value, 16) for value in action["track_list_refs"]))
        for list_key in list_keys:
            payload = records.get(list_key)
            if payload is None:
                continue
            _, parsed = parse_list(payload)
            for track in parsed["tracks"]:
                gizmo = track["gizmo"]
                if gizmo not in by_gizmo:
                    continue
                elapsed = 0
                points = []
                for event in track["events"]:
                    if event["event_type"] == 2 and event["interpolation_type"] == 1 \
                            and event["value_size"] == 12 and event["value_offset"] is not None:
                        vector = struct.unpack_from("<3f", payload, event["value_offset"])
                        if all(math.isfinite(value) for value in vector):
                            points.append((elapsed, vector))
                    elif event["event_type"] == 2 and event["interpolation_type"] == 0x4010 \
                            and event["value_size"] == 4 and event["value_offset"] is not None:
                        word = u32(payload, event["value_offset"])
                        try:
                            quaternion = decode_compressed_quaternion10(word)
                        except ValueError:
                            quaternion = None
                        if quaternion is not None:
                            angle = 2.0 * math.degrees(math.acos(min(1.0, abs(quaternion[3]))))
                            action_rotations[gizmo].append(angle)
                    elapsed += event["frames_word"] & 0x7FFF
                if points:
                    by_gizmo[gizmo].append(points)
                if track["events"] and any(
                        event["event_type"] == 2 and event["interpolation_type"] == 0x4010
                        and event["value_size"] == 4 for event in track["events"]):
                    seen_rotation_tracks[gizmo] += 1

        for gizmo in gizmos:
            angles = action_rotations[gizmo]
            if angles:
                stats = rotation_stats[gizmo]
                stats["actions_with_keys"] += 1
                stats["track_count"] += seen_rotation_tracks[gizmo]
                stats["key_count"] += len(angles)
                stats["near_identity_key_count"] += sum(angle < 1.0 for angle in angles)
                stats["maximum_angle_from_identity_degrees"] = max(
                    stats["maximum_angle_from_identity_degrees"], max(angles))

        for name, left_gizmo, right_gizmo in pairs:
            if len(by_gizmo[left_gizmo]) > 1 or len(by_gizmo[right_gizmo]) > 1:
                ambiguous[name] += 1
                continue
            if len(by_gizmo[left_gizmo]) != 1 or len(by_gizmo[right_gizmo]) != 1:
                continue
            comparison = compare_candidate_vector_curves(
                by_gizmo[left_gizmo][0], by_gizmo[right_gizmo][0])
            if comparison is not None:
                pair_results[name].append({"action_key": action["action_key"], **comparison})

    def summarize(comparisons, pair_ambiguous=0):
        residuals = [item["residual_rms"] for item in comparisons]
        offsets = [item["mean_offset"] for item in comparisons]
        return {
            "compared_action_count": len(comparisons),
            "ambiguous_action_count": pair_ambiguous,
            "median_residual_rms": statistics.median(residuals) if residuals else None,
            "mean_residual_rms": statistics.mean(residuals) if residuals else None,
            "residual_rms_below_0_2_count": sum(value < 0.2 for value in residuals),
            "residual_rms_below_0_5_count": sum(value < 0.5 for value in residuals),
            "median_mean_offset": [statistics.median(row[axis] for row in offsets)
                                   for axis in range(3)] if offsets else None,
            "per_action": comparisons,
        }

    primary = summarize(pair_results["gizmo_0_vs_0xffff"], ambiguous["gizmo_0_vs_0xffff"])
    primary["note"] = (
        "Candidate numerical comparisons only: float3 tracks at raw gizmos 0, 33 and 0xffff "
        "are compared after cumulative-frame interpretation and linear sampling. The raw gizmo "
        "IDs do not establish bone/actor semantics, hierarchy, or which channels should be applied."
    )
    primary["additional_candidate_pairs"] = {
        name: summarize(pair_results[name], ambiguous[name])
        for name in ("gizmo_33_vs_0xffff", "gizmo_0_vs_33")
    }
    primary["candidate_rotation_profiles"] = {
        str(gizmo): stats for gizmo, stats in rotation_stats.items()
    }
    primary["rotation_profile_note"] = (
        "Quaternion distance-to-identity is computed using the candidate 10:10:10:2 decode; "
        "near-identity means under 1 degree and is an encoding statistic, not a semantic mapping."
    )
    return primary


def build_report(records):
    output = {
        "source": "decoded TURTLES.BF resource-13 FileEntry stream",
        "interpretation": "EVE-style animation track lists resolved through ACT_ActionKit and ACT_Action references; structural parsing only, not animation playback",
        "schema_reference": "Ray1Map Jade/TMNT ACT_Action.cs, ACT_ActionKit.cs, EVE_ListTracks.cs, EVE_Track.cs, EVE_Event.cs at commit a619c0dcaa1ef139115e8af7015fc287c7844814",
        "method_notes": [
            "The observed action payload starts with a one-byte item count; all linked items examined here have count 1.",
            "The 50-byte item stride corresponds to the Montreal serializer's eight track-list keys plus trailing fields; this remains a schema comparison, not proof of the exact game build.",
            "The parser checks each referenced record is consumed exactly under these candidate field-size rules, including nested TRS serialization; exact-end agreement is internal consistency, not an independent engine validation.",
            "Type 0x4010 now has a candidate 10:10:10:2 smallest-three quaternion decode supported by the identity sentinel and key continuity; channel mapping, handedness, timebase, interpolation, and runtime playback remain unverified.",
            "Type 0x0001 values are still reported as candidate float3 translations; no animation is evaluated or played by this inspection tool.",
            "Gizmo values are preserved as raw u16s; their overlap with the separate 33-node skeleton index range is not proof of a joint/channel mapping.",
            "ActionItem transition arrays are checked against their nonzero TransitionPointer and the binary count/key/value layout; exact resource-record consumption supports the 50-byte item stride for this sample.",
            "No AI-function events were found in the 57 currently linked lists; the event parser retains an unvalidated eight-byte AI_Node skip branch for other candidates only.",
            "Only the two named ActionKit roots are traversed; unresolved file formats and runtime/reference behavior remain outside scope."
        ],
        "root_action_kits": []
    }
    for label, (kit_key, actor_name) in ROOTS.items():
        if kit_key not in records:
            raise ValueError(f"missing ActionKit 0x{kit_key:08x}")
        kit = records[kit_key]
        if len(kit) % 4:
            raise ValueError(f"ActionKit 0x{kit_key:08x} size is not a multiple of 4")
        action_keys = [u32(kit, i) for i in range(0, len(kit), 4)]
        actions, unresolved_actions, refs = [], [], []
        transition_count_histogram = collections.Counter()
        action_payload_sizes = collections.Counter()
        action_shape_refs = collections.Counter()
        for action_key in action_keys:
            if action_key in (0, 0xFFFFFFFF):
                continue
            if action_key not in records:
                unresolved_actions.append(action_key)
                continue
            action = records[action_key]
            item_count = action[0]
            if item_count != 1 or 2 + 50 * item_count > len(action):
                raise ValueError(f"Action 0x{action_key:08x} does not fit observed 50-byte item layout")
            action_payload_sizes[len(action)] += 1
            item_refs = []
            shape_refs = []
            transition_pointers = []
            for item in range(item_count):
                base = 2 + 50 * item
                for slot in range(8):
                    key = u32(action, base + slot * 4)
                    if key not in (0, 0xFFFFFFFF):
                        item_refs.append(key)
                        refs.append(key)
                shape_key = u32(action, base + 40)
                shape_refs.append(shape_key)
                action_shape_refs[shape_key] += 1
                transition_pointers.append(u32(action, base + 36))
            cursor = 2 + 50 * item_count
            transition_counts = []
            for item, transition_pointer in enumerate(transition_pointers):
                if transition_pointer == 0:
                    transition_counts.append(0)
                    transition_count_histogram[0] += 1
                    continue
                if cursor + 8 > len(action):
                    raise ValueError(f"Action 0x{action_key:08x} transition header is truncated")
                count, _gran = struct.unpack_from("<II", action, cursor)
                if count > 0x10000 or cursor + 8 + count * 8 > len(action):
                    raise ValueError(f"Action 0x{action_key:08x} transition count {count} exceeds record")
                transition_counts.append(count)
                transition_count_histogram[count] += 1
                cursor += 8 + count * 8  # binary BAS header, u32 keys, 4-byte transitions
            if cursor != len(action):
                raise ValueError(f"Action 0x{action_key:08x} has {len(action) - cursor} unexplained trailing bytes")
            actions.append({"action_key": f"0x{action_key:08x}", "action_items": item_count,
                            "payload_bytes": len(action),
                            "transitions_pointers": [f"0x{k:08x}" for k in transition_pointers],
                            "transition_counts": transition_counts,
                            "track_list_refs": [f"0x{k:08x}" for k in item_refs],
                            "shape_refs_raw": [f"0x{k:08x}" for k in shape_refs]})
        lists = []
        total_tracks = 0
        event_types = collections.Counter()
        interpolation_types = collections.Counter()
        all_frames = []
        aggregate_track_flags = collections.Counter()
        gizmo_sequences = collections.Counter()
        type1_vectors = collections.defaultdict(list)
        type4010_words = []
        type4010_selectors = collections.Counter()
        type4010_decode_errors = 0
        type4010_angles = []
        unique_refs = sorted(set(refs))
        for key in unique_refs:
            if key not in records:
                raise ValueError(f"unresolved candidate track-list key 0x{key:08x}")
            payload = records[key]
            end, parsed = parse_list(payload)
            if end != len(payload):
                raise ValueError(f"0x{key:08x}: parser ended at {end}, record size {len(payload)}")
            per_events = collections.Counter()
            per_interp = collections.Counter()
            per_track_flags = collections.Counter(t["flags"] for t in parsed["tracks"])
            gizmo_sequence = [t["gizmo"] for t in parsed["tracks"]]
            gizmo_sequences[tuple(gizmo_sequence)] += 1
            aggregate_track_flags.update(per_track_flags)
            frames = []
            for track in parsed["tracks"]:
                total_tracks += 1
                decoded_quats = []
                for event in track["events"]:
                    per_events[event["event_type"]] += 1
                    if event["interpolation_type"] is not None:
                        per_interp[event["interpolation_type"]] += 1
                    if (event["event_type"] == 2 and event["interpolation_type"] == 1
                            and event["value_size"] == 12 and not (event["basic_flags"] & 0x20)):
                        vector = struct.unpack_from("<3f", payload, event["value_offset"])
                        if all(math.isfinite(component) for component in vector):
                            type1_vectors[track["gizmo"]].append(vector)
                    if (event["event_type"] == 2 and event["interpolation_type"] == 0x4010
                            and event["value_size"] == 4):
                        word = u32(payload, event["value_offset"])
                        type4010_words.append(word)
                        type4010_selectors[(word >> 30) & 0x3] += 1
                        try:
                            decoded_quats.append(decode_compressed_quaternion10(word))
                        except ValueError:
                            type4010_decode_errors += 1
                            decoded_quats.append(None)
                    frames.append(event["frames_word"] & 0x7FFF)
                for q0, q1 in zip(decoded_quats, decoded_quats[1:]):
                    if q0 is not None and q1 is not None:
                        dot = abs(sum(a * b for a, b in zip(q0, q1)))
                        type4010_angles.append(2 * math.degrees(math.acos(min(1.0, dot))))
            event_types.update(per_events)
            interpolation_types.update(per_interp)
            all_frames.extend(frames)
            lists.append({
                "key": f"0x{key:08x}", "payload_bytes": len(payload),
                "embedded_trs_key": f"0x{parsed['ref']:08x}", "track_count": parsed["count"],
                "track_gizmo_sequence_raw": gizmo_sequence,
                "track_flags_counts": {f"0x{k:04x}": v for k, v in sorted(per_track_flags.items())},
                "event_count": sum(per_events.values()),
                "event_type_counts": {str(k): v for k, v in sorted(per_events.items())},
                "interpolation_type_counts": {f"0x{k:04x}": v for k, v in sorted(per_interp.items())},
                "frame_min": min(frames) if frames else None,
                "frame_max": max(frames) if frames else None
            })
        all_type1_vectors = [v for vectors in type1_vectors.values() for v in vectors]
        type1_vector_summary = {
            "note": "Candidate float3 payload summary for raw interpolation type 0x0001; serializer-based interpretation only.",
            "finite_vector_count": len(all_type1_vectors),
            "component_min": [min(v[i] for v in all_type1_vectors) for i in range(3)] if all_type1_vectors else None,
            "component_max": [max(v[i] for v in all_type1_vectors) for i in range(3)] if all_type1_vectors else None,
            "by_raw_gizmo_u16": {
                str(gizmo): {
                    "count": len(vectors),
                    "component_min": [min(v[i] for v in vectors) for i in range(3)],
                    "component_max": [max(v[i] for v in vectors) for i in range(3)]
                }
                for gizmo, vectors in sorted(type1_vectors.items())
            }
        }
        sorted_angles = sorted(type4010_angles)
        angle_count = len(sorted_angles)
        if angle_count:
            midpoint = (angle_count - 1) / 2
            median_angle = (sorted_angles[int(midpoint)] + sorted_angles[math.ceil(midpoint)]) / 2
            p90_angle = sorted_angles[int(0.9 * (angle_count - 1))]
        else:
            median_angle = p90_angle = None
        quaternion10_summary = {
            "status": "candidate decode; structurally parsed sample values all decode and adjacent keys are mostly continuous, but runtime playback is not yet verified",
            "layout": "top 2 bits select omitted largest-magnitude component; remaining 10-bit fields are ordered x/y/z and map linearly to [-1/sqrt(2), +1/sqrt(2)]",
            "word_count": len(type4010_words), "unique_words": len(set(type4010_words)),
            "largest_component_selector_counts": {str(k): v for k, v in sorted(type4010_selectors.items())},
            "decode_errors": type4010_decode_errors,
            "adjacent_valid_key_pairs": angle_count,
            "adjacent_rotation_degrees_median": median_angle,
            "adjacent_rotation_degrees_p90": p90_angle,
            "known_identity_word": "0xe0080200",
            "known_identity_decodes_approximately": [0.0007, 0.0007, 0.0007, 1.0],
            "caveat": "Strong encoding evidence is not proof of the game runtime's channel semantics, handedness, timebase, or blend rules."
        }
        output["root_action_kits"].append({
            "actor": actor_name, "root_label": label, "action_kit_key": f"0x{kit_key:08x}",
            "actionkit_entries": len(kit) // 4, "resolved_nonnull_actions": len(actions),
            "action_payload_size_counts": {str(k): v for k, v in sorted(action_payload_sizes.items())},
            "transition_array_count_counts": {str(k): v for k, v in sorted(transition_count_histogram.items())},
            "action_item_shape_ref_raw_counts": {f"0x{k:08x}": v for k, v in sorted(action_shape_refs.items())},
            "unresolved_actions": [f"0x{k:08x}" for k in unresolved_actions],
            "action_track_list_references": len(refs), "unique_resolved_track_lists": len(unique_refs),
            "track_list_records_parsed_exactly_to_end": len(lists),
            "aggregate_unique_list_tracks": total_tracks,
            "aggregate_track_flags_counts": {f"0x{k:04x}": v for k, v in sorted(aggregate_track_flags.items())},
            "gizmo_sequence_patterns": [
                {"records": n, "raw_u16_sequence": list(seq)}
                for seq, n in gizmo_sequences.most_common()
            ],
            "aggregate_event_count": sum(event_types.values()),
            "aggregate_event_type_counts": {str(k): v for k, v in sorted(event_types.items())},
            "aggregate_interpolation_type_counts": {f"0x{k:04x}": v for k, v in sorted(interpolation_types.items())},
            "type_0x0001_float3_candidate_summary": type1_vector_summary,
            "gizmo0_vs_actor_root_float3_curve_comparison": _candidate_root_translation_comparison(records, actions),
            "type_0x4010_quaternion10_candidate": quaternion10_summary,
            "frame_min": min(all_frames) if all_frames else None,
            "frame_max": max(all_frames) if all_frames else None,
            "actions": actions, "track_lists": lists
        })
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("decoded_stream", type=Path, help="raw decoded FileEntry stream, not the compressed BF block")
    parser.add_argument("--output", type=Path, default=Path("BlackGator_animation_tracks.json"))
    args = parser.parse_args()
    report = build_report(read_records(args.decoded_stream))
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {args.output}: " + ", ".join(
        f"{r['actor']} {r['unique_resolved_track_lists']} lists / {r['aggregate_event_count']} events"
        for r in report["root_action_kits"]))


if __name__ == "__main__":
    main()
