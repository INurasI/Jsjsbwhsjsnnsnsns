from __future__ import annotations

import json
import struct
import tempfile
import unittest
from pathlib import Path

from tools.tmnt_ps2_gltf_export import build_gltf


def _matrix_from_gltf_column_major(values: tuple[float, ...] | list[float]) -> list[list[float]]:
    return [[values[c * 4 + r] for c in range(4)] for r in range(4)]


def _multiply(a: list[list[float]], b: list[list[float]]) -> list[list[float]]:
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def _identity() -> list[list[float]]:
    return [[float(row == column) for column in range(4)] for row in range(4)]


def _write_export_inputs(directory: Path) -> tuple[Path, Path, Path]:
    """Create tiny, wholly synthetic OBJ/skin/skeleton inputs for CI."""
    names = [f"Bone_{index:02d}" for index in range(33)]
    elements = []
    obj_lines: list[str] = []
    vertex_index = 1
    for element_index in range(6):
        element_vertices = []
        for _ in range(3):
            element_vertices.append([{"bone_id": 0, "weight": 1.0}])
        elements.append({"vertices": element_vertices})
        obj_lines.append(f"o BlackGator_element_{element_index:02d}")
        x_offset = 0.0
        # Source is Z-up. After export, Y spans three units and is the longest
        # dimension, exercising the axis conversion without original game data.
        points = [(x_offset, 0.0, 0.0), (x_offset + 1.0, 0.0, 3.0), (x_offset, 1.0, 0.0)]
        for x, y, z in points:
            obj_lines.append(f"v {x} {y} {z}")
        obj_lines.extend(("vt 0 0", "vt 1 0", "vt 0 1"))
        obj_lines.extend(("vn 0 0 1", "vn 0 0 1", "vn 0 0 1"))
        first = vertex_index
        obj_lines.append(f"f {first}/{first}/{first} {first + 1}/{first + 1}/{first + 1} {first + 2}/{first + 2}/{first + 2}")
        obj_lines.append(f"f {first}/{first}/{first} {first + 2}/{first + 2}/{first + 2} {first + 1}/{first + 1}/{first + 1}")
        vertex_index += 3

    skin_path = directory / "synthetic_skinning.json"
    skeleton_path = directory / "synthetic_skeleton.json"
    obj_path = directory / "synthetic.obj"
    skin_path.write_text(json.dumps({
        "elements": elements,
        "bone_resource_mapping": {"bone_id_to_resource": [
            {"name": name, "bone_id_candidate": index} for index, name in enumerate(names)
        ]},
    }), encoding="utf-8")
    skeleton_path.write_text(json.dumps({"parent_hierarchy": {"nodes": [
        {
            "name": name,
            "bone_id_candidate": index,
            "parent_name": names[index - 1] if index else None,
            "local_bind_matrix_row_major": _identity(),
            "derived_inverse_global_bind_matrix_row_major": _identity(),
        }
        for index, name in enumerate(names)
    ]}}), encoding="utf-8")
    obj_path.write_text("\n".join(obj_lines) + "\n", encoding="utf-8")
    return obj_path, skin_path, skeleton_path


class TmntPs2GltfExportTests(unittest.TestCase):
    def _export(self, directory: Path) -> tuple[dict, bytes]:
        obj, skin, skeleton = _write_export_inputs(directory)
        output = directory / "synthetic.gltf"
        binary, vertices, triangles = build_gltf(obj, skin, skeleton, output)
        gltf = json.loads(output.read_text(encoding="utf-8"))
        data = binary.read_bytes()
        self.assertEqual(len(data), gltf["buffers"][0]["byteLength"])
        self.assertEqual((vertices, triangles), (18, 6))
        return gltf, data

    def test_exports_valid_bind_pose_mesh_and_skin(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            gltf, data = self._export(Path(temp))

        self.assertEqual(gltf["asset"]["version"], "2.0")
        self.assertEqual(len(gltf["nodes"]), 35)
        self.assertEqual(len(gltf["skins"][0]["joints"]), 33)
        self.assertEqual(len(gltf["meshes"][0]["primitives"]), 6)
        self.assertNotIn("animations", gltf)
        position_accessor = gltf["accessors"][gltf["meshes"][0]["primitives"][0]["attributes"]["POSITION"]]
        extents = [position_accessor["max"][axis] - position_accessor["min"][axis] for axis in range(3)]
        self.assertAlmostEqual(extents[1], 3.0)
        self.assertGreater(extents[1], extents[0])
        for view in gltf["bufferViews"]:
            self.assertGreaterEqual(view["byteOffset"], 0)
            self.assertLessEqual(view["byteOffset"] + view["byteLength"], len(data))
        for primitive in gltf["meshes"][0]["primitives"]:
            self.assertEqual(
                primitive["extras"]["one_sided_triangle_count"],
                gltf["accessors"][primitive["indices"]]["count"] // 3,
            )

    def test_exported_bind_pose_cancels_inverse_bind_matrices(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            gltf, data = self._export(Path(temp))

        def accessor_values(index: int) -> tuple[float, ...]:
            accessor = gltf["accessors"][index]
            view = gltf["bufferViews"][accessor["bufferView"]]
            offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
            count = accessor["count"] * 16
            return struct.unpack_from("<" + "f" * count, data, offset)

        identity = _identity()
        skin = gltf["skins"][0]
        inverse_binds = accessor_values(skin["inverseBindMatrices"])
        worlds: dict[int, list[list[float]]] = {}

        def walk(node_index: int, parent_world: list[list[float]]) -> None:
            node = gltf["nodes"][node_index]
            local = _matrix_from_gltf_column_major(node["matrix"]) if "matrix" in node else identity
            world = _multiply(parent_world, local)
            worlds[node_index] = world
            for child in node.get("children", []):
                walk(child, world)

        for scene_root in gltf["scenes"][gltf["scene"]]["nodes"]:
            walk(scene_root, identity)
        mesh_world = worlds[0]
        mesh_world_inverse = [[mesh_world[c][r] for c in range(4)] for r in range(4)]
        errors = []
        for joint_index, node_index in enumerate(skin["joints"]):
            inverse_bind = _matrix_from_gltf_column_major(inverse_binds[joint_index * 16:(joint_index + 1) * 16])
            product = _multiply(_multiply(mesh_world_inverse, worlds[node_index]), inverse_bind)
            errors.extend(abs(product[r][c] - identity[r][c]) for r in range(4) for c in range(4))
        self.assertLess(max(errors), 1e-5)


if __name__ == "__main__":
    unittest.main()
