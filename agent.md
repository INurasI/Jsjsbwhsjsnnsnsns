# Agent continuity notes — TMNT 2007 Android port

Last updated: 2026-11-15 (UTC)

## Active objective and scope

- Port the **Windows PC release** of TMNT (2007) to native ARM64 Android.
- **PS2 is out of scope.** Existing PS2 code/docs are legacy work; do not resume a PS2 milestone, use PS2 files as PC-format evidence, or describe the old PS2 playtest APK as a PC build.
- The user says the PC game is now installed in a folder on their device. This agent cannot directly browse the phone's storage. The app must ask the user to select that folder through Android's Storage Access Framework (SAF); the user can export the report from the app and share it if deeper follow-up is needed.
- The user now explicitly wants the actual native Android port, not another analyzer APK. Existing APKs are diagnostics, not the game. Keep making testable native-port progress; report blockers directly and never claim the game is playable until original PC content is loaded and the gameplay/render path is validated.
- Earlier analysis APK request still matters for delivery/builds: ARM64 Android packages are built through GitHub Actions. Analysis is only a bridge to safely understand locally owned game data, not the final deliverable.

## Non-negotiable handling rules

- Never run the installer, `setup.exe`, or the Windows game executable. Never use Wine, Winlator, or a PS2 emulator.
- Do not extract, modify, upload, or commit proprietary game files. Keep user data on their device; only report metadata and bounded analysis results.
- Read-only indexing only. Use SAF permissions for only the folder the user chooses.
- Apply strict per-file and aggregate read limits, traversal limits, archive-entry limits, output size limits, and bounds checks before trusting offsets/counts.
- Do not claim a format is supported merely from its extension or a public report. Mark it as verified/probable/unknown and distinguish header probes from full decoding.
- Preserve existing broad worktree changes. Never reset, clean, or force-overwrite files. Work only on branch `arena/63477e42-tmnt-2007-android-port`.

## User-supplied InstallShield facts

`setup.ini`:

- `AppName=TMNT`
- `CompanyName=Ubisoft`
- `ProductGUID=B3583D27-C12A-483E-98B8-235506F71502`
- `EngineVersion=12.0.0.58849`
- `Default=0x0009`
- `count=5`; languages EN/FR/DE/IT/ES

`data1.hdr` diagnostic:

- size 34,288 bytes
- magic `ISc(`
- version `0x020004b0`
- CAB descriptor offset 512, size 15,068 (range `[512, 15580)` is inside this header)
- Android previously read only the first 256 bytes; CAB payload has not been opened.

## Current implementation snapshot

- `app/src/main/java/com/tmnt2007/port/MainActivity.kt`: main menu has a Windows PC folder-analysis action, a separate InstallShield prefix check, and candidate BF/RAR inspectors. The folder action uses SAF, inventories the selected tree, logs/export reports, performs bounded signature prefixes and tries a capped number of native BF/Virtus metadata-index probes. It never executes or extracts files.
- `app/src/main/java/com/tmnt2007/port/SafTreeScanner.kt`: iterative/cycle-safe bounded SAF traversal; carries a private document URI for app-internal bounded reads but does not export that URI.
- `app/src/main/java/com/tmnt2007/port/PcAssetAnalyzer.kt`: extension-family classification; fixed signatures; bounded PE architecture, sections and imported-DLL-name metadata; text-like script/config indicators without printing source. This is not a model/audio/script decoder. Probe priority reserves the aggregate byte budget for BF/Virtus, primary game EXEs, audio/archive candidates and scripts before ordinary libraries. Pure Kotlin tests are in `app/src/test/java/com/tmnt2007/port/PcAssetAnalyzerTest.kt`.
- User-provided folder report `tmnt-report-1795009711160.txt` was analyzed in chat (attachment remains external; do not commit it): 91 files, 6 directories, no scan errors/truncation; `TMNTGame.exe` 7,266,304 bytes and `TMNT.exe` 585,728 bytes were reported x86 PE32; `turtles.bf` is 757,573,632 bytes; `Sound/sound.big` is 186,857,025 bytes paired with `Sound/sound.fat` 4,404 bytes; 47 BIK videos and several INI configs are present. No loose model files appeared in the inventory, so models may be inside `turtles.bf` (unverified). D3DX9 24–32, XInput, EAX and Bink DLL candidates are present; imports were not in that first report, so Direct3D usage is still a strong clue, not an import-table-confirmed fact.
- First report exposed a probe-budget priority bug: alphabetical traversal consumed 16 MiB on DLL headers before reaching `turtles.bf`, so no archive index probe ran. Fix now sorts candidate probes by priority: BF/Virtus and primary game EXEs first, then other archives/audio, models/configs/video, then ordinary DLLs.
- Reports from `0.9.1` and `0.9.2` confirm `turtles.bf` starts `BIG\\0`, version DWORD 42, file count 1855, directory count 5; the first 64 bytes also show repeated counts and offset DWORD 68. No index entry schema, payload names, or offsets have been established. The old generic `BIG v37` label was corrected to family-candidate/unknown layout.
- Latest user report `tmnt-report-1795012617103.txt` (temporary attachment; do not commit) has 93 files / 6 folders, no scan errors or truncation. It confirms imports of `binkw32.dll`, `d3d9.dll`, `d3dx9_32.dll`, `DINPUT8.dll`, `DSOUND.dll`, `EAX.DLL`, `XINPUT1_3.dll` from `TMNTGame.exe`, confirming the PC executable's D3D9/Bink/input/audio dependencies. This proves dependencies, not Android compatibility or gameplay behavior.
- The latest report still says `turtles.bf` is 757,573,632 bytes; the related sound pair is 186,857,025-byte `Sound/sound.big` plus 4,404-byte `Sound/sound.fat`, whose relationship/codecs remain unknown. All 47 BIK files are signature candidates only. The aggregate 16 MiB probe limit was reached. Two prior exported reports were inside the scanned folder, so avoid that for future runs.
- `TMNT.exe` import list includes Win32, MFC71/MSVCP71/MSVCR71 and `base.dll`/`detectionapi.dll`; it is likely a launcher/support executable, not proof of the game renderer. `directx9tests.dll` imports `d3d9.dll`, `DDRAW.dll`, `DSOUND.dll`, but that is a test DLL, so it does not prove `TMNTGame.exe`'s imports. Its import table was outside the prior 1 MiB probe. Version 0.9.2 gives `TMNTGame.exe` an 8 MiB cap to try reading its actual import directory.
- The 0.9.1 report had 47 `.bik` videos but classified their signatures as printable text. Version 0.9.2 recognizes a Bink-family `BIK*` signature candidate; this is identification only, not decoding. The second report itself was present in the scanned game folder as a text file (92 vs 91 entries); suggest saving future reports outside the game folder.
- `app/src/main/cpp/resources/bf_reader.cpp` and `virtus_reader.*`: existing bounded candidate archive probes. BF support is only the observed BIG v37 subset; unknown variants must stay unknown.
- `app/src/main/cpp/resources/tmnt_big42_reader.*` is a new native, read-only **header probe only** for the observed PC `turtles.bf` BIG version-42 candidate. JNI uses it when the v37 probe refuses the archive. It validates the repeated-count/offset invariants and bounded candidate table range, but intentionally decodes zero entries because the on-disk index schema is not established. Synthetic tests cover candidate/inconsistent/unsupported/oversized cases; these tests do not prove actual archive compatibility beyond matching observed header facts.
- `app/src/main/cpp/vendor/unshield/lib/libunshield.c`: common-header/descriptor/file-table bounds checks and 64 MiB header allocation cap were added. Synthetic malformed fixtures pass, but linked records, strings, directories and all parser paths have not been fully audited. Keep Unshield full CAB indexing disabled in the UI until that work and regression tests are complete.
- `README.md`, `docs/TECHNICAL_BASELINE.md`, `docs/RESEARCH_FINDINGS.md`, `docs/ARCHITECTURE.md`, `docs/POP_ANDROID_REFERENCE.md`, `docs/TESTING.md`, `docs/DEVICE_ACCEPTANCE.md`, and `app/src/main/cpp/resources/README.md` now identify PC as active and PS2 as legacy/out of scope.
- `tests/test_installshield_reader.cpp` exercises short, out-of-range, oversized and InstallShield-12-shaped synthetic headers. It is not a fixture from the actual game installer.

## Folder-analysis read limits (current intended values)

- SAF traversal: at most 32 directory levels, 4,096 directories and 20,000 files.
- Candidate probes: at most 1,024 files and 16 MiB aggregate prefix bytes.
- PE candidate prefixes: at most 1 MiB/file; scripts/config: 8 KiB/file; other recognized asset candidates: 4 KiB/file.
- Native BF/Virtus index probe: at most 8 candidates, listing bounded by the existing parser.
- Report: bounded to 8 MiB. Export excludes content URIs.
- No full model/audio/video/script payload decode is currently implemented. Report paths, sizes, categories, signatures, PE header facts, text-like indicators, and recognized archive index metadata only.

## Tests and APK workflow

- App version for the current native-port bootstrap build is `0.9.3-pc-port-bootstrap` (versionCode 12).
- `.github/workflows/ci.yml` has a fast `validate` job and manual `workflow_dispatch` input `build_android_apk`; set it to `true` to build the ARM64 debug APK. A push commit message containing `[build-apk]` also requests the APK job.
- Successful APK build runs `:app:assembleDebug` and `:app:testDebugUnitTest`, then publishes a prerelease `android-preview-${GITHUB_RUN_ID}` with the APK and SHA-256 file. Read the workflow logs/release notes and confirm the artifact is for the PC folder diagnostic build.
- Current local checkout has no `gradlew`; CI generates Gradle wrapper 8.5. Host InstallShield test passed locally using available zlib headers/runtime, including ASan/UBSan. Python tests passed locally.
- Previous diagnostic build: commit `107f1ee`, workflow run `44313152507` succeeded (both `validate` and `apk`, including `:app:testDebugUnitTest`). Release `android-preview-44313152507` contains `app-debug.apk` (15,593,676 bytes) plus `tmnt2007-debug-arm64.sha256`. APK version is `0.9.0-pc-folder-analysis`; it had the probe-priority bug described above.
- Follow-up build `0.9.1-pc-folder-analysis` (versionCode 10) is complete: commit `39f9204`, workflow run `44318031201` succeeded (APK and Kotlin tests); release `android-preview-44318031201` has APK size 15,601,868 bytes and a SHA-256 sidecar. It produced the attached `0.9.1` folder report summarized above.
- `0.9.2-pc-folder-analysis` (versionCode 11) is historical: commit `b8303ce`, workflow run `44324477654` succeeded; it fixes the BIG-family label, adds 64-byte BIG header words, recognizes Bink-family signatures, and raises the primary `TMNTGame.exe` prefix read to 8 MiB. Newer report `tmnt-report-1795012617103.txt` is available in session context.
- `0.9.3-pc-port-bootstrap` (versionCode 12) is built from commit `e0752bf`; Actions run `44328379782` succeeded for both `validate` and `apk`, including Kotlin tests. Release `android-preview-44328379782` contains `app-debug.apk` (15,623,816 bytes) and `tmnt2007-debug-arm64.sha256`: https://github.com/INurasI/TMNT-2007-Android-port/releases/tag/android-preview-44328379782 . The APK contains the v42 header candidate probe, not decoded game assets or a playable port.
- Direct local download of the SHA sidecar failed because the signed release-asset host returned EOF in this sandbox; the GitHub release reports both assets uploaded. Do not claim a locally verified SHA unless the sidecar is fetched in a supported client.
- Before later changes, run `git diff --check`, relevant native/Python tests and inspect Android changes. Preserve other worktree changes. If another workflow run is needed, only push the current branch.

## Current native-port checkpoint (2026-11-15)

- Added a native `TmntBig42Reader` header probe and JNI route for the reported PC archive. This is deliberately not an asset decoder: it emits no entries and refuses to infer the schema from the 68-byte header.
- Host checks after this change: Python suite 50/50 passed; legacy BF reader tests 6/6 passed; new PC BIG v42 candidate-header tests 4/4 passed; all native gameplay `.cpp` files pass `-Werror` syntax checks; `git diff --check` is clean. These tests use synthetic data and are not validation against the user's proprietary archive.
- This does not make a playable game. Immediate genuine-port blocker is decoding and validating original PC `turtles.bf` resource index and at least one model/animation/material + level resource, then adapting the PC D3D9 gameplay behavior to Android GLES/Vulkan. No original PC model/level data is available in the repository, and the Android app cannot access the user's phone folder until they select it through SAF.

## Next steps

1. Build this native/JNI change in the ARM64 APK workflow on the current branch; after installation, let the user select the game folder and report only bounded metadata needed to confirm the exact archive structures. Never request or commit proprietary payloads.
2. Reverse-engineer the BIG v42 index using corroborating count/offset/range invariants, synthetic negative tests, and metadata from user-selected files; only then implement a reader that returns resources.
3. Decode one original PC level/model/animation and prove it renders in the native Android GLES path before claiming a playtest; keep PS2 assets/parsers out of this PC conversion path.
4. Add/validate PC sound.fat + sound.big index and codec independently; DirectSound/XInput/DirectInput/Bink/D3D9 imports are dependencies to replace, not reusable Android components.
5. Continue updating this file with verified facts and exact CI results. Do not mark the game playable until original PC content drives gameplay and render on device.
