# TMNT (2007) — Native Android Port

Research and development toward a **native ARM64 Android port of the Windows PC release** of TMNT (2007). **PC is the active target; the PS2 version is out of scope.** This is not a playable port yet. The user's authorization permits private analysis and runtime use of their original `turtles` assets; the latest verified milestone is a native, bounded, untextured static-geometry preview for a subset of PC BIG v42 `.bin` resources. Proprietary assets remain runtime-only and are not committed, published, or bundled in the APK.

## Project constraints

- Native Android application targeting ARM64; no Windows emulator, Wine, Winlator, or PS2 emulation.
- The user explicitly permits private analysis/runtime use of their original PC assets. Do not commit, publish, or package proprietary executables, assets, or extracted game data.
- Never execute the installer or game executable as part of inventory/format research.
- Keep archive reads and decoding bounded; preserve unknown bytes and reject unsupported framing rather than guessing.
- Distinguish measured local-file evidence from public-source claims, hypotheses, and unknowns. Do not claim gameplay or format support without validation against the PC files.

## Current status

**Current milestone: a native PC static-geometry preview is wired into the ARM64 GLES app.** The original archive index is validated; its block decoder and FileEntry reader pass 1,702 of 1,709 `.bin` resources. A bounded geometry/placement reader was checked on 748 `_wow`-named resources: 269 produced a static preview subset (14,689 placements / 2,951,180 triangles across resource outputs). Materials, textures, full world membership, animation, collisions, and gameplay are still unsupported; this is not a playable port. The app's SAF folder inventory and bounded InstallShield-header diagnostic remain separate tools; the full CAB index is still disabled pending bounds review.

A bounded PC material-reference reader now records a few measured FileEntry link candidates (type-4 key arrays, type-5/version-9 records, and linked 60-byte records). It leaves the 71-byte material data opaque and does not decode texture bytes or feed the renderer; the link chain is not yet a confirmed texture format. The vendored Unshield reader bounds the common header, caps header allocation at 64 MiB, checks the CAB descriptor span, and validates referenced file-table ranges; synthetic regression cases cover truncated, out-of-range, and oversized inputs. Full CAB indexing is **not enabled**: linked descriptor records, strings, directory/file entries and all parser paths still need complete bounds review. No crash root cause is claimed. Model/audio/script payload decoding, full PC archive support and game execution are not provided; the tool reports evidence and unknowns instead of guessing.

| Area | Status |
|---|---|
| PC InstallShield header | User-provided metadata recorded; bounded prefix read only |
| InstallShield/CAB index | Under hardening; full Unshield parsing remains disabled in the UI |
| PC executable | Earlier user reports identify x86 PE32 and D3D9-related imports; executable behavior is not mapped |
| PC `turtles.bf` | BIG v42 index validated; 1,702 `.bin` resources pass bounded LZO and FileEntry validation |
| PC static geometry | A subset of version-13 GAO placements and type-1 revision-13 geometry renders untextured from selected `.bin` resources |
| PC world membership, materials/textures, animation, collision | Not yet implemented or validated for gameplay |
| Native gameplay, rendering and controls for the PC release | Not yet connected to the decoded PC scene path; no playable game claim |
| Existing PS2 ISO/GEO/BF experiments | Legacy research/code in the repository only; not the target and not a PC-port milestone |
| Tests | Latest CI run `44476568634` passed `validate` (including the new native material-reference reader test); the APK job was skipped for that validation-only commit. Prior run `44475562338` passed both `validate` and ARM64 APK build. Physical-device gameplay is untested |

## Active PC milestones

1. Validate which decoded PC resources form active worlds and how `.wow`/GAO objects are selected/visible; do not infer level membership from filenames.
2. Reverse-engineer the material-pack and texture-reference chain with bounded PC-specific readers, and carry UV/material groups into the renderer without guessing image formats.
3. Install the new ARM64 build on a physical Android device and verify the static preview, then add confirmed PC textures and world bounds/camera.
4. Only after full scene rendering, connect PC-specific animation, collision, controls, progression and audio; keep unknown formats explicit. InstallShield/CAB parsing remains separate and disabled until its bounds audit is complete.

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
