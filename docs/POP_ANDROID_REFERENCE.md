# PoP Android reference — what the Prince of Persia ports prove (and don't prove) for TMNT

**Date:** 2026-11-14  
**Question from discussion:** *Prince of Persia ойындарының порты бар Android-та. Ал ол да Jade движок.*  
**Short answer:** Yes. TMNT (2007) is listed as a Jade-engine game, and Prince of Persia titles came from the same Jade engine family. A native Android release of OpenJade exists for the PoP trilogy. That does **not** mean it can load TMNT files. The fastest credible first step is a small compatibility spike against TMNT's own files—not assuming the PoP engine or assets are drop-in compatible.

> Бұл құжат `RESEARCH_FINDINGS.md` және `ARCHITECTURE.md` толықтырады. Ешқандай TMNT порты дайын деп мәлімдемейді.

## 1. Which PoP Android ports exist?

### 1.1 Official mobile ports (not a TMNT model)

* Gameloft made mobile/J2ME ports of *Prince of Persia: The Sands of Time* (2004) and *Prince of Persia Classic* (Android) — listed on Wikipedia as *Engine: Jade* for the original PC/console SoT, but the **mobile versions themselves** were rebuilt for phones (side-scroller, no Sands powers) and are not Jade-on-Android references [Wikipedia SoT](https://en.wikipedia.org/wiki/Prince_of_Persia:_The_Sands_of_Time).  
* Useful only as note: official Android **Classic** exists, but its tech is phone-specific.

**Relevance to TMNT:** low. TMNT needs native ARM64 with user-supplied PC files, not a Gameloft rebuild.

### 1.2 Community native Android ports — Jade-relevant

These two *are* directly relevant:

#### A. OpenJade (dekamaru/openjade) — Jade reimplementation on Android

* Initial announcement: *PoP Trilogy is now available on Android natively!* — OpenJade runs natively with **Vulkan**, **on-screen controls**, **graphics presets**, **custom Vulkan driver support**, requires you to copy your PC game data + PoP Mod Manager first. Early note said Snapdragon + Adreno guaranteed, Mali may have compatibility issues [Reddit r/PrinceOfPersia](https://www.reddit.com/r/PrinceOfPersia/comments/1xcd82i/pop_trilogy_is_now_available_on_android_natively/).
* Update — **Mali support added**: `experimental-android` release lists `feat: mali support (2faf5e37)` and `custom drivers for Mali` in changelog; developer comment confirms Mali support was added — *“I added support for Mali in the latest version. Even custom drivers for Mali. It runs at 10 FPS on older Mali GPUs. If you have a fairly recent phone, you may see better results.”* [GitHub release experimental-android](https://github.com/dekamaru/openjade/releases/tag/experimental-android) + developer reply [Reddit](https://www.reddit.com/r/PrinceOfPersia/comments/1xcd82i/pop_trilogy_is_now_available_on_android_natively/).
* Social confirmation: X post summarizes same — Vulkan, on-screen controls, mod manager [X @mdaman010](https://x.com/mdaman010/status/2113342055531635063).
* The public `experimental-android` release contains an ARM64 APK and Android launcher/engine changes; its release notes document Vulkan orientation, SDL window creation, touch controls, and Android-specific fixes [GitHub release](https://github.com/dekamaru/openjade/releases/tag/experimental-android). The default `main` README still describes installing `openjade.exe`, and the public `main` source tree has no Android project paths. Treat the APK as a real PoP Android reference, but do not assume the published main branch alone reproduces that Android build.
* Status: targets **PoP Sands of Time / Warrior Within / Two Thrones**; TMNT is **not listed**. The `dekamaru/openjade` repository has no GitHub license metadata, so its code is not presumed reusable without a license review. (This is distinct from DarkArshyn/OpenJade, which is GPL-3.0-or-later.)

**Lesson for TMNT:** proves a from-scratch **Jade reimplementation can reach Android ARM64 with Vulkan + touch**, now validated on **both Adreno and Mali** (with generation-dependent perf). It is the *Path A/C hybrid done for PoP*.

#### B. rePOP / reSOT (FulGerNet/rePOP) — static recompilation to Android

* What it is: lifts **Xbox** `default.xbe` into C, replaces Xbox services, produces **native Windows + one Android APK `com.fulger.resot` (arm64-v8a, Vulkan via SDL GPU)**, with launcher, ISO installer, touch controls, vibration, graphics presets, FPS panel [FulGerNet/rePOP](https://github.com/FulGerNet/rePOP).
* Scope: *Prince of Persia: The Sands of Time* **Xbox** demo + retail, marked completable start-to-finish in v0.5.0, English/French/Spanish/Deutsch/Italiano, saves via memory units. Android baseline: **Android 10+ API 29, arm64-v8a, Vulkan 1.0+** [reSOT docs](https://github.com/FulGerNet/rePOP).
* Build outputs: `bin/reSOT-android.apk`, `bin/sot-xbox-demo.exe` etc., all local, not redistributed. Source layout: `source/xbox-demo/`, `port/android/`, `port/render/`, `third_party/xboxrecomp/` [same README].
* Android reality check: status tables explicitly flag **Mali-G57/G710/G78** shader/SPIR-V issues, FPS variance by device (Adreno 640/MediaTek/Samsung tested, Poco fix documented), sustained performance still device-dependent, installer rejects unknown XBE hashes [status tables + setup guide](https://techyorker.com/resot-setup-guide-xbox-files-windows-and-android-steps/).
* Legal: MIT covers new integration code only; **generated C stays derived** and is not MIT — same boundary TMNT would face with static recompilation.

**Lesson for TMNT:** proves **static recompilation to Android Vulkan** works for a Jade Xbox game, but TMNT is a **PC D3D9 PE** (not Xbox XBE), with SecuROM risk, different audio/video stack, and different engine version. The technique transfers, the lifted code does not.

## 2. What this means for TMNT (2007) PC → Android

| Fact | Implication for TMNT |
|---|---|
| Jade *can* run natively on Android ARM64 (both reimplementation and recompilation have real APKs on Adreno/Mali) | Our goal — native `.so` + APK, no Wine/Winlator/emulator — is **technically demonstrated** for Jade family. Not fantasy. |
| Both successful Android ports target **PoP**, not TMNT, and each required per-game research | TMNT's `turtles.bf` / `sound.big/.fat` / animation / combat are PoP-like but **not drop-in**. GameSpot interview warns: input/animation were *streamlined for TMNT fluidity* — so PoP controller code cannot be copied verbatim [GameSpot]. |
| Android Vulkan + touch + gamepad + file-picker (user supplies own files) already exists as pattern | TMNT Android design (Vulkan primary / OpenGL ES fallback, Oboe audio, virtual joystick + Bluetooth/USB pad, APK does not bundle assets) can **copy the pattern, not the binaries**. |
| Device fragmentation improved: Adreno guaranteed, Mali **now supported in OpenJade experimental-android** (custom drivers, ~10 FPS on older Mali, normal on newer — user verified), Mali still needs shader rebuilds in reSOT | TMNT must still test on **both** Adreno and Mali from first triangle, log FPS per device, not claim performance before measurement — per `TESTING.md`, but Mali is no longer a blocker. |
| No Store distribution of copyrighted data; hash-checked installer; derived code ≠ MIT | TMNT must keep same legal line: metadata-only inventory, user-supplied `turtles.bf` etc. at runtime via system picker, no EXE/assets in repo. |

## 3. Fastest credible route for TMNT (decision)

The fastest route depends on which original build is actually available, but neither PoP Android project is a drop-in TMNT port:

1. **Keep the target build fixed for each spike.** The current branch and device evidence are PS2-only. Do not mix PC/Xbox/PS2 asset assumptions. For the build already in hand, the shortest path to a playable result is a native vertical slice: one correctly placed level section, one controllable turtle with a checked animation, then a small set of traversal/combat actions. Fix the current level geometry/placement gate first; the static GEO viewer is only infrastructure.
2. **Run a bounded PC-Jade compatibility check only if TMNT PC files are available.** Compare archive headers, compression, one GAO, one GEO and one material against OpenJade's documented/implemented readers. If those match without title-specific rewrites, then consider sharing format-reading ideas in a clean-room native implementation. If they do not, stop this branch quickly and stay on the PS2 vertical slice. This check should not silently change the active PS2 target.
3. **Do not base the plan on rePOP code transfer.** rePOP/reSOT's proven Android route statically recompiles a particular original-Xbox PoP executable and replaces Xbox services. TMNT's PC executable or PS2 image is a different binary, platform ABI and rendering/resource path. The method is a reference, not a shortcut that directly produces TMNT.

The Android APK proves that a Jade-related PoP game can be made to run natively on Android. It does not prove that OpenJade's engine implementation supports TMNT or that the APK's source is available for lawful reuse. DarkArshyn/OpenJade is GPL-3.0-or-later; `dekamaru/openjade` has no GitHub license metadata, so code reuse from either project requires an explicit license/compatibility review. The low-risk, fast action is therefore **format compatibility testing against user-owned TMNT PC files if available**, while continuing the already-in-progress PS2 vertical slice until that test proves a better route.

## 4. Bounded reuse

* Study the PoP Android release for platform integration patterns—file picker, Vulkan setup, touch/gamepad flow, lifecycle and device diagnostics. Reimplement those patterns in this project rather than copying unlicensed/uncleared code.
* Study reSOT's build and validation discipline—static recompilation boundaries, per-device tests and platform replacement—but do not transplant its Xbox-only generated game code.
* Neither APK should be expected to load `turtles.bf` or a PS2 ISO directly.

## 4. Sources

* Wikipedia: SoT uses Jade engine (Beyond Good & Evil lineage), mobile Gameloft variant — not a Jade Android model [Wikipedia](https://en.wikipedia.org/wiki/Prince_of_Persia:_The_Sands_of_Time)
* Reddit: OpenJade PoP Trilogy now on Android natively — Vulkan, OSD controls, Adreno/Mali note [Reddit](https://www.reddit.com/r/PrinceOfPersia/comments/1xcd82i/pop_trilogy_is_now_available_on_android_natively/)
* X summary of same [X](https://x.com/mdaman010/status/2113342055531635063)
* dekamaru/openjade README — x64/Vulkan/OpenAL baseline [GitHub](https://github.com/dekamaru/openjade)
* FulGerNet/rePOP — static recompilation to Windows+Android, one APK, Vulkan SDL GPU, touch, installer, device tables [GitHub](https://github.com/FulGerNet/rePOP)
* Setup guide — Android 10+ arm64 Vulkan 1.0 baseline, install-from-ISO flow, hash verification [techyorker](https://techyorker.com/resot-setup-guide-xbox-files-windows-and-android-steps/)
* GameSpot Jade interview — TMNT streamlined input/animation warning [GameSpot](https://www.gamespot.com/articles/teenage-mutant-ninja-turtles-the-movie-qanda-early-details-combat-and-movie-magic/1100-6163534/)

---
*No Android port is claimed for TMNT here. PoP Android is evidence that the *approach* works, not that the *game* works.*
