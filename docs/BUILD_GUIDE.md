# Build guide

**Status:** Foundation `app/` now exists (Stage 3). No gameplay/Vulkan yet — only native `arm64-v8a` lib load.

## What is done

* `app/` NDK/CMake skeleton: `arm64-v8a` only, C++17, `libtmnt2007.so` via `System.loadLibrary`, JNI `nativeGetVersion/nativeInit`.
* Kotlin `MainActivity` — shows foundation text, tap to pick folder (SAF), no game data bundled.
* Reserved modules `core/platform/renderer/audio/input/resources/game/jni` — empty until milestones need them (see `ARCHITECTURE.md` §4).

## What not to do

* Do not claim gameplay — foundation only logs `adb logcat -s TMNT2007`.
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

### 3. Build the foundation APK

Prereqs: Android Studio Hedgehog+, JDK 17, SDK 34, NDK r26+, CMake 3.22.1.

```sh
export ANDROID_SDK_ROOT=$HOME/Android/Sdk
export ANDROID_NDK_ROOT=$ANDROID_SDK_ROOT/ndk/26.3.11579264
./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb logcat -s TMNT2007:V
```

Expected: launch shows “Foundation only — no game yet” + version string from JNI, tap opens SAF folder picker. No Vulkan/GLES rendering until `turtles.bf` resource type is decoded.

## Legal

This repository must not contain the original EXE, DLLs, BF archives, extracted textures/models/audio/video, or copyrighted source. The build will load user-supplied files at runtime via a system file picker.
