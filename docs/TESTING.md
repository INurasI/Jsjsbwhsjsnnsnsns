# Testing

> **Scope correction:** PC Windows release is the active Android-port target; PS2 is out of scope. The historical PS2 tests and device observations below are retained as records only and are not acceptance evidence for the PC port.

**Current PC status:** The app's one-tap SAF folder action inventories files and groups executable/code, archive, model/animation, texture, audio, video, script/config and opaque-data candidates. It reads bounded prefixes (8 MiB for `TMNTGame.exe`, 1 MiB for other PE candidates, 8 KiB text, 4 KiB other candidates; 16 MiB aggregate), reports fixed signatures plus PE architecture/sections/imported DLL names when those tables fit inside the probe, reports the first 64 bytes/LE words for BIG candidates, recognizes Bink-family BIK signatures, and tries at most eight safe BF/Virtus metadata index probes. This inventory workflow still does not decode models, audio, videos or scripts. Separately, the native PC BIG v42 resource decoder and FileEntry reader pass synthetic tests and a bounded pass on 1,702 original `.bin` resources. A narrow native static-geometry reader and an exact-mip indexed-texture subset reader now have synthetic tests and corpus checks. An experimental indexed-texture GLES2 renderer path is wired for PC resource previews, and passed the ARM64 Actions build in run `44495299319`; the viewer has since opened on a device (preview `android-preview-44690240869`, ~120 FPS in the app's own diagnostics) which is execution evidence, not rendering-correctness evidence: material assignment, world selection and gameplay remain unestablished. See `docs/PC_RESOURCE_DECODING.md`. A PC-level walk path now exists in the app: `nativeLoadPcBig42SceneWalkable` selects near-horizontal faces from the decoded static geometry, uses them as the collision floor, spawns the player on the most floored cell and draws a placeholder box for the body; the up axis is measured from face areas and reported as ambiguous when the geometry does not decide it. It is host-tested (`tests/test_pc_scene_collision.cpp`, `tests/test_player_proxy.cpp`, both run by `validate`; the asset pipeline around them is exercised by `tools/tmnt_pc_big42_walk_host.cpp --self-test`, also run by `validate`, which builds a synthetic BIG v42 archive and drives the production reader, decoder, scene reader, up-axis assessment and ground extraction over it)  and has now been run on a device against three real decoded levels, which is not yet gameplay evidence: the log records loads, a render loop at ~120 FPS and the viewer closing, and nothing about what was on screen or where the body was relative to the floor. See `docs/PC_RESOURCE_DECODING.md` for the run and the `pc_big42_walk_host` report that measures the whole archive with the same code. `tools/tmnt_pc_big42_walk_host.cpp --self-test` runs the whole reader→decoder→scene→ground chain on a synthetic BIG v42 archive with no game data and is part of `validate`; the `pc_real_archive` job runs the same binary over the authorized 757 MB archive on the runner and commits only counts to `docs/artifacts/pc_big42_walk_host.json`, which `tools/pc_lift_report_check.py` then checks against the app's own caps. The user-provided InstallShield 12 header has only been read as a bounded prefix; full CAB indexing remains disabled pending complete parser bounds validation. Kotlin tests cover classification/signature behavior. GitHub Actions run `44495299319` passed the native/Python `validate` job (including both PC probes and native reader tests), ARM64 APK build, and Kotlin SAF unit tests for the experimental GLES2 changes; it published prerelease `android-preview-44495299319`. Do not interpret legacy PS2 test results as PC gameplay validation.

**Historical PS2 status:** The ARM64 debug APK and Kotlin scanner tests passed in GitHub Actions. The user has confirmed on an Android phone that original GEO geometry loads directly from the PS2 ISO and renders. Device model/GPU and broader input behavior are not yet recorded. The original TMNT game itself is not yet playable.

Latest APK actually published: [TMNT Android debug preview
288](https://github.com/INurasI/TMNT-2007-Android-port/releases/tag/android-preview-44690240869) —
run `44690240869` from `e564aee`, arm64 debug, 16 092 076 bytes, SHA-256
`60957e4b5e509e97b4750a76d33b9915ebee0d496cfe63eaff6fa2dc0c97e17b`. It is the first *published*
build that contains the PC walk path (`nativeLoadPcBig42SceneWalkable`), and it has not been run on
a device, so it is not gameplay evidence. The attempt before it (run `44682439646`) compiled the
same code and passed `:app:testDebugUnitTest` but its publish step exited 1 with nothing readable to
say why; the retry succeeded with no releases deleted, so the storage-quota reading of that failure
was never confirmed and is not claimed here. What is confirmed: the release's own asset count is
what makes "published" mean "downloadable", and the run still uploaded **0** Actions artifacts (`GET
/repos/…/actions/artifacts`), so no build log is downloadable and the two `Upload … artifact` steps
read as successes only because they are `continue-on-error`. The older line in this file named
preview 198, and preview 266 was the last one before 288; both are PS2-era viewers.

## Stages (from task §10)

| Stage | How to test | Log |
|---|---|---|
| Android ARM64 lib compilation | `./gradlew assembleDebug` succeeds for `arm64-v8a` on a clean checkout | CI log or `build/output` hash, not a screenshot |
| APK install | `adb install ...` on at least one real Adreno and one Mali device | `adb devices` output |
| Native library load | Launch APK, check `adb logcat` for `System.loadLibrary` success/failure | logcat snippet |
| Game file picker | User selects their own PC folder; app lists candidate files but does not copy them to repo | picker screenshot (no game data shown) |
| Archive read | Native BF/FAT header parser enumerates entries, validates one offset into `.big` | parser log: magic, entry count, one offset/size |
| Menu display | First native Activity shows menu background + Vulkan/GL frame (even if incomplete) | device video or frame dump, device model + GPU |
| 3D test scene | One decoded mesh + texture rendered | screenshot, resolution, FPS from `logcat`, not claimed numbers |
| Character model | Isolated turtle mesh displayed | same as above |
| Animation | Skeletal animation ticks | log of bone count, animation time |
| Input | Virtual joystick + gamepad move character | input event log |
| Audio | `sound.big/.fat` layer plays via AAudio/Oboe | audio log, no copyrighted audio committed |
| Full gameplay | Complete level loop | full device run log |

## Rules

* Every "pass" must attach the raw log + device model. No log = not tested.
* The viewer displays an in-engine render-callback FPS estimate and a copy/save diagnostic journal. It measures GLSurfaceView callback rate, not GPU time or sustained device performance; do not present it as a benchmark without device/GPU context and a sustained run.
* Do not edit multiple files to hide a failure — identify the single cause first.
* Keep proprietary game data out of logs: truncate file contents, share only headers/offsets.

**Native viewer HUD (0.9.8):** Touch controls have a hide/show toggle for external gamepad use, use Russian labels, and are reset on app pause/hide to prevent stuck input. The FPS badge reports frames per second from actual `GLSurfaceView.Renderer.onDrawFrame` callbacks. The `Журнал` overlay shows app version/device, the latest render callback rate, a concise latest scan summary, and the last 200 timestamped app events; it can copy the snapshot to clipboard or save it via SAF. It is an app event journal, not a full Android logcat capture. FPS is a callback-rate estimate, not GPU timing or a performance guarantee.

## Current state

* `tools/tmnt_inventory.py` was self-tested on a dummy folder (`/tmp/tmnt_test`): 2 files found, PE correctly flagged as `Missing DOS MZ header` for a 0-byte fake EXE. Real EXE test is pending a local TMNT install.
* Android ARM64 debug builds have succeeded in GitHub Actions. User-provided screenshot confirms a PS2 GEO loaded directly from the ISO and rendered on a phone (1,669 vertices / 1,181 strip triangles); device model/GPU, touch feel, and gamepad behavior remain unverified.

## Stage 13 — host smoke tests (implemented)

A single test runner (`app/src/main/cpp/testing/test_runner.cpp`) executes every
stage's smoke test in one process and emits a structured PASS/FAIL log.
Wired to JNI as `nativeRunTests()` — callable from the app; log also goes to logcat.

**Latest host run (2026-11-14):**

```
[PASS] stage7/scene_character_camera — 3 objects, 7 bones, fov 59.379082
[PASS] stage8/collision_physics — fall from 1.87m lands y=0 at frame 27
[PASS] stage8/save_system — save/load roundtrip levelId+pos ok, checksum verified by load
[PASS] stage8/gameplay_loop — move+jump+land ok, landed frame 35
[PASS] stage10/input_manager — stick in/out, attack zone, gamepad buttons + sticks ok
[PASS] stage9/audio_engine — init/load/play/stop/pause-resume ok (PCM s16le, no resampler)
[PASS] stage11/perf_sampler — 100 frames sampled, avg 0.000051ms, fps 19542686.3
[PASS] stage12/game_loop — 66 frames move+jump+land, perf sampled ok
[PASS] stage12/game_loop_audio_jump — jump edge triggers audio, held no repeat, release stops, re-jump works
[PASS] stage12/game_loop_audio_attack — attack edge triggers, held no repeat, combines with jump
[PASS] stage12/game_loop_autosave — 3 saves (2 auto + 1 force), position verified, no-path error handled
[PASS] stage12/game_loop_loadsave — position restored (3.333333), missing file + empty path error handled
[PASS] resources/folder_scanner — exe=1 virtus=1 bf=1 big=1 fat=1 jade=0 paired_audio=yes, PE magic + data.virtus probed
[PASS] resources/virtus_reader — VIRTUS header probed, size=32, sig=VIRTUS, hex=56495254555300000100000002000000 ...
[PASS] stage5/bf_reader — BIG v37 header + 3 entries + metadata names ok
[PASS] stage5.2/sound_reader — sound.big/.fat pair: 4 entries, entrySize 16 LE, probe ok
[PASS] pipeline/full_integration — scanner+bf+sound+loop+audio+save+load — full pipeline ok, x=2.800000
=== summary: 17 pass, 0 fail, 17 total ===
```

All tests are synthetic — no proprietary game data. FPS numbers here are host
synthetic-scene only and are NOT device claims. Real on-device FPS comes from
`adb shell dumpsys gfxinfo` + in-engine counter once a real scene renders.


## Candidate original EVE playback path (2026-11-16)

The PS2 GEO viewer and loaded scene now have an opt-in **EVE candidate** toggle and next-clip button when the selected GEO key has the known Black Gator model/action kit (`0x8100020f`). In the scene path this also skins the player mesh while it follows native player movement, and the skeleton overlay follows the sampled pose when enabled. The scene import dialog accepts the level resource plus the character resource/key, shows a non-cancelable progress indicator while decoding, and surfaces loader failures in a dialog rather than leaving the user unsure whether anything happened. At current candidate assumptions, the preview samples decoded 0x4010 quaternion and 0x0001 float3 tracks and runs them through CPU skinning; with preview off, the overlay remains the static bind pose. Other GEO keys retain their normal resource load but do not claim animation support. The 30 FPS timing, gizmo-to-bone mapping, channel interpretation, and root-motion handling are not established as the PS2 runtime contract; `0xffff` actor-level tracks are still ignored. Unsupported/invalid pose evaluation stops the preview safely and leaves the bind mesh visible. This is a diagnostic playback path, not proof that original gameplay animation has been reconstructed.

Automated checks cover the evaluator and skinner on synthetic clips/rigs. CI must additionally pass the ARM64 APK build and Kotlin SAF tests. An actual run against the supplied ISO/device is still required to judge the candidate motion before promoting it to normal gameplay.

## Scene-resource diagnostic and GEO parser expansion (2026-11-15)


The user's device report for scene resource 1245 found 248 GAO records, 76 distinct referenced GEO keys, 16 keys present in indexed FileEntries (262 type-1 occurrences), but only one accepted mesh. The latest screenshot identifies three frequent failures: a zero DMA-chain count at payload offsets 1376 (71 occurrences), 1384 (6), and 1580 (128). Zero DMA counts are not inherently malformed: the upstream Jade PS2 serializer defines `DMAChainProgramsCount` as an ordinary count and serializes zero entries without error. It also labels the adjacent triangle-count field unused. The parser previously rejected these legitimate empty elements and treated that unused count as mandatory. It now skips zero-DMA elements, continues with remaining elements, and only rejects the whole GEO when no renderable VIF/DMA batches were decoded. It no longer gates a valid batch on the stored triangle-count field. The VIF decoder also implements bounded OFFSET/BASE/TOPS-relative addressing, based on the upstream VIF state machine. Host fixtures cover an empty element followed by a renderable one, an all-empty GEO rejection, top-relative position uploads, masked UNPACK, and 65 DMA programs. The scene-loader error summary now shows the eight most frequent rejection categories, frequency-sorted (the previous implementation accidentally showed the first three alphabetically). This is evidence-backed format handling, but the latest Android screenshot is still the only device evidence for the failing scene; this patch needs to be tested against the user's ISO before claiming resource 1245 is fixed.

## Follow-up: empty GEO records and declared-buffer tails (2026-11-16)

The user's next device result reports 262 matching type-1 FileEntry occurrences: 216 GEOs contain no renderable DMA/VIF batches, 45 fail only because bytes remain after the `DEADBEEF` element marker, and one parses. `GEO_GeoObject_PS2.ElementDataBuffer.SerializeImpl` explicitly seeks to the declared buffer end when serialized data stops before `ElementDataBufferSize`; remaining bytes are intentionally opaque, not necessarily corruption. Since the GEO framing already enforces that the declared buffer exactly fits the bounded payload and the end marker plus all element records are validated, the reader now skips the remaining in-buffer bytes without interpreting or allocating them. For the no-instance case, the Jade reader also reports counts of referenced GAOs, references with/without decoded meshes, malformed records, and rejected transforms with the most common transform error. Added regressions cover a 45-byte nonzero opaque trailer and precise GAO transform failure reporting. This targets the 45 records in the user's current screenshot; device confirmation remains necessary.

## GAO matrix W compatibility (2026-11-16)

The user's latest resource-1245 screenshot reports 53 GEO meshes with matching GAO references, but all 53 instance transforms were rejected solely because the serialized `Jade_Matrix.W` field was not 1. The upstream Jade `Jade_Matrix` helper serializes W but extracts position from Tx/Ty/Tz and rotation from I/J/K under TypeFlags; those helpers do not use W. The native reader now requires W to be finite but normalizes the output affine matrix's homogeneous component to 1, instead of rejecting finite W values. Synthetic tests cover W=0 and W=7.25, preserve translation, and ensure the generated affine matrix has m[15]=1. This should remove the reported transform blocker but still requires a device rerun to validate the resulting scene.

## GEO attribute layouts and renderer topology (2026-11-15)

The native GEO reader now selects the observed VU attribute layout by DMA ID: ID -1 has padding plus colors, IDs 0/1/3 carry UV lanes, IDs 1/2 carry normal lanes, and DMA ID 2 supplies strip restart flags from the normal record's fourth lane. IDs outside the observed -1 and 0–3 layouts are rejected rather than decoded with the wrong offsets. Available signed-int normals are normalized; layouts without normals use geometric face normals. The GLES renderer now also transforms those normals by the inverse-transpose of each model matrix, including each GAO rotation and nonuniform scale. Because decoded triangles are duplicated with opposite winding/normals for two-sided visibility, GLES back-face culling selects the camera-facing copy instead of letting a coplanar second draw overwrite its lighting; mirrored transforms switch front-face winding. GEO strip decoding also alternates triangle winding per strip parity, with a four-vertex synthetic strip regression. When a GIFtag has PRE set, PRIM types for triangle lists, strips, and fans are decoded separately; non-triangle types are rejected rather than silently connected as strips. PRE-clear tags still rely on the observed output-layout assumption. Python probe/export topology handling mirrors the native reader and has matching synthetic index tests. Host tests cover normal transforms, winding sign, and singular fallback. The user's device screenshot still shows malformed-looking level triangles; these decoding and shading corrections are not proof that the actual level positions/topology are correct. The five-layout behavior is synthetic-tested, while the full ISO report documents the user's real archive but its raw level resource is not stored in this workspace. Host GEO, GAO, ISO-scene loader, and the then-current 49 Python regressions passed at that checkpoint; subsequent vertex-color coverage is recorded below.

## One-pass device acceptance build (2026-11-17)

The next preview uses app version `0.7.6-ps2-geo-color-preview` (version code 7) and displays that build stamp in the gameplay screen so a single visual check identifies the tested APK. The one-pass smoke-check steps are in [`docs/DEVICE_ACCEPTANCE.md`](DEVICE_ACCEPTANCE.md); no intermediate APK checks are needed.

## PS2 GEO vertex-color decoding (2026-11-17)

Native GEO decoding now reads packed RGBA color records for DMA IDs -1, 0, and 2, propagates colors through triangle expansion and the animated-mesh copy, then supplies them as GLES vertex colors for level and character GEO draws. Meshes whose VU layouts have no color block retain their fallback tint. The external GAO material/texture system is not implemented, so this is vertex-color support, not complete original material reproduction. Details: [`docs/VERTEX_COLORS.md`](VERTEX_COLORS.md). Synthetic native coverage exercises color decoding in all three color-bearing layouts; Python regressions check each layout's color offset. Native GEO test and 50 Python unittests pass locally; device appearance is unverified.

## Cross-resource scene GEO resolution (2026-11-16)

A GAO may reference a GEO FileEntry outside its own compressed TURTLES.BF resource. Scene loading now first resolves local meshes, then—only for unresolved geometry keys—streams the indexed archive resources one at a time, decodes bounded FileEntry streams, and tries the strict GEO reader only on referenced keys. Resolved external meshes are attached to matching GAO placements. Stored/decoded resource and total mesh/vertex caps remain enforced; invalid resources are skipped. The scene UI reports loader failure details rather than treating a named `.gao` or a synthetic test as proof that a real level is supported. Host tests cover attaching an external mesh to its GAO reference; the full resource walk still needs device verification on the user's ISO.

## Original-asset port work (2026-11-15)

The user explicitly rejected a clone. The direct-ISO path defaults to the inventory-confirmed Turtle GEO candidate (resource 35, key `0x890008d1`) and reads the source image through its SAF fd. The previous generated training floor has been removed; it was not an original game asset. The current renderer can show the imported Turtle geometry in bind pose and the native movement controls are still prototype-level, not a port of the PS2 game's level or combat behavior.

The GEO parser accepts a bounded sequence of DMA programs within one element. The DMA ID is not an instruction-set selector, but it selects one of five observed attribute staging layouts (-1 and 0–3); unknown IDs are rejected because UV/normal/restart offsets are not verified. Every nonempty chain must pass bounds-checked DMA/VIF parsing. Zero-DMA elements are skipped, and the serializer's unused triangle-count field is no longer a strict gate. Unknown VIF opcodes remain rejected; V4_5 UNPACK is decoded with a bounded 16-bit packed-vector path.

Checks: `tests/test_ps2_geo_mesh_reader.cpp` passes, including a two-chain synthetic fixture; the native input/gameplay host regression and all 46 Python tests also pass. Android APK/device validation is still pending. This does not yet constitute a real playable TMNT level.

## Latest controls / ISO report checkpoint (2026-11-15)

The latest user report confirms 1,847 of 1,847 BF block prefixes satisfy `littleEndian32(prefix) + 4 == indexedBlockSize`; this is an observed length field, not a decoded asset format. The report's paths are mostly unavailable/implausible, and the actual PS2 models/scenes remain undecoded.

Native controls now include aspect-correct left/right touch sticks, five separate action zones, pointer-ID preservation, independent simultaneous touches, cancellation reset, Android gamepad analog/D-pad/buttons, keyboard fallback, camera-relative movement, edge-triggered jump, and timed dodge/special states. Host control test: `tests/test_native_controls.cpp`; phone feel and gamepad compatibility still require a real device check.

## Latest BF reader / Android picker checkpoint (2026-11-15)

- Python BIG v37 candidate reader: synthetic unit tests pass in GitHub Actions.
- Native C++ BIG v37 candidate reader and Virtus SAF probe: host compile and regression tests pass (5/5).
- Android SAF file selection: Kotlin now opens one selected .bf document and passes
  its file descriptor to JNI; native code duplicates the descriptor and reads it with
  bounded positional reads.
- Android APK build and on-device picker test: **not run** in this checkpoint.
- Real TMNT PC turtles.bf validation: **pending**; synthetic fixtures do not confirm
  the actual game archive format.
- The full game is not playable yet. Native code parses a bounded, observed PS2 GEO DMA/VIF/VU staging subset and submits its static mesh to GLES; the app's selected-ISO path reads one TURTLES.BF entry, LZO-decodes it, selects a FileEntry key, and hands the GEO payload to that parser. Host parser tests pass on synthetic data and locally on six original samples: Black Gator plus five unskinned sibling meshes. The OBJ route remains available. GEO per-vertex weights are preserved, the known Black Gator ISO route reconstructs its 33-bone GAO hierarchy and validates bind/inverse-bind cancellation, and the native loader parses candidate ACT/EVE clip keys into memory. A separate CPU skinning kernel passes host tests. However, the Android renderer does not yet apply animation poses; no PS2 VU instruction execution, texture/material decoding, original animation playback, level, collision or campaign gameplay is implemented. The ARM64 APK build has passed in GitHub Actions and the user has confirmed direct-ISO model rendering and ACT/EVE catalog parsing on-device; animated playback is unverified and disconnected.

## User device confirmation: direct ISO → GEO rendering

The user reported that the preview loaded the original PS2 GEO directly from ISO resource 13 and rendered the model on their Android phone. The ISO stayed at its original location; it was not copied into app storage. This verifies the narrow asset-loading/render path, not game animation or gameplay.

## User confirmation of latest ISO animation-catalog preview (2026-11-16)

On prerelease [android-preview-43816213503](https://github.com/INurasI/TMNT-2007-Android-port/releases/tag/android-preview-43816213503), the user confirmed direct rendering of the original ISO resource 13 model (1,669 vertices, 1,181 strip triangles) and reported 33 skeleton bones plus 33 candidate clips, 31 unique EVE lists, 1,207 tracks, and 11,455 keys parsed from that ISO. The supplied screenshots show two orbit viewpoints. This establishes the static model path and on-device resource parsing/reporting on the user's phone; animation playback remains disconnected, so the clip counts are not evidence of animated motion or a playable game.

## Experimental candidate-pose evaluation (2026-11-16)

`Ps2AnimationPoseEvaluator` samples the candidate 0x4010 quaternion and 0x0001 float3 tracks into local matrices with explicit assumptions: gizmo-to-bone mapping, local component overrides, key timing, linear translation interpolation and quaternion slerp. Synthetic interpolation/error-bound tests pass. An optional ASan/UBSan host sweep over the original local Black Gator GEO/GAO/resource sample evaluated 33 clips at start/mid/end and successfully ran the CPU skinning kernel; the largest sampled single-axis vertex delta was 8.07 source units for action key `0x4600e0fc` at frame 10. That large movement may be meaningful root motion or a semantic/mapping error; it is not validation. The evaluator is not invoked by the Android renderer. APK [android-preview-43818591962](https://github.com/INurasI/TMNT-2007-Android-port/releases/tag/android-preview-43818591962) includes the compiled module but remains a static viewer. CI run [43818591962](https://github.com/INurasI/TMNT-2007-Android-port/actions/runs/43818591962) passed both the ARM64 APK build and host validation.

## Host parser sanitizer checkpoint (2026-11-16)

- Host GEO/skinning, skeleton, ACT/EVE, POP-LZO, and direct-FD ISO integration tests were built with AddressSanitizer and UndefinedBehaviorSanitizer; the synthetic integration fixtures passed. Where supplied, the local original Black Gator GEO and decoded resource fixtures also passed.
- UBSan exposed an unaligned `uint16_t` read in the vendored LZO decoder when a compressed block began at a non-aligned ISO offset. The reader now uses `memcpy` for little-endian words, with an explicit unaligned-input regression fixture; the LZO test is also run under UBSan in CI.
- Python suite: 46 tests pass. CI run [43829742056](https://github.com/INurasI/TMNT-2007-Android-port/actions/runs/43829742056) passed Python/native validation, the ARM64 APK build, and Kotlin SAF scanner tests; it published [android-preview-43829742056](https://github.com/INurasI/TMNT-2007-Android-port/releases/tag/android-preview-43829742056). Optional Actions artifact uploads hit the repository's storage quota, but the APK release asset was published successfully. This workspace itself has no Android SDK/NDK/CMake/Gradle; on-device animation playback remains unimplemented and was not tested.

## PS2 candidate-channel profile preview — user-verified

On preview [android-preview-43827090113](https://github.com/INurasI/TMNT-2007-Android-port/releases/tag/android-preview-43827090113), the user imported resource `13` / key `0x8100020f` from their ISO. The displayed counts matched the local sample: gizmo 0 `T=33/389 Q=33/404 near-I=0/404`, gizmo 33 `T=33/74 Q=33/113 near-I=68/113`, gizmo `0xffff` `T=33/175 Q=33/66 near-I=66/66`; plus 1,669 vertices, 1,181 strip triangles, 33 bones, 33 clips, 31 unique lists, 1,207 tracks and 11,455 keys. This verifies on-device parsing/profile reporting for the sample, not the semantic mapping of animation channels. The model remained static and no candidate pose was applied.

## Static bind-skeleton overlay — preview ready

Install [android-preview-43829742056](https://github.com/INurasI/TMNT-2007-Android-port/releases/tag/android-preview-43829742056). After importing the same PS2 GEO, tap **Скелет (bind): вкл.** in the top-right corner to show cyan line segments between the recovered bind-pose bone origins; tap again to hide them. This uses the GAO hierarchy already checked against GEO inverse-bind matrices and does not evaluate animation. User screenshot from the frontal bind-pose view confirms the toggle works and cyan bone segments are visible over the model; no obvious gross offset is apparent in that single view. Rotation/zoom tracking has not yet been confirmed. The GEO remains in static bind pose.

## CPU bind-pose skin comparison toggle — implementation checkpoint

The direct PS2 ISO GEO route now builds an additional CPU-skinned copy using the recovered skeleton's own local bind matrices, while keeping the original GEO mesh as the baseline. The import report records the maximum per-vertex 3D position delta in source units; the viewer has a **CPU skin** toggle to switch between the baseline and the computed bind-pose result. Camera centering and scale stay anchored to the source GEO during the switch. A raw GEO or OBJ import clears rig-dependent diagnostic state, so an old skeleton cannot be applied to another asset. This is a bind-pose consistency diagnostic only; it does not apply ACT/EVE animation channels.

Host GEO/skinner tests pass, including the recovered Black Gator fixture assertions for near-identity skin matrices and unchanged vertex positions. CI run [43835889984](https://github.com/INurasI/TMNT-2007-Android-port/actions/runs/43835889984) passed host validation, the ARM64 APK build, and Kotlin SAF tests. Installable preview: [android-preview-43835889984 APK](https://github.com/INurasI/TMNT-2007-Android-port/releases/download/android-preview-43835889984/app-debug.apk). On device, the user imported PS2 resource 13 / GEO key `0x8100020f` with both **CPU skin** and **Скелет (bind)** enabled. The report measured maximum vertex position delta `2.46327e-07` source units; the screenshot shows the front-facing model with cyan skeleton segments visible and no obvious gross offset. This is effectively zero at the current float precision and verifies the sampled ISO's bind-pose CPU skin result matches the source GEO vertex positions. Only the supplied frontal view is confirmed; orbit/zoom comparison remains unconfirmed. This does not prove PS2 runtime blending semantics, animation channels, or gameplay.

## One-pass full PS2 ISO inventory — implementation checkpoint

A new **Полный анализ всех ресурсов PS2 ISO** action is intended to replace repeated manual selection for archive research. It scans the complete `TURTLES.BF` index in one pass, attempts bounded LZO and FileEntry parsing for every indexed resource, records all parsed record keys/types/sizes and recognized `.gao` names/references, and tries the GEO decoder on every type-1 candidate. It retains only one decoded resource at a time and never extracts or modifies the ISO. The complete TSV-style report is retained for the existing **Сохранить последний отчёт** action; the screen shows its totals/summary to avoid rendering a huge report at once. Stored resources above 16 MiB and decoded resources above 64 MiB are refused and counted. The v2 text report is bounded to 24 MiB; if unusually large indexes exceed that, the complete totals remain and the report explicitly counts omitted listing rows in its main summary. Malformed resources are reported individually and do not stop the remainder of the scan.

A synthetic two-valid/one-invalid-resource ISO integration fixture checks that the scan processes all index entries, finds both GEO candidates, and continues after an LZO failure; the fixture also confirms that scanning leaves the ISO file offset unchanged. CI run [43841235059](https://github.com/INurasI/TMNT-2007-Android-port/actions/runs/43841235059) passed the complete host validation, ARM64 APK build, and Kotlin SAF tests. Installable APK: [android-preview-43841235059](https://github.com/INurasI/TMNT-2007-Android-port/releases/download/android-preview-43841235059/app-debug.apk).

The user's first full-scan attachment (report v1) confirms the actual 4,677,795,840-byte ISO and 323,915,776-byte `TURTLES.BF` were scanned: 1,847/1,847 resources read, 1,702 LZO/FileEntry streams parsed, 248,761 FileEntries and 47,325 named `.gao` records. It found 13,334 type-1 GEO candidates; 124 decoded as meshes (58 distinct keys among 124 resource/key occurrences), summing 38,865 vertices and 26,795 strip triangles including duplicate occurrences. Resource 13 contained seven valid GEOs, including Black Gator `0x8100020f` (1,669 vertices / 1,181 strip triangles), and the byte-identical sibling key `0x81000787` also parsed with those counts. These are parser results, not proof every type-1 record is a GEO. The other 13,210 candidates failed the current parser: 5,971 unsupported DMA/empty VIF framing, 5,314 multiple DMA programs, 1,080 too-short payloads, 773 unknown exact-size framing, 61 unexpected trailing-data cases, and 11 invalid bone tables. The report summary shows 145 resources that did not LZO/FileEntry-decode; no stored-size limit was hit.

The v1 listing was incomplete: its 12 MiB section caps omitted 86,395 lines (only 957/1,847 resource rows and 163,256/248,761 FileEntry rows were included), although its totals and all 13,334 GEO-candidate rows were present. I raised the v2 report budget to 24 MiB and moved the omitted-row count into the on-screen summary so completeness is apparent without inspecting the file manually. The larger report has not yet been run against the user's ISO. Updated installable APK: [android-preview-43844523464](https://github.com/INurasI/TMNT-2007-Android-port/releases/download/android-preview-43844523464/app-debug.apk); CI [43844523464](https://github.com/INurasI/TMNT-2007-Android-port/actions/runs/43844523464) passed host validation, ARM64 build, and Kotlin SAF tests.
