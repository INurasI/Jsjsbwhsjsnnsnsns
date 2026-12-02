# PS2 GEO vertex colors

The VU layouts described by Ray1Map expose packed RGBA arrays for DMA IDs `-1`, `0`, and `2`:

- `-1`: one opaque padding qword per vertex, then one packed RGBA qword.
- `0`: UV qwords, then packed RGBA qwords.
- `2`: normal qwords, then packed RGBA qwords.
- IDs `1` and `3` do not contain a color array in this staging layout.

Each packed RGBA channel is a byte at offsets 0, 4, 8, and 12 in the 16-byte record; this follows the serializer's [`GIF_Packed_RGBA`](https://github.com/BinarySerializer/BinarySerializer.PlayStation/blob/main/src/PS2/GS/GIFPacked/GIF_Packed_RGBA.cs). Native decoding matches Ray1Map's `ProcessColorValue` behavior by doubling each normalized channel and clamping it to `[0,1]`, then copies colors through triangle expansion (including the reverse-winding duplicate), and keeps them aligned with per-expanded-vertex skinning data. Animated meshes preserve the color array through the CPU skinning copy. The GLES shader multiplies this vertex color by lighting and an object tint; source-colored meshes use a white tint so their colors are not recolored, while formats without a color block keep the existing fallback object tint. Level meshes, the player character, and other GEO mesh draws all use the same color attribute path.

This does not decode GAO materials, textures, or palette/texture animation. GEO layouts without packed vertex colors cannot reproduce original surface colors by vertex-color decoding alone. Synthetic native regressions check byte-channel decoding for DMA IDs `-1`, `0`, and `2`; Python reference tests check the `-1` and `2` offsets. These tests validate layout and rendering data plumbing, not visual fidelity on the original ISO.
