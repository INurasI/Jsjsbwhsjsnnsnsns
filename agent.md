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
- Reports through `0.9.4` confirm `turtles.bf` starts `BIG\\0`, version DWORD 42, file count 1855, directory count 5; header offsets include skipCount `0x31020`, one file-index descriptor, repeated counts, listing offset 68, and next-descriptor sentinel `0xffffffff`. The newest report (from 0.9.3) only ran the header probe; it predates the new index parser, so decoded names/offsets are not confirmed yet. The old generic `BIG v37` label was corrected to family-candidate/unknown layout.
- Report `tmnt-report-1795012617103.txt` has 93 files / 6 folders, no scan errors/truncation, and confirms imports of `binkw32.dll`, `d3d9.dll`, `d3dx9_32.dll`, `DINPUT8.dll`, `DSOUND.dll`, `EAX.DLL`, `XINPUT1_3.dll` from `TMNTGame.exe`; this proves PC dependencies, not Android compatibility/gameplay.
- Newer report `tmnt-report-1795014115038.txt` has 94 files / 6 folders, no scan errors/truncation. Its `INDEX turtles.bf` is from version 0.9.3 and therefore still only has the header-only report (`entries_decoded=0`); it does not test the 0.9.4 index reader.
- The latest report still says `turtles.bf` is 757,573,632 bytes; the related sound pair is 186,857,025-byte `Sound/sound.big` plus 4,404-byte `Sound/sound.fat`, whose relationship/codecs remain unknown. All 47 BIK files are signature candidates only. The aggregate 16 MiB probe limit was reached. Two prior exported reports were inside the scanned folder, so avoid that for future runs.
- `TMNT.exe` import list includes Win32, MFC71/MSVCP71/MSVCR71 and `base.dll`/`detectionapi.dll`; it is likely a launcher/support executable, not proof of the game renderer. `directx9tests.dll` imports `d3d9.dll`, `DDRAW.dll`, `DSOUND.dll`, but that is a test DLL, so it does not prove `TMNTGame.exe`'s imports. Its import table was outside the prior 1 MiB probe. Version 0.9.2 gives `TMNTGame.exe` an 8 MiB cap to try reading its actual import directory.
- The 0.9.1 report had 47 `.bik` videos but classified their signatures as printable text. Version 0.9.2 recognizes a Bink-family `BIK*` signature candidate; this is identification only, not decoding. The second report itself was present in the scanned game folder as a text file (92 vs 91 entries); suggest saving future reports outside the game folder.
- `app/src/main/cpp/resources/bf_reader.cpp` and `virtus_reader.*`: existing bounded candidate archive probes. BF support is only the observed BIG v37 subset; unknown variants must stay unknown.
- `app/src/main/cpp/resources/tmnt_big42_reader.*` is a native, read-only candidate index reader for the PC `turtles.bf` BIG v42 archive. A public QuickBMS Jade-family script explicitly lists TMNT and uses the `0x2a`/124-byte file-record layout: https://github.com/RetingencyPlan/le_quickbms_script_compendium/blob/master/sally_bf.bms . The independent C++ reader validates descriptor counts and calculated table ranges, resolves candidate directory-parent chains and names, and checks each resource's 4-byte size prefix; it never reads/extracts payload bytes. Still a format candidate until 0.9.4 output is checked against the user's retail archive.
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

- Current app version is `0.9.4-pc-index-prototype` (versionCode 13).
- `.github/workflows/ci.yml` has a fast `validate` job and manual `workflow_dispatch` input `build_android_apk`; set it to `true` to build the ARM64 debug APK. A push commit message containing `[build-apk]` also requests the APK job.
- Successful APK build runs `:app:assembleDebug` and `:app:testDebugUnitTest`, then publishes a prerelease `android-preview-${GITHUB_RUN_ID}` with the APK and SHA-256 file. Read the workflow logs/release notes and confirm the artifact is for the PC folder diagnostic build.
- Current local checkout has no `gradlew`; CI generates Gradle wrapper 8.5. Host InstallShield test passed locally using available zlib headers/runtime, including ASan/UBSan. Python tests passed locally.
- Previous diagnostic build: commit `107f1ee`, workflow run `44313152507` succeeded (both `validate` and `apk`, including `:app:testDebugUnitTest`). Release `android-preview-44313152507` contains `app-debug.apk` (15,593,676 bytes) plus `tmnt2007-debug-arm64.sha256`. APK version is `0.9.0-pc-folder-analysis`; it had the probe-priority bug described above.
- Follow-up build `0.9.1-pc-folder-analysis` (versionCode 10) is complete: commit `39f9204`, workflow run `44318031201` succeeded (APK and Kotlin tests); release `android-preview-44318031201` has APK size 15,601,868 bytes and a SHA-256 sidecar. It produced the attached `0.9.1` folder report summarized above.
- `0.9.2-pc-folder-analysis` (versionCode 11) is historical: commit `b8303ce`, workflow run `44324477654` succeeded; it fixes the BIG-family label, adds 64-byte BIG header words, recognizes Bink-family signatures, and raises the primary `TMNTGame.exe` prefix read to 8 MiB. Newer report `tmnt-report-1795012617103.txt` is available in session context.
- `0.9.3-pc-port-bootstrap` (versionCode 12) is built from commit `e0752bf`; Actions run `44328379782` succeeded for both `validate` and `apk`, including Kotlin tests. Release `android-preview-44328379782` contains `app-debug.apk` (15,623,816 bytes) and `tmnt2007-debug-arm64.sha256`; it contains the v42 header probe only.
- `0.9.4-pc-index-prototype` (versionCode 13) is built from commit `74d1799`; Actions run `44332570643` succeeded for `validate` and `apk`, including native C++ index tests and Kotlin tests. Release `android-preview-44332570643` contains `app-debug.apk` (15,665,200 bytes) plus SHA sidecar: https://github.com/INurasI/TMNT-2007-Android-port/releases/tag/android-preview-44332570643 . It lists candidate index metadata, not decoded asset payloads; retail archive validation is pending.
- Direct local download of the SHA sidecar failed because the signed release-asset host returned EOF in this sandbox; the GitHub release reports both assets uploaded. Do not claim a locally verified SHA unless the sidecar is fetched in a supported client.
- Before later changes, run `git diff --check`, relevant native/Python tests and inspect Android changes. Preserve other worktree changes. If another workflow run is needed, only push the current branch.

## Current native-port checkpoint

- Implemented a bounded native BIG v42 **candidate index reader** in `tmnt_big42_reader.*`, connected to JNI. It follows the public Jade-family 0x2a record candidate (the external script lists TMNT), validates table ranges, reads candidate file/folder names + keys/offsets, follows folder parents and checks resource size prefixes. It never reads or extracts resource payloads.
- Synthetic native tests: 6/6 passed, including valid names/paths, cap handling, unknown version, inconsistent counts, out-of-archive data blocks and truncated tables. These fixtures test safety/our interpretation, not actual archive compatibility.
- Previous diagnostic report from 0.9.3 contains only the header probe and confirms its known header values; it does not include index entries. The next build is 0.9.4 (`versionCode 13`) and reports up to 80 candidate entries. Need inspect that output for plausible names, table offsets and valid data ranges before treating the format as confirmed.
- This is not yet a playable game. After index confirmation, identify/decode one PC character model/animation/material and level resource; then render those assets in the native Android GLES path and connect real game behavior. The user's copyrighted game folder remains on device; request metadata/report output, never the raw game files.

## Next steps

1. Ask the user to install `0.9.4-pc-index-prototype`, select the PC game folder via SAF and share the new `INDEX turtles.bf` section (save report outside the game folder). That version includes the native candidate index parser, unlike 0.9.3.
2. Validate listed offsets/names/ranges against the 757,573,632-byte retail archive; if the candidate fails, revise rather than treating the public script as proof.
3. After index validation, implement bounded read/decompression for one resource, identify GEO/GAO/skeleton/texture formats from PC data, and render one original scene/model; then incrementally implement PC gameplay and Android replacements for D3D9, XInput/DirectInput, DirectSound/EAX, and Bink.
4. Keep PS2 out of the active PC conversion path; do not call any prototype a playable TMNT port until original PC assets and behavior run on-device.
4. Add/validate PC sound.fat + sound.big index and codec independently; DirectSound/XInput/DirectInput/Bink/D3D9 imports are dependencies to replace, not reusable Android components.
5. Continue updating this file with verified facts and exact CI results. Do not mark the game playable until original PC content drives gameplay and render on device.
