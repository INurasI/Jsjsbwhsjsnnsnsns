# Technical baseline — TMNT (2007) Windows PC (deferred)

> **Scope notice (2026-11-16):** Current port work targets the PS2 version only. This PC baseline is retained as historical reference; none of its PC files, formats, or milestones are prerequisites for active PS2 work.

**Status:** initial research, 2026-11-14  
**Target:** native ARM64 Android; no emulator/Wine/Winlator  
**Important:** this document separates public evidence from assumptions. Nothing here proves that an Android port is already working.

## 1. Confirmed target characteristics

The target is the **Windows PC release**, not the Xbox 360, PS2, PSP, DS, or GameCube build.

| Item | Current finding | Evidence |
|---|---|---|
| Developer | Ubisoft Montreal | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |
| Engine | Jade | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT); [GameSpot interview with lead designer](https://www.gamespot.com/articles/teenage-mutant-ninja-turtles-the-movie-qanda-early-details-combat-and-movie-magic/1100-6163534/) |
| Graphics API | Direct3D 9.0c | [PCGamingWiki technical information](https://www.pcgamingwiki.com/wiki/TMNT) |
| Executable | 32-bit x86 | [PCGamingWiki technical information](https://www.pcgamingwiki.com/wiki/TMNT) |
| Audio | DirectSound3D | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |
| Video | Bink | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |
| Config | `TMNTConfig.ini`; hardware settings under `%APPDATA%\TMNT\Hardware.ini` | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |

A developer interview explicitly refers to the Jade engine and says it provided a head start, while noting that the game's movement and animation/input mechanics were adapted for TMNT. That is a warning against assuming that another Jade game's gameplay systems can simply be reused.

## 2. Known PC data files

A ResHax discussion about the PC release identifies:

- `turtles.bf` — a forum user reported extracting `.dat` entries with a script named `tmnt_2007.bms`.
- `sound.big` and `sound.fat` — the same PC-game discussion reports successful extraction by selecting `sound.big`; the paired `.fat` file is read automatically.
- **Important ambiguity:** the public QuickBMS script index labels `tmnt_2007.bms` as a **TMNT 2007 PS2** script, not specifically the Windows PC release. Therefore the forum report is not enough to treat it as a verified PC archive parser. We must inspect the exact script and validate it against the user's PC files before relying on it.

Evidence: [ResHax — PC archive discussion](https://reshax.com/topic/6653-tmnt-2007-pc-dat-big-fat-file-extension-extract-and-import/); [QuickBMS script index](https://mirror.aluigi.org/quickbms_list.php); [vgmstream discussion of Ubisoft TMNT audio archives](https://hcs64.com/mboard/forumlong.php?showpage=12&showthread=8687).

**Not yet established:** the full PC archive specification, whether the `.bf` script is compatible with the PC build, all resource types, compression methods, endianness, texture/model layouts, animation format, or whether layouts vary by release. Do not write a decoder based only on file extensions.

## 3. Candidate open-source foundations — assessment

### OpenJade

- [DarkArshyn/OpenJade](https://github.com/DarkArshyn/OpenJade) describes itself as a Jade reimplementation, initially researched against Prince of Persia: The Sands of Time.
- Its README says the current native prototype is a Windows Rust/Vulkan menu-and-scene viewer and explicitly says the game is not playable yet.
- Its listed game targets do not include TMNT.
- The repository is GPL-3.0-or-later.

**Decision:** not a drop-in TMNT engine or Android port. It may be useful as a research reference, but no code should be copied until its architecture, compatibility, and GPL obligations are deliberately reviewed.

### dekamaru/openjade

- [dekamaru/openjade](https://github.com/dekamaru/openjade) documents a native x64/Vulkan implementation targeting the Prince of Persia trilogy.
- Its README's install instructions describe running `openjade.exe`; the README does not document TMNT compatibility.

**Decision:** not currently established as an Android-ready or TMNT-compatible base. Verify actual source, release target, and license before considering adaptation.

### rePOP / reSOT

- [FulGerNet/rePOP](https://github.com/FulGerNet/rePOP) demonstrates a static-recompilation approach for the original Xbox Prince of Persia trilogy, including an ARM64 Android target.
- It targets Xbox executables and Xbox platform services, not the Windows PC TMNT executable.
- Its license file distinguishes newly authored integration code from generated/derived game code.

**Decision:** useful as an architectural reference for static recompilation and Android runtime integration, not a ready-made TMNT port. Do not assume its generated game code or platform layer can be transplanted.

## 4. Proposed technical direction

No engine strategy is selected yet. The choice depends on executable and asset inspection.

Candidate paths:

1. **Jade subsystem reimplementation/adaptation:** only if the PC executable and resource formats match systems that can be independently implemented or legally reused.
2. **Static recompilation of the PC executable:** investigate only after checking PE sections, imports, code layout, compiler patterns, and external API dependencies. This is not automatically feasible just because the executable is 32-bit x86.
3. **Hybrid runtime:** retain game logic only if it can be translated or reimplemented, and replace Windows-only graphics/audio/input services with Android-native equivalents.

The Android application is expected to use the Android NDK and CMake for native ARM64 code. The renderer (Vulkan or OpenGL ES), audio backend, and input layer should be selected after dependency inspection rather than guessed now.

## 5. Next implementation milestone

### Milestone 0 — local installation inventory

Use [`tools/tmnt_inventory.py`](../tools/tmnt_inventory.py) and the [inventory instructions](LOCAL_INVENTORY.md).

From a legally obtained local PC installation, collect **metadata only**:

- exact game release/region/language;
- file and directory names;
- sizes and SHA-256 hashes of the main executable and archive files;
- PE architecture, sections, and imported DLL/API names for the executable;
- first bytes/header signatures of `turtles.bf`, `sound.big`, and `sound.fat`.

Do not upload the original executable, archive contents, extracted models, textures, music, video, or other proprietary game data to this repository.

### Acceptance criteria

- Exact target build is identified.
- The executable is confirmed as the intended 32-bit PC release.
- Archive signatures and index/data relationships are documented from actual files.
- At least one representative non-sensitive structural sample can be parsed and validated locally.
- The project can then select a defensible engine strategy before spending build time on Android.

## 6. Open questions

- Which PC release/region is available for testing?
- Does the main executable expose a conventional PE import table, and which Windows APIs are required?
- Are the game logic and resource formats close enough to any existing Jade research implementation?
- Which parts can be independently implemented without copying proprietary code?
- What is the smallest reproducible test scene/resource set for validating rendering and animation?

## 7. Sources

- [PCGamingWiki — TMNT (2007)](https://www.pcgamingwiki.com/wiki/TMNT)
- [GameSpot — interview discussing Jade and TMNT movement/animation](https://www.gamespot.com/articles/teenage-mutant-ninja-turtles-the-movie-qanda-early-details-combat-and-movie-magic/1100-6163534/)
- [ResHax — PC archive discussion](https://reshax.com/topic/6653-tmnt-2007-pc-dat-big-fat-file-extension-extract-and-import/)
- [QuickBMS script index](https://mirror.aluigi.org/quickbms_list.php)
- [vgmstream discussion of Ubisoft TMNT audio archives](https://hcs64.com/mboard/forumlong.php?showpage=12&showthread=8687)
- [OpenJade — DarkArshyn](https://github.com/DarkArshyn/OpenJade)
- [OpenJade — dekamaru](https://github.com/dekamaru/openjade)
- [rePOP / reSOT](https://github.com/FulGerNet/rePOP)
