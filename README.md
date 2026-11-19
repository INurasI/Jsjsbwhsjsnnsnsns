# TMNT (2007) — Native Android Port

Research and development toward a **native ARM64 Android port of the Windows PC release** of TMNT (2007). **PC is the active target; the PS2 version is out of scope.** This is not a playable port yet. The user's authorization permits private analysis and runtime use of their original `turtles` assets; the latest verified milestone is a native, bounded, untextured static-geometry preview for a subset of PC BIG v42 `.bin` resources. Proprietary assets remain runtime-only and are not committed, published, or bundled in the APK.

## Project constraints

- Native Android application targeting ARM64; no Windows emulator, Wine, Winlator, or PS2 emulation.
- The user explicitly permits private analysis/runtime use of their original PC assets. Do not commit, publish, or package proprietary executables, assets, or extracted game data.
- Never execute the installer or game executable as part of inventory/format research.
- Keep archive reads and decoding bounded; preserve unknown bytes and reject unsupported framing rather than guessing.
- Distinguish measured local-file evidence from public-source claims, hypotheses, and unknowns. Do not claim gameplay or format support without validation against the PC files.

## Current status

**Current milestone: a native PC static-geometry preview is wired into the ARM64 GLES app.** The original archive index is validated; its block decoder and FileEntry reader pass 1,702 of 1,709 `.bin` resources. A bounded geometry/placement reader was checked on 748 `_wow`-named resources: 269 produced a static preview subset (14,689 placements / 2,951,180 triangles across resource outputs). The expanded mesh retains UVs and geometry-group ranges; a provisional zero-based slot-to-key candidate is recovered when a local type-4 material pack matches the observed subset. Across 748 `_wow` resources, 5,167 geometry groups reached an exact local indexed-texture candidate through the bounded material chain. The scene retains raw mip indices/palettes under an 8 MiB CPU-cache cap, and an experimental GLES2 path now uploads indexed textures and draws UV/group ranges with four diagnostic palette byte-order modes (RGBA/BGRA/ARGB/ABGR). The path passed the ARM64 Actions build and Kotlin tests in run `44495299319`, but has not been tested on a device; channel order and rendered material/texture assignment remain unverified. World membership, animation, collisions, and gameplay remain unsupported; this is not a playable port. The app's SAF folder inventory and bounded InstallShield-header diagnostic remain separate tools; the full CAB index is still disabled pending bounds review.

A bounded PC material-reference probe traces links from version-13 GAO material-key candidates through type-4 key arrays and type-5/version-9 records. A separate native reader accepts only an exact 60-byte header + byte-per-texel mip extent plus a same-resource 1,028-byte palette candidate; it retains palette bytes without deciding channel order. The experimental GLES2 consumer passed the ARM64 Actions build in run `44495299319`; device validation remains pending. The vendored Unshield reader bounds the common header, caps header allocation at 64 MiB, checks the CAB descriptor span, and validates referenced file-table ranges; synthetic regression cases cover truncated, out-of-range, and oversized inputs. Full CAB indexing is **not enabled**: linked descriptor records, strings, directory/file entries and all parser paths still need complete bounds review. No crash root cause is claimed. Model/audio/script payload decoding, full PC archive support and game execution are not provided; the tool reports evidence and unknowns instead of guessing.

| Area | Status |
|---|---|
| PC InstallShield header | User-provided metadata recorded; bounded prefix read only |
| InstallShield/CAB index | Under hardening; full Unshield parsing remains disabled in the UI |
| PC executable | Local static inspection confirms IA-32 PE32, 19 import entries across 16 DLLs, dynamic API lookup patterns, and a heuristic partial lift of 1,822 candidate functions; no complete Android game runtime or launch test exists |
| PC `turtles.bf` | BIG v42 index validated; 1,702 `.bin` resources pass bounded LZO and FileEntry validation |
| PC static geometry | A subset of version-13 GAO placements and type-1 revision-13 geometry renders from selected `.bin` resources |
| PC indexed-texture preview | Experimental GLES2 indexed-texture upload and group/UV draw path with diagnostic palette modes; Android build passed in run `44495299319` but device validation is pending; visual assignments/channel order remain unverified |
| PC world membership, material assignment, animation, collision | Not yet implemented or validated for gameplay |
| Native gameplay, rendering and controls for the PC release | Not yet connected to the decoded PC scene path; no playable game claim |
| Existing PS2 ISO/GEO/BF experiments | Legacy research/code in the repository only; not the target and not a PC-port milestone |
| Tests | CI run `44495299319` passed `validate`, both PC probes, native reader tests, ARM64 debug APK build, and Kotlin SAF tests; it published prerelease `android-preview-44495299319`. Physical-device rendering/gameplay remains untested |

## Active PC milestones

1. Validate which decoded PC resources form active worlds and how `.wow`/GAO objects are selected/visible; do not infer level membership from filenames.
2. Build and run the experimental indexed-texture GLES path on ARM64; then establish palette channel order and group-to-texture visual assignment from direct PC evidence, without importing another game's assumptions.
3. Install the new ARM64 build on a physical Android device and verify the static preview, then add confirmed PC textures and world bounds/camera.
4. Only after full scene rendering, connect PC-specific animation, collision, controls, progression and audio; keep unknown formats explicit. InstallShield/CAB parsing remains separate and disabled until its bounds audit is complete.

## Documentation

- [PC technical baseline](docs/TECHNICAL_BASELINE.md)
- [PC research findings](docs/RESEARCH_FINDINGS.md)
- [PC executable recompilation status](docs/PC_RECOMPILATION_STATUS.md)
- [Direct PC resource-decoding validation](docs/PC_RESOURCE_DECODING.md)
- [PC architecture analysis](docs/ARCHITECTURE.md)
- [Local inventory tools](tools/tmnt_inventory.py), [BF inspector](tools/tmnt_bf_inspect.py) and [PC lift verifier](tools/pc_lift_verify.py)
- [Build guide](docs/BUILD_GUIDE.md)
- [Testing](docs/TESTING.md)
- [Agent continuity notes](agent.md)

## Legal and licensing

This is an independent fan research project, not affiliated with Ubisoft or the TMNT rights holders. Review third-party licenses before adapting code. Do not add original game executables, proprietary assets, extracted data, or copyrighted source material to this repository.
