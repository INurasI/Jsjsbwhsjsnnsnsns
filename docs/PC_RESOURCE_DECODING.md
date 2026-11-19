# TMNT PC resource decoding: direct-asset validation

**Scope:** Windows PC retail resource data only. PS2 is out of scope and was not used as evidence for this decoder. No proprietary asset bytes or decoded payloads are included in the repository.

## Source and verification

The user authorized private analysis of the supplied split `turtles` archive. Its six ZIP volumes were downloaded for this analysis and joined only in temporary storage. The contained `turtles.bf` was 757,573,632 bytes; its CRC-32 (`4a0f5f59`) matched the ZIP central-directory value, and its header was `BIG\0`, version 42. The reconstructed game file and all ZIP volumes were kept outside Git.

The existing bounded PC BIG v42 reader then validated the actual archive: 1,855/1,855 entries were indexed, all 1,855 resource ranges were valid, and all 1,855 stored-size prefixes matched the index records.

## Observed PC block envelope

The decoder is scoped to the byte pattern found in this PC archive. A resource consists of repeated little-endian pairs `(decodedBytes, storedBytes)`, followed by that block's bytes. Decoded blocks are at most 128 KiB. Equal sizes select a verbatim block; unequal sizes are passed to the vendored LZO1X decoder and accepted only when it returns a clean success and the exact declared output length. A short final block ends the decoded stream. Bytes after that block are returned as an opaque tail, not discarded or interpreted as zero padding. Unknown or partial framing is rejected.

`TmntPcResourceDecoder` enforces a 16 MiB stored-resource cap, 64 MiB decoded-output cap, 8,192-block cap, and the 128 KiB per-block output limit. It materializes one resource at a time. `TmntPcFileEntryReader` independently checks the decoded stream's 12-byte record headers and each payload range (maximum 250,000 entries) without copying payloads.

This is **validated support for the observed PC archive subset**, not a claim that all Jade games or all TMNT resource types use the same envelope.

## Result on the user's original PC `turtles.bf`

The read-only `tools/tmnt_pc_resource_probe` pass examined only `.bin` resources and wrote no payloads:

| Check | Result |
|---|---:|
| BIG v42 index entries | 1,855
| `.bin` entries | 1,709
| Block-envelope/LZO decodes accepted | 1,702
| `.bin` entries not accepted by this envelope | 7 (left unknown; not treated as corrupt)
| Decoded streams with complete bounded FileEntry framing | 1,702 / 1,702
| Decoded blocks | 9,761
| Decoded bytes (ephemeral, aggregate) | 1,089,786,353
| Opaque stored-tail bytes retained/reported | 2,753,716
| FileEntry records checked | 242,983
| Recognized FileEntry type tags | 748 `.wow`, 47,329 `.gao`

All decoded bytes were held transiently in memory and then discarded. The seven unaccepted `.bin` entries include metadata/non-level categories; the decoder deliberately does not guess an alternate layout. `.mgb`, `.mft`, audio, and texture payloads are not decoded by this pass. A separate, deliberately narrow static-geometry path described below now handles one observed PC geometry subset.

Reproduce against a locally available original PC archive (host compiler required):

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic \
  -Iapp/src/main/cpp -Iapp/src/main/cpp/vendor/lzokay \
  tools/tmnt_pc_resource_probe.cpp \
  app/src/main/cpp/resources/tmnt_big42_reader.cpp \
  app/src/main/cpp/resources/tmnt_pc_resource_decoder.cpp \
  app/src/main/cpp/resources/tmnt_pc_file_entry_reader.cpp \
  app/src/main/cpp/vendor/lzokay/lzokay.cpp \
  -o /tmp/tmnt_pc_resource_probe
/tmp/tmnt_pc_resource_probe /path/to/turtles.bf
```

Synthetic boundary, malformed-input, raw-block, compressed-block, tail-preservation, and FileEntry tests are `tests/test_tmnt_pc_resource_decoder.cpp` and `tests/test_tmnt_pc_file_entry_reader.cpp`. They do not require proprietary files.

## Narrow native PC static-geometry preview (2026-11-15)

A new C++ path connects the bounded block decoder, FileEntry reader, revision-13
geometry reader, and existing GLES mesh viewer for a user-selected `.bin` entry.
It does not export the original or decoded bytes. Per-resource input and output
are capped at 16 MiB stored and 32 MiB decoded; each geometry is capped at
150,000 triangles and an assembled preview at 450,000 expanded vertices. It only
accepts unskinned geometry with payload type 1 / revision 13, the color-present
flag off, bounded position/UV/group/face tables, valid indices, and finite values
(the adjacent color-count candidate is range-checked but not interpreted when
the color-present flag is off). UVs are checked but not rendered;
unknown geometry-tail bytes are counted and left uninterpreted.

The static assembler accepts a version-13 `.gao` only when its bounded name and
candidate placement fields are valid and the candidate link pair resolves uniquely
to a sibling type-1 geometry record; the companion material key need
not occur in the same resource and is counted as unresolved when absent/ambiguous.
It assembles supported geometry using the observed finite affine placement.
Material identifiers are never decoded, and object visibility or membership in a
displayed world is not inferred.

Validation on the user's original PC archive used entry #45,
`ROOT/0708_Jungle_wow_ff000be7.bin`: 2,149,490 decoded bytes, 916 bounded
FileEntries, 252 version-13 GAOs, 100 geometry-link candidates, 91 supported
static objects rendered (10,997 triangles), 15 material references absent or
ambiguous within that one resource, and 9 linked geometry records outside/rejected
by the implemented subset. The supported geometry had 319,194 trailing bytes
across parsed records, reported only as opaque counts. A
second pass over all 748 `_wow`-named `.bin` resources in the same archive found
that all 748 passed block decoding and FileEntry framing; 269 produced at least
one supported static object. Across those outputs the reader assembled 14,689
object placements and 2,951,180 triangles, with 1,688 material references not
unique within their individual resource and 1,504 linked geometry candidates
outside/rejected by the implemented subset. These are raw corpus counts
(placements can repeat across resources), not unique scene-object counts or proof
of world membership. This is direct corpus evidence, not a complete format
specification or proof that the selected objects are the complete/visible level.

Reproduce the read-only host probe against a locally available original archive:

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic \
  -Iapp/src/main/cpp -Iapp/src/main/cpp/vendor/lzokay \
  tools/tmnt_pc_scene_probe.cpp \
  app/src/main/cpp/resources/tmnt_big42_reader.cpp \
  app/src/main/cpp/resources/tmnt_pc_resource_decoder.cpp \
  app/src/main/cpp/resources/tmnt_pc_file_entry_reader.cpp \
  app/src/main/cpp/resources/tmnt_pc_geometry_reader.cpp \
  app/src/main/cpp/resources/tmnt_pc_scene_reader.cpp \
  app/src/main/cpp/vendor/lzokay/lzokay.cpp \
  -o /tmp/tmnt_pc_scene_probe
/tmp/tmnt_pc_scene_probe /path/to/turtles.bf --entry 45
/tmp/tmnt_pc_scene_probe /path/to/turtles.bf --scan-wow
```

The tool outputs metadata counts only and writes no resource files.

### Material-reference observations (not a texture decoder)

A read-only corpus scan over the decoded FileEntry streams found 36,415 records
with the observed type-5 / version-9 / 71-byte shape. In that subset, the
little-endian word at byte 67 points to a candidate record whose first word
matches the key; 2,975 references resolved to a unique same-key candidate in
the scanned corpus, 794 resolved candidates were not 60 bytes, and 209 further
links from 60-byte candidates at byte 56 reached unique 1,028-byte records.
These are structural coincidences/links observed in the corpus, not proof that
those bytes are pixels or that the resources are renderable textures. The
60-byte candidates contain recurring constants and dimension-like values, but
their field meanings, compression/pixel format, channel order, and sampling
semantics have not been established. No texture payload is decompressed or
interpreted by the native reader.

`TmntPcMaterialReader` now accepts only tightly bounded subsets: a type-4
12-byte header plus an exact little-endian key array when its second word is
zero (1,562 of 3,950 type-4 records matched this shape in the scan); a type-5,
version-9, 71-byte record; and a 60-byte candidate with a matching first word.
Other shapes remain opaque. The 71-byte body is retained verbatim, and only the
observed reference words at offsets 67 and 56 are exposed; this reader is not
yet connected to the viewer. It does not promote field labels into an asserted
format specification. Host tests cover truncation, invalid versions, wrong
keys, and excessive counts.

Synthetic malformed-input and transform tests live in
`tests/test_tmnt_pc_geometry_reader.cpp`; the file is added to native CI. The
Android UI now offers “Показать геометрию” for a selected `.bin`, loading the
combined static mesh into the existing native viewer. Animation, textures,
collision, world linkage, input-to-gameplay integration, level progression,
saves, audio, and device playtesting remain unimplemented or unverified.

## What this does not prove / next gate

This is meaningful native PC geometry support, but **not** a playable-port milestone. The selected resource's linked static subset now renders as an untextured preview; `.wow` world membership/visibility and a complete level are not established. Materials, textures, animated/skinned objects, collision, audio, game scripts, progression, save integration, and Android device gameplay remain unimplemented or unverified. The next gates are to validate scene/world linking and broader PC model/material formats from direct corpus evidence, then build and test on an Android ARM64 device. Do not revive the rejected raw-prefix `.wow` guess or use PS2 assets/coordinate assumptions as evidence for PC.
