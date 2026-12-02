# Gameplay systems: what exists, what is blocked, what to do next

This page lists the six gameplay systems the PC port still needs, with what the repository actually
contains for each one. "Exists" means code is present; it does not mean the behaviour was verified on a
device. Device evidence so far comes only from diagnostic logs and screenshots the user supplied, and those
show the walk preview loading and the viewer opening, not a playable game.

Reference used for the decoding plan: Ray1Map at commit `a619c0d` (`BinarySerializer/Ray1Map`), which
contains Jade serializers for these formats. It is read for structure only; no code is copied, and its
licence file is absent from the repository root.

| System | Exists in the repository | Blocked by | Reference for the next step |
|---|---|---|---|
| Collision (walk on floor) | `game/pc_scene_collision`, `game/player_proxy`, `game/collision`; PC walk mode in `tmnt_jni.cpp` | Floor is "provisional": it takes near-horizontal faces, with no wall, slope, or step response measured on a device | Ray1Map does not decode collision; verify on device through the `Viewer session` diagnostic line |
| Camera | `game/camera`, camera-relative movement in `game/gameplay` | Follow and bounds are tuned against the PC level bounds only; not checked on a device | Measure with the `Viewer session` line (frames, instances drawn) |
| Controls | `input/input`, touch and gamepad mapping; on-screen controls visible in the user's screenshots | Attack, jump and dodge move only the placeholder box; no game action is bound to a PC asset | None needed for input; the actions need the animation and script systems below |
| Animation | PS2 reader and skinning exist (`resources/ps2_animation_*`, `ps2_skinning`); PS2 is out of scope | PC action clips decode through the same reader (115 kits, see the measurement below), but no skeleton is attached and no object is linked to its action kit yet. The PC geometry reader keeps the skin weights (`tmnt_pc_geometry_reader.cpp`) | `AG/AG_AnimGraph.cs`, `AG/AG_AnimGraphFile.cs`, `MDF/Modifiers/GAO/GAO_ModifierAnimatedGAO.cs` |
| Sound | `audio/audio_engine` (Oboe, PCM s16le only), `audio/sound_reader` (metadata only) | The PC sound data is raw and its reference form is not identified: no RIFF/WAVE record and no 8-byte sound bank exists on the archive (`sound_probe`) | `Serializable/DARE/DARE_SoundParam.cs`, `GameActions/Export/Jade_GameActions_ExportSounds.cs`, `MDF/Modifiers/GEN/GEN_ModifierSound.cs` |
| Progress and saves | `game/save` stores a synthetic record (level id, position, turtle, checksum) | No mission, level-order or trigger data. The save format is not tied to any PC game state | `Serializable/AI/Scripting` and `AI/Links/*` for the AI and trigger structures |

## Decision: the native port is the main route

- The main route is the native port: systems reimplemented in native code from the archive data, measured as above. It does not depend on unwrapping `TMNTGame.exe`.
- The recompilation track (AntiStatic on `TMNTGame.exe`) is paused. Its wrapper is SecuROM v7 (see `docs/PC_RECOMPILATION_STATUS.md`). Work on the unwrapped modules (`TMNT.exe`, `base.dll`, `local.dll`, `DeviceMapper.exe`) continues only as a reference for the runtime behaviour.
- Wine, Winlator and Windows emulators stay out of scope, as the project README requires.

## Order of work, with the reason

1. **Collision and camera on device.** They already run. The next step is measurement: a fall test, a step
   test, and the `Viewer session` line after each. This needs no new format.
2. **Animation.** It is the prerequisite for attack, dodge and any character motion. The first measurement
   is whether the PC GAO records carry skin data and an animation-graph link, counted over the archive.
3. **Sound.** Playback is already in place for PCM. The blocker is the compressed PC format; it needs its own
   measurement before any code.
4. **Progress and scripts.** This is the largest unknown. Missions, triggers and level order all depend on
   the scripting format, which has not been measured for PC at all.

Nothing on this list is finished. Each item is a multi-step decoding task, and steps 2 to 4 each need a
measurement on the user's `turtles.bf` before code is written. The archive is not in the sandbox; it is
available only on Google Drive, and the connector cannot transfer it (100 MB limit), so those measurements
depend on the CI job `pc_real_archive` or on a file the user provides.

## What the real archive index shows (measured, not assumed)

Source: `docs/artifacts/pc_big42_entries.json` (1855 index entries, the committed names from `turtles.bf`,
SHA-256 `f7f8e7ec1b4f058f…`). The archive itself is on Google Drive (`turtles.bf`, 757 573 632 bytes) and is
read only on an ephemeral CI runner by the `pc_real_archive` job (`gdown`, then discarded), so the bytes of
these resources are not in this repository and are not measured here.

| Measure | Value |
|---|---|
| Index entries | 1855 (`.bin` 1709, `.mgb` 104, `.mft` 40, `.ico` 1, `.grs` 1) |
| Resource names containing `_SND_` | 162, all `wow` variant; 161 distinct level prefixes |
| Resource names containing `anim`, `anm`, `skin`, `script`, `trig`, `save`, `mission`, `music`, `wav`, `vag` | 0 each |
| Names containing `cam` | 26 (camera resources) |
| Names containing `ai` | 24 (AI/level-logic resources; names only, not parsed) |

**Animation, scripts, triggers and save data cannot be found by resource name in this index.** The names carry
no marker for them. Their records have to be identified by type and payload, which is not done yet.

## Measured on the archive: skinning weights (CI `ponderation_probe`, `docs/artifacts/pc_big42_ponderation_probe.json`)

- 139 PC geometry records in 86 resources carry the 0xC0DE2002 skinning code. All 139 parse with the Ray1Map layout
  (72-byte list header, then one u32 per weight: vertex index low 16 bits, float upper 16 bits high).
- Across them: 2 812 bone lists, 87 807 weights, 59 685 vertices. Every weight names a vertex of its record, no weight
  is negative or non-finite, every vertex has at least one influence (1: 34 754, 2: 21 740, 3: 3 191), and every
  vertex's weights sum to one within 0.6%. Bone indices run 0–40 (41 distinct).
- The reader accepts 135 of the 139. It now keeps the weights per drawn vertex (`tmnt_pc_geometry_reader.cpp`), and
  leaves the skin empty when any drawn vertex has none. No skeleton is attached yet, so the skin is not applied.
  The bones still need per-frame matrices from an animation record.

## Measured: PC action kits (ACT_Action)

`tools/tmnt_pc_big42_action_probe.cpp` now counts records by their structure before handing them to the PS2 reader.
An ACT_Action record has a 1-byte item count (1 to 32), a loop byte, then 50-byte items whose first eight u32 words
name EVE track lists. The same 50-byte layout as Ray1Map's Montreal `ACT_Action` (CI `action_probe`):

- Records with the shape: 23 183, of which 1 342 hold exactly `2 + 50 × count` bytes. Most of them do not resolve
  their references (below), so the shape alone is weak.
- Track-list references that name a record of the same resource: 9 632 of 490 594.
- Records whose every reference resolves: 3 227. Kits whose every key is one of them: 126, of which the PS2 reader
  accepts 115 (3 177 clips, 142 955 tracks, 1 662 012 keys). The 11 rejections name the quaternion10 decoder.

So the earlier "does not fit the 50-byte layout" count (11 014) came from loose candidates, not from the format.
The PC action format is the Montreal one. What is still missing is the link from each game object to its kit.

## Measured: which objects name those kits (CI `link_probe`, `docs/artifacts/pc_big42_link_probe.json`)

- Of 47 329 `.gao` records, 69 name an accepted kit: 13 through a key of their own resource, 56 through one of another
  resource. Named kits: 115 accepted, 126 structural. The names with kits are characters and enemies (`Leonardo`,
  `Michelangelo`, `Turtles`, `Enemy`, `Boss`, `Gym`, `Nightwatcher`) and numbered level prefixes. Most character
  objects name no kit in this census, so the object-to-kit link is not yet complete.
- Track-list references of the 23 183 act-shaped records resolve against the whole archive in 15 153 of 490 594 cases
  (3.1%), against their own resource in 9 632 (2.0%). Records whose every reference resolves: 3 227, the same count
  either way. Most act-shaped records are therefore not ACT_Action records.
- Keys are not unique: 15 239 keys belong to more than one record. The most repeated one (`0x66038e26`) appears in
  1 507 records. Resolution by key alone is not enough to name a target.

## Measured: all structural action kits now decode (CI `action_probe`, run `46935227426`, `docs/artifacts/pc_big42_action_probe.json`)

- The quaternion10 decoder rejected 11 kits with a norm check of 1e-6. The 10-bit fields can exceed the unit norm by a few
  thousandths after quantisation. The decoder now accepts up to 1% excess and renormalises (`3919d13`, test `tests/test_ps2_animation_reader.cpp`).
- Kits accepted: 115 → 126 of 126 structural kits, rejected 0. Clips 3 177 → 3 227, tracks 142 955 → 144 727, keys 1 662 012 → 1 697 219.
- The object-to-kit link is still incomplete (see the link measurement above). The next animation step is the pose: sampling
  these tracks into per-gizmo transforms and checking them against the skin bones. This is not measured for the PC data yet.

## Measured: sound records (CI `sound_probe`, `docs/artifacts/pc_big42_sound_probe.json`)

- No record of the archive is RIFF/WAVE shaped (0 of 242 983). The PC sound data is raw. Ray1Map's Montreal `SND_Wave`
  reads raw `WaveData` for the same reason.
- The 162 `_SND_` resources hold 25 870 records. Their first bytes are not a recognisable format.
- No bank of 8-byte references with a sound file type (`.wav`, `.wad`, `.wac`, `.wam`, `.waa`, `.snk`, `.msk`, `.smd`)
  exists, with or without a count word. The 3 421 printable 8-byte tables are AI and text records (`.ova` 2 344,
  `.txm` 748, `.wow` 204, `.ofc` 125).
- So the sound references of the PC archive are not in the form Ray1Map reads for Montreal. The next measurement is
  the header of a `_SND_` resource, not a format guess.

## Measured: what the .gao records reference

`gao_reference_targets` counts, for each .gao record, the archive keys its 4-byte words name, grouped by the target's
type and first word. The most-named targets are type 5 (MAT_MTT, 11 048 records), `0x8300387A` (6 159), type 1 (GEO,
5 801), `0x6F61672E` (3 717), type 4 (MAT_MSM, 3 632), type 2 (LIGHT, 2 621). The animation-graph target is not
among the named types yet: its first word has to be matched to a Ray1Map AG_AnimGraphFile record head before it
can be called animation.

**Defect candidate: sound resources reach the level list.** Of the 347 grounded levels, 6 have `_SND_` names:
`1104_SND_wow_ff0edc37.bin` (572 ground triangles, 2 linked objects), `1202_SND_…` (751, 1), `1207_SND_…` (404, 1),
`1804_SND_…` (133, 2), `0309_SND_…` (2304, 23), `0805_SND_…` (40, 5). The pipeline classifies them as
geometry because their bytes decode to triangles, but the name suggests sound. Whether those triangles are real
level geometry or misread bytes is not known. Next step: a targeted census of these six on the archive (CI
`pc_pipeline`), comparing their geometry records with the same-prefix level records. Until then nothing in the
app is changed on this basis.

**Next measurement:** count, on the archive, the object records that carry an ActionData or skin reference to a
kit, and the `_SND_` payload layout. Both need a census change in `tools/tmnt_pc_big42_walk_host.cpp` and one CI run
each.

## Measured: file-level keys (CI `link_probe`, report from `bf68e85`)

Ray1Map resolves a Jade reference through `LOA_Loader.FileInfos`, which is keyed by the FAT key of each entry (`LOA_Loader.cs`,
`file.Key`). The link probe had only matched keys of records inside each resource, so the file-level test was not run before:

- The archive has 1 855 FAT keys, all unique. For the 1 702 entries whose name ends in `_<8 hex>.<ext>`, that hex value equals the
  FAT key in every case. The names therefore carry the key, so a key can be shown as a file name.
- ACT track-list words that equal a FAT key: 1 of 490 594. So the action track lists are not file references in this form, and the
  `act_refs` link is not a file link.
- `.gao` words that equal a FAT key: 247 of all `.gao` words. Too few to be the animation link.

The `.gao` `ActionData` layout (Ray1Map `OBJ_GameObject_ActionData.cs`) names the action kit as a file reference (`ActionKit`), and
the animation graph as a second one (`AnimGraph`, only for version 14 and up). Both are FAT-key references in Ray1Map's reader. The
archive does not show them as FAT keys in a count of 247, so either the `.gao` version differs from that reader's assumption, or the
object header has to be parsed before the reference can be found. Parsing the object header is the next measurement, not a guess.

## Measured: the split turtles.zip (CI `zip_listing`, `docs/artifacts/pc_turtles_zip_listing.json`)

The Drive folder holds `turtles.zip` with `.z01` to `.z05` next to `turtles.bf`. Joined, the set has one member: `turtles.bf`,
757 573 632 bytes, the same size as the archive the other jobs read. So no second archive exists there. Unresolved references
cannot be explained by files outside `turtles.bf`; the cause is still open (the ACT layout, or a reference form not yet read).

## Measured: kit joints are the skin bones (CI `link_probe`, report `9700802`)

The accepted action kits animate gizmo ids, and the skinned PC geometry weights bones per vertex. Counted per resource:

- Resources with skinned geometry: 85. Of those, 80 also hold an accepted kit.
- Skin bones named by those resources: 1 448. Of them, 1 312 are gizmos of the kit in the same resource (90.6%).
- Resources where every skin bone is a gizmo of the kit: 72 of 80.
- Over the whole archive: 41 distinct skin bones (0 to 40), and 40 of them are gizmos of some kit (the largest gizmo is 39).
  Bone 40 is the one that no kit animates.

This is a count of matching ids, not a verified motion. It does say that the kit's tracks address the same joints the skin
uses, which is the link the skinning needs. The keys are still the candidate decoding (Black Gator layout) and have not been
evaluated against a skinned mesh.

## Measured: kit keys against the bind pose (CI `link_probe`, reports `68e6a8c`, `bcb877f`)

Each skin list carries a `Jade_Matrix` bind pose (columns I, J, K, T and a type word, 68 bytes). Compared with the first key of
the kit's track for the same joint (joints named by both the skin and the kit of the same resource: 1 312):

- First translation key equal to the bind translation: 3 of 755 joints with translation keys. Zero translation: 4.
- First rotation key equal to the bind rotation: 21 of 1 312. Equal to its conjugate: 23. Identity (|w| > 0.999): 86.
- No bind basis vector is off unit length (`bind_non_orthonormal` 0).

So the first key of a joint does not hold the bind pose, and it is neither an absolute pose nor a plain delta from it. The
likely reason is that the counts merge every clip of a kit into one first key per joint, so the first key is an arbitrary
frame of an arbitrary action. Next measurement: per clip (`actionKey` of each clip), the frame-0 key of each joint, and whether
some clip holds the bind pose at all. Until then, the key convention is not known and no skinned pose is applied.

## Measured: clip by clip, and the parent hypothesis (CI `link_probe`, reports `b3abd72`, `2244360`, `8e20757`, `c8fbf76`)

- Clips of the kits in resources with skin: 2 734. Clips where at least 80% of the joints match the bind pose: 0. So no clip is
  the rest pose in absolute terms. Joints that match the bind rotation in some clip: 53 (57 for the conjugate); translation: 5.
- Parent hypothesis: each key is the local pose under a bone of the same skin, `inv(B_p) * B_j` (translation in the parent frame).
  Rotation keys match this for 452 of 1 312 joints (19 739 clip-joint pairs). A control with pseudo-random parent rotations gives
  97 joints (312 pairs). So the signal is real, and about a third of the joints are explained.
- Translation: no parent-frame match (0). Without the parent rotation, 40 joints match, which is at chance level.

Reading: the rotation keys are local to a parent bone. The joints that do not match probably have a parent that is not in the
41-bone skin (a bone with no weights has no bind matrix in the skin), so the parent is unknown. The translation convention is
still open. Next: take the parent set from the kit itself, not from the skin, and find the translation convention on the
joints that do match the rotation.

## Reference rules and archive checks (Ray1Map `a619c0d`, Drive metadata)

- Source archive: `turtles.bf`, 757 573 632 bytes, sha256 `f7f8e7ec1b4f058f8a5cb583181c765f74e0d5eaf8877f02a691798274f0829d`
  (Drive metadata, checked against the size the CI downloader enforces). The file is not stored in the sandbox or the repository;
  CI downloads it to the runner and records the sha256 in every probe report (`source_sha256`).
- Key lookup (Ray1Map `LOA_Loader.CreateFileDictionaries`, `Jade_Key`): a reference is a plain 32-bit key. The loader maps
  `FileInfos[fat.Key]` for every FAT entry of every `.bf` (and every pak entry with `IsKeyID`). A lookup is exact equality.
  Null is `0` or `0xFFFFFFFF`. Keys are not hashed or relocated when reading; relocation only applies when writing.
  So a reference that does not match a FAT key of `turtles.bf` points to a file that is not in this archive.
- Reference types: `Jade_GenericReference` = key (4 bytes) + `Jade_FileType` (4 characters). The fourcc `0x6F61672E` read
  little-endian is `.gao`, which is the object type (`Jade_FileType.Types`). `0x8300387A` reads as bytes `7A 38 00 83`, which
  is not a fourcc; it is not in Ray1Map. It is still unexplained.
- Sound: `Jade_FileType.Types` lists `.wav`, `.wad`, `.wac`, `.wam`, `.waa` (sound), `.snk` (bank), `.msk` (metabank),
  `.smd` (sound modifier). The probe found no 8-byte record whose second word is a sound extension, and the printable
  8-byte records start only with `.ova`, `.txm`, `.wow` and `.ofc`. The new `sound_ext_occurrences` counter searches every
  decoded resource byte for those extensions, on or off the record grid. Until it reports a non-zero count, the sound bank
  is not in `turtles.bf`.
- Version 13 `.gao` block (Ray1Map `OBJ_GameObject_Visual`): three UInt fields (`V13_Editor_UInt_0..2`) are read only when
  `!Loader.IsBinaryData`, and the PC archive is read as binary data, so the block is not present there. The layout after
  version 13 still has to be measured on real records.
- Skinning rejects (`flagged_reader_refused` 4): the probe's own parser accepts all 139 flagged records; the reader
  refuses 4. The probe now writes the reader's message per refusal (`reader_refusals`) and the resources (`reader_refused_resources`).

## Measured results of the reader-refusal and sound checks (`9a04d00`, `8466c8b`, CI `45393387663`)

- Skinning records refused by the geometry reader: 4 of 139 flagged. All four give the same reason, `PC geometry has fewer
  colours than vertices`, in `Leonardo_wow_ff0b7b76.bin`, `Leonardo_Cloak_wow_ff0d5b0d.bin`, `Ccarl_wow_ff0737ef.bin`,
  `CHWii_Don01_PartA_wow_ff0d8f6b.bin`. The weight layout parses on all 139 records; the refusal is about the colour section
  of those four records, not about the weights. Open: measure their colour count against the vertex count.
- Sound extensions in decoded resources (`sound_ext_occurrences`): `.wav`, `.wad`, `.wac`, `.wam`, `.waa`, `.snk`, `.msk`,
  `.smd` all 0 across the 1702 decoded resources. 153 of the 1855 FAT entries are not decoded by the current decoder, so
  sound is not ruled out for them. Sound data for the game is not in the decoded part of `turtles.bf`.

## The four refused skinning records (`db9eea3`, report `f3b058e`)

- All four records have 636 vertices, a colour flag of 1 and a colour count of 0. The reader refuses a record whose flag is
  set while its colour count is below its vertex count, so the reader is right about this layout. What the records hold
  instead of colours is not measured yet. Open: check whether the bytes after the vertex block are a colour array of another
  size, or a different section.

## Layout end of the flagged skinning records (`layout_fit`, report `f8ec90e`)

- The reader walks header, ponderation, normals, colours, UVs, elements, triangles, strip flag and sprites count. The walk
  ends exactly at the record end for 7 of the 135 accepted records and overruns for 9 of them (without colours).
- The other 119 accepted records and all 4 refused records end with a tail of bytes that this walk does not read. The reader
  reads those tails with its own `optimizedTailBytes` rule for the accepted records. The four refused records have a tail of
  54 300 bytes, and the same tail length with or without their colour block, so the layout does not separate them from the
  accepted ones.
- Conclusion: the refusal is the colour count alone (0 against 636 vertices with the flag set). Whether those four records
  are meant to have no colours is still a question for the tail rule, not for this walk. Open.

## The optimized vertex buffer of the flagged skinning records (`tail_fit`, `point_stats`, `point_samples`, report `be785d9` and later)

- Of the 139 flagged records, 132 end in an optimized object: element headers, one vertex buffer of type 3 with 52 bytes
  per point, and a u16 index buffer. Its element count, buffer size and end all match the record in every case. The other
  7 records end right after the layout walk, with no tail.
- The four refused records have the same tail shape as the accepted ones, and their layout walk with zero colour bytes ends
  exactly at the record end. Their colour block is therefore absent, not lost: the colour flag is 1 and the colour count is 0.
  The reader refuses them only because it requires a colour count of at least the vertex count. Whether to read
  `colour flag 1, count 0` as "no colours" is a policy change in `tmnt_pc_geometry_reader.cpp`; it is not made yet.
- Each point in the buffer, measured on 128 accepted records (76 374 points) and the 4 refused ones (3 592 points):
  - bytes 0–11 are a position of the record itself, in every point (76 374 and 3 592 of 3 592);
  - bytes 12–23 are a unit normal in 76 372 of 76 374 accepted points;
  - bytes 24–31 are integers (low 16 bits 3 or 15 in the first points; bytes 28–31 are zero in 73 095 points);
  - bytes 32–35 are a float 1.0 in the high 16 bits, with a small integer in the low 16 bits (1, 3, 5, 7 in the samples);
  - bytes 36–51 hold float weights (for example 0.918 and 0.119 in sample point 0). The four weights do not sum to 1 in
    most points (333 of 76 374 sum to 1 within 1e-3), so this is not a plain four-weight list.
- Bytes 32–35 are not the vertex colour: 0 of 11 783 points matched the colour of a vertex at the same position. They are
  not bone indices either: bytes ≤ 40 in 0 points.
- Open: what the 16-bit integers in bytes 24–35 index, and how the weights at bytes 36–51 map to the 41 bones.

## The installed PC copy: metadata only (`drive_inspect`, run `46492302582`, record `docs/installed/installed_copy_metadata.json`)

- The archive is a zip of 1 332 998 187 bytes with 91 members, one folder `Teenage Mutant Ninja Turtles/`.
- Its sha256 equals the sha256 that Google Drive reports for the file, so the download is complete.
- The folder holds the game executable `TMNTGame.exe` (7 266 304 bytes), `TMNT.exe`, a launcher, DirectX 9 and MFC runtime DLLs, and `turtles.bf` (757 573 632 bytes), the same data file the CI downloads from its own Drive link.
- The job downloads the file to the ephemeral runner, prints and commits only this metadata, and deletes the file. The file id is read from the `DRIVE_GAME_FILE_ID` secret; the repository, its code, its commit messages and its job inputs do not contain it.
- Not done: no member was executed, extracted or recompiled. PE headers and imports of `TMNTGame.exe` are not read yet.
