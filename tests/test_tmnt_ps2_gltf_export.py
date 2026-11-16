from __future__ import annotations

import json
import struct
import tempfile
import unittest
from pathlib import Path

from tools.tmnt_ps2_gltf_export import build_gltf


ROOT = Path(__file__).resolve().parents[1]
GEO = ROOT / "research-output" / "ps2_geo"


def _matrix_from_gltf_column_major(values: tuple[float, ...] | list[float]) -> list[list[float]]:
    return [[values[c * 4 + r] for c in range(4)] for r in range(4)]


def _multiply(a: list[list[float]], b: list[list[float]]) -> list[list[float]]:
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


class TmntPs2GltfExportTests(unittest.TestCase):
    def _export(self, output: Path) -> tuple[dict, bytes]:
        binary, vertices, triangles = build_gltf(
            GEO / "BlackGator.obj",
            GEO / "BlackGator_skinning.json",
            GEO / "BlackGator_skeleton.json",
            output,
        )
        gltf = json.loads(output.read_text(encoding="utf-8"))
        data = binary.read_bytes()
        self.assertEqual(len(data), gltf["buffers"][0]["byteLength"])
        self.assertEqual((vertices, triangles), (1669, 1181))
        return gltf, data

    def test_exports_valid_bind_pose_mesh_and_skin(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / "BlackGator.gltf"
            gltf, data = self._export(output)

        self.assertEqual(gltf["asset"]["version"], "2.0")
        self.assertEqual(len(gltf["nodes"]), 35)
        self.assertEqual(len(gltf["skins"][0]["joints"]), 33)
        self.assertEqual(len(gltf["meshes"][0]["primitives"]), 6)
        self.assertNotIn("animations", gltf)
        position_accessor = gltf["accessors"][gltf["meshes"][0]["primitives"][0]["attributes"]["POSITION"]]
        extents = [position_accessor["max"][axis] - position_accessor["min"][axis] for axis in range(3)]
        self.assertGreater(extents[1], 2.2)  # source Z-up height becomes glTF Y-up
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
            output = Path(temp) / "BlackGator.gltf"
            gltf, data = self._export(output)

        def accessor_values(index: int) -> tuple[float, ...]:
            accessor = gltf["accessors"][index]
            view = gltf["bufferViews"][accessor["bufferView"]]
            offset = view.get("byteOffset", 0) + accessor.get("byteOffset", 0)
            count = accessor["count"] * 16
            return struct.unpack_from("<" + "f" * count, data, offset)

        identity = [[float(r == c) for c in range(4)] for r in range(4)]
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
