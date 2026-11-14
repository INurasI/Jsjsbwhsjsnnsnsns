# TMNT (2007) — Native Android Port

Research and development project for a native ARM64 Android port of the **Windows PC version** of TMNT (2007).

## Project constraints

- Native Android application targeting ARM64.
- No Windows emulator, Wine, or Winlator.
- Game files are supplied by the user from their own installation; proprietary game assets and executables are not committed here.
- Performance, memory use, graphics quality, and touch controls are evaluated on real Android hardware.
- Reverse-engineering observations must be marked as verified, probable, or unknown.

## Current status

**All 13 stages implemented (host-tested, 17/17 smoke tests pass). ARM64 debug APK builds in GitHub Actions:**

| Stage | Status |
|---|---|
| 1–3 Research & architecture | ✅ Hybrid native C++17, Vulkan planned, Jade reference studied |
| 4 Graphics abstraction | ✅ Renderer interface + Stub + GLES3 fallback |
| 5 Archive formats | ✅ BF loader (BIG v37 + BGEBF), 84-byte metadata, sound.big/.fat reader, Virtus probe for data.virtus |
| 6–7 Scene/character/camera | ✅ Synthetic menu (3 objects), 7-bone turtle, FOV 59.379 |
| 8 Collision/physics/save/gameplay | ✅ AABB ground, gravity/jump, save system, gameplay tick |
| 9 Audio | ✅ Oboe engine (stub on host), PCM s16le, JNI wired |
| 10 Input | ✅ Touch overlay + gamepad buttons + sticks, JNI wired |
| 11 Performance | ✅ Frame-time sampler (avg/min/max/p95/fps) |
| 12 Main game loop | ✅ Input → Gameplay → Renderer → Perf, JNI wired |
| 13 Testing | ✅ Structured PASS/FAIL runner, 17 tests, `nativeRunTests()` |

**All subsystems wired through JNI** — renderer, input, audio, save, game loop, folder scanner, test runner. The app builds as `arm64-v8a` via NDK/CMake in GitHub Actions; the debug APK is published as a release asset and pushed to the `ci-build-logs` branch. The APK is also mirrored on the user's Google Drive.

**Folder scanner** recognizes the user's real files: `setup.exe` (PE MZ), `data.virtus` (Virtus container), `.rar/.iso/.zip` archives, `turtles.bf`, `sound.big/.fat`, `jade*`.

**Still pending (need the user's real game files + real hardware):**
- Vulkan rendering of real BF assets (meshes/textures)
- Ubisoft compressed audio decode (DecUbiSndGui)
- On-device FPS via `adb shell dumpsys gfxinfo` + in-engine counter
- Real Adreno/Mali performance profiling

The Windows PC release uses Ubisoft's Jade engine, Direct3D 9.0c, a 32-bit x86 executable, DirectSound3D, and Bink video. The archive layout includes `turtles.bf` and `sound.big` / `sound.fat`; BF header spec is testable via `tools/tmnt_bf_inspect.py` (BGEBF `BIG\0` hypothesis).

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
- [Architecture decision (A/B/C)](docs/ARCHITECTURE.md)
- [PoP Android reference](docs/POP_ANDROID_REFERENCE.md)
- [Build guide — foundation APK](docs/BUILD_GUIDE.md)
- [Testing](docs/TESTING.md)
- [Local installation inventory](docs/LOCAL_INVENTORY.md)
- [Inventory script](tools/tmnt_inventory.py) + [BF inspector](tools/tmnt_bf_inspect.py) + [Virtus inspector](tools/tmnt_virtus_inspect.py)

## Legal and licensing

This repository must not contain the original game's executable, proprietary assets, extracted game data, or copyrighted source material. Keep third-party code separate and review its license before copying or adapting it. This is an independent fan research project and is not affiliated with Ubisoft or the TMNT rights holders.
