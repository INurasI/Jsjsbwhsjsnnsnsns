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
the color-present flag is off). The expanded mesh now retains UV coordinates and
the ordered geometry-group triangle ranges with their raw source slot words.
For locally unique supported type-4 packs, the scene reader attaches a
provisional zero-based slot-to-key candidate. It follows local type-5 records to
an exact indexed-texture candidate and stores the candidate's keys/dimensions
and, under an 8 MiB aggregate index-byte cap, raw mip indices/palette bytes in
the mesh. These CPU buffers are not uploaded to GLES; the preview still does not
render textures or prove visual material assignment. Unknown geometry-tail bytes are counted and left uninterpreted.

The static assembler accepts a version-13 `.gao` only when its bounded name and
candidate placement fields are valid and the candidate link pair resolves uniquely
to a sibling type-1 geometry record; the companion material key need
not occur in the same resource and is counted as unresolved when absent/ambiguous.
It assembles supported geometry using the observed finite affine placement.
A supported local type-4 key array may populate each in-range geometry group's
`candidateMaterialKey`; other material payloads remain opaque. No material record
is rendered, and object visibility or membership in a displayed world is not
inferred.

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

A refreshed static-scene probe now follows supported local group-slot keys through
type-5 records into the bounded indexed-texture parser. Across the same 748
`_wow`-named resources, it found 31,481 in-range group-key candidates and 5,167
groups whose selected key reached a local exact-mip descriptor/pixel/palette
candidate, using 5,415 unique descriptor attempts (at most 90 attempts in any
one scanned resource; runtime cap 256). Groups and keys can repeat across
placements; these counts do not mean 5,167 unique or visible textures. The
scene-mesh CPU cache retains at most 8 MiB of mip index bytes per selected
resource (plus bounded palette/mip metadata). Across the 748-resource scan,
1,045 per-resource texture records were retained, totaling 61,198,464 index
bytes with repetitions across resources. The experimental GLES2 path now consumes
these buffers for candidate group draws, and passed the ARM64 Actions build in run `44495299319`; device rendering
has not yet been validated.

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
These are structural links observed in the corpus, not proof that those bytes
are pixels or that the resources are renderable textures. The 60-byte candidates
contain recurring constants and dimension-like values, but their field meanings,
compression/pixel format, channel order, and sampling semantics have not been
established.

A second metadata-only probe now traces links starting at version-13 GAO material
keys. It requires a unique local type-4 record matching the bounded key-array
shape, follows its keys to type-5/version-9/71-byte records, then resolves the
observed byte-67 and byte-56 references. Local unique records are preferred;
otherwise a link is counted only when its key is unique across all decoded `.bin`
streams. On this archive scan, all 1,702 decodable `.bin` resources passed
FileEntry framing; 20,457 GAO records had candidate material keys, 13,953 led to
supported local type-4 packs, and those packs contained 628,941 key references.
Of these, 468,781 references resolved to type-5 records (9,395 distinct keys),
171,057 reached the bounded 60-byte candidate shape (827 distinct keys), and
36,872 reached a 1,028-byte terminal candidate (185 distinct keys). Of the
60-byte links, 155,336 resolved in the type-5 record's resource and 15,721 used
a unique cross-resource match. Every accepted 1,028-byte link resolved within
the corresponding 60-byte record's resource; ambiguous repeated keys were left
unresolved. These are reference counts with repeats across GAOs, not counts of unique
materials or textures.

The material probe now also inspects groups from locally linked geometry and
supported local type-4 packs. Among 12,294 GAO-linked geometry/pack candidates accepted by both bounded readers,
33,930 group slot words were observed. A provisional zero-based array lookup was
numerically in range for 33,691 groups (239 were out of range); a one-based lookup
would apply to 29,390 nonzero groups. Following the zero-based candidate keys
through the observed type-5 → 60-byte → 1,028-byte chain yielded 4,529 terminal
references, versus 3,501 under the one-based alternative. Comparing exact
(resource index, key) pairs with the indexed-texture subset found 884 zero-based
candidate descriptor records and 854 palette records also present in parsed
indexed textures; the one-based alternative matched 619 descriptor and 608
palette records. This favors the zero-based lookup as a useful candidate, but
these are aggregate structural links, not proof of visual assignment or that
every group belongs to the displayed scene. The reader stores only a
`candidateMaterialKey`; texture sampling, channel order, and visual fidelity
remain unverified. The new `tools/tmnt_pc_material_probe.cpp` prints counts only
and writes no asset files. Reproduce its scan with:

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic \
  -Iapp/src/main/cpp -Iapp/src/main/cpp/vendor/lzokay \
  tools/tmnt_pc_material_probe.cpp \
  app/src/main/cpp/resources/tmnt_big42_reader.cpp \
  app/src/main/cpp/resources/tmnt_pc_resource_decoder.cpp \
  app/src/main/cpp/resources/tmnt_pc_file_entry_reader.cpp \
  app/src/main/cpp/resources/tmnt_pc_material_reader.cpp \
  app/src/main/cpp/resources/tmnt_pc_indexed_texture_reader.cpp \
  app/src/main/cpp/vendor/lzokay/lzokay.cpp \
  -o /tmp/tmnt_pc_material_probe
/tmp/tmnt_pc_material_probe /path/to/turtles.bf --scan-material-chain
```

A separate bounded content check of 63 globally unique 1,028-byte candidates
found that all begin with their matching four-byte key followed by 1,024 opaque
bytes (aggregate byte entropy 6.82 bits/byte; 2.1% zero bytes). No PNG, JPEG,
DDS, KTX, BMP, or QOI signature matched at offset 0 or 4. Bounded exact-stream
attempts for zlib, gzip, raw DEFLATE, bzip2, and XZ/LZMA—with a 64 KiB output
cap—did not identify a stream. This rejects only those tested encodings for
that sample; it does not decode or rule out proprietary packing. The terminal
bytes remain uninterpreted as colors. A stronger direct TMNT check found 1,843
same-resource records whose 60-byte prefix exactly matches the linked candidate
and whose total length is exactly 60 plus the mip texel sum derived from the
candidate words at offsets 44, 48, and 52. Of those, 1,834 also have a unique
same-resource 1,028-byte palette candidate. This length-and-header agreement
supports the byte-per-texel mip interpretation for this subset without borrowing
another game's decoder.

`TmntPcIndexedTextureReader` implements that bounded subset: it requires the
unique 60-byte descriptor, a same-key record with the identical 60-byte header
and exact mip extent, and a same-resource palette record of 1,028 bytes whose
leading key matches. It returns the byte index chain and the palette's 1,024
body bytes unchanged; it does not select RGBA/BGRA ordering, apply materials, or
upload textures to GLES. The host material probe parsed 1,225 such resource-local
records reached from the GAO/type-4/type-5 chain (253 distinct keys across the
corpus, 65,387,328 index bytes including repetitions). This is not a count of
unique in-game textures and does not establish their screen visibility.

In 63 globally unique 1,028-byte candidates, grouping the body into 256 four-byte
tuples yielded a median of 256 distinct tuples; the fourth byte was constant
within the median candidate, and each of its 256 values was 0 or 255. That is compatible
with a 256-entry color table but does not establish channel order or visual
semantics. No PNG/JPEG/DDS/KTX/BMP/QOI signatures or exact bounded
zlib/gzip/DEFLATE/bzip2/XZ/LZMA streams were found in that candidate sample.

`TmntPcMaterialReader` now accepts only tightly bounded subsets: a type-4
12-byte header plus an exact little-endian key array when its second word is
zero (1,562 of 3,950 type-4 records matched this shape in the scan); a type-5,
version-9, 71-byte record; and a 60-byte candidate with a matching first word.
Other shapes remain opaque. The 71-byte body is retained verbatim, and only the
observed reference words at offsets 67 and 56 are exposed. The static scene
reader uses only the bounded type-4 key array to attach provisional candidate
keys to in-range geometry groups; the experimental app path now attempts candidate
texture rendering, but visual material assignment is not confirmed. This does not
promote field labels into an asserted format specification. Host tests cover
truncation, invalid versions, wrong keys, and excessive counts.

Synthetic malformed-input and transform tests live in
`tests/test_tmnt_pc_geometry_reader.cpp`; they verify that UV values, source
slot words, and group ranges survive parsing and scene assembly. The Android UI
now offers “Показать геометрию” for a selected `.bin`, loading the combined
static mesh into the existing native viewer. The indexed-texture reader now
validates candidate group chains and retains raw indices/palettes in a capped CPU
cache; the experimental renderer consumes those candidates with palette-channel
swizzles; the ARM64 Actions build passed in run `44495299319`, but device
rendering and visual material assignment remain unverified. Animation, collision, world linkage, input-to-gameplay
integration, level progression, saves, audio, and device playtesting remain
unimplemented or unverified.

## Walking a decoded level (2026-11-20)

`nativeLoadPcBig42SceneWalkable` takes the same bounded decode and adds the one
piece of world logic that turns a picture into a place:
`game/pc_scene_collision.cpp` selects near-horizontal, non-degenerate faces
from the assembled mesh, feeds them to `CollisionWorld::setGroundTriangles`,
and returns the transform it used so the renderer draws the level through the
identical mapping. `Gameplay::resetPlayer` then starts the player on the 4 m
cell holding the most floor area, at the height the faces in that cell agree
on. The up axis is not assumed: `assessPcUpAxis` compares how much face area is
horizontal under a Y-up and a Z-up reading, picks the larger, and reports the
result as ambiguous when the two are within 15 % of each other, because the PC
stream's up direction has not been established from authored data. Selection
uses |normal·up| rather than the sign of the normal because the reader emits
one winding per face and the authors' order is unverified; the level is drawn
with back-face culling disabled for the same reason.

Host coverage is `tests/test_pc_scene_collision.cpp` (9 groups: filter axis-
sensitivity, measured up axis, reversed winding, steep/degenerate/over-budget
rejection, non-finite handling, spawn selection, a player standing, walking,
jumping and falling off the floor, a Z-up level after the remap, and the
renderer matrix agreeing with the collision transform) and
`tests/test_player_proxy.cpp` (5 groups on the placeholder body: stream layout,
feet-on-floor extents, outward winding with unit normals, closed volume, and
clamping of non-finite configuration). Both are built and run by the `validate`
job, and `tests/test_pc_lift_ci.py` fails if a file in `tests/` stops being
built by CI. A mutation pass over the extractor (identity matrix in place of
the Z-up remap, signed instead of absolute slope test, first-cell instead of
largest-area spawn, zero slope limit, flattened height bucketing, a 12-float
triangle stride) was caught by all six; the spawn check is order-independent by
construction, which its first version was not.

Two defects surfaced while wiring this up, both of the kind that only appear at
the seams:

* `MainActivity` decided a PC scene load had succeeded by testing the prefix
  `"Loaded PC static-geometry preview:"`, while the native message puts the
  entry number before the colon. The check could never match, so every
  successful `.bin` load opened the failure dialog and skipped the viewer. The
  literals are now named constants pinned against `tmnt_jni.cpp` by
  `tests/test_pc_load_sentinel.py`, which also rejects unpinned `"Loaded…"`
  literals and Kotlin fallback messages that no native loader would write.

* `app/src/main/cpp/tmnt_jni.cpp` was compiled only by the NDK, i.e. only
  behind a `[build-apk]` push. `tests/host_stubs/` now models the JNI and GLES2
  declarations the file uses so the `validate` job can type-check it on Linux;
  a stub cannot run GL, so this catches signature and member mistakes, not
  rendering.

None of this is playability evidence. The extractor has run on synthetic
meshes, never on a decoded level: which axis a real `_wow` level considers up,
whether its floor is authored as separate triangles, and whether the accepted
face set matches the intended walkable surface are all still open, and
`docs/DEVICE_ACCEPTANCE.md` remains a legacy PS2 record. Walls, ceilings, ramps
beyond the slope limit, visibility, scripted collision, characters and combat
are not loaded.

### The first device run (2026-11-20), and what it changed

Preview `android-preview-44690240869` (`e564aee`, arm64 debug, 16 092 076 bytes, sha256
`60957e4b5e509e97b4750a76d33b9915ebee0d496cfe63eaff6fa2dc0c97e17b`) was installed on a TECNO KL4 running
API 34, and the app's own diagnostics reported this for the walk path:

```text
PC BIG v42 index inspected: 1855 entries
PC walkable level: PC walkable level failed: no supported linked PC static geometry was found …
PC walkable level: Loaded PC walkable level preview from BIG v42 #11: 168 linked objects, 3114 triangles
                   (784 FileEntries). Up axis read from the level: source Y (passed through)
                   (44% of face area is horizontal for Y-up, 41% for Z-up; …)
Native GLES viewer opened / Touch controls hidden / Native viewer closed; last render FPS=120.13821
PC walkable level: PC walkable level failed: bounded resource decode: PC resource block exceeds the
                   observed 128 KiB output limit                      (twice)
PC walkable level: Loaded … #45: 91 linked objects, 10997 triangles (916 FileEntries). Up axis: source
                   Z-up -> native Y-up (29% for Y-up, 70% for Z-up; …)
PC walkable level: Loaded … #29: 106 linked objects, 7709 triangles (856 FileEntries). Up axis: source
                   Z-up -> native Y-up (33% for Y-up, 60% for Z-up; …)
```

Three things were learned and each changed code in the same round, because a document cannot argue with a
number:

* **The path executes on hardware.** Three real PC levels were indexed, decoded, assembled into meshes,
  given a ground set and drawn, with the app reporting ~120 FPS and a clean viewer close. That is the first
  time any of this ran outside `validate`. It says nothing about whether what was drawn was the level, or
  whether the body was on the floor — those need pixels, which the log does not contain.
* **The up-axis measurement picked Z-up on two of three levels with a clear margin** (70 % against 29 %,
  60 % against 33 %), the third was 44 % against 41 %, which is the ambiguous branch by construction. So
  the source-Z-up convention the PS2 path already uses is *supported by* real PC geometry, without this
  document claiming it is established: two clear cases and one tie is not a convention.
* **Two refusals in that log were bounds, and both bounds were wrong.** They died on
  `decodedBytes > 128 KiB`, a number carried in from a 1,702-resource sample and never compared against the
  archive; its replacement, an 8 MiB per-block ceiling, was the same mistake one size up. The walk below
  removed both. What it did *not* do is unblock those two entries, and the log does not name which indices
  they were — but no `_wow`-named level refuses framing in this archive: the seven that do are metadata
  whose declared block overruns its own stored length, and the app lists them alongside levels. So whatever
  the phone refused, it was not a level this reader could have assembled by widening a number. Both
  materialization budgets moved 16 MiB → 64 MiB so the UI, the reader and the decoder agree, which the walk
  also measured as not the obstacle.

Nothing in this section is gameplay evidence. There is no character, no material assignment proof, no
walls, ceilings, animation, audio or scripted gameplay, and the body remains a labelled box.

## What the whole-archive walk measured (run `44695117563`, 2026-11-15)

`tools/tmnt_pc_big42_walk_host.cpp`, built by CI against the same sources the APK uses, walked every
index entry of the 757,573,632-byte archive (`f7f8e7ec…`) and committed the counts to
`docs/artifacts/pc_big42_walk_host.json`. No game data is in the repository; only the numbers are.

| measured | value |
| --- | --- |
| index entries, all with a validated data range | 1,855 |
| `.bin` resources, and non-`.bin` entries skipped | 1,709 / 146 |
| resources whose block framing decoded | 1,702 |
| resources refused at the framing stage | 7 |
| framed but refused at assembly: no linked PC static geometry | 1,433 |
| assembled into a mesh and given a walkable ground | 269 |
| `_wow`-named resources, of which walkable | 748 / 269 |
| stored bytes total, decoded bytes total | 708,678,988 / 1,089,786,353 |
| largest single resource stored | 10,031,100 |
| largest level: triangles, ground triangles, floor cells | 76,018 / 29,862 / 2,172 |
| triangles total, ground triangles total | 2,951,180 / 1,274,789 |
| blocks above the 128 KiB envelope | 0 |
| entries the old 16 MiB stored cap would have blocked | 0 |
| entries the old 32 MiB decode cap would have blocked | 0 |
| levels above the 450,000 expanded-vertex cap | 0 |
| levels whose ground hit the 250,000-triangle budget | 0 |
| levels with a spawn cell, and with no floor at all | 269 / 0 |
| axis choice across the 269 walkable levels | 103 Y-up, 166 Z-up→Y-up |
| walkable levels whose axis measurement was ambiguous | 68 |

The first walk (run `44695117563`) and a second one after the bound was removed (run `44696822216`) say
this:

* **No block in the archive is above the 128 KiB envelope, and no level was ever refused for it.** Across
  the 1,702 resources whose framing was read, the largest block declared 131,072 decoded bytes — exactly
  the envelope. The rule that fired twice on a phone therefore never rejected a level: it rejected
  `TimeLine.bin`, `versiontag.bin`, `PS2_Loading_Bar.bin`, `PS2_Loading_Blank.bin`, `WOLInfo.bin`,
  `MagmaPackageKeys.bin` and `MagmaTextureKeys.bin`, the seven resources that still refuse, all of them
  metadata rather than `_wow`-named level data. Their framing is not the block container this decoder
  models — six declare a block larger than the resource's stored length, one has a half-empty size pair —
  and that is a format gap, not a number to retune. Both bounds that were tried (128 KiB, then 8 MiB) had
  been describing a sample, and neither was what stood between the app and a playable level.
  The decoder now holds a block to the checks that are about its bytes — containment in the stored resource,
  exact decompression to the declared count, the caller's output budget, and `kMaxChunks` — counts any
  out-of-envelope block, and reports its size on both sides of the pair. Nothing refuses a block for its
  size, and `tests/test_tmnt_pc_resource_decoder.cpp` asserts that from both directions: a 1 GiB claim is
  refused by the budget when the budget is tight and by the decompressor when it is loose, and a
  128 KiB + 1 claim may not mention any size wording at all.
* **The materialization caps are now measured as sufficient, not guessed.** The largest level needs 228,054
  expanded vertices against the 450,000 the scene reader reserves (1.97× headroom), and no level's floor
  came near the 250,000-triangle ground budget, so `kMaxExpandedVertices` and `buildPcSceneGround`'s budget
  stay where they are — with `levels_over_vertex_cap` and `budget_truncated_levels` in the report as the
  checks that fail the moment an archive disagrees. The largest resource decoded 14,284,981 bytes inside a
  64 MiB budget, used 109 blocks of the 8,192 allowed, and compressed at most 245:1, which is the same
  measurement for the two caps that no longer exist: a bound nobody can compare against data is a bound
  nobody can defend.
* **The 64 MiB budgets block nothing, and the old 16/32 MiB pair blocked nothing either.** Largest stored
  resource is 10,031,100 bytes, largest decoded 14,284,981. So neither the cap moves nor the block rule
  unblocked a level: what the app cannot load today, it cannot load because of what its bytes mean, not
  because of how big they are. The ~4.5× headroom over the archive's worst decoded case is the number to
  retune against if a future resource is refused for size, and it is in the artifact, not in this sentence.
* **Reading a number off this report found a bug in the reader.** The schema-2 run classified all 1,433
  assembly refusals as "no FileEntry chain in the decoded stream", which cannot be true of a corpus where
  748 resources pass that very framing check: `TmntPcSceneReader`'s failure lambda was resetting
  `TmntPcSceneDiagnostics` along with the mesh, so every count on a refused row was the reset, not the
  scan. The mesh is still dropped — a caller must not draw a scene the reader does not understand — but the
  counts survive now, and `tests/test_tmnt_pc_geometry_reader.cpp` asserts that a refusal with seven
  FileEntry records still reports seven of them. Report schema 3 marks that boundary: in a schema-2 artifact,
  `refusal_shapes` and every count on a refused row must not be quoted as a fact about the game data, and no
  document here does.
* **What the 479 refused levels are missing, now that the counts are real** (run `44699668158`):

  | refused after framing | shape |
  | --- | --- |
  | 284 | version-13 GAOs present, no *unique* geometry link (see the split below) |
  | 180 | a FileEntry chain with no version-13 GAO in it |
  | 15 | linked objects, but no triangle inside the bounds |

  None of them is a framing failure. The largest bucket was this reader's own rule rather than the game's
  format: a GAO names its geometry by key, and the link resolved only when exactly one FileEntry in the
  resource carried that key — while these streams legitimately put a payload and a sibling record under the
  same key (that is how a texture descriptor and its pixels are stored). Key-plus-record-type resolution is
  now used, which is the discriminator the caller already applied one line later, and two records of the same
  key *and* type are still refused because nothing in the stream picks between them.
  `tests/test_tmnt_pc_geometry_reader.cpp` pins both halves: a geometry record sharing its key with a
  type-9 sibling now assembles, a second type-1 record under the same key does not.
  **It did not, and the follow-up walk says why** (run `44701110475` produced a byte-identical report: still
  269 walkable, still 284 in that bucket; run `44702683282` then counted the keys themselves):
  **no resource in the archive has two geometry-type records under one key**
  (`key_multiplicity.rows_with_duplicate_geometry_keys = 0`, out of 507 resources that do repeat a
  key-and-type pair for other record types). So there is nothing ambiguous to choose between — those GAOs
  name a geometry key that their own resource does not contain. The records live in other files of the
  archive, which is why the same code resolves a geometry record when it happens to sit in the stream and
  gives up otherwise, and why the reader's own test is named "material keys can be global and absent from
  this one FileEntry stream": the key space is the archive's, not the resource's.
  That is the shape of the remaining work, and it is not a bound to widen: assembling those levels needs
  cross-resource resolution. `resources/tmnt_pc_cross_resource_linker.{h,cpp}` is that resolver, and the walk
  now measures it: after the single pass over the archive it re-walks every level refused for an absent
  geometry key with `TmntPcCrossResourceLinker` attached to the same `decodeStaticGeometry` the app calls, and
  reports `cross_resource` — levels attempted, levels that assembled, levels that then grounded, records
  resolved and refused, bytes and resources spent, and the key map's own counts. The reader side is pinned by
  `tests/test_tmnt_pc_geometry_reader.cpp`: a level whose geometry record is served only by an external source
  assembles with the same triangle the local record would have given it, a local record wins over the resolver
  (which is never called), an empty payload is refused rather than assembled from nothing, and a refusal still
  reports its `fileEntries` and `version13Objects` so the bucket it lands in is not an artefact of the failure.

  Three things this changed about what may be claimed:

  * **The 284 is a bucket, not a cause, and one row of it was misfiled by the reader's own skip rule.** A GAO
    is dropped before any lookup when its material link DWORD is 0 or its geometry link is all-ones, so those
    objects counted as "no geometry record here" although nothing was ever looked for. `gaoWithoutMaterialLink`
    and `gaoWithoutGeometryLink` are now diagnostics, the walk assigns such a row the separate shape
    "version-13 GAOs whose links name no resource at all", and the fixture that proves the resolver works had
    to give its GAO a material key to reach the resolver at all — that is how the conflation was found. Until
    a run with the split lands, no document here may state how many levels are waiting on cross-resource
    linking specifically.
  * **A GAO's link is a *record* key, not a file key.** Resolving it through the archive's index answers only
    for keys the file records themselves carry; `TmntPcRecordKeyMap` therefore has two build modes, and
    `tests/test_tmnt_pc_cross_resource_linker.cpp` asserts the difference on a synthetic archive: with the
    index map the key stays absent, with the record scan it resolves to the right bytes. Which mode the real
    archive needs is what `keys_absent_from_archive` and `key_map_keys` will say; the walk builds the map by
    the record scan because that is the mode that can answer for the keys in question.
  * **The resolver's caps are derived, and the report says whether they bind.** Resources per level is the
    scene reader's existing `kMaxInstances` (a level cannot link more resources than it has objects to link),
    and bytes per level is the app's existing per-resource budget. `cross_resource.cap_refusals` counts every
    link refused by either, `tools/pc_lift_report_check.py` fails a report where it is nonzero, and
    `kMaxResourcesPerLevel` is not a second number to retune on its own.

* **The first cross-resource run contradicted the rule it was written to test** (the schema-4 artifact
  committed with it). The 284-row bucket was three buckets, not one: 177 GAOs whose links name no resource at
  all, 54 whose records end before the link DWORDs and so asked nothing, and **53** with a geometry key
  genuinely absent from their own stream. The first of those three was attributed to the wrong link when it was
  first split — it was described as GAOs with `materialKey == 0`, skipped before any lookup — and the manifest
  now says otherwise: in all 177 of those levels `gao_without_geometry_link == version13_objects`, so every GAO
  there carries the `0xffffffff` *geometry* sentinel and asks for no record of any kind, which is why none of
  them holds a type-1 record its own GAO names (22 type-1 records across all 177 resources, none named).
  53 the resolver got `levels_attempted 53`, `records_resolved 0`, `levels_assembled 0`,
  `keys_absent_from_archive 0`, `external_resources_read 228`, `cap_refusals 0`, against a key map of `108128`
  record keys of which `14664` are held by more than one resource. Read together: the keys the levels name are
  *in* the archive — never absent — but a record key is not a resource selector, because the archive puts the
  same record key in many resources' streams. "Find the one resource that holds this key and take the record
  from it" therefore cannot be the rule, and the per-level caps are not what stopped anything.
  The refusal total did not add up either, and that gap is a fact about the instrument: 476 links were refused
  while 348 were classified (123 with several holders or several matching records, 225 with one holder that
  carries no record of the asked type — of which 111 do carry that type under a *different* key, the shape a
  link naming a file rather than a record would have). Schema 5 is where the report checker requires the two
  totals to be equal, and the two classes that can close the sum are counted separately now:
  `refusals_from_cache` (the same dead key asked again by the same level, which is one fact about the archive,
  not four) and `empty_records` (a record of the right key and type with no bytes behind it). The run that
  followed answered it: `refusals_from_cache 128`, `empty_records 0` — the 128 were levels asking again about a
  key the archive had already refused, and the archive holds no zero-length geometry record under those keys.
  What the 111 says is the shape of the next candidate rule: a link whose key names exactly one resource, where
  that resource holds the asked record type under another key, may be a link naming a *file* rather than a
  record, and taking the geometry that file offers would be the rule. Whether it recovers levels is a per-level
  question — a level with one link left unresolvable is still not walkable — so `cross_resource
  .levels_recoverable_by_file_link_rule` counts the levels whose *every* distinct refusal has that shape, and
  `tests/test_tmnt_pc_big42_walk_host.cpp`'s own fixture carries one such level alongside one the current rule
  already recovers, which is what makes the counter checkable before any archive has to tell us whether it
  works. The run answered it, and the answer is that the rule does not follow: **8 of the 53** levels have every
  distinct refusal of that shape, but `that_type_unique_in_its_holder` came back **28** against
  `that_type_held_under_another_key` **111**. So in 83 of those 111 links the holding resource keeps *several*
  geometry records, and "take the geometry the file offers" would have to choose between them — the choice this
  reader refuses to invent anywhere else, and one the archive has not been observed to make for us. The
  candidate is therefore not a bound to widen or a lookup to add: it needs a selector the format has not yet
  been shown to carry. That is a question for a probe that dumps one of the 8 levels' holding resources and
  lists its records — what order, what counts, whether one is flagged — not for another counter, and until it
  answers, the resolver stays unattached and coverage stays 269 of 748.
  * The non-geometry rule (`e3e5940`). A visual link whose geometry key is held in the archive only by records of
    other types is not a refusal. Ray1Map's `GeometricObject` allows PAG, CAM, STR and other objects under a visual,
    so such a link names an object the static geometry path does not draw. The walk-host now counts those links in
    `cross_resource.non_geometry_links_skipped`: **177** on the real archive, where `records_refused` is **0** (it was
    177 before the rule, split across `keys_ambiguous` 24, `unique_holder_without_that_record_type` 114 and
    `refusals_from_cache` 39). The count is a classification, not recovered geometry: `levels_assembled` stays
    **0** and `levels_grounded` stays **0**. The 15 levels in that bucket still have no geometry to draw.
  * What other projects do with the same question. Ray1Map (`Assets/Scripts/Games/Jade/LOA/LOA_Loader.cs`,
    `CreateFileDictionaries`) resolves a Jade key through one dictionary over every FAT and PAK entry,
    `FileInfos[file.Key] = fileInfo`, so a repeated key takes the last entry and is never refused. pop-bf-lab
    (`bf_lab/archives.py`, `bf_lab/level_scene.py`) keys its FAT the same way. This linker refuses an ambiguous key,
    which is stricter than both. The refusal does not change the result here: each of the 24 keys that were
    ambiguous before the non-geometry rule has no type-1 holder anywhere in the archive, so a last-wins choice
    would land on a non-geometry record and be skipped. The GAO layout differs from pop-bf-lab by a consistent
    4 bytes (its matrix at name+26 against name+30 here, its visual link at name+118 against name+122). That is a
    Prince of Persia layout and was not adopted. The TMNT placement offset is the one that decodes with 0 refusals.
  * The next question this points at: Ray1Map's `GeometricObject` admits PAG, CAM and STR as a visual, so the 15
    levels may be object sets whose visual is a particle, camera or string rather than a level mesh. That is a
    hypothesis for the next measurement, not a finding.
  * Version 12 against version 13, measured on the real archive (CI `pc_real_archive`, run 45017504322, artifact
    `docs/artifacts/pc_big42_walk_host.json`, key `gao_version12_census`). The reader refuses a level whose GAOs are
    all version 12 (180 levels hold 11 such GAOs, none version 13). The census asks whether a version-12 GAO's
    visual link, read at the version-13 offset, names a geometry record. Of the 98 named version-12 GAOs in the
    archive, none names a geometry record at that offset. Seven carry the visual flag (5 absent from the archive,
    2 with no geometry record); 91 do not (72 absent, 18 with no geometry record, 1 link outside the object). The
    census draws nothing and changes no classification. Read against the same offset, the version gate is not
    what hides these levels' geometry, and the 0 `levels_assembled` stays as measured.
  * Ray1Map's Jade code, read on its `master` at commit `a619c0d` (not run). `OBJ_GameObject_Visual` reads the
    version-13 block only inside `if (!Loader.IsBinaryData)`, so a binary TMNT archive does not read it. The FAT
    entry is an 8-byte record, with the offset at +0 and the key at +4 (`BIG_FatFile.cs`). Its `LevelInfo` list
    holds 952 entries: 748 `WOW` and 204 `WOL`. The 748 `WOW` names match, one for one, the 748 levels in
    `docs/artifacts/pc_big42_levels.json`. The repository has no licence file at its root, only `README.md`, so
    its list is read from the clone and not copied into this repository.
  * What the 401 refused levels hold, measured on `docs/artifacts/pc_big42_levels.json` (`refused`). Of the 401,
    17 contain any type-1 (GEO) record, 0 have a linked object and 0 render one. Their names are managers, GFX,
    camera and visual-manager files, not level meshes. The 347 grounded levels hold 3,443,601 triangles, 343 of
    them with a spawn. Ray1Map's `GRO_Type.PAG = 11` is `PAG_ParticleGeneratorObject`, so the 1,320 visual
    links to type 11 are particle emitters and not level meshes. The static-geometry question is therefore
    closed for this decoder. What remains open is gameplay, which the repository does not implement.
  * The probe ran, on data the phone itself produced rather than on a fixture. A single captured resource
    (`tmnt-bf-entry-13.bin`, 485 376 bytes, BIG v42 entry 13 as read off the device) is accepted by the shipped
    `TmntPcResourceDecoder` once its capture's own 4-byte stored-size prefix is skipped — that prefix is
    `0x000767fc` = 485 372, the rest of the file — and returns 919 879 decoded bytes in 8 chunks that
    `TmntPcFileEntryReader` accepts as exactly 419 tiled records. So the app's read path is confirmed end to
    end against bytes taken out of the real archive, and the framing it assumes for *records* is the framing the
    device's own dump presents.
  * What that resource contains answers one adjacent question and asks a new one. It holds 77 version-13 `.gao`
    records, 73 of which name a geometry key that resolves to a type-1 record *in the same stream* — and the
    reader refused all 73, correctly: those records are skinned actor meshes, whose words at +32/+36 are
    `0xF0CEFACE` and `1` (the element-data marker documented for the PS2 layout in `PS2_RESEARCH.md`) rather
    than a group count and `metadata == 0`. The refusal is the format's, not a bound's. Two gaos do resolve to
    static-looking records, and their geometry and material keys are consecutive (`Weapon_BlackGator.gao` →
    `0x2a003359`, `0x2a00335a`), which is the best local evidence available that the link offset
    `nameBytes + 122` (plus 24 when the extended-link flag is set) is read at the right place — so the 54-level
    bucket of "records too short to name a link" is not an off-by-N in that formula, at least not one this
    sample can show.
  * **The naming counts found one real over-restriction, and it is fixed.** Counting how many type-1 records a
    refused level holds against how many its GAOs names turned up 63 levels that name a record sitting in their
    own resource and still assemble nothing — 37 of the 53 "key absent here" bucket and 26 of the 54
    "records too short" bucket. For those levels the reader was not missing bytes: it was dropping the object
    before the lookup, because the GAO's *material* link was the "none" value and the code skipped the whole
    object on that. That rule was the stricter of two rules about the same absent thing — an object whose
    material key is non-zero and names no pack here is drawn and counted as an unresolved reference — and a
    level's floor is not something to lose to it. `TmntPcSceneReader` now skips an object only when the
    *geometry* link says there is none, attaches no record under the material key when it is zero (a
    `unique(0)` would otherwise return whatever single record lives under key 0), and still counts
    `gaoWithoutMaterialLink` so the shape stays visible. What this recovers on the archive is the next run's
    number, not this one's: 63 is the count of levels the old rule could have been blocking, and whether their
    records parse as static geometry and place finitely is exactly what the walk measures.
    The run after the change measured it, and the answer is that the material rule was not what blocked those
    levels: the whole-archive report came back byte-identical (same `stages`, same `refusal_shapes`, same
    coverage), so a level whose GAO names a local record still refuses for what happens *after* the link —
    placement or the static subset. The rule stays because it was wrong on its own terms, not because it was
    expensive, and no coverage is claimed for it. `docs/artifacts/pc_big42_levels.json` now carries
    `linked_objects` and `rejected_geometry_records` per refused level, which is what tells those two apart on
    the next run; expecting a report to change without a per-row field to point at is how a bucket ends up
    explained by the wrong cause again.
  * The 180 "no version-13 GAO in the chain" levels got their own answer from the same counts and it is a
    negative one: across all 180 of them the resources hold 2 type-1 records in total, none of them named.
    These are not levels whose geometry is waiting for a rule — there is no geometry in the file to link. No
    link rule, local or cross-resource, recovers them: a wider bound or a resolver cannot supply bytes the
    resource does not contain, and those levels stay refused until something says where their geometry is.
  * The gap's remaining shape is now instrumented instead of argued. `TmntPcSceneReader` reports
    `geometryRecordsHere` / `geometryRecordsNamedHere` — how many type-1 records a resource holds and how many
    at least one version-13 GAO names — and the walk sums them over the refused levels in `geometry_naming`.
    Those two numbers are what tell a level whose geometry sits unnamed in its own file from a level whose
    bytes genuinely live in another resource, and no cross-resource counter can distinguish them, which is why
    the distinction was previously only inferred from `duplicate_geometry_keys == 0`. `tools/tmnt_pc_big42_walk_host.cpp`'s
    fixture pins the unnamed shape (3 type-1 records, 0 named) and `tests/test_tmnt_pc_geometry_reader.cpp` pins
    the opposite one (2 records, 2 named, refused for ambiguity rather than for a missing name), so a report
    that confuses the two fails a test before it can be quoted.
  * The same walk now writes `docs/artifacts/pc_big42_levels.json`: every grounded level with the archive index
    the app loads it by, and every refused `_wow` level with its refusal shape and its two naming counts — in
    full, not sampled, because a list someone has to cap is a list someone has to trust. Nothing in the app
    reads that file yet; a picker built from it is the next step, and the tie between manifest and report is
    checked in `validate` (skipped, not passed, until the first run that produces it).
  * `docs/artifacts/pc_big42_entries.json` is the same walk's list of *every* entry in archive order — index,
    name, and the two flags the gates read (`_wow`, `.bin`). It maps the index the walk's rows and manifest use,
    which is what made the sentence above checkable at all: "entry 13" is a claim about an ordering, and until
    the ordering was committed nobody could say what entry 13 was. (It is *not* a map from the device's picker,
    which numbers the list the app built for itself; saying so is part of why the file exists.) The tie is checked twice: the
    index's own flags are re-derived from its names, and its counts are compared with the walk report's
    (`tools/pc_lift_report_check.py`), so an index and a report from different archives cannot both stand.

  What is *not* claimed: the app's level-load path does not attach the resolver — and the archive run says
  that is where it stays: re-attempting the 15 refused levels whose geometry key has no record in their own
  resource, the resolver recovers 0 of the 15 it re-attempts (`cross_resource.levels_assembled`, recomputable),
  with no key resolving to a foreign record anywhere in the pass. Attaching it would ship a full-archive scan
  per level load for a measured return of nothing, so the resolver stays a tool-side instrument and the parity
  question is closed by that number, not by argument. The 180 (no version-13
  GAO in the chain) and the 15 (linked objects whose triangles all fell outside the bounds) are separate work
  behind it. The typed resolution stays — a foreign record sharing a key must not cost a level its geometry,
  tested in both directions — but it is credited with no coverage it did not produce.
* **The comparison and the palette measurement** (introduced at schema 7, second block). The walk now also aggregates the
  grounded population's record types and GAO versions, so "no level hides its geometry under a record type the
  assembler has never been shown" is answered by two histograms beside each other rather than by the refused
  one alone — and the answer is now measured rather than inferred: the grounded rows hold 13,217 type-1 records against 18 across the whole refused population, and the type keys refused resources do carry (0, 4, 5, 52,
  56, 60, 64, …) all appear in grounded resources too. No record type is abundant in refused rows and absent
  from grounded ones, so "some other type hides level geometry here" has no byte behind it, and version-12 GAOs
  turn up inside working levels as well (80 of them), which closes the other half: v12 records are not a level
  format the reader refuses, they are non-geometry records that happen to be versioned 12.
  `palette_channels` measures the palettes the scene reader retained for the levels that *do*
  assemble: per-channel counts of zero and `0xFF` bytes, per-channel means, how many retained candidates have
  exactly one constant channel and at which position — the fact that settles which of the four diagnostic
  byte orders the GLES path keeps: of 1203 retained candidates, 1171 have a palette filling the reader's
  1024-byte array, and of those 823 have exactly one constant channel and it is at byte 3, which is 0xFF in 87.8% of the measured entries at mean 238. Alpha-last is the archive's own statement, so ARGB and ABGR are
  out of the on-device cycle entirely (`g_paletteChannelMode ^= 1` in `tmnt_jni.cpp`, and the mode button now
  offers RGBA/BGRA only); whether byte 0 is R or B is *not* settled by this measurement — the per-channel means
  97.4/107/113 are colorimetry, not order, and 298 palettes have no single constant channel at all — so the
  toggle stays and no default is asserted. A candidate whose palette does
  not fill the reader's fixed 1024-byte array is counted and excluded (`candidates_retained` vs
  `candidates_fully_populated`), because padding zeros would otherwise be read as a channel value; the helper is
  tested against a mesh built inside `--self-test`, so the measurement is not first exercised on a 757 MB run.
* **The 0-sum of `linked_objects` was a field mapping, and schema 8 says so.** The archive report summed
  `linked_objects` to zero over the refused rows while 15 rows carried the label "linked objects, no triangle
  inside the bounds" — and reading both counters in the walk host showed why: the labels are computed from
  `sceneStats.linkedObjects` (the GAO resolved a key and its placement decoded) while the row copied
  `sceneStats.renderedObjects` (the instance survived geometry parsing and reached the combined mesh). Both
  numbers were true, of different things; one field name hid that. The manifest now carries
  `linked_objects` and `rendered_objects` side by side, the refusal-shape labels keep their placement-accepted
  source, and `levels_over_instance_cap` — a cap the scene reader enforces on the render pass — counts the
  render counter it guards. The JNI load messages quote both ("24 linked objects, 0 rendered") because the
  app-side sentence had the same conflation. Nothing about coverage changes; the point is that the tool can
  now tell "no GAO linked" from "linked and then thrown away", which is the pair the 15 rows and the 177 rows
  differ on — and the re-run reads out the pair: the 0 labelled rows carry 0 linked objects and 0 rejected geometry records under schema 17 (the Ray1Map layout), so the 15 rows and 27 thrown-away objects that schema 12 measured are no longer there; all four other refusal classes
  show 0 linked and 0 rendered, so the labels and the sums now describe the same walk. The grounded side of
  the same pair — 16,193 linked against 14,689 rendered over the 269 working levels, with 184 of them losing
  at least one instance at expansion — is the reminder that "linked, then rejected" is normal even in levels
  that walk fine, not a symptom the 15 suffer uniquely.
  * The guard for the shipped copy of the manifest paid for itself immediately: `test_pc_levels_manifest_asset`
    failed because the walk job `cp`'d the manifest into `app/src/main/assets/` but staged only `docs/artifacts`
    for commit, so the tree carried an asset one generation behind the artifact it claims to copy. The asset
    path is staged now, and the test is what makes the two stay together.
* **Why the actor layer is a census question now, not a dump question** (schema 9 for the causes, 10 for the
  values, 11 for the resources the name gate skips). The one real actor-shaped capture ever taken byte-for-byte
  from a device (its records are named `ACT_Enemy_BlackGator.gao` and friends — a *record* name inside the
  stream, not an entry in the archive, which is the distinction that took a cycle and a committed index to see)
  carries 79 `".gao"`
  records of its own, 77 of them version 13, and 73 of its 75 type-1 records are linked by those GAOs —
  the actor is assembled by the same mechanism a level is, and what refuses it is the geometry reader's
  header stage, not the absence of a format. The reader's combined refusal is now decomposed: every header
  condition is a named bit in `TmntPcGeometryDiagnostics` (surviving the diagnostic reset that `fail`
  performs), the scene reader counts per-bit and counts parse-stage rejections separately from the later
  stages that also raise `rejectedGeometry`, and the walk carries the seven buckets per row and in two
  archive-wide totals (main pass, link pass). In the capture, of the 75 type-1 records, 70 fire
  exactly `group_count | metadata`, 3 add `colors` to those two, and
  2 carry foreign revisions (331 and 445) — and what fires the first pair is that the word `0xF0CEFACE`
  sits exactly where the reader reads `groupCount` and a 1 exactly where it reads `metadata`. One reading
  is that actor headers carry a word level headers do not, shifting every field after it; the census
  over all resources is what tells that apart from "these fields really are refused", because under
  the shifted-word reading `group_count` rejections would form a broad population whose `metadata`
  partners are all 1, while a genuine refusal would show varied values in both. The archive has answered the
  first half for the resources the walk opens, and none of it looks like BlackGator: 67 linked geometry records are refused at the header stage across the 1,709 `.bin` resources, and the dominant cause is `colors` at 35 — not the `group_count | metadata` pair, which is the minority (32 with `vertex_count`, and none with `metadata` alone, since equal populations would be the signature of the shift). The values put a
  number on each of those shapes (`geometry_reject_values`, schema 10: sentinel/zero/other for `groupCount`,
  one/other for `metadata`, flag/other for `hasColors`): those 32 are `groupCount == 0` and none of them is the marker, and the 0 metadata words are neither 0 nor 1 — no refused header carries a metadata word outside those two values, so there is no shifted-word population here. So the level population is an ordinary refusal of degenerate header shapes, and nothing about it bears on the actor reading. `type_or_revision` fires 0 times over the same population: every
  geometry record any GAO in this archive links is revision 13, so the actor question is *which optional
  sections these headers declare*, not which version to accept.
  * What the census above cannot say, and what came back when schema 11 said it anyway. The walk gates on the
    `.bin` name, so the 146 entries it skips were outside that population, and reading them turned the question
    around instead of answering it: the walk probes all 146 of them and parses 0 as a record container, because
    they are `.mgb` movies and `.mft` font atlases plus one icon and one `.grs`. There is no actor half of this
    archive for the level census to have missed — every resource that carries `".gao"` records is a `.bin` and
    was already counted, and the 1,855 entries of this archive's index include 0 whose name ends `.gao`.
    Which leaves the capture, and the capture is not this archive: entry 13 here *is*
    `Enemy_BlackGator_wow_ff048bb2.bin`, its decode is 1,359,819 bytes and it reports no geometry refusal at
    all, while the dumped file decodes to a shorter stream of a different record set. So the marker sitting in
    those two header slots is a fact about some other build's actor resources, and the reading that came with
    it — an actor header carrying one word a level header lacks — has now been tested and dropped: deleting one
    header word at each of the ten positions recovers no parse of the capture's refused records, at any
    position, while the same probe against a record with a word genuinely inserted recovers exactly that
    position. Both halves are pinned in the walk host's self-test, so the negative is a measurement and not a
    quiet instrument. The consequence for the port is concrete rather than editorial: no relaxation of the
    geometry header is justified by the actor question any more, and the one cause that still refuses records on its own is `colors`, at 35 of its 67 header refusals — which is what the next census counts signatures for, since
    a record that refuses *only* for its colour section is a different amount of work from one that refuses for
    four reasons at once.
  * What schema 12 adds, before any of it is read: the *combination* each refusal carries. Per-cause counts
    answer "which checks fire"; they cannot answer "how many records would a single reader change open",
    because a record that trips three checks is counted in all three of those columns. So the scene reader now
    keeps one counter per subset of the seven causes (`rejectedGeometrySignatures`, keyed by the bit mask the
    report publishes as `cause_bit_map`), plus the single-bit case as its own array, and the walk reports the
    histogram and the single-cause totals for each of its three populations. `tests/
    test_tmnt_pc_geometry_reader.cpp` pins what the arrays mean at the reader level — one colours-only refusal
    and one three-cause refusal land in different buckets and only the first raises an `alone` count — and
    `tools/pc_lift_report_check.py` refuses any report whose `*_reject_alone` is not recomputable from its
    `*_reject_signatures`, so the number a decision would be taken on is a projection of the census rather than
    a second opinion next to it. Whether the PC colour section is worth implementing is the question this
    answers, and the answer came back with the artifact: of the 67 header refusals, 35 records refuse for the colour requirement and nothing else. The histogram now has two non-empty buckets and no more — 35 `colors` alone, and 32 that trip `group_count` together with `vertex_count` (the records whose group count is zero), with no record in any other bucket — and they add to the failure count exactly, which is what the checker insists on. Schema 12 counted 1,531 refusals and 1,331 colour-only records under the reader that the Ray1Map layout replaced; those figures are no longer produced and are not quoted as current.
  * The colour section is no longer the largest thing standing between this reader and this archive's geometry: under the Ray1Map layout it is read, and the colour-only refusals that remain stand at 52% of the refusals, and they are the open item the next census measures. The step
    after that is decided by schema 13, which splits the `colors` cause into the four shapes it can actually be
    — a flag with no colour count declared behind it, a flag whose count is exactly one entry per vertex (the
    shape a colour array would have), a flag with some other count, and an impossible count with no flag —
    because "parse the colour array" is only a plan for records whose header says one exists. The reason buckets
    are the archive's to fill in; the buckets themselves are pinned here, and the fixture's actor resource
    carries a record of the second kind — one entry per vertex, with an array of tints actually present in
    its bytes — so the split cannot silently become a no-op and the next question has something to be asked
    of locally.
  * That next question is not "is a colour count declared" but "does the declared array have a place in
    this record", and the archive answers that one too. The header says where the array *begins* only if
    the sections that follow it are where the header says they are, so the reader now asks each candidate
    the record's own arithmetic: the array at float3 or float4 per vertex, in front of the positions,
    between the UVs and the group table, or as the tail; and each candidate is judged by whether the group
    table read *through* it is still a group table, whether the face indices still land inside the vertex
    array, whether the positions and UVs are still finite, and — for the array itself — whether every
    component is a number inside [0,1], which is where a tint differs from a coordinate. A candidate that
    puts the array in the wrong place moves the group table off the group table, so most records settle
    themselves; `app/src/main/cpp/resources/tmnt_pc_geometry_color_section.h` is that measurement and
    nothing else, and `tests/test_tmnt_pc_geometry_color_section.cpp` holds it to account on records whose
    truth is known, including the three that must *not* produce an answer: a record carrying no array, an
    array of coordinates, and — written by hand, because no generator does it by accident — a record whose
    group and face tables repeat at exactly an array's width apart, where two placements really are
    equally consistent. That last one is reported as ambiguous rather than resolved, which is the rule that
    keeps the whole census from becoming a place where a guess could sit.
  * The consequence for the port is deliberately narrow at first: the geometry reader's acceptance rules are
    unchanged — the level path still calls `parse`, which reads no colour section — so `color_sections` (and
    its `link_pass_`/`not_bin_` twins) counts what the archive would give up if and only if the reading is
    confirmed, and the refusal census above stays comparable because nothing in it moved. Each block carries
    both halves of the question: `probed`/`accepted`/`ambiguous`/`refused` are what the records said about the
    six candidate readings, and `would_parse` with `recovery_shortfalls` is what the shipped colour-aware entry
    point makes of the records that said yes, with the triangles and source vertices it would build. Those two
    views have to agree record for record (`tools/pc_lift_report_check.py` fails a report where they do not),
    because a located array that the reader's own walk then refuses is the shape of a mistake, and it is a
    number the walk reports rather than hides. Wiring the confirmed layout into the accepted path is the step
    after this one; it is taken on this artifact's numbers, and not on the fixture's.
  * The reading is not left as a number either: `TmntPcGeometryReader::parseWithColorSection` is the geometry
    reader with that confirmed section actually consumed — positions, normals, UVs, groups and faces walked at
    the offsets the record named, and the tints expanded onto the triangle-vertex stream where the renderer's
    colour attribute already expects them. `tests/test_tmnt_pc_geometry_reader.cpp` pins what that has to mean:
    the mesh it builds is the mesh the plain parse builds from the same sections, vertex for vertex, with the
    colours added and the formerly-opaque tail accounted for; a float4 array keeps the file's alpha rather than
    the reader's; and a record whose array is followed by unexplained bytes is refused, because a tail array is
    only believed when it is what is left. What is *not* in this build is the call: the level path still asks
    for the plain parse, so the accepted set, the grounded levels and every refusal count above are unchanged.
    The flip was to be taken on this artifact's `color_sections`, and the archive has answered it: at schema 14
    no level record confirmed any of the six readings, so the call stays where it is. The colour-aware entry
    point stays as the measured, tested alternative it would use, and it is not wired in on a count of zero.
  * The width census (schema 15) asks the question a refusal count cannot: when a record's own bytes leave a
    tail after its face table, how many bytes per declared vertex are left over? `color_census` counts the six
    probe candidates of every probed record (`verdicts`, which total six per probed record), and gives every
    probed record exactly one width bucket (`tail_widths`, which total the probed count). Two of the buckets are
    not widths: `not_whole_or_over_30` is a leftover that is not a whole number of bytes per vertex, and
    `not_reached` is a candidate that stopped before the face table, so it measured nothing. A width that many
    records share, in the level population, is the candidate for a layout; a population with no shared width
    says the reading is not a width this probe can find, and the colour section is dropped rather than guessed.
    `tools/pc_lift_report_check.py` enforces both partitions, and `tests/test_tmnt_pc_geometry_reader.cpp` drives
    the same census on records whose leftover is known by construction. The first real-archive census is in
    `docs/artifacts/pc_big42_walk_host.json` (schema 15), and it answers two things without a width. No level
    record's colour candidate is accepted, and no tail candidate reached its face table, so the `tail_widths`
    of the level population hold only the `not_reached` bucket and there is no width to adopt. The reason the
    tail candidate stops before its face table is not yet measured; the next instrument has to say at which
    stage (positions, UVs, groups) each candidate stops, per placement, before any layout is proposed.
    That stage census is now measured (schema 16, `color_census.stages`), and it closes the colour lead for
    these records. Of the 1,300 level records that refuse for colours, the control that assumes no colour array
    stops at the group table in 897 (a group with no triangles, or a negative material slot), and in the other
    403 the group table passes its rule while the face table runs past the end of the record. The tail candidates
    stop at exactly the same steps, stage for stage, so a 12- or 16-byte colour array at the end of the body does
    not explain them; the in-body candidates mostly reach the face table and fail there. Because no record reaches
    an exact face table, the width census has nothing to read. The group rule is weak on its own (it only checks
    for a zero count and a negative slot, and nothing measured here says how often it passes by chance), so the 403 are a weaker claim than the 897: what is solid is
    that no tested layout gives the same consistent walk for every record. The colour section is therefore not the
    reason these records refuse; their header counts or body layout are what the next measurement has to examine.
  The fixture walks the end-to-end path (`--self-test` refuses an external
  metadata-7 geometry and pins the exact emitted block — including that the fixture's per-vertex record is
  probed once, accepted once, and located in the tail at three floats, with the level and link-pass
  populations showing an empty census because neither contains such a record),
  `tests/test_tmnt_pc_geometry_reader.cpp` pins the bit classification including the captured pair, and the
  checker rejects a census whose buckets do not add up to its denominator, whose probe outcomes do not
  partition what was probed, or whose probe claims to have asked more records than the reason and single-cause
  censuses allow.
  No reader rule changed: the relaxation the census might justify is a decision, and this turn commits
  only the instrument.

* **The refused levels are judged on their records, not their names** (introduced at schema 7 of the walk). The
  tool's own pass over each FileEntry stream now emits `record_types` — the eight commonest payload types in
  that resource — and `gao_versions`, the version word of every `".gao"` record it holds, whether or not the
  assembler would accept it, aggregated per refusal shape in `refused_record_types` and per level in the
  manifest. Two things are decided by that and by nothing before it: whether a `_wow` resource classified as
  "no version-13 GAO" holds GAOs of *another* version (a layout the reader simply does not read yet, and the
  one finding that would turn refused levels into work rather than into a negative result), and whether the
  ancillary-name buckets contain any geometry-typed records at all. The label
  `record_types_are_top_eight_samples` is in the report because these histograms are samples of each
  resource's type list, and `tools/pc_lift_report_check.py` fails a report that drops it — the sum over a
  shape is a sum of the eight commonest types, not a census. No coverage claim is made from any of this until
  a run commits the numbers.
* **What the 479 refusals are, now that the manifest names them.** Sorting every refused `_wow` resource by the
  tag the archive itself puts in the file name gives 457 with an ancillary tag — 162 `_NG_`, 156 `_SND_`,
  101 `_GFX_`, 15 `_Accessories_`, 23 camera, 2 Wii — and 22 without one, which are manager and shared-actor
  files (`Global_wow`, `Base_wow`, `Enemies_Manager_wow`, `Projectiles_wow`, `DialogEvents_wow`, chapter
  `CH_*` data). Not one of them is a level's geometry file. The independent check is the geometry: 401 of the
  479 hold no type-1 record that any of their GAOs names, and of the 78 that do name one, 75 are `_GFX_` effect
  packs, one is a camera, and the two exceptions are `0700_SkyBox_wow` and `Bandana_wow` — both of which *do*
  assemble objects and have no triangle inside the walkable bounds, which is what a skybox and a head accessory
  should do. So the coverage sentence this file has carried, "269 of the 748 `_wow`-named resources", is a
  count of `_wow` files, not of levels: by the archive's own naming the level-geometry files are 269, and all
  269 are assembled and walkable. The limit of that claim is stated with it — the `_SND_`/`_GFX_`/`_NG_` tags
  are a naming convention this reader cannot prove, and the strongest form of the sentence is the pair
  "269 level files ground; 457 of the 479 that do not carry an ancillary tag and 401 of them contain no named
  geometry at all".
  The record-type histograms now say the same thing without the names. The 180 "no version-13 GAO" resources are
  built from 799 type-0 records, 174 `".wow"` records, 175 of the `0x0FF7C0DE` sentinel record, 171 of type 255
  and 8 `".gao"` records — the `.wow` payload, its terminator, and metadata, with no geometry to link. Version-12
  GAOs do exist in the archive and are not read: 18 of them, in 11 refused resources, and each of those resources
  holds at most two type-1 records, so accepting version 12 would recover no level — that hypothesis is now
  closed by measurement rather than by argument. And of the 479 refused resources, 83 have a geometry-typed record
  in their (top-eight, sampled) type list at all, 77 of them carrying an ancillary name. What remains unproven is
  the reverse direction: that no level's geometry is hidden under a record type the assembler has never been
  shown, which would need the type histogram of the *grounded* population to compare against.
  * `docs/artifacts/pc_big42_levels.json` is now bundled in the APK as `app/src/main/assets/pc_big42_levels.json`
    (the walk job copies it, and `tests/test_pc_levels_manifest_asset.py` fails the suite if the two differ),
    and the resource picker filters itself to those indices when the chosen archive's byte size matches the
    manifest's — a coarse identity check, labelled in the UI as such, with the full 1,855-row list one button
    away and the picker falling back to it whenever the manifest does not apply. What the app embeds is
    therefore a measurement of *which indices assemble* plus names and sizes, not resource bytes: the game data
    is still read only from the user's own file, at the moment they pick it.
* **269 walkable levels is the coverage as measured, and the 479 gap now has a shape.** Of 748 `_wow`-named
  resources, 269 assemble into a static mesh with a floor and 479 do not; the other 954 `.bin` resources never produced
  linked geometry because they are not levels. The next report splits every stage by name
  (`stage_kinds`), so "a level this reader cannot assemble" and "not a level" stop being conflated — that
  difference is the actual size of the remaining port work, and it is the number to read off the artifact
  rather than to argue about.
* **Seven resources still fail, and they fail on their bytes.** Four hit the output budget with blocks
  declaring gigabytes, two have a block extending past the stored resource, one has a half-empty size pair.
  The report now lists every such row verbatim (`decode_failures`) instead of only the largest blocked
  examples, because "which seven, and how" is the whole question a cap cannot answer.

The walk is a host measurement: it exercises the same functions the APK calls, but it says nothing about
pixels, and the 7 refused resources are reported as refusals, not as a format this port supports.

## Trying it on a phone

The first build that contains this path is prerelease `android-preview-44690240869`
("TMNT Android debug preview 288"), published by run `44690240869` from `e564aee`: an
arm64 debug APK of 16,092,076 bytes, SHA-256
`60957e4b5e509e97b4750a76d33b9915ebee0d496cfe63eaff6fa2dc0c97e17b`, with that digest also in
the release's `tmnt2007-debug-arm64.sha256`. It has been installed on one device
(run `44690240869`, TECNO KL4, Android API 34), which is what the section above records;
what it still does not have is a rendering or gameplay verdict.

1. Download `app-debug.apk` from that release and install it (`adb install -r app-debug.apk`,
   or open it in a browser that is allowed to install unknown apps; it is a debug-signed build).
2. Main menu → **PC BIG v42: выбрать turtles.bf** → the PC game's `turtles.bf`. No folder scan
   needs to run first, and picking the archive in the OBJ importer will not reach this path.
3. Tap a `*.bin` row, then **Пройтись по уровню** in the dialog. The report area prints the
   loader's own verdict and the viewer opens only if it begins
   `Loaded PC walkable level preview from BIG v42 #`.
4. In the viewer: the left stick walks, the right stick or a drag orbits the camera, the round
   button jumps. A gamepad works as well.

The readings, decided before the run rather than after it: a floor you can stand on and walk
across is the first evidence that the face filter picks the walkable surface of a real level.
Standing on nothing, or falling immediately, means the measured up axis or the per-cell spawn is
wrong for that resource, and the two horizontal-area percentages in the printed message are the
numbers to report. A dialog titled `По полу пройти не удалось` means the decode or the sentinel
check failed, and its text is the whole report. No outcome here makes this a playable port: the
body is a labelled box, and materials, walls, ceilings, characters and scripted gameplay are
not loaded.

## What this does not prove / next gate

This is meaningful native PC geometry, UV/group-link candidate, and indexed-texture-chain support, but **not** a playable-port milestone. An experimental GLES2 path now uploads retained index/palette textures, uses geometry-group ranges and UVs, and exposes RGBA/BGRA/ARGB/ABGR channel swizzles through a touch control. These modes are diagnostics, not evidence of the source palette format. The change passed the ARM64 Actions build in run `44495299319`, but has not had a device rendering test; the candidate group-to-texture links have not been visually confirmed. `.wow` world membership/visibility and a complete level are not established. Animated/skinned objects, collision, audio, game scripts, progression, save integration, and Android device gameplay remain unimplemented or unverified. The next gates are device rendering tests, then establish palette channel order and visual material assignment against direct PC evidence. Do not revive the rejected raw-prefix `.wow` guess or use PS2 assets/coordinate assumptions as evidence for PC.
