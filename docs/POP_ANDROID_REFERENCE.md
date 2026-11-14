# PoP Android reference — what the Prince of Persia ports prove (and don't prove) for TMNT

**Date:** 2026-11-14  
**Question from discussion:** *Prince of Persia ойындарының порты бар Android-та. Ал ол да Jade движок.*  
**Short answer:** Иә — PoP үшін Jade негізіндегі native Android порт бар, және ол TMNT портына жол көрсеткіш бола алады, бірақ дайын TMNT порты емес.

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
* Codebase: native x64 Windows `openjade.exe` + Android APK `openjade-arm64.apk` (13.6 MB), OpenAL audio, 60+ FPS, frame-rate-independent logic, modern display support (ultrawide, borderless) — documented in repo README [dekamaru/openjade](https://github.com/dekamaru/openjade).
* Status: supports **PoP SoT / Warrior Within / Two Thrones** trilogy; TMNT **not** listed. Requires local PC data, like TMNT will. **User verification on Mali:** local test reports OpenJade runs *normally* on Mali — consistent with the recent Mali fix (older Mali ~10 FPS, newer Mali normal).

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

## 3. Recommended reuse (bounded)

* Study OpenJade's Android **host layer** (`port/android` in reSOT, `app/src/main` when we create it): Activity → JNI → native lib, Vulkan init via SDL GPU, touch overlay, gamepad mapping, file-picker flow. **Do not copy GPL code without audit** (DarkArshyn OpenJade is GPL-3.0-or-later).
* Study reSOT's **build + validation discipline**: shader compilation off executor, pipeline caches, per-device FPS logs, synthetic GPU tests — relevant if we ever pursue Path B.
* **Do not** expect `openjade.apk` or `reSOT-android.apk` to load `turtles.bf`. Next step remains: `tools/tmnt_bf_inspect.py` + `tmnt_inventory.py` JSON → lock TMNT PC header → then choose Path A/C vs contingent B.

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
