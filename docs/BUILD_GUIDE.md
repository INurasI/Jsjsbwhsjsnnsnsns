# Build guide

**Status:** All 13 stages implemented. All subsystems wired through JNI. 12/12 host smoke tests pass. On-device APK build pending local Android SDK/NDK setup.

## What is done

* `app/` NDK/CMake project: `arm64-v8a` only, C++17, `libtmnt2007.so` via `System.loadLibrary`.
* **RAR inspection UI** — system document picker + Junrar 8.1.2; reads archive headers and lists paths, packed/unpacked sizes, and likely TMNT file counts. No member extraction or execution. The selected archive is streamed into app cache (64 KiB buffer, 4 GiB limit), parsed off the UI thread, then deleted.
* **Stage 4** — Renderer abstraction (Stub + GLES3 fallback), `nativeInit/Resize/Render/RendererInfo`.
* **Stage 5** — BF reader (BIG v37 + BGEBF), 84-byte metadata, `nativeOpenBfFromFolder`.
* **Stage 5.2** — sound.big/.fat paired reader, `nativeOpenSoundPair`.
* **Stage 7** — Scene (3 objects), Character (7 bones), Camera (FOV 59.379).
* **Stage 8** — Collision, Physics, SaveSystem, Gameplay tick.
* **Stage 9** — AudioEngine (Oboe on device / stub on host), `nativeAudioInit/Load/Play/Stop`.
* **Stage 10** — InputManager (touch + gamepad buttons + sticks), `nativeInput*`.
* **Stage 11** — FrameSampler (avg/min/max/p95/fps).
* **Stage 12** — GameLoop (input → gameplay → renderer → perf), `nativeLoopInit/Step/PerfReport/SetSavePath`.
* **Stage 13** — Test runner (12 tests), `nativeRunTests`.
* **Install folder scanner** — detects EXE/BF/BIG/FAT/Jade, PE MZ magic probe, no copying.
* **Auto-save** — periodic + force save in game loop, save-on-exit in `JNI_OnUnload`.
* **Kotlin `MainActivity`** — touch dispatcher, JNI declarations for all subsystems.

## What not to do

* Do not claim on-device gameplay — all tests are host synthetic-scene; real FPS needs `adb shell dumpsys gfxinfo`.
* Do not add heavy GitHub Actions NDK matrix — workflow stays lean (`docs/tools` validation only).
* Do not commit generated `.so`, `.apk`, or extracted game data.

## What you can do now

### 1. Verify the local PC install (metadata only)

Python 3.9+ required, standard library only.

```powershell
python tools/tmnt_inventory.py "C:\Games\TMNT" --output tmnt-inventory.json
# or
python3 tools/tmnt_inventory.py "/path/to/TMNT" --output tmnt-inventory.json
```

Inspect the JSON locally. It contains:
* `file_count`, `candidate_files`, per-file `size_bytes`
* `sha256` for `turtles.bf` / `sound.big` / `sound.fat` / likely EXEs
* `pe.machine_hex`, `pe.architecture`, `pe.optional_header`, `pe.sections`, `pe.imported_dlls` for EXEs

Remove `root_directory` if it contains private path segments before sharing. See `docs/LOCAL_INVENTORY.md`.

### 2. Capture archive headers (metadata only)

After inventory, locally capture the first bytes without committing game data:

```sh
xxd turtles.bf | head -n 100
xxd sound.fat | head -n 100
xxd sound.big | head -n 20
strings TMNT.exe | grep -i -E "d3d9|bink|jade|directsound" | head
```

Share those snippets (or describe the magic) alongside the JSON when asking for parser help.

### 3. Inspect a selected RAR in the APK

Launch the app and tap **Select RAR — inspect contents**. The report appears in the app and Logcat (`adb logcat -s TMNT2007:I`). Each archive entry is logged as `RAR_ENTRY`; the final counts are logged as `RAR_SUMMARY`. The inspector is read-only and does not extract or run archive members. Junrar supports RAR formats up to v7; encrypted-header, damaged, split-volume, and unusually large archives may need separate validation.

### 4. Build the APK

Prereqs: Android Studio Hedgehog+, JDK 17, SDK 34, NDK r26+, CMake 3.22.1.

```sh
export ANDROID_SDK_ROOT=$HOME/Android/Sdk
export ANDROID_NDK_ROOT=$ANDROID_SDK_ROOT/ndk/26.3.11579264
./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb logcat -s TMNT2007:V
```

Expected: launch shows the native version string and archive-inspection buttons. RAR selection displays archive entries and emits `RAR_ENTRY` / `RAR_SUMMARY` Logcat lines. All subsystems are wired — touch input, gamepad, audio, save, game loop, folder scanner. Real Vulkan rendering of BF assets requires decoding `turtles.bf` resource types (Stage 5 done, rendering pending). Run `nativeRunTests()` from the app or `adb logcat` to see the 12 stage smoke tests.

## Legal

This repository must not contain the original EXE, DLLs, BF archives, extracted textures/models/audio/video, or copyrighted source. The build will load user-supplied files at runtime via a system file picker.
