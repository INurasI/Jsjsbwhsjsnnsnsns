# Research findings — TMNT (2007) Windows PC

> **Active scope:** These findings support the native Android port of the Windows PC release. PS2 is out of scope. Treat public-source claims as provisional until checked against the user's own PC files.

**Date:** 2026-11-15
**Scope:** Native Android port of the Windows PC release; findings combine public sources with bounded inspection of the user's authorized original `turtles.bf`.
**Status:** The actual PC BIG v42 archive is verified against its index and CRC; bounded block decoding/FileEntry framing passes 1,702 original PC `.bin` resources. A native untextured static-geometry preview accepts a measured revision-13 subset: 269 of 748 `_wow`-named `.bin` resources produced preview geometry. A bounded native reader now parses a validated subset of byte-indexed mip chains and raw 1,028-byte palette bodies. Corpus tracing supports a provisional zero-based geometry-group-slot → type-4 key-array candidate; a bounded local chain reaches indexed-texture records for 5,167 groups across the `_wow` corpus. Visual material assignment, channel order, GLES texture rendering, world membership/visibility, and physical-device operation remain unverified. Claims below distinguish direct evidence from hypotheses.

> This document does not claim that an Android port already works. See `TECHNICAL_BASELINE.md` and this file's open questions before any engine or build decision.

## 1. Summary

| What was asked | What we actually know | What still needs a local file |
|---|---|---|
| EXE architecture | Public sources and earlier user folder reports indicate x86 PE32; the current authorized archive set did not include the PC executable for direct validation in this run. | Inspect the user's PC `TMNTGame.exe` import table and sections before mapping replacement APIs. |
| Graphics API | Earlier user report lists D3D9/D3DX9 imports from `TMNTGame.exe`; no renderer calls or shader behavior have been decoded. | Map the relevant D3D9 behavior from PC-specific evidence and replace it with native GLES. |
| Audio / Video | Earlier folder report identifies `sound.big/.fat` and Bink candidates; codecs/index semantics remain unknown. | Parse the PC sound pair and identify the Bink runtime requirements. |
| Archives, geometry, indexed-texture subset | The user's `turtles.bf` validates as BIG v42: 1,855/1,855 ranges and size prefixes match. Bounded PC LZO/FileEntry passes 1,702 `.bin` resources; static-geometry subsets appear in 269 of 748 `_wow`-named resources. An exact mip-extent/header check accepts 1,225 local indexed-texture records reached through the observed GAO/type-4/type-5 chain. | Establish world membership, material-slot/UV mapping, palette channel order and textured GLES rendering; validate the preview on a physical Android device. `data.virtus` remains a separate untested candidate. |
| Engine | Public interviews identify Jade lineage and TMNT-specific movement/animation. The PC archive provides direct evidence for its own v42, block, and FileEntry subset. | Continue from the actual PC resource corpus; no PoP or PS2 assumptions. |
| Next gate | Validate the provisional group-slot/key mapping visually, connect one bounded indexed texture to its UV/group on GLES, then test the textured preview on Android. | Structural corpus evidence and synthetic tests exist; visual assignment, world selection and gameplay are not confirmed. |

## 2. Target definition

The port target is the **Windows PC retail/Steam release**, not Xbox 360 / PS2 / PSP / DS / GameCube.

Evidence:

* PCGamingWiki `Engine: Jade`, `Direct3D 9.0c`, `32-bit` executable, `DirectSound3D`, `Bink Video`, SecuROM v7 on disc retail [PCGamingWiki](https://www.pcgamingwiki.com/wiki/TMNT).
* GameSpot interview with Ubisoft Montreal creative director Nick Harper: *"Using the Prince of Persia engine definitely gave us a great head start, but the game mechanics have been optimized for the turtles' adventure. We streamlined the input and animation systems"* — confirms Jade lineage but warns against reusing PoP gameplay verbatim [GameSpot](https://www.gamespot.com/articles/teenage-mutant-ninja-turtles-the-movie-qanda-early-details-combat-and-movie-magic/1100-6163534/).
* MobyGames lists `Game Engine: JADE`, Middleware: `Bink Video` [MobyGames](https://www.mobygames.com/game/27435/tmnt/).

**Classification:** probable (multiple independent secondary sources). Still needs primary EXE evidence.

## 3. Executable (EXE) — what to check

Since no EXE was available in this workspace, this section defines the **checklist** that the inventory tool already implements, and what the next local run must report.

### 3.1 PE type and CPU

* Task asks: PE32 or PE32+? x86 or x64?
* Public claim: 32-bit x86 PE32, which matches D3D9 era and `Minimum: Pentium 4 1.5 GHz`.
* Local check with `tools/tmnt_inventory.py`:
  * Reads DOS `MZ` header, `PE\0\0` signature, COFF `Machine` field, `Optional header magic` (`0x10B` = PE32, `0x20B` = PE32+).
  * Reports `architecture` via `MACHINE_NAMES` map (`0x014C` x86, `0x8664` x86_64, `0xAA64` ARM64 etc.) and `optional_header` kind.

**Result today:** *unknown — no local EXE scanned*. The JSON field `pe.machine_hex` / `pe.architecture` will be the gate.

### 3.2 PE sections, imports, exports

Required evidence per task:

* `pe.section_count`, `pe.sections[].name`, `virtual_size`, `virtual_address`, `raw_size`, `raw_pointer`
* `pe.imported_dlls` sorted list

Expected (probable) imports for a Jade/D3D9 title of 2007:

* `kernel32.dll`, `user32.dll`, `gdi32.dll`, `advapi32.dll`, `ole32.dll`, `winmm.dll`
* `d3d9.dll`, possibly `d3dx9_30.dll` / `d3dx9_32.dll` / `d3dx9_34.dll` (exact version needs file)
* `dsound.dll` or `dsound3d` path for DirectSound3D
* `binkw32.dll` for Bink playback
* `msvcrt.dll` / `msvcr80.dll` / `msvcp80.dll` (VS2005 era)

**Do not assume** the import list without a file — SecuROM-protected retail may show a packed import table; Steam build may differ.

### 3.3 Windows API surface

What the task asks to map:

* File I/O: `CreateFileW`, `ReadFile`, `SetFilePointer`
* Window/input: `CreateWindowEx`, `RegisterClass`, `GetMessage`, `DirectInput` if used
* Threading/sync: `CreateThread`, `WaitForSingleObject`, `CriticalSection`
* Registry/config: `RegOpenKey`, `GetPrivateProfileString` for `TMNTConfig.ini` / `%APPDATA%\TMNT\Hardware.ini`

**Status:** unknown — requires `strings` / `dumpbin /imports` on the real EXE. The inventory tool deliberately does not dump full API names to keep the JSON small; a follow-up manual inspection should be done locally after the inventory.

### 3.4 Direct3D version and graphics calls

* PCGamingWiki `API: Direct3D 9.0c` — matches `Shader model 1.1`, 64 MB VRAM cards (GeForce 3/4/FX/6/7, Radeon 9500-9800) listed in system requirements.
* Expected D3D9 pipeline to map later to Vulkan/GL ES:
  * Vertex processing, pixel shaders (ps_1_1 / ps_2_0 era), `SetTexture`, `SetStreamSource`, `DrawIndexedPrimitive`
  * Texture formats: likely `DXT1/DXT5` for compressed, `A8R8G8B8` for UI; filtering, alpha blending, depth/stencil, render targets, shadow maps
  * Post-processing, camera, frame sync

**Status:** probable for D3D9 9.0c, unverified for exact shader model mix. Need frame capture (PIX / apitrace) on a running PC install — out of scope until the local build is available.

### 3.5 Audio and video middleware

* Audio: PCGamingWiki `Middleware Audio: DirectSound3D` [PCGamingWiki]. Forum discussion of `sound.big`/`sound.fat` notes layered Ubisoft audio (`*_L#`) requiring `DecUbiSndGui` for decode — still not playable as plain WAV without extraction [vgmstream](https://hcs64.com/mboard/forumlong.php?showpage=12&showthread=8687). Treat as **probable but incomplete**: DS3D is the Windows API, `sound.big/fat` is the container.
* Video: Middleware `Bink Video` on PCGamingWiki; `Video\*.BIK` referenced for skip-intro fix (`ATTRACT.BIK`, `RATING.BIK`, `UBISOFT.BIK`). Xbox 360 HD `Video\` replacements documented as `*.BIK` as well. **Probable.**

**Status:** middleware names are probable; codec parameters (audio sample rate, channels, Bink version) are unknown without file inspection.

## 4. Archives and resource layout

### 4.1 `turtles.bf`

Task asks: structure, `.dat` inner layout.

* What public source says:
  * ResHax thread *TMNT 2007 PC .dat .big .fat file extension extract and import* reports a user extracting `.dat` entries from `turtles.bf` with script `tmnt_2007.bms` [ResHax](https://reshax.com/topic/6653-tmnt-2007-pc-dat-big-fat-file-extension-extract-and-import/).
  * QuickBMS script index lists `tmnt_2007.bms` as **TMNT 2007 PS2** script [QuickBMS](https://mirror.aluigi.org/quickbms_list.php) — the same ambiguity noted in `TECHNICAL_BASELINE.md` §2.

**Decision in this file:** Do **not** treat the BMS extractor as a verified PC parser. The PC `turtles.bf` may be:
* BigFile (Ubisoft's generic container seen in many Jade titles)
* Or a TMNT-specific variant with different header, endianness, compression (LZO / zlib), alignment, name table.

**Required local checks (first 1-4 KB of `turtles.bf`):**
* Magic bytes / header size / version / file count / toc offset
* String table presence, path style (`\` vs `/`), extension mix (`.dat`, `.tga`, `.dds`, `.mgm` etc.)
* Per-entry: name hash vs name string, offset, compressed size, uncompressed size, flags

`.dat` is a *payload* extension inside the BF, not a format by itself. Each `.dat` can hold different resource types (models, textures, scripts). One extractor cannot be assumed universal across regions/releases — per-task note: *"Один ойын нұсқасына арналған extractor басқа нұсқамен үйлеседі деп болжама"*.

**Internet-learned update (2026-11-14, no local file — from public specs only):**

* `panzi/bgebf` documents the **Beyond Good and Evil** BF layout extracted from `bfbs.c` (hcs64): `BIG\0` magic, 68-byte little-endian header (`0x22`, file/dir counts repeated, `0x71003FF9`, offset table at 68), 8-byte offset entries, `0x54`-byte filename entries with 64-char names — BSD-licensed reference, not a claim that TMNT PC uses identical offsets [panzi/bgebf](https://github.com/panzi/bgebf).
* `RetingencyPlan/le_quickbms_script_compendium/sally_bf.bms` (54 KB, 1340 lines) explicitly lists **TMNT** among Jade BigFile titles handling `BIG`/`BUG` with tabbed `file`/`folder` fields, `entry_info_size 0x54`, `bigfile_parameters` variants `0x24`/`0x2a`/`0x2b` (extra header bytes for encrypted/fat variants) — but that list is a *candidate set*, not proof of byte-identical PC `turtles.bf` layout, and the script handles split-BF Xbox cases TMNT PC likely does not use [sally_bf.bms](https://github.com/RetingencyPlan/le_quickbms_script_compendium/blob/master/sally_bf.bms).
* New tool `tools/tmnt_bf_inspect.py` implements a **read-only** header check against the BGEBF spec and prints predicted table offsets only as *hypotheses*; a non-`BIG\0` result is treated as potential `BUG` encrypted or TMNT variant, not an error. No game data is dumped or committed.

**Status:** `turtles.bf` existence is probable; internal layout is **unknown** (now with a testable BGEBF hypothesis and inspector).

### 4.2 `sound.big` + `sound.fat`

Task asks: index vs data, audio decoding.

* Forum report: successful extraction by selecting `sound.big`; `.fat` is read automatically. Same pattern appears in other Ubisoft Jade titles [ResHax][vgmstream].
* Expected layout: `.fat` = table of contents (count, offsets, sizes, codec ids), `.big` = concatenated audio blobs.
* Codec: Ubisoft's layered ADPCM/vorbis-like segments where `*_L#` suffix denotes layers. Tool `DecUbiSndGui` / `vgmstream` discussion shows the files are **not** plain WAV/OGG — extraction must preserve layer files.

**Required local checks:**
* `sound.fat` size vs entry count, entry struct size (e.g. 16/24/32 bytes), endianness
* `sound.big` first bytes: is it raw PCM/ADPCM or interleaved? Does an offset in `.fat` point to a valid frame header?

**Status:** paired-file relationship is probable; exact index struct and codec is **unknown**.

### 4.3 Config and save files

Per PCGamingWiki Game data section:

* `TMNTConfig.ini` next to EXE, `Hardware.ini` under `%APPDATA%\TMNT\`
* Save location documented on PCGamingWiki (varies by retail vs Steam)

These are useful for the Android port's **settings bridge** later (resolution, graphics toggles) but not needed for Milestone 0.

**Status:** probable, low risk.

### 4.4 DLL dependencies

Beyond D3D9/Bink, check locally:

* `binkw32.dll` version string (RAD Game Tools)
* `jade*.dll` or statically linked Jade — Jade may be statically linked, so absence of a Jade DLL does **not** disprove Jade
* SecuROM loader (`CMS*.dll` on retail) — affects whether static recompilation can even read the EXE

**Status:** unknown.

## 5. Engine hypothesis — Jade

* Developer primary source: Jade provided head start, movement/animation/input were adapted for TMNT fluidity — implies shared core but **TMNT-specific gameplay** [GameSpot].
* Secondary: PCGamingWiki `Engine: Jade`, MobyGames `Game Engine: JADE` [PCGamingWiki][MobyGames].

**What not to do (per task rule):** Do not accept *"Jade Engine therefore all PoP tools work"*.

Jade is a multi-title engine with versioned resource formats. Observations from two public Jade reimplementations:

1. **DarkArshyn/OpenJade** — independent Jade reimplementation targeting **Prince of Persia: The Sands of Time (GOG PC)**. Current prototype is Windows Rust/Vulkan menu+scene viewer, not playable; focus is 50-scene objects, fog, rain, lighting still under investigation; GPL-3.0-or-later. Explicitly **no TMNT compatibility** listed; PoP:WW/PoP:TT/BoG are planned/long-term [DarkArshyn](https://github.com/DarkArshyn/OpenJade).
2. **dekamaru/openjade** — native x64/Vulkan reimplementation targeting the **Prince of Persia trilogy** (Sands/Warrior/Two Thrones). Distributed as `openjade.exe` drop-in, Vulkan+OpenAL, 60+ FPS, modern display modes. README install says drop into game dir and run `openjade.exe`; TMNT is **not** listed as target [dekamaru](https://github.com/dekamaru/openjade).

Both are PoP-centric. Their BF/BIG research (archive extraction, LZO decoding, MGM materials, MFT fonts, DDS textures) is **potentially reusable as study material** for TMNT's similar containers, but texture/model/animation layouts must be re-verified per TMNT — see DarkArshyn's caution that even menu fog, lighting receivers, shader paths needed per-resource verification.

**PoP on Android — what it adds (2026-11-14 internet update):** PoP *does* have native Android ports and they are Jade-relevant, but they are not TMNT ports. (1) **OpenJade (dekamaru)** PoP trilogy now runs natively on Android with Vulkan, on-screen controls and graphics presets — Snapdragon/Adreno, Mali support added in `experimental-android` (`mali support 2faf5e37`, custom drivers) [Reddit r/PrinceOfPersia](https://www.reddit.com/r/PrinceOfPersia/comments/1xcd82i/pop_trilogy_is_now_available_on_android_natively/) [X](https://x.com/mdaman010/status/2113342055531635063) [dekamaru/openjade](https://github.com/dekamaru/openjade). (2) **rePOP/reSOT (FulGerNet)** — static recompilation of Xbox PoP SoT to **one Android APK `com.fulger.resot` (arm64-v8a, Vulkan SDL GPU) + Windows**, with ISO installer, touch/vibration, per-device FPS/Mali shader caveats, and generated C not covered by MIT [FulGerNet/rePOP](https://github.com/FulGerNet/rePOP) [Setup guide](https://techyorker.com/resot-setup-guide-xbox-files-windows-and-android-steps/). Both prove Jade games *can* reach native Android without emulator, but neither targets TMNT PC `turtles.bf`/`sound.big` — see `docs/POP_ANDROID_REFERENCE.md` for lessons and limits. Deep dive on DarkArshyn methodology in `docs/DARKARSHYN_STUDY.md`.

**Verdict on engine claim:** Jade as engine family is **probable**; Jade *version* and TMNT resource compatibility are **unknown**. PoP Android proves the *approach* is feasible, not that the *resources* are compatible.

## 6. What remains unknown — explicit list

Marked per repo rule *verified / probable / unknown*:

| # | Question | Level | How to resolve |
|---|---|---|---|
| 1 | PE32 vs PE32+ and Machine type of retail vs Steam EXE | Unknown | `tmnt_inventory.py "C:\Games\TMNT"` — inspect `pe.machine_hex`, `pe.optional_header`, `pe.sections` |
| 2 | Full import DLL list and Windows API set | Unknown | Local `dumpbin /imports` or `pe.imported_dlls` expansion; check for packed/protected import table |
| 3 | D3D9 exact device creation flags, shader models | Unknown | Local PIX/apitrace frame capture |
| 4 | Audio backend beyond DS3D tag — XAudio2 fallback? | Unknown | Strings in EXE + audio device init code |
| 5 | Bink version used for `Video\*.BIK` | Unknown | `strings Video\*.BIK \| head` / Bink SDK version |
| 6 | `turtles.bf` header magic, file count, compression | Unknown | Hex dump first 4 KB: `xxd turtles.bf \| head -n 100` + inventory SHA256 |
| 7 | `.dat` resource type registry (models, textures, anims, scripts) | Unknown | Extract one `.dat` of each apparent type, inspect magic (e.g. DDS `DDS `, MGM, `BK2`, RIFF) |
| 8 | `sound.fat` entry size/fields/endian, `sound.big` codec | Unknown | Parse `.fat` as u32le table candidates, try offsets into `.big` |
| 9 | Whether PC BigFile = PS2 BigFile vs variant | Unknown | Compare header with QuickBMS script expectations; do not assume |
| 10 | Region/language differences (RU, EU, US Steam) affecting layouts | Unknown | Collect `file_count` + SHA256 per release; at least two samples |
| 11 | Reusable fraction of OpenJade PoP resource code for TMNT | Unknown | After 6-9, trial-parse one MG/M file with OpenJade's MGM path under GPL review |
| 12 | Smallest testable scene for renderer bring-up | Unknown | After archive parse, pick menu 3D background or first corridor room |

## 7. Risks flagged by this stage

* **Format invention risk:** Writing a decoder from extensions only (`.bf`, `.big`, `.dat`, `.tga`) will mis-parse. Guard: only add parsers after header bytes are seen.
* **Single-release extractor risk:** One QuickBMS success ≠ cross-release spec. Guard: test at least Steam + one disc build before claiming support.
* **Static-recompilation trap:** 32-bit x86 ≠ easy ARM64. Without PE sections, threading model, and full D3D9 surface use, estimates of *"just lift x86"* are unfounded.
* **OpenJade license:** DarkArshyn/OpenJade is GPL-3.0-or-later; copying code without compliance would pollute this repo. Guard: study-then-reimplement, or keep GPL-isolated.

## 8. What was done in this stage

* Audited repo: `README.md`, `docs/TECHNICAL_BASELINE.md`, `docs/LOCAL_INVENTORY.md`, `tools/tmnt_inventory.py` — confirmed research-scaffold state, no engine/Android code yet.
* Collected public evidence: PCGamingWiki technical specs, GameSpot Jade interview quote, MobyGames engine tag, ResHax PS2/PC archive discussion, QuickBMS index ambiguity, vgmstream Ubisoft audio notes, both OpenJade targets and current status.
* Produced this findings doc with explicit unknowns and local validation steps, without inventing binary layout.
* Deferred Android NDK/CMake scaffolding until Milestone 0 passes (per task rule: no heavy build prematurely).

## 9. Suggested immediate next step

Run the inventory tool on a legally owned PC install:

```powershell
python tools/tmnt_inventory.py "C:\Games\TMNT" --output tmnt-inventory.json
```

Share the **metadata-only JSON** (strip `root_directory` if private). With that JSON + first-KB hex dumps of `turtles.bf`, `sound.big`, `sound.fat`, the next commit can:
1. Lock the target build (region, SHA256, PE type),
2. Write a minimal `turtles.bf` header inspector (read-only, no game-data commit),
3. Draft `docs/ARCHITECTURE.md` with a defensible A/B/C choice.

---
*Sources are linked inline. Nothing here asserts an Android port is already working.*
