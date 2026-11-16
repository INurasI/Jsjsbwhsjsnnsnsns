#!/usr/bin/env python3
"""Export the recovered Black Gator mesh and bind skeleton to glTF 2.0.

This preserves the decoded static bind-pose GEO, bone weights, GAO local-bind
matrices, and GEO inverse-bind matrices. It does not synthesize animation or
execute the PS2 VU microprogram. Standard library only.
"""
from __future__ import annotations

import argparse
import json
import math
import struct
from pathlib import Path
from typing import Any


class ExportError(ValueError):
    pass


class BinaryBuilder:
    def __init__(self) -> None:
        self.data = bytearray()
        self.buffer_views: list[dict[str, Any]] = []
        self.accessors: list[dict[str, Any]] = []

    def add_accessor(
        self,
        values: list[float] | list[int],
        fmt: str,
        component_type: int,
        accessor_type: str,
        count: int,
        *,
        target: int | None = None,
        minimum: list[float] | list[int] | None = None,
        maximum: list[float] | list[int] | None = None,
        normalized: bool | None = None,
    ) -> int:
        while len(self.data) % 4:
            self.data.append(0)
        offset = len(self.data)
        try:
            self.data.extend(struct.pack("<" + fmt * len(values), *values))
        except struct.error as exc:
            raise ExportError(f"cannot pack accessor data: {exc}") from exc
        view: dict[str, Any] = {
            "buffer": 0,
            "byteOffset": offset,
            "byteLength": len(self.data) - offset,
        }
        if target is not None:
            view["target"] = target
        view_index = len(self.buffer_views)
        self.buffer_views.append(view)
        accessor: dict[str, Any] = {
            "bufferView": view_index,
            "byteOffset": 0,
            "componentType": component_type,
            "count": count,
            "type": accessor_type,
        }
        if minimum is not None:
            accessor["min"] = minimum
        if maximum is not None:
            accessor["max"] = maximum
        if normalized is not None:
            accessor["normalized"] = normalized
        accessor_index = len(self.accessors)
        self.accessors.append(accessor)
        return accessor_index


def parse_obj(path: Path) -> tuple[list[list[float]], list[list[float]], list[list[float]], dict[str, list[list[int]]]]:
    positions: list[list[float]] = []
    uvs: list[list[float]] = []
    normals: list[list[float]] = []
    objects: dict[str, list[list[int]]] = {}
    current: str | None = None
    for line_number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        fields = line.split()
        if not fields or fields[0].startswith("#"):
            continue
        if fields[0] == "o":
            if len(fields) != 2 or fields[1] in objects:
                raise ExportError(f"invalid or duplicate OBJ object at line {line_number}")
            current = fields[1]
            objects[current] = []
        elif fields[0] == "v":
            positions.append([float(x) for x in fields[1:4]])
        elif fields[0] == "vt":
            uvs.append([float(x) for x in fields[1:3]])
        elif fields[0] == "vn":
            normals.append([float(x) for x in fields[1:4]])
        elif fields[0] == "f":
            if current is None or len(fields) != 4:
                raise ExportError(f"expected a triangular face after an OBJ object at line {line_number}")
            face: list[int] = []
            for ref in fields[1:]:
                parts = ref.split("/")
                if len(parts) != 3 or not (parts[0] == parts[1] == parts[2]):
                    raise ExportError(f"OBJ indices must be aligned v/vt/vn at line {line_number}")
                idx = int(parts[0]) - 1
                if idx < 0 or idx >= len(positions):
                    raise ExportError(f"OBJ vertex index out of range at line {line_number}")
                face.append(idx)
            objects[current].append(face)
    if not positions or len(positions) != len(uvs) or len(positions) != len(normals):
        raise ExportError("OBJ position/UV/normal arrays are empty or not one-to-one")
    if not all(math.isfinite(v) for array in (positions, uvs, normals) for row in array for v in row):
        raise ExportError("OBJ contains non-finite vertex attributes")
    return positions, uvs, normals, objects


def load_inputs(obj_path: Path, skin_path: Path, skeleton_path: Path) -> tuple[Any, ...]:
    try:
        skin = json.loads(skin_path.read_text(encoding="utf-8"))
        skeleton = json.loads(skeleton_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ExportError(f"cannot read JSON input: {exc}") from exc
    positions, uvs, normals, objects = parse_obj(obj_path)
    elements = skin.get("elements", [])
    nodes = skeleton.get("parent_hierarchy", {}).get("nodes", [])
    if len(elements) != 6 or len(nodes) != 33 or len(objects) != len(elements):
        raise ExportError("expected six GEO elements and a 33-node Black Gator skeleton")
    if len(positions) != sum(len(e.get("vertices", [])) for e in elements):
        raise ExportError("OBJ vertex count does not match skinning element counts")
    ids = skin.get("bone_resource_mapping", {}).get("bone_id_to_resource", [])
    if len(ids) != len(nodes) or [x["name"] for x in ids] != [x["name"] for x in nodes]:
        raise ExportError("candidate bone-ID mapping does not agree with skeleton nodes")
    if any(not n.get("local_bind_matrix_row_major") or len(n["local_bind_matrix_row_major"]) != 4 for n in nodes):
        raise ExportError("skeleton is missing reconstructed local bind matrices")
    return skin, skeleton, positions, uvs, normals, objects


def _matmul4(a: list[list[float]], b: list[list[float]]) -> list[list[float]]:
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def _to_gltf_y_up_matrix(row_matrix: list[list[float]]) -> list[float]:
    """Change basis from source row-vector Z-up to glTF row-vector Y-up.

    glTF stores column-major column-vector matrices; flattening this converted
    row matrix in row order gives the required column-major serialized array.
    """
    c = [[1.0, 0.0, 0.0, 0.0], [0.0, 0.0, -1.0, 0.0],
         [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 0.0, 1.0]]
    c_inv = [[c[j][i] for j in range(4)] for i in range(4)]
    converted = _matmul4(_matmul4(c_inv, row_matrix), c)
    return [float(v) for row in converted for v in row]


def _to_gltf_y_up_vector(vector: list[float]) -> list[float]:
    return [vector[0], vector[2], -vector[1]]


def build_gltf(obj_path: Path, skin_path: Path, skeleton_path: Path, out_path: Path) -> tuple[Path, int, int]:
    skin_data, skeleton_data, positions, uvs, normals, objects = load_inputs(obj_path, skin_path, skeleton_path)
    # Convert the actual vertex data and all skeletal matrices into the glTF
    # Y-up basis; do not rely on a parent transform for a skinned mesh.
    positions = [_to_gltf_y_up_vector(v) for v in positions]
    normals = [_to_gltf_y_up_vector(v) for v in normals]
    elements = skin_data["elements"]
    nodes_data = skeleton_data["parent_hierarchy"]["nodes"]
    id_to_skin_joint = {int(x["bone_id_candidate"]): i for i, x in enumerate(skin_data["bone_resource_mapping"]["bone_id_to_resource"])}
    positions_flat = [v for row in positions for v in row]
    uvs_flat = [v for row in uvs for v in row]
    normals_flat = [v for row in normals for v in row]
    joints_flat: list[int] = []
    weights_flat: list[float] = []
    element_start = 0
    for element in elements:
        count = len(element["vertices"])
        for vertex in element["vertices"]:
            if len(vertex) > 4:
                raise ExportError("a vertex has more than four decoded influences")
            row_joints: list[int] = []
            row_weights: list[float] = []
            for influence in vertex:
                bid = int(influence["bone_id"])
                if bid not in id_to_skin_joint:
                    raise ExportError(f"unknown bone ID {bid}")
                row_joints.append(id_to_skin_joint[bid])
                row_weights.append(float(influence["weight"]))
            if abs(sum(row_weights) - 1.0) > 1e-5:
                raise ExportError("decoded vertex weights do not sum to one")
            joints_flat.extend(row_joints + [0] * (4 - len(row_joints)))
            weights_flat.extend(row_weights + [0.0] * (4 - len(row_weights)))
        if count == 0:
            raise ExportError("empty mesh element")
        element_start += count
    if len(joints_flat) != len(positions) * 4:
        raise ExportError("joint data is not aligned with the OBJ position array")

    bin_data = BinaryBuilder()
    position_accessor = bin_data.add_accessor(positions_flat, "f", 5126, "VEC3", len(positions), target=34962,
        minimum=[min(v[a] for v in positions) for a in range(3)],
        maximum=[max(v[a] for v in positions) for a in range(3)])
    normal_accessor = bin_data.add_accessor(normals_flat, "f", 5126, "VEC3", len(normals), target=34962)
    uv_accessor = bin_data.add_accessor(uvs_flat, "f", 5126, "VEC2", len(uvs), target=34962)
    joints_accessor = bin_data.add_accessor(joints_flat, "H", 5123, "VEC4", len(positions), target=34962)
    weights_accessor = bin_data.add_accessor(weights_flat, "f", 5126, "VEC4", len(positions), target=34962)
    inverse_binds_flat: list[float] = []
    for node in nodes_data:
        inverse_binds_flat.extend(_to_gltf_y_up_matrix(node["derived_inverse_global_bind_matrix_row_major"]))
    ibm_accessor = bin_data.add_accessor(inverse_binds_flat, "f", 5126, "MAT4", len(nodes_data))

    primitives = []
    vertex_base = 0
    expected_names = [f"BlackGator_element_{i:02d}" for i in range(len(elements))]
    if list(objects) != expected_names:
        raise ExportError("OBJ mesh object ordering/names differ from the skinning elements")
    total_triangles = 0
    for index, element in enumerate(elements):
        name = expected_names[index]
        faces = objects[name]
        if len(faces) % 2:
            raise ExportError(f"{name} does not contain forward/reversed face pairs")
        indices: list[int] = []
        for pair in range(0, len(faces), 2):
            face, reverse = faces[pair], faces[pair + 1]
            if reverse != [face[0], face[2], face[1]]:
                raise ExportError(f"{name} face pair {pair // 2} is not an exact reversed backface")
            indices.extend(face)
        if not indices:
            raise ExportError(f"{name} has no faces")
        begin = vertex_base
        end = begin + len(element["vertices"])
        if any(i < begin or i >= end for i in indices):
            raise ExportError(f"{name} references vertices outside its skinning element")
        accessor = bin_data.add_accessor(indices, "H", 5123, "SCALAR", len(indices), target=34963,
            minimum=[min(indices)], maximum=[max(indices)])
        primitives.append({
            "attributes": {"POSITION": position_accessor, "NORMAL": normal_accessor,
                           "TEXCOORD_0": uv_accessor, "JOINTS_0": joints_accessor,
                           "WEIGHTS_0": weights_accessor},
            "indices": accessor,
            "material": 0,
            "mode": 4,
            "extras": {"source_element": index, "one_sided_triangle_count": len(indices) // 3},
        })
        vertex_base = end
        total_triangles += len(indices) // 3

    # Scene node 0 groups the mesh and skeleton; mesh node has identity transform.
    # Keep the skinned mesh itself as a scene root. The source Z-up to glTF
    # Y-up conversion has already been applied to vertices and conjugated into
    # every local/inverse-bind matrix, so no parent transform is needed.
    gltf_nodes: list[dict[str, Any]] = [
        {"name": "BlackGatorMesh", "mesh": 0, "skin": 0},
        {"name": "BlackGatorSkeletonRoot", "children": []},
    ]
    bone_node_by_name = {node["name"]: 2 + int(node["bone_id_candidate"]) for node in nodes_data}
    children_by_name: dict[str, list[str]] = {node["name"]: [] for node in nodes_data}
    root_name = None
    for node in nodes_data:
        if node["parent_name"] is None:
            root_name = node["name"]
        else:
            children_by_name[node["parent_name"]].append(node["name"])
    if root_name is None:
        raise ExportError("skeleton has no root")
    for node in nodes_data:
        item: dict[str, Any] = {"name": node["name"], "matrix": _to_gltf_y_up_matrix(node["local_bind_matrix_row_major"])}
        child_indices = [bone_node_by_name[name] for name in children_by_name[node["name"]]]
        if child_indices:
            item["children"] = child_indices
        gltf_nodes.append(item)
    # Keep the skinned mesh itself as a scene root (avoids parent-transform
    # ambiguity in glTF) and place the bone hierarchy under its own Y-up root.
    gltf_nodes[1]["children"].append(bone_node_by_name[root_name])

    binary_path = out_path.with_suffix(".bin")
    out_path.parent.mkdir(parents=True, exist_ok=True)
    binary_path.write_bytes(bin_data.data)
    gltf = {
        "asset": {"version": "2.0", "generator": "tmnt_ps2_gltf_export.py", "extras": {
            "source": "TMNT PS2 Black Gator type-1 GEO and GAO resources",
            "pose": "bind pose only; no animation clips",
            "vu_microprogram": "not found or executed",
        }},
        "scene": 0,
        "scenes": [{"nodes": [0, 1]}],
        "nodes": gltf_nodes,
        "meshes": [{"name": "BlackGator", "primitives": primitives}],
        "skins": [{"name": "BlackGatorSkeleton", "skeleton": 1,
                   "joints": [bone_node_by_name[node["name"]] for node in nodes_data],
                   "inverseBindMatrices": ibm_accessor}],
        "materials": [{"name": "Untextured recovered mesh", "doubleSided": True,
                       "pbrMetallicRoughness": {"baseColorFactor": [0.72, 0.82, 0.92, 1.0],
                                                  "metallicFactor": 0.0, "roughnessFactor": 0.82}}],
        "buffers": [{"uri": binary_path.name, "byteLength": len(bin_data.data)}],
        "bufferViews": bin_data.buffer_views,
        "accessors": bin_data.accessors,
        "extras": {"source_static_triangle_count": total_triangles,
                   "source_vertex_count": len(positions), "bone_count": len(nodes_data),
                   "limitations": ["No animation", "No recovered textures/material assignment", "VU program not executed"]},
    }
    out_path.write_text(json.dumps(gltf, indent=2) + "\n", encoding="utf-8")
    return binary_path, len(positions), total_triangles


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("obj", type=Path, help="recovered BlackGator.obj")
    parser.add_argument("skinning_json", type=Path, help="BlackGator_skinning.json")
    parser.add_argument("skeleton_json", type=Path, help="BlackGator_skeleton.json")
    parser.add_argument("--out", type=Path, required=True, help="output .gltf path")
    args = parser.parse_args()
    try:
        binary, vertices, triangles = build_gltf(args.obj, args.skinning_json, args.skeleton_json, args.out)
    except (ExportError, OSError, KeyError, TypeError, ValueError, struct.error) as exc:
        parser.error(str(exc))
    print(f"Wrote {args.out} and {binary}: {vertices} vertices, {triangles} triangles, 33 joints; bind pose only")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
