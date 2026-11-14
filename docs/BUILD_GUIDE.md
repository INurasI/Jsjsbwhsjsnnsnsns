# Build guide

**Status:** No Android build exists yet. This is a research-scaffold instruction so contributors do not create a speculative NDK project before Stage 0 passes.

## What not to do yet

* Do not run a CMake/NDK build — `app/` does not exist until `RESEARCH_FINDINGS.md` Milestone 0 is met.
* Do not add GitHub Actions workflows that compile C++ without native sources.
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

### 3. Future Android build (when created)

When `docs/RESEARCH_FINDINGS.md` and `docs/ARCHITECTURE.md` gates pass, the project will add:

```
app/
  build.gradle.kts
  src/main/AndroidManifest.xml
  src/main/cpp/CMakeLists.txt
  src/main/cpp/...
```

Target ABI: `arm64-v8a` only.

Expected local build commands (to be documented when the NDK project lands):

```sh
export ANDROID_SDK_ROOT=$HOME/Android/Sdk
export ANDROID_NDK_ROOT=$ANDROID_SDK_ROOT/ndk/<version>
./gradlew assembleDebug
adb install app/build/outputs/apk/debug/app-debug.apk
adb logcat | grep -i tmnt
```

Do not expect Vulkan/OpenGL ES rendering until at least one `turtles.bf` resource type is decoded and a native viewer exists.

## Legal

This repository must not contain the original EXE, DLLs, BF archives, extracted textures/models/audio/video, or copyrighted source. The build will load user-supplied files at runtime via a system file picker.
