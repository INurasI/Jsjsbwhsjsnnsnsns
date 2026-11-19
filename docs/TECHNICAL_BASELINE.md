# Technical baseline — TMNT (2007) Windows PC

> **Active scope:** Native Android port of the Windows PC release. PS2 is out of scope. This baseline records PC evidence and hypotheses; local game files must validate format assumptions before implementation.

**Status:** direct PC BIG v42, bounded static-geometry and indexed-texture subsets, and ARM64 CI build validated, 2026-11-15
**Target:** native ARM64 Android; no emulator/Wine/Winlator  
**Important:** this document separates public evidence from assumptions. Nothing here proves that an Android port is already working.

## 1. Confirmed target characteristics

The target is the **Windows PC release**, not the Xbox 360, PS2, PSP, DS, or GameCube build.

| Item | Current finding | Evidence |
|---|---|---|
| Developer | Ubisoft Montreal | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |
| Engine | Jade | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT); [GameSpot interview with lead designer](https://www.gamespot.com/articles/teenage-mutant-ninja-turtles-the-movie-qanda-early-details-combat-and-movie-magic/1100-6163534/) |
| Graphics API | Direct3D 9.0c | [PCGamingWiki technical information](https://www.pcgamingwiki.com/wiki/TMNT) |
| Executable | The user-provided `TMNTGame.exe` is 7,266,304 bytes, PE32/i386, SHA-256 `d6d011c2bec03b1fc506d86b182b0e8d97e6dcb743aa36f581c329ac931c83c1`. PE timestamp: 2007-02-15 18:29:46 UTC. It has nonstandard `rr01`/`rr02` sections and direct imports including D3D9, D3DX9, DirectInput, DirectSound/EAX, Bink, XInput, plus `LoadLibraryA`/`GetProcAddress`/`VirtualProtect`. Static metadata only; it has not been executed. | Local metadata inspection of the user-provided `Файлы.zip`; public architecture context: [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |
| Audio | DirectSound3D | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |
| Video | Bink | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |
| PC resource archive | User-provided `turtles.bf` is BIG v42; 1,855/1,855 ranges and size prefixes validate. Bounded LZO/FileEntry passes 1,702 of 1,709 `.bin` resources; static geometry appears in 269/748 `_wow` resources. An exact local header/mip/palette check accepts 1,225 indexed-texture records reached by GAO material links. Geometry-group ranges and UVs are retained; corpus links favor a provisional zero-based group-slot lookup into locally supported type-4 key arrays, and 5,167 groups across `_wow` resources reached exact local indexed-texture candidates. These links are not yet visually validated or rendered. | Direct inspection of the authorized archive; details and limits in [PC resource decoding](PC_RESOURCE_DECODING.md) |
| Config | `TMNTConfig.ini`; hardware settings under `%APPDATA%\TMNT\Hardware.ini` | [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT) |

The user-provided `Файлы.zip` (44,273,141 bytes; 46 entries) supplies the executable, launcher, runtime DLLs, `sound.fat`, and one Bink intro. It does not contain `turtles.bf` or `sound.big`; those are separate game files. The executable was inspected as data only and was not run. Its unusual `rr01`/`rr02` section names and `VirtualProtect`/dynamic-loader imports make direct static recompilation an investigation, not a ready recipe; section and API behavior must be mapped before choosing that path. The ZIP and extracted binaries are kept out of Git and APKs.

### Static unpack analysis (metadata and decompression only)

The PE entry stub at `0x059D23F0` reads the raw `rr02` section at file offset `0x400`. Its bit-reader and literal/match sequence match UCL NRV2E little-endian 32-bit decoding. A bounded call to `ucl_nrv2e_decompress_safe_le32` on those section bytes returned 89,981,101 decoded bytes and `UCL_E_INPUT_NOT_CONSUMED` (trailing packed-section bytes remained); this is data decompression, not execution of the game. Mapping the output at RVA `0x1000` ends at RVA `0x55D10AD`, just before `.rsrc` at RVA `0x55D3000`. A temporary reconstructed PE exposes 191 exports, including Jade/Dare sound-engine symbols. The exact packer/protection chain is not yet attributed; `AddD` was only a weak SecuROM signature hit. The scratch decoded image and external tools remain under `/tmp`.

The pcrecomp disassembler recovered only the small packed wrapper before decompression. Its broad scan of the reconstructed ~90 MB image exceeded the 180-second command limit while scanning code/data together; no complete function catalog or translated game code resulted. A later bounded lift is documented below, but does not establish that the decoded bytes or control-flow recovery are correct. Do not repeat the broad scan unchanged. The immediate technical blocker is validating the call-fix/image mapping and understanding startup initialization of the zero-filled indirect-call slots, then mapping additional code and Windows API bridges before considering any Android runtime integration.

A later `/tmp`-only experiment applied the entry stub's apparent `E8 8F` call rewriting and recursively walked the first dense ~4.2 MiB candidate range. The first lift covered 1,489 candidate functions (85,579 instructions), and its generated C passed GCC syntax-only parsing with pcrecomp's `RECOMP_GENERATED_CODE` preamble. A subsequent call-fix script initially produced seven zero-fill destinations because it mistakenly re-processed already-fixed calls whose relative displacement happened to retain the byte pattern `E8 8F`; discard that intermediate result. The corrected guarded experiment only rewrote reached `E8 8F` sites beyond the still-unverified `0x36f3a4` assumed scan boundary. After 411 such rewrites and a fresh bounded walk, pcrecomp covered 1,578 candidate functions / 90,119 instructions with no direct-call targets outside this 4.2 MiB segment; all 1,578 lifted.

The default lift inflated `sub_0077FB64` to 13.65 MB by emitting the union of 2,931 jump-table labels for each of 112 indirect jumps (328,272 cases). A temporary `/tmp`-only lifter scopes each indirect jump to its own discovered jump-table entries; this body shrank to 1.39 MB / 13,984 cases and GCC object generation succeeded. Additional bounded walks through static indirect-tail targets yielded 234 stub candidates and 10 more helper candidates. The combined temporary lift therefore covers 1,822 unique candidate functions / 94,679 instructions. GCC compiled the C to object files, and a temporary dispatch table plus pcrecomp `host_lite.c` and `guest_mem.c` partially linked them into a relocatable object. This is not an executable: 36 libc/pthread symbols remain, no Windows API shim layer was linked, and the Android project contains no pcrecomp runtime. The image mapping, function boundaries, call rewrite, indirect-call semantics and remaining code are still unverified; the executable exposes 19 Windows imports including D3D9, for which this checkout has no pcrecomp HLE. No Android game build or playable port exists. All generated C, objects, tools and game binaries remain in `/tmp`; do not treat this as a complete recompilation.

A developer interview explicitly refers to the Jade engine and says it provided a head start, while noting that the game's movement and animation/input mechanics were adapted for TMNT. That is a warning against assuming that another Jade game's gameplay systems can simply be reused.

## 2. Known PC data files

A ResHax discussion about the PC release identifies:

- `turtles.bf` — a forum user reported extracting `.dat` entries with a script named `tmnt_2007.bms`.
- `sound.big` and `sound.fat` — the same PC-game discussion reports successful extraction by selecting `sound.big`; the paired `.fat` file is read automatically.
- **Important ambiguity:** the public QuickBMS script index labels `tmnt_2007.bms` as a **TMNT 2007 PS2** script, not specifically the Windows PC release. Therefore the forum report is not enough to treat it as a verified PC archive parser. We must inspect the exact script and validate it against the user's PC files before relying on it.

Evidence: [ResHax — PC archive discussion](https://reshax.com/topic/6653-tmnt-2007-pc-dat-big-fat-file-extension-extract-and-import/); [QuickBMS script index](https://mirror.aluigi.org/quickbms_list.php); [vgmstream discussion of Ubisoft TMNT audio archives](https://hcs64.com/mboard/forumlong.php?showpage=12&showthread=8687).

The actual PC `turtles.bf` now validates as BIG v42, and bounded LZO/FileEntry, static-geometry, and one indexed-texture subset are directly checked against the original archive. See [PC resource decoding](PC_RESOURCE_DECODING.md) for exact counts and limits. **Still not established:** full archive coverage, the seven unaccepted `.bin` layouts, `.mgb`/`.mft` decoding, world membership, broader material formats, palette channel order/visual fidelity, animation, or release-to-release variation. Do not infer support from extensions or reuse another platform's layouts.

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

The Android application and native C++/CMake path are already in place, and direct PC archive evidence now supports bounded loading/decompression of one resource at a time. The overall Jade/gameplay reimplementation strategy remains undecided until PC world, geometry, animation and executable behavior are understood.

Candidate paths:

1. **Jade subsystem reimplementation/adaptation:** only if the PC executable and resource formats match systems that can be independently implemented or legally reused.
2. **Static recompilation of the PC executable:** investigate only after checking PE sections, imports, code layout, compiler patterns, and external API dependencies. This is not automatically feasible just because the executable is 32-bit x86.
3. **Hybrid runtime:** retain game logic only if it can be translated or reimplemented, and replace Windows-only graphics/audio/input services with Android-native equivalents.

The Android application is expected to use the Android NDK and CMake for native ARM64 code. The renderer (Vulkan or OpenGL ES), audio backend, and input layer should be selected after dependency inspection rather than guessed now.

## 5. Next implementation milestone

### Milestone 0 — PC inventory and archive bootstrap (partially complete)

The SAF inventory and user's direct `turtles.bf` archive have supplied the initial PC evidence. The v42 index, resource ranges, observed LZO blocks and FileEntry framing are verified for the subset documented in [PC resource decoding](PC_RESOURCE_DECODING.md). The executable and sound pair are not part of this archive validation.

For any additional locally installed PC files, use [`tools/tmnt_inventory.py`](../tools/tmnt_inventory.py) and the [inventory instructions](LOCAL_INVENTORY.md); inspect metadata only:

- exact game release/region/language;
- file and directory names;
- sizes and SHA-256 hashes of the main executable and archive files;
- PE architecture, sections, and imported DLL/API names for the executable;
- first bytes/header signatures of `turtles.bf`, `sound.big`, and `sound.fat`.

Do not upload the original executable, archive contents, extracted models, textures, music, video, or other proprietary game data to this repository.

### Remaining acceptance criteria

- Confirm the exact PC executable build/region and map its Windows API dependencies.
- Parse a real `.wow` world plus linked geometry records, with bounds-checked reference resolution.
- Decode the matching material/texture records and render one original PC scene on Android GLES.
- Validate movement, animation, input, audio and level progression against PC behavior before describing the game as playable.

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
