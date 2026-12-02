#!/usr/bin/env python3
"""Run the verified PS2 GEO -> glTF conversion for one user-supplied decoded record.

This deliberately processes one selected FileEntry at a time. It does not scan an
ISO, execute PS2 code, package game assets, or claim that the output is a complete
animated character. Standard library only; generated proprietary-derived files
should stay outside the repository.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Any

FILEENTRY_MAGIC = 0xEEFFC099
MAX_STREAM_BYTES = 512 * 1024 * 1024
MAX_RECORD_BYTES = 128 * 1024 * 1024
REPO_ROOT = Path(__file__).resolve().parents[1]
GEO_EXPORTER = REPO_ROOT / "tools" / "tmnt_ps2_geo_export.py"
GLTF_EXPORTER = REPO_ROOT / "tools" / "tmnt_ps2_gltf_export.py"


def parse_fileentry_stream(data: bytes) -> dict[int, bytes]:
    """Index an exact decoded FileEntry stream; duplicate keys use last-record-wins."""
    if len(data) > MAX_STREAM_BYTES:
        raise ValueError(f"decoded stream exceeds {MAX_STREAM_BYTES} byte safety limit")
    records: dict[int, bytes] = {}
    pos = 0
    while pos < len(data):
        if len(data) - pos < 12:
            raise ValueError(f"truncated FileEntry header at offset 0x{pos:x}")
        size, magic, key = struct.unpack_from("<III", data, pos)
        if magic != FILEENTRY_MAGIC:
            raise ValueError(f"invalid FileEntry magic 0x{magic:08x} at offset 0x{pos:x}")
        if size > MAX_RECORD_BYTES or size > len(data) - pos - 12:
            raise ValueError(f"invalid FileEntry size {size} at offset 0x{pos:x}")
        records[key] = data[pos + 12:pos + 12 + size]
        pos += 12 + size
    return records


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def describe_output(path: Path, root: Path) -> dict[str, Any]:
    return {
        "path": str(path.relative_to(root)),
        "bytes": path.stat().st_size,
        "sha256": sha256_file(path),
    }


def normalize_skinning(decoded: dict[str, Any], template: dict[str, Any], skeleton: dict[str, Any]) -> dict[str, Any]:
    """Adapt freshly decoded influences to the independently checked exporter schema."""
    nodes = skeleton.get("parent_hierarchy", {}).get("nodes", [])
    mapping = template.get("bone_resource_mapping", {}).get("bone_id_to_resource", [])
    if len(nodes) != 33 or len(mapping) != 33:
        raise ValueError("expected the validated 33-bone Black Gator skeleton and mapping template")
    if [x.get("name") for x in mapping] != [x.get("name") for x in nodes]:
        raise ValueError("skeleton and skinning-template bone order/names differ")
    old_records = template.get("bone_table_records", [])
    new_records = decoded.get("bone_table_records", [])
    if len(old_records) != len(new_records) or len(new_records) != 33:
        raise ValueError("decoded GEO and validated template bone-table counts differ")
    for old, new in zip(old_records, new_records):
        a, b = old.get("matrix16_raw", []), new.get("matrix16_raw", [])
        if len(a) != 16 or len(b) != 16 or any(abs(float(x) - float(y)) > 1e-6 for x, y in zip(a, b)):
            raise ValueError("decoded GEO bind matrices differ from the validated template")

    elements = []
    for index, element in enumerate(decoded.get("elements", [])):
        influences = element.get("vertex_influences", [])
        local_ids = element.get("local_palette_global_bone_ids", [])
        vertices = []
        for row in influences:
            vertices.append([{
                "palette_slot": int(item["palette_slot"]),
                "bone_id": int(item["bone_id"]),
                "weight": float(item["weight"]),
            } for item in row])
        if not vertices or any(not row for row in vertices):
            raise ValueError(f"GEO element {index} has missing skinning influences")
        if any(item["bone_id"] not in range(33) for row in vertices for item in row):
            raise ValueError(f"GEO element {index} refers to an invalid bone ID")
        elements.append({"element_index": index, "local_palette_global_bone_ids": local_ids, "vertices": vertices})
    if len(elements) != 6:
        raise ValueError("expected six validated Black Gator GEO elements")
    return {
        **template,
        "source_geo_key": decoded.get("source_geo_key"),
        "bone_table_records": new_records,
        "elements": elements,
    }


def run(source: Path, key: int, skeleton: Path, skin_template: Path, out_dir: Path, stem: str,
        raw_geo_out: Path | None = None) -> dict[str, Any]:
    source = source.resolve()
    skeleton = skeleton.resolve()
    skin_template = skin_template.resolve()
    out_dir = out_dir.resolve()
    raw_geo_out = raw_geo_out.resolve() if raw_geo_out is not None else None
    if out_dir == REPO_ROOT or REPO_ROOT in out_dir.parents:
        raise ValueError("--out-dir must be outside the repository to keep game-derived assets out of Git")
    if raw_geo_out is not None and (raw_geo_out == REPO_ROOT or REPO_ROOT in raw_geo_out.parents):
        raise ValueError("--raw-geo-out must be outside the repository")
    if not source.is_file() or not skeleton.is_file() or not skin_template.is_file():
        raise ValueError("decoded stream, skeleton JSON and validated skinning template must be existing files")
    if not stem or any(ch not in "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-" for ch in stem):
        raise ValueError("stem may contain only ASCII letters, digits, underscore and hyphen")
    stream_bytes = source.stat().st_size
    if stream_bytes > MAX_STREAM_BYTES:
        raise ValueError(f"decoded stream exceeds {MAX_STREAM_BYTES} byte safety limit")
    records = parse_fileentry_stream(source.read_bytes())
    if key not in records:
        raise ValueError(f"FileEntry key 0x{key:08x} not found in decoded stream")
    payload = records[key]
    if not payload:
        raise ValueError(f"FileEntry key 0x{key:08x} has an empty payload")
    if raw_geo_out is not None:
        raw_geo_out.parent.mkdir(parents=True, exist_ok=True)
        temporary_geo = raw_geo_out.with_suffix(raw_geo_out.suffix + ".tmp")
        temporary_geo.write_bytes(payload)
        temporary_geo.replace(raw_geo_out)

    out_dir.mkdir(parents=True, exist_ok=True)
    obj_path = out_dir / f"{stem}.obj"
    geo_report_path = out_dir / f"{stem}_geo.json"
    skinning_path = out_dir / f"{stem}_skinning.json"
    gltf_path = out_dir / f"{stem}.gltf"
    manifest_path = out_dir / f"{stem}_manifest.json"

    with tempfile.TemporaryDirectory(prefix="tmnt-ps2-geo-") as temp:
        raw_path = Path(temp) / "BlackGator.geo"
        raw_path.write_bytes(payload)
        decoded_skin_path = Path(temp) / "decoded_skinning.json"
        subprocess.run([
            sys.executable, str(GEO_EXPORTER), str(raw_path),
            "--obj", str(obj_path), "--report", str(geo_report_path),
            "--skinning-json", str(decoded_skin_path),
        ], cwd=REPO_ROOT, check=True, stdout=subprocess.DEVNULL)
        decoded_skin = json.loads(decoded_skin_path.read_text(encoding="utf-8"))

    skeleton_data = json.loads(skeleton.read_text(encoding="utf-8"))
    template = json.loads(skin_template.read_text(encoding="utf-8"))
    normalized_skin = normalize_skinning(decoded_skin, template, skeleton_data)
    normalized_skin["source_geo_key"] = f"0x{key:08x}"
    skinning_path.write_text(json.dumps(normalized_skin, indent=2) + "\n", encoding="utf-8")
    subprocess.run([
        sys.executable, str(GLTF_EXPORTER), str(obj_path), str(skinning_path),
        str(skeleton), "--out", str(gltf_path),
    ], cwd=REPO_ROOT, check=True)

    geo_report = json.loads(geo_report_path.read_text(encoding="utf-8"))
    gltf = json.loads(gltf_path.read_text(encoding="utf-8"))
    buffers = gltf.get("buffers", [])
    if not buffers:
        raise ValueError("generated glTF contains no binary buffers")
    buffer_paths = [out_dir / str(item["uri"]) for item in buffers]
    missing_buffers = [str(path) for path in buffer_paths if not path.is_file()]
    if missing_buffers:
        raise ValueError("generated glTF references missing buffers: " + ", ".join(missing_buffers))

    outputs = [obj_path, geo_report_path, skinning_path, gltf_path, *buffer_paths]
    manifest = {
        "workflow": "single-record TMNT PS2 GEO -> bind-pose glTF; no runtime game port",
        "source": {
            "decoded_fileentry_stream": source.name,
            "stream_bytes": stream_bytes,
            "stream_sha256": sha256_file(source),
            "record_key": f"0x{key:08x}",
            "payload_bytes": len(payload),
            "payload_sha256": hashlib.sha256(payload).hexdigest(),
        },
        "raw_geo_copy": None if raw_geo_out is None else {
            "filename": raw_geo_out.name,
            "bytes": len(payload),
            "sha256": hashlib.sha256(payload).hexdigest(),
        },
        "skeleton_json": {
            "path": skeleton.name,
            "sha256": sha256_file(skeleton),
        },
        "geometry_summary": {
            "elements": len(geo_report.get("elements", [])),
            "vertices": geo_report.get("total_vertices"),
            "strip_triangles": geo_report.get("total_strip_triangles"),
            "bone_count_candidate": geo_report.get("bone_count_candidate"),
        },
        "gltf": {
            "asset_version": gltf.get("asset", {}).get("version"),
            "node_count": len(gltf.get("nodes", [])),
            "joint_count": len(gltf.get("skins", [{}])[0].get("joints", [])) if gltf.get("skins") else 0,
            "animation_count": len(gltf.get("animations", [])),
        },
        "outputs": [describe_output(path, out_dir) for path in outputs],
        "limitations": [
            "The GEO subset is structurally decoded using the observed PS2 sample schema; other assets need independent validation.",
            "The glTF represents bind pose only; PS2 EVE animation, textures/materials, level scripts, collision and audio are not included.",
            "Keep all generated game-derived assets outside Git and use only files from your own lawful game image.",
        ],
    }
    temporary_manifest = manifest_path.with_suffix(manifest_path.suffix + ".tmp")
    temporary_manifest.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    temporary_manifest.replace(manifest_path)
    return manifest


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("decoded_stream", type=Path, help="decoded FileEntry stream, not the compressed ISO block")
    parser.add_argument("--key", required=True, type=lambda x: int(x, 0), help="exact GEO FileEntry key, e.g. 0x8100020f")
    parser.add_argument("--skeleton", required=True, type=Path, help="validated skeleton sidecar JSON")
    parser.add_argument("--skinning-template", required=True, type=Path,
                        help="validated Black Gator skinning sidecar JSON used to check bone mapping/bind matrices")
    parser.add_argument("--out-dir", required=True, type=Path, help="external output directory; do not commit generated assets")
    parser.add_argument("--raw-geo-out", type=Path,
                        help="optionally save the selected raw GEO payload for the Android native importer")
    parser.add_argument("--stem", default="tmnt_character", help="output basename")
    args = parser.parse_args()
    try:
        report = run(args.decoded_stream, args.key, args.skeleton, args.skinning_template,
                    args.out_dir, args.stem, args.raw_geo_out)
    except (OSError, ValueError, subprocess.CalledProcessError, json.JSONDecodeError) as exc:
        print(f"asset workflow failed: {exc}", file=sys.stderr)
        return 2
    summary = report["geometry_summary"]
    print(f"Verified asset conversion: {summary['vertices']} vertices, "
          f"{summary['strip_triangles']} strip triangles, "
          f"{report['gltf']['joint_count']} joints, "
          f"{report['gltf']['animation_count']} animations (bind pose only).")
    print(f"Manifest: {Path(args.out_dir) / (args.stem + '_manifest.json')}")
    if args.raw_geo_out is not None:
        print(f"Native-importable raw GEO payload: {Path(args.raw_geo_out)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
