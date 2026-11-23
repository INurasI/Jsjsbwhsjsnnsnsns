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
| Animation | PS2 reader and skinning exist (`resources/ps2_animation_*`, `ps2_skinning`); PS2 is out of scope | No PC animation or skin decoder. The PC geometry reader skips skinned records (`tmnt_pc_geometry_reader.cpp`, the 0xC0DE2002 skinning flag) | `AG/AG_AnimGraph.cs`, `AG/AG_AnimGraphFile.cs`, `MDF/Modifiers/GAO/GAO_ModifierAnimatedGAO.cs` |
| Sound | `audio/audio_engine` (Oboe, PCM s16le only), `audio/sound_reader` (metadata only) | Compressed tracks from the PC sound archive are not decoded; the reader does not know the PC `sound` layout | `Serializable/DARE/DARE_SoundParam.cs`, `GameActions/Export/Jade_GameActions_ExportSounds.cs`, `MDF/Modifiers/GEN/GEN_ModifierSound.cs` |
| Progress and saves | `game/save` stores a synthetic record (level id, position, turtle, checksum) | No mission, level-order or trigger data. The save format is not tied to any PC game state | `Serializable/AI/Scripting` and `AI/Links/*` for the AI and trigger structures |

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
- The reader accepts 135 of the 139. It skips these weights today. Keeping them is the first concrete step to
  skinned characters (turtles, enemies, bosses). The bones still need per-frame matrices from an animation record,
  which is not yet identified.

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

**Next measurement:** count, on the archive, the object records that carry a skin/animation-graph reference
(the PC geometry reader currently skips the 0xC0DE2002 skinning flag), and the `_SND_` payload layout. Both need
a census change in `tools/tmnt_pc_big42_walk_host.cpp` and one CI run each. That change is not made in this
commit.
