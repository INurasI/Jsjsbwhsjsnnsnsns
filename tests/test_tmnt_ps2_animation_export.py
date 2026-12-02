from __future__ import annotations

import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from tmnt_ps2_animation_export import (  # noqa: E402
    AnimationExportError,
    decompose_gltf_matrix,
    source_quaternion_to_gltf,
    export_animated_gltf,
    attach_actor_motion_root,
)


class TmntPs2AnimationExportTests(unittest.TestCase):
    def test_decomposes_bind_matrix_to_equivalent_trs(self) -> None:
        # 90-degree Z rotation, non-uniform scale, and translation in glTF column-major order.
        matrix = [0.0, 2.0, 0.0, 0.0,
                  -3.0, 0.0, 0.0, 0.0,
                  0.0, 0.0, 4.0, 0.0,
                  1.25, -2.5, 0.75, 1.0]
        translation, rotation, scale = decompose_gltf_matrix(matrix)
        self.assertEqual(translation, [1.25, -2.5, 0.75])
        self.assertEqual(scale, [2.0, 3.0, 4.0])
        self.assertAlmostEqual(abs(rotation[2]), math.sqrt(0.5), places=6)
        self.assertAlmostEqual(abs(rotation[3]), math.sqrt(0.5), places=6)

    def test_rejects_shear_instead_of_silently_altering_bind_pose(self) -> None:
        matrix = [1.0, 0.0, 0.0, 0.0,
                  0.25, 1.0, 0.0, 0.0,
                  0.0, 0.0, 1.0, 0.0,
                  0.0, 0.0, 0.0, 1.0]
        with self.assertRaisesRegex(AnimationExportError, "shear"):
            decompose_gltf_matrix(matrix)

    def test_axis_converted_quaternion_remains_unit_length(self) -> None:
        result = source_quaternion_to_gltf((0.0, 0.0, 0.0, 1.0))
        self.assertAlmostEqual(sum(value * value for value in result), 1.0, places=7)
        self.assertAlmostEqual(abs(result[3]), 1.0, places=7)

    def test_actor_motion_root_parents_rig_but_not_skinned_mesh(self) -> None:
        gltf = {"scene": 0, "scenes": [{"nodes": [0, 1]}],
                "nodes": [{"name": "mesh", "mesh": 0, "skin": 0},
                          {"name": "skeleton", "children": [2]},
                          {"name": "joint"}]}
        actor_node = attach_actor_motion_root(gltf, "BlackGator", 1)
        self.assertEqual(actor_node, 3)
        self.assertEqual(gltf["scenes"][0]["nodes"], [0, 3])
        self.assertEqual(gltf["nodes"][actor_node]["children"], [1])

    def test_rejects_unknown_actor_before_touching_inputs(self) -> None:
        with self.assertRaisesRegex(AnimationExportError, "unknown actor"):
            export_animated_gltf(Path("missing-stream"), Path("missing-rig.gltf"),
                                 Path("unused.gltf"), actor="SomeOtherCharacter")


if __name__ == "__main__":
    unittest.main()
