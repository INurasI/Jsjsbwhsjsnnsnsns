# TMNT (2007) — Native Android Port

Research and development toward a native ARM64 Android port of TMNT (2007). **Active scope is PS2 only**; PC-version work is deferred. The app does not use a PS2 emulator; it can decode and render a verified original GEO mesh from a user-selected ISO, but the original game is not yet playable.

## Project constraints

- Native Android application targeting ARM64.
- No Windows emulator, Wine, or Winlator.
- Game files are supplied by the user from their own installation; proprietary game assets and executables are not committed here.
- Performance, memory use, graphics quality, and touch controls are evaluated on real Android hardware.
- Reverse-engineering observations must be marked as verified, probable, or unknown.

## Current status

**Current status: original-asset rendering milestone, not a complete game port.** The native GLES view can decode the observed PS2 GEO DMA/VIF/VU staging subset directly—including the skinned Black Gator and five tested unskinned sibling meshes—or import a user-supplied OBJ, then render recovered triangles with orbit/zoom controls; game-derived files are not bundled. For the known Black Gator GEO key, the ISO loader now also reconstructs the matching 33-bone GAO parent hierarchy and local bind matrices from the same decoded resource, cross-checking their composition against GEO inverse-bind matrices. GEO bone influences are retained in the native mesh stream, and a separate CPU linear-blend skinning kernel passes host tests; the Android renderer still displays static bind-pose geometry with generated normals and a neutral material. This does not execute PS2 VU code or yet play the recovered animation tracks. Original textures, animation playback, levels, combat and campaign logic are not yet implemented. There is no synthetic turtle/arena presented as game content.

| Area | Status |
|---|---|
| Android ARM64 shell, SAF folder scan and report export | Implemented; selected InstallShield set can be indexed read-only |
| Original mesh rendering | Bounded native PS2 GEO subset + OBJ import and GLES2 render path; GEO bone influences preserved, separate CPU skinning kernel host-tested, Android pose remains static |
| Black Gator skeleton extraction | Known ISO/GEO key path reconstructs 33 GAO parent links/local binds and validates against GEO inverse binds; optional cyan bind-pose bone overlay is in the latest preview, runtime animation still absent |
| Animation research/runtime data path | Native selected-ISO loader parses candidate Black Gator ACT/EVE data into 33 in-memory clips (31 unique lists, 1,207 tracks, 11,455 keys); user confirmed parsing/report counts on device. Experimental local-pose evaluator passes host sweeps, but uses unverified TRS/gizmo assumptions and is not called by the Android renderer |
| Native GLES mesh viewer | User confirmed original GEO rendered from ISO on an Android phone (1,669 vertices / 1,181 strip triangles) and showed two orbit views; static geometry only, device model/GPU not recorded |
| PS2 ISO/resource inspection | Native ISO9660 reader opens a user-selected `.iso` directly through SAF; reports `SOUNDPS2.FAT` and all 1,847 BF records, including block ranges, metadata hashes and 16-byte prefixes; no ISO extraction |
| Original PS2 gameplay | Not implemented. MIPS ELF is not executed; resource decoding and a native replacement engine remain |
| Original game content | User has a full local PS2 ISO with `TURTLES.BF`, `SOUNDPS2.BIG/.FAT`, `MODULES`, and `VIDEO`; assets are not uploaded to this repository |
| PC-version work | Deferred by current scope; retain existing PC inventory research, but do not make PC assets or formats a dependency for PS2 milestones |
| PS2 sound/video | `SOUNDPS2.BIG/.FAT` are identified by metadata; decoding/playback is not integrated |
| Testing | ARM64 preview APK built by GitHub Actions and verified for direct-ISO GEO rendering plus ACT/EVE catalog parsing on the user's phone; broader device testing and animation playback remain pending |

## Active PS2 milestones

1. Resolve animation track/gizmo mapping and transform composition against a PS2 reference; keep experimental pose evaluation disconnected until validated.
2. Expand the tested PS2 resource set beyond the current GEO sample, documenting each format and confidence level.
3. Add textures/materials and scene-level loading to the Android viewer only after their PS2 data paths are validated.
4. Implement PS2 character, camera, collision, and level behavior in native Android code against observed game behavior.
5. Integrate PS2 audio/video and user controls, then test the assembled game loop on-device.

PC-specific EXE/CAB/Direct3D research in the linked PC documents is **historical and deferred**. Do not treat its inventory or format assumptions as prerequisites for the PS2 port. The Jade-engine research remains useful as general context, but PS2 formats and behavior must be validated independently. See [PS2 research](docs/PS2_RESEARCH.md); deferred PC notes are kept in [research findings](docs/RESEARCH_FINDINGS.md) and [technical baseline](docs/TECHNICAL_BASELINE.md).

## Documentation

- [PS2 ISO/asset/animation research](docs/PS2_RESEARCH.md)
- [Deferred PC technical baseline](docs/TECHNICAL_BASELINE.md)
- [Deferred PC research findings](docs/RESEARCH_FINDINGS.md)
- [Deferred PC architecture analysis](docs/ARCHITECTURE.md)
- [PoP Android reference](docs/POP_ANDROID_REFERENCE.md)
- [Build guide — foundation APK](docs/BUILD_GUIDE.md)
- [Testing](docs/TESTING.md)
- [Local installation inventory](docs/LOCAL_INVENTORY.md)
- [Inventory script](tools/tmnt_inventory.py) + [BF inspector](tools/tmnt_bf_inspect.py)

## Legal and licensing

This repository must not contain the original game's executable, proprietary assets, extracted game data, or copyrighted source material. Keep third-party code separate and review its license before copying or adapting it. This is an independent fan research project and is not affiliated with Ubisoft or the TMNT rights holders.
