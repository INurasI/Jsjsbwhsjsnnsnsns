# Architecture decision — TMNT (2007) PC → Android ARM64

> **Active scope:** The target is the Windows PC release. PS2 is out of scope. PC BIG v42 and one LZO/FileEntry subset are now directly validated; other format and runtime assumptions remain provisional until checked against original PC data.

**Date:** 2026-11-15
**Status:** Native Android scaffolding exists, but it is not a playable PC port. Direct PC BIG v42/LZO/FileEntry validation now passes on the authorized archive subset; PC scene geometry/material decoding and on-device scene rendering remain incomplete. Historical host smoke tests are not gameplay acceptance evidence.
**Constraint:** Native ARM64 APK, no Wine/Winlator/emulator, no proprietary data in repo.

## 1. Goals and non-goals

**Goals:**
* Produce a native `arm64-v8a` APK that runs on real Adreno/Mali devices.
* Replace Windows-only services (D3D9, DirectSound3D, Win32 windowing) with Android-native equivalents.
* Keep the project legally clean — user supplies their own PC files at runtime; repo only holds metadata parsers and engine code we author or reuse under compatible license.

**Non-goals for this stage:**
* Full gameplay in one step. First visible milestone is menu or a single 3D test scene.
* Automatic support for all regions/releases before we have two samples.
* Claiming FPS/compat numbers without device logs.

## 2. The three candidate paths

The task description defines three paths. This doc compares them against what `TECHNICAL_BASELINE.md` and `RESEARCH_FINDINGS.md` actually prove today.

### Path A — Jade subsystem reimplementation (reuse/adapt)

Implement needed Jade systems independently:

*Rendering, scene, animation/skeletal animation, physics+collision, audio, input, resource loading, UI/scripting, save/load, cutscene playback.*

Reference study: OpenJade.

| Project | Target | Actual status | License | Relevance to TMNT |
|---|---|---|---|---|
| **DarkArshyn/OpenJade** | PoP: The Sands of Time (GOG PC) | Windows Rust/Vulkan menu+scene viewer, ~50 objects, fog/rain, not playable; 29 commits, active Nov 2026 | GPL-3.0-or-later | BF/BIG extraction + MGM/material/DDS/MFT research useful as methodology. Not TMNT-compatible out of box. Copying requires GPL compliance audit. |
| **dekamaru/openjade** | PoP trilogy (SoT/WW/TT) | Native x64/Vulkan + OpenAL, 60+ FPS, drop-in `openjade.exe`, 1.0.0 release Nov 2026 | To verify in repo; distribution is exe-in-game-dir | Proves a from-scratch Jade runtime can reach playable PoP. Architecture pattern useful; TMNT resource and gameplay differences not addressed. |

A key primary source warns against shallow reuse: GameSpot interview — *"Using the Prince of Persia engine definitely gave us a great head start, but the game mechanics have been optimized for the turtles' adventure. We streamlined the input and animation systems to enable these abilities to flow together rapidly."* So even if PoP parsing transfers, **character controller, animation state machines, co-op attacks are TMNT-specific**.

* **Pros:** Clean native code, portable to Android, incremental (can bring up menu → one room → one turtle), no Windows API shim.
* **Cons:** Largest upfront reverse-engineering: need to map every resource type TMNT actually uses; animation/physics/combat must be re-derived.
* **Risks:** Underestimating TMNT divergence from PoP; GPL contamination if OpenJade code is copied without review.

### Path B — Static recompilation of the PC x86 EXE

Lift x86 code → ARM64, reimplement Windows/D3D9 services.

Inspiration reference: `FulGerNet/rePOP` does this for **original Xbox** PoP trilogy to ARM64 Android, but it targets Xbox executables + Xbox services, not the Windows PC TMNT PE.

What B requires (per task):

* PE analysis: sections, code layout, compiler pattern (MSVC 2005/2008), obfuscation/packing
* x86 instruction lifting + ARM64 codegen, self-modifying code / anti-debug (SecuROM v7 may be present on disc retail — retail table on PCGamingWiki)
* Full Windows API reimplementation: file, registry, threading/sync, windowing, `TMNTConfig.ini` / `Hardware.ini`, plus D3D9 → Vulkan/GL ES translation, Bink, DirectSound3D → Oboe/AAudio
* Threading, TLS, SEH, exception handling

* **Pros:** If it worked, 100% of game logic preserved.
* **Cons:** Highest complexity. D3D9 translation alone is a project (state machine, shaders, render targets, shadows, post). SecuROM-protected EXE may not be liftable at all. Legal status of generated/derived code must be distinguished from new integration code (as rePOP's license does). No PC TMNT precedent for this route was found.
* **Risks:** Chosen before studying the PE, it commits to shimming the entire Windows surface. One wrong assumption about the import table stalls the whole port.

**Current evidence (2026-11-15):** the PE dump and import list now exist, and a heuristic lift of 1,822 candidate functions compiles into a partial x86-64 relocatable object. A validated control-flow model, complete dynamic-API inventory, D3D9 render-call traces, ARM64 linking and device launch do not exist. See [PC executable recompilation status](PC_RECOMPILATION_STATUS.md). B stays **investigate-only**: the partial lift shows lifting is tractable on selected functions, not that the port works.

### Path C — Hybrid native port

Game logic as native ARM64; rendering/audio/input/resource-loading/UI replaced:

* Game logic — native ARM64 (reimplemented or translated where feasible)
* Rendering — Vulkan (primary, matches OpenJade's modern path) or OpenGL ES fallback
* Audio — Oboe / `AAudio` + OpenSL ES decode of extracted audio, not DirectSound shim
* Input — Android input system + virtual joystick + gamepad (Bluetooth/USB)
* Resource loading — native BF/BIG loader written from inspected headers
* UI — touch-adapted Android Activity + native rendering

* **Pros:** Practical middle ground. Resource loader + renderer can be validated with just archives (no need to lift the whole EXE). Allows staged milestones (see §4). Vulkan choice aligns with OpenJade's renderer and Android's future.
* **Cons:** Gameplay still needs reimplementation — hybrid doesn't avoid understanding animation/physics/combat, it just avoids shimming Windows.
* **Risks:** If TMNT's scripting ties logic tightly to D3D state or to Bink-timed events, the boundary between "logic" and "Windows service" is fuzzier than hoped.

## 3. Recommended direction

**Recommend C as the starting direction, implemented as a Jade-inspired reimplementation.**

Rationale, tied to evidence levels:

1. No EXE inspected yet → B is premature. Do not commit to binary lifting without the PE import table and D3D surface scope.
2. A in pure form assumes PoP reuse; the developer interview explicitly says input/animation were streamlined for TMNT → PoP subsystems cannot be dropped in.
3. C lets us make progress on the **smallest reproducible test** without pretending we have the whole game: parse `turtles.bf` header → list resources → decode one DDS/MGM-type resource → show a 3D scene in a native viewer (same staged path DarkArshyn followed for PoP menu).
4. C keeps B on the table as a later contingency: after PE + D3D trace, if the EXE turns out to be a clean untamperable build with modest API use, a limited static-recompilation study could be added. But the default stays independent reimplementation.

This matches the task's own next-step rule: *first inventory the local install, then choose* — not choose first and hope imports fit.

### What this means in repo terms

* **Do not** create `app/src/main/java/cpp` NDK project yet. The task says: no heavy build before the engine choice is evidence-based.
* **Do** add read-only inspectors that never commit game data: e.g. `tools/tmnt_bf_inspect.py` that prints header magic, entry count, and a safe sample of entry metadata — to be written after the first JSON arrives.
* **Do** keep OpenJade as a **reference**, not a dependency. Any future code borrow must note GPL and be isolated or reimplemented.

## 4. Staged implementation plan (after Milestone 0)

Aligned with task §12 priorities. Each stage has a visible artifact and stays out of the repo's large-binary ignore.

| Stage | Artifact | Gate |
|---|---|---|
| 0 | Validated inventory JSON + header dumps | `pe.architecture == x86` and `turtles.bf` header defined |
| 1 | `turtles.bf` header parser + `sound.big/.fat` index reader (read-only tools) | Can list resources and validate one `.fat` offset → `.big` bytes without inventing codecs |
| 2 | Resource type registry (DDS/MFT/MGM vs unknown) from sampled `.dat` | At least 3 resource types identified by magic, not extension |
| 3 | Android NDK/CMake skeleton: `arm64-v8a`, native lib loads, JNI bridge, no game yet | APK installs, lib loads, logs appear via `adb logcat` |
| 4 | Rendering bring-up: Vulkan (or GL ES fallback) draws one decoded mesh + texture in APK | Menu background or test room visible; FPS/memory logged on real device, not claimed |
| 5 | Scene + character (skeletal animation stub) | Prince-head-style isolated render → TMNT turtle model |
| 6 | Input: virtual joystick + gamepad | Movement in test scene |
| 7 | Audio + Bink→MP4 fallback (as dekamaru supports) | Sound plays from extracted layers; video not Bink-licensed |
| 8 | Full stage loop, save/load, profiling on Adreno/Mali | Performance doc with measured numbers, device-specific notes without per-GPU forks unless proven |

Touch controls (from §8 of task) remain a separate input module, resolution-aware, with Bluetooth/USB gamepad as second path.

## 4.1 Implemented modules (Stages 1–13 done)

All stages below are implemented, host-tested (13/13), and wired through JNI. No proprietary data — all tests use synthetic scenes.

```
app/src/main/cpp/
├── renderer/        Stage 4  — Renderer abstraction (Stub + GLES3 fallback)
├── resources/       Stage 5  — BF reader (BIG v37 + BGEBF), Virtus reader (data.virtus probe), folder scanner
├── audio/           Stage 5.2 — sound.big/.fat reader; Stage 9 — AudioEngine (Oboe)
├── game/            Stage 7  — Scene, Character, Camera
│                    Stage 8  — Collision, Physics, SaveSystem, Gameplay
│                    Stage 12 — GameLoop (input→gameplay→renderer→perf→save→audio)
├── input/           Stage 10 — InputManager (touch joystick + gamepad buttons + sticks)
├── perf/            Stage 11 — FrameSampler (avg/min/max/p95/fps)
├── testing/         Stage 13 — TestRunner (13 stage smoke tests)
└── tmnt_jni.cpp     JNI bridge — all subsystems wired from Kotlin
```

**JNI surface** (called from `MainActivity.kt`):

| Domain | Functions |
|---|---|
| Renderer | `nativeInit`, `nativeResize`, `nativeRender`, `nativeRendererInfo` |
| Folder | `nativeOnGameFolderPicked` (scanner), `nativeOpenBfFromFolder`, `nativeOpenSoundPair` |
| Input | `nativeInputSetScreen`, `nativeInputTouchDown/Move/Up`, `nativeInputGamepadButton`, `nativeInputGamepadStick`, `nativeInputTick` |
| Audio | `nativeAudioInit`, `nativeAudioLoad`, `nativeAudioPlay`, `nativeAudioStop`, `nativeAudioActiveCount` |
| Loop | `nativeLoopInit`, `nativeLoopStep`, `nativeLoopPerfReport`, `nativeLoopSetSavePath`, `nativeLoopSetAudio` |
| Save | `nativeSaveGame`, `nativeLoadGame` |
| Tests | `nativeRunTests` |

**Key design decisions:**
- `GameLoop` owns `InputManager` + `Gameplay` (heap-constructed, no default ctors); renderer is shared, not owned.
- `JNI_OnUnload` cleanup order: loop (save-on-exit) → audio → renderer.
- Audio integration: edge-triggered (jump sound plays on false→true, stops on true→false).
- Save: periodic auto-save in loop + force save + save-on-exit in `JNI_OnUnload`.

## 5. Technology choices (deferred but sketched)

* **Language:** C++17+ for engine, Kotlin/Java for Activity. Per task.
* **Build:** Android NDK + CMake, `arm64-v8a` only initially.
* **JNI:** Minimal surface: file picker → native resource root → lifecycle callbacks.
* **Renderer:** Vulkan preferred; OpenGL ES as fallback for older Mali/Adreno if Vulkan bring-up stalls. Choice made after §4 gate.
* **Audio:** Oboe / AAudio, streaming decode (async, as dekamaru did for zone-load stutters).
* **File picking:** APK must not bundle archives; user picks their own PC install via system picker — legal requirement.

Proposed tree (only created when Stage 3 gate passes):

```
app/
  src/main/
    java/
    cpp/
      core/ platform/ renderer/ audio/ input/ resources/ game/ jni/
    assets/
docs/
  TECHNICAL_BASELINE.md
  RESEARCH_FINDINGS.md
  ARCHITECTURE.md        // this file
  BUILD_GUIDE.md         // later
  TESTING.md             // later
tools/
tests/
```

Empty placeholder files are anti-goal — no module without a test or parser.

## 6. Open decisions

* Exact BF entry struct and compression — needs header. Don't write format now.
* Renderer backend lock (Vulkan vs GLES) — after Milestone 2.
* Save location mapping (`%APPDATA%\TMNT\Hardware.ini` → Android `getExternalFilesDir` / `SharedPreferences`) — after config dump.
* Whether any OpenJade subsystem (e.g., BF extraction, DDS handling) is legally reusable under review — after license read.

## 7. Sources referenced in this decision

* PCGamingWiki TMNT PC page: Jade, D3D9 9.0c, 32-bit, DS3D, Bink, SecuROM, Hardware.ini [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT)
* GameSpot Jade interview: head start + TMNT-specific input/animation [GameSpot](https://www.gamespot.com/articles/teenage-mutant-ninja-turtles-the-movie-qanda-early-details-combat-and-movie-magic/1100-6163534/)
* ResHax PC archive thread + QuickBMS PS2 ambiguity [ResHax](https://reshax.com/topic/6653-tmnt-2007-pc-dat-big-fat-file-extension-extract-and-import/) [QuickBMS](https://mirror.aluigi.org/quickbms_list.php)
* vgmstream Ubisoft TMNT audio layering [vgmstream](https://hcs64.com/mboard/forumlong.php?showthread=8687&showpage=12&showthread=8687)
* DarkArshyn/OpenJade: PoP:SoT focus, menu/scene viewer, GPL-3.0, not TMNT [DarkArshyn](https://github.com/DarkArshyn/OpenJade)
* dekamaru/openjade: PoP trilogy, x64/Vulkan/OpenAL, 1.0.0, not TMNT [dekamaru](https://github.com/dekamaru/openjade)
* rePOP Xbox static recompilation precedent and license split (new integration vs derived) [FulGerNet/rePOP](https://github.com/FulGerNet/rePOP) referenced in `TECHNICAL_BASELINE.md`

---
*No build is claimed here. The next commit that adds native code must cite the inventory JSON that unlocked it.*
