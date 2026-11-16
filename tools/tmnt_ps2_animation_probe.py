#!/usr/bin/env python3
"""Structurally inspect Black Gator ACT/EVE links in a decoded Jade FileEntry stream.

This is a research probe, not an animation decoder/player. Its ACT layout and EVE
serialization follow the external Ray1Map Jade/TMNT serializer as a candidate
schema and should not be generalized without validating the game build.
"""
import argparse
import collections
import json
import math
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


def try_smallest_three_word(word):
    """Unvalidated diagnostic only: low 2-bit selector, then three signed 10-bit fields."""
    omitted = word & 0x3
    components = []
    for index in range(3):
        value = (word >> (2 + 10 * index)) & 0x3FF
        if value & 0x200:
            value -= 0x400
        components.append(value / (511 * math.sqrt(2)))
    squared = sum(value * value for value in components)
    if squared > 1:
        return None, squared
    quat = []
    component_index = 0
    for index in range(4):
        if index == omitted:
            quat.append(math.sqrt(max(0.0, 1 - squared)))
        else:
            quat.append(components[component_index])
            component_index += 1
    length = math.sqrt(sum(value * value for value in quat))
    return tuple(value / length for value in quat), squared


def build_report(records):
    output = {
        "source": "decoded TURTLES.BF resource-13 FileEntry stream",
        "interpretation": "EVE-style animation track lists resolved through ACT_ActionKit and ACT_Action references; structural parsing only, not animation playback",
        "schema_reference": "Ray1Map Jade/TMNT ACT_Action.cs, ACT_ActionKit.cs, EVE_ListTracks.cs, EVE_Track.cs, EVE_Event.cs at commit a619c0dcaa1ef139115e8af7015fc287c7844814",
        "method_notes": [
            "The observed action payload starts with a one-byte item count; all linked items examined here have count 1.",
            "The 50-byte item stride corresponds to the Montreal serializer's eight track-list keys plus trailing fields; this remains a schema comparison, not proof of the exact game build.",
            "The parser checks each referenced record is consumed exactly under these candidate field-size rules, including nested TRS serialization; exact-end agreement is internal consistency, not an independent engine validation.",
            "It records raw event/interpolation types and does not semantically decode/play animation values; serializer branches or interpolation encodings specific to this PS2 build may differ.",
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
        type4010_low_bits = collections.Counter()
        type4010_bad_norm = 0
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
                trial_quats = []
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
                        type4010_low_bits[word & 0x3] += 1
                        trial_quat, _ = try_smallest_three_word(word)
                        if trial_quat is None:
                            type4010_bad_norm += 1
                        trial_quats.append(trial_quat)
                    frames.append(event["frames_word"] & 0x7FFF)
                for q0, q1 in zip(trial_quats, trial_quats[1:]):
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
        sorted_trial_angles = sorted(type4010_angles)
        angle_count = len(sorted_trial_angles)
        if angle_count:
            midpoint = (angle_count - 1) / 2
            median_trial_angle = (sorted_trial_angles[int(midpoint)] + sorted_trial_angles[math.ceil(midpoint)]) / 2
            p90_trial_angle = sorted_trial_angles[int(0.9 * (angle_count - 1))]
        else:
            median_trial_angle = p90_trial_angle = None
        trial_4010_summary = {
            "status": "rejected as an unvalidated decode; retained only as a bit-pattern diagnostic",
            "assumption": "low 2-bit omitted-component selector; three signed 10-bit fields in bits 2..31 scaled by 1/(511*sqrt(2)); omitted component reconstructed positive",
            "word_count": len(type4010_words), "unique_words": len(set(type4010_words)),
            "low_2_bit_counts": {str(k): v for k, v in sorted(type4010_low_bits.items())},
            "words_with_candidate_component_norm_at_most_one": len(type4010_words) - type4010_bad_norm,
            "words_with_candidate_component_norm_over_one": type4010_bad_norm,
            "adjacent_valid_key_pairs": angle_count,
            "adjacent_trial_rotation_angle_degrees_median": median_trial_angle,
            "adjacent_trial_rotation_angle_degrees_p90": p90_trial_angle,
            "caveat": "Norm fit is not proof of quaternion encoding; large adjacent angles and unvalidated field layout make this decode unsuitable for animation output."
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
            "trial_0x4010_smallest_three_hypothesis": trial_4010_summary,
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
