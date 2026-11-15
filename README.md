# TMNT (2007) — Native Android Port

Research and development project for a native ARM64 Android port of TMNT (2007), with the **PS2 version as the current target**. The Android app does not use a PS2 emulator; its current gameplay view remains a prototype, not the original game.

## Project constraints

- Native Android application targeting ARM64.
- No Windows emulator, Wine, or Winlator.
- Game files are supplied by the user from their own installation; proprietary game assets and executables are not committed here.
- Performance, memory use, graphics quality, and touch controls are evaluated on real Android hardware.
- Reverse-engineering observations must be marked as verified, probable, or unknown.

## Current status

**Current status: native gameplay/control prototype and full PS2 resource-index lab, not a complete game port.** The prototype now has visible aspect-correct dual sticks, independent multitouch Attack/Jump/Dodge/Special/Pause controls, gamepad and keyboard input, camera-relative movement, one-shot jump and short dodge behavior. The on-screen turtle and arena are still placeholder geometry, not extracted game assets; these controls do not yet reproduce TMNT's original animation/combat or level logic. The ISO report is reverse-engineering support, not a runtime for the original game.

| Area | Status |
|---|---|
| Android ARM64 shell, SAF folder scan and report export | Implemented; selected InstallShield set can be indexed read-only |
| Native gameplay foundation | Aspect-correct touch/gamepad/keyboard controls, camera-relative movement, jump/dodge actions and frame loop; synthetic scene only |
| Native GLES prototype | C++ shader/geometry render through `GLSurfaceView`; needs device verification |
| PS2 input analysis | Native ISO9660 reader opens a user-selected `.iso` directly through SAF; reports SOUNDPS2.FAT and all 1,847 BF records, including block ranges, metadata hashes and 16-byte prefixes; no ISO extraction |
| Original PS2 gameplay | Not implemented. MIPS ELF is not executed; resource decoding and a native replacement engine remain |
| Original game content | User has a full local PS2 ISO with `TURTLES.BF`, `SOUNDPS2.BIG/.FAT`, `MODULES`, and `VIDEO`; assets are not uploaded to this repository |
| PC assets | Header-prefix diagnostics are enabled; Unshield table parsing is paused during device crash investigation, and CAB payload extraction/Jade decoding remain |
| Sound/video | `sound.big`/`.fat` are identified by metadata; decoding/playback is not integrated |
| Testing | Reader/scanner tests and Android build run in CI; prototype has not been verified on a device |

The scan report's `CrackFIX/TMNTGame.exe` is a 32-bit Windows PE executable. Its presence does not make the game native or reveal the CAB payloads: the scan only recorded names and sizes. The user's installation also contains `data1.cab` and `data2.cab`; their contents have not yet been read. A true game port still needs the game data to be extracted/decoded and the Jade-specific assets, scenes, animation and gameplay to be implemented or reverse-engineered.

The Windows PC release uses Ubisoft's Jade engine, Direct3D 9.0c, a 32-bit x86 executable, DirectSound3D, and Bink video. Existing BF and sound readers are format-specific tools, not proof that those formats are the game's actual runtime resource layout. See [research findings](docs/RESEARCH_FINDINGS.md) and [technical baseline](docs/TECHNICAL_BASELINE.md).

OpenJade is not a ready-made TMNT port: its documented target is the Prince of Persia trilogy (with Android `openjade-arm64.apk` now validated on Adreno + Mali), and its PoP scope does not imply TMNT compatibility. See [POP Android reference](docs/POP_ANDROID_REFERENCE.md) and [technical baseline](docs/TECHNICAL_BASELINE.md).

## First milestones

1. Inventory the user's local PC game installation without uploading copyrighted game data.
2. Identify the exact executable build, PE architecture/imports, archive headers, and resource types.
3. Validate extraction and decoding of a small set of representative resources.
4. Choose the engine strategy based on evidence: adapt a reusable Jade implementation, build replacement subsystems, or investigate static recompilation.
5. Create the Android NDK/CMake runtime only after the engine and platform dependencies are understood.
6. Add rendering, audio, input/touch controls, save handling, and performance profiling incrementally.

## Documentation

- [Technical baseline and evidence](docs/TECHNICAL_BASELINE.md)
- [Research findings](docs/RESEARCH_FINDINGS.md)
- [Initial PS2 file analysis](docs/PS2_RESEARCH.md)
- [Architecture decision (A/B/C)](docs/ARCHITECTURE.md)
- [PoP Android reference](docs/POP_ANDROID_REFERENCE.md)
- [Build guide — foundation APK](docs/BUILD_GUIDE.md)
- [Testing](docs/TESTING.md)
- [Local installation inventory](docs/LOCAL_INVENTORY.md)
- [Inventory script](tools/tmnt_inventory.py) + [BF inspector](tools/tmnt_bf_inspect.py)

## Legal and licensing

This repository must not contain the original game's executable, proprietary assets, extracted game data, or copyrighted source material. Keep third-party code separate and review its license before copying or adapting it. This is an independent fan research project and is not affiliated with Ubisoft or the TMNT rights holders.
