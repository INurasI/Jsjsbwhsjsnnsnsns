# TMNT (2007) — Native Android Port

Research and development toward a **native ARM64 Android port of the Windows PC release** of TMNT (2007). **PC is the active target; the PS2 version is out of scope.** This is not a playable port yet. The immediate gate is safe, read-only indexing of the user's own PC InstallShield set, followed by evidence-driven study of the PC executable and game assets.

## Project constraints

- Native Android application targeting ARM64; no Windows emulator, Wine, Winlator, or PS2 emulation.
- Game files are selected from the user's own installation. Do not commit proprietary executables, assets, or extracted game data.
- Never execute the installer or game executable as part of inventory/format research.
- Keep indexing read-only and bounded: no CAB payload extraction during the current InstallShield diagnostic stage.
- Distinguish measured local-file evidence from public-source claims, hypotheses, and unknowns. Do not claim gameplay or format support without validation against the PC files.

## Current status

**Current milestone: one-tap, read-only Windows PC folder inventory with bounded header/signature probes.** The supplied installer metadata identifies Ubisoft's InstallShield 12 package (`TMNT`, engine `12.0.0.58849`, five languages). The user's `data1.hdr` is 34,288 bytes and reports `ISc(`, version `0x020004b0`, CAB descriptor offset 512, and descriptor size 15,068. The Android folder scanner can inventory every selected file within traversal limits, classify code, archives, models/animation, textures, audio, video, scripts/config and other data, and read only bounded prefixes. PE probes report architecture/sections and bounded imported-DLL names; text-like config/script files are summarized without printing source contents. It also tries the existing metadata-only BF/Virtus candidate index probe on a small capped number of files. This does not decode all game assets.

The vendored Unshield reader bounds the common header, caps header allocation at 64 MiB, checks the CAB descriptor span, and validates referenced file-table ranges; synthetic regression cases cover truncated, out-of-range, and oversized inputs. Full CAB indexing is **not enabled**: linked descriptor records, strings, directory/file entries and all parser paths still need complete bounds review. No crash root cause is claimed. Model/audio/script payload decoding, full PC archive support and game execution are not provided; the tool reports evidence and unknowns instead of guessing.

| Area | Status |
|---|---|
| PC InstallShield header | User-provided metadata recorded; bounded prefix read only |
| InstallShield/CAB index | Under hardening; full Unshield parsing remains disabled in the UI |
| PC executable and asset inventory | App can inventory the user-selected SAF folder; no folder report has been returned to this workspace yet |
| PC formats / Jade runtime | Research notes exist; hypotheses require validation against PC files |
| Native gameplay, rendering and controls for the PC release | Not implemented; no playable game claim |
| Existing PS2 ISO/GEO/BF experiments | Legacy research/code in the repository only; not the target and not a PC-port milestone |
| Tests | Synthetic Unshield range tests pass on the host (using the sandbox's bundled zlib headers/runtime); Android Gradle checks were unavailable because this checkout has no `gradlew` wrapper |

## Active PC milestones

1. Complete bounds validation for InstallShield header fields, descriptor-linked records, offsets, counts, and strings; keep CAB payload data unopened.
2. Enable read-only indexing only after synthetic malformed-header/table tests and CI pass; report candidate filenames and metadata without extraction.
3. Inspect the user's PC executable and assets using bounded metadata probes; verify architecture, archive signatures and format claims from those actual files.
4. Design native Android resource-loading/rendering/gameplay work from confirmed PC evidence. Keep unsupported formats and unknown gameplay behavior explicitly marked.

## Documentation

- [PC technical baseline](docs/TECHNICAL_BASELINE.md)
- [PC research findings](docs/RESEARCH_FINDINGS.md)
- [PC architecture analysis](docs/ARCHITECTURE.md)
- [Local inventory tools](tools/tmnt_inventory.py) and [BF inspector](tools/tmnt_bf_inspect.py)
- [Build guide](docs/BUILD_GUIDE.md)
- [Testing](docs/TESTING.md)
- [Agent continuity notes](agent.md)

## Legal and licensing

This is an independent fan research project, not affiliated with Ubisoft or the TMNT rights holders. Review third-party licenses before adapting code. Do not add original game executables, proprietary assets, extracted data, or copyrighted source material to this repository.
