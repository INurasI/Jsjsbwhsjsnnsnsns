# TMNT (2007) — Native Android Port

Research and development toward a **native ARM64 Android port of the Windows PC release** of TMNT (2007). **PC is the active target; the PS2 version is out of scope.** This is not a playable port yet. The user's authorization now permits private analysis and runtime use of their original `turtles` assets; the latest verified milestone is bounded decoding of the PC BIG v42 archive's LZO/FileEntry subset. The next gate is decoding and rendering a real PC scene/model with its materials and textures.

## Project constraints

- Native Android application targeting ARM64; no Windows emulator, Wine, Winlator, or PS2 emulation.
- The user explicitly permits private analysis/runtime use of their original PC assets. Do not commit, publish, or package proprietary executables, assets, or extracted game data.
- Never execute the installer or game executable as part of inventory/format research.
- Keep archive reads and decoding bounded; preserve unknown bytes and reject unsupported framing rather than guessing.
- Distinguish measured local-file evidence from public-source claims, hypotheses, and unknowns. Do not claim gameplay or format support without validation against the PC files.

## Current status

**Current milestone: original PC `turtles.bf` BIG v42 indexing, block decoding, and FileEntry framing validated.** The actual archive CRC-32 matches the split ZIP metadata; the bounded index reader accepts all 1,855 entries and resource ranges. A PC-specific decoder then exactly decodes 1,702 of the archive's 1,709 `.bin` resources (7 are left unknown) and parses 242,983 bounded FileEntry records. This is real PC-asset format progress, not gameplay or rendering validation. The app's SAF folder inventory and bounded InstallShield-header diagnostic remain separate tools; the full CAB index is still disabled pending bounds review.

The vendored Unshield reader bounds the common header, caps header allocation at 64 MiB, checks the CAB descriptor span, and validates referenced file-table ranges; synthetic regression cases cover truncated, out-of-range, and oversized inputs. Full CAB indexing is **not enabled**: linked descriptor records, strings, directory/file entries and all parser paths still need complete bounds review. No crash root cause is claimed. Model/audio/script payload decoding, full PC archive support and game execution are not provided; the tool reports evidence and unknowns instead of guessing.

| Area | Status |
|---|---|
| PC InstallShield header | User-provided metadata recorded; bounded prefix read only |
| InstallShield/CAB index | Under hardening; full Unshield parsing remains disabled in the UI |
| PC executable | Earlier user reports identify x86 PE32 and D3D9-related imports; executable behavior is not mapped |
| PC `turtles.bf` | BIG v42 index validated on the original archive; 1,702 `.bin` resources pass bounded LZO and FileEntry validation |
| PC `.wow` / `.gao`, geometry, materials and textures | Record framing is found; semantic decoding and scene rendering are still in progress |
| Native gameplay, rendering and controls for the PC release | Not yet connected to the decoded PC scene path; no playable game claim |
| Existing PS2 ISO/GEO/BF experiments | Legacy research/code in the repository only; not the target and not a PC-port milestone |
| Tests | GitHub Actions run `44469493661` passed both `validate` and `apk`, including native/Python checks, ARM64 debug assembly, and Kotlin SAF tests; this local checkout still has no `gradlew` wrapper |

## Active PC milestones

1. Continue PC-only `.wow` world and `.gao` component/reference analysis from the newly decoded FileEntry streams; identify the real geometry representation using original PC data.
2. Decode the matching material and texture records with bounds checks, without exporting user assets into the repository.
3. Connect streaming reads from the user-selected PC folder to the native Android loader and render one original PC level/model on-device.
4. Only after real scene rendering, connect PC-specific gameplay, animation, input and audio behavior; keep unknown formats and unsupported behavior explicit. InstallShield/CAB parsing remains a separate, disabled diagnostic until its bounds audit is complete.

## Documentation

- [PC technical baseline](docs/TECHNICAL_BASELINE.md)
- [PC research findings](docs/RESEARCH_FINDINGS.md)
- [Direct PC resource-decoding validation](docs/PC_RESOURCE_DECODING.md)
- [PC architecture analysis](docs/ARCHITECTURE.md)
- [Local inventory tools](tools/tmnt_inventory.py) and [BF inspector](tools/tmnt_bf_inspect.py)
- [Build guide](docs/BUILD_GUIDE.md)
- [Testing](docs/TESTING.md)
- [Agent continuity notes](agent.md)

## Legal and licensing

This is an independent fan research project, not affiliated with Ubisoft or the TMNT rights holders. Review third-party licenses before adapting code. Do not add original game executables, proprietary assets, extracted data, or copyrighted source material to this repository.
