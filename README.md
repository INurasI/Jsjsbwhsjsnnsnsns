# TMNT (2007) — Native Android Port

Research and development project for a native ARM64 Android port of the **Windows PC version** of TMNT (2007).

## Project constraints

- Native Android application targeting ARM64.
- No Windows emulator, Wine, or Winlator.
- Game files are supplied by the user from their own installation; proprietary game assets and executables are not committed here.
- Performance, memory use, graphics quality, and touch controls are evaluated on real Android hardware.
- Reverse-engineering observations must be marked as verified, probable, or unknown.

## Current status

**Research scaffold only.** No engine implementation, Android application, asset parser, or successful build exists yet.

The Windows PC release is documented as using Ubisoft's Jade engine, Direct3D 9.0c, a 32-bit x86 executable, DirectSound3D, and Bink video. The game's archive layout includes a `turtles.bf` archive and separate `sound.big` / `sound.fat` files; the internal resource formats still need inspection.

OpenJade is not a ready-made TMNT port: its documented target is the Prince of Persia games, and its current compatibility claims do not establish TMNT support. See [the technical baseline](docs/TECHNICAL_BASELINE.md).

## First milestones

1. Inventory the user's local PC game installation without uploading copyrighted game data.
2. Identify the exact executable build, PE architecture/imports, archive headers, and resource types.
3. Validate extraction and decoding of a small set of representative resources.
4. Choose the engine strategy based on evidence: adapt a reusable Jade implementation, build replacement subsystems, or investigate static recompilation.
5. Create the Android NDK/CMake runtime only after the engine and platform dependencies are understood.
6. Add rendering, audio, input/touch controls, save handling, and performance profiling incrementally.

## Documentation

- [Technical baseline and evidence](docs/TECHNICAL_BASELINE.md)
- [Local installation inventory](docs/LOCAL_INVENTORY.md)
- [Inventory script](tools/tmnt_inventory.py)

## Legal and licensing

This repository must not contain the original game's executable, proprietary assets, extracted game data, or copyrighted source material. Keep third-party code separate and review its license before copying or adapting it. This is an independent fan research project and is not affiliated with Ubisoft or the TMNT rights holders.
