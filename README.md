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

### Recompilation status — which percentage means what

1. **Selected lift batch** — 1,822/1,822 chosen candidate functions were translated and compiled into host object code (segment 0: 1,578, segment 1: 234, segment 3: 10). That is 100% of a small hand-picked batch, not 100% of the game's code.
2. **Heuristic function/code-byte coverage** — two different heuristics, neither a port percentage: the whole-range estimate was 668,937 of 89,989,120 bytes (0.74%); the walked-range estimate reads 45.34% of the walked slice, but 1,267 of 1,489 walked ranges overlap each other and 31 claim more than 64 KiB, so after removing those outliers the deduped union is 8.4% of the slice. Function boundaries are unvalidated, so none of these may be converted into a percentage of the game recompiled.
3. **Function-start denominator (heuristic)** — 6,808 padding-delimited candidate function starts exist in the reconstructed code section; 540 of them (7.9%) are inside the lifted set. This is the first usable denominator candidate for a future coverage metric; it is not a census of the game's functions.
4. **Executed lifted code** — 18 leaf functions run correctly on a Linux x86-64 host through the pcrecomp host spine (`tools/pc_lift_harness.c`): 5 hand-picked (absolute loads, a stack-argument read, two pointer-field reads) plus 13 from a generated table that only keeps candidates an independent disassembly confirms. 18/18 checks pass, including a 500-call stability loop, a live-write check and a cross-talk check. All 13 generated getters read words that are zero in the image, so their strength comes from the write/cross-talk tests, not from the constant comparison. This is a translation-semantics check, not gameplay, and not an Android run.
5. **Lifted code vs the guest's own bytes (emulator differential)** — `tools/pc_lift_emu_diff.py` compares 49 eligible lifted functions against the same instructions emulated in Unicorn on an identical machine state — EAX, all eight GPRs, the ESP delta, the 16-byte windows around each store, and a CRC-32 of the whole mapped image before and after the call: **147 tests generated, 147 compared, 0 mismatches, none left untested**. A crash is part of what is compared: the host runner installs an async-signal-safe `SIGSEGV`/`SIGBUS` handler that reports the register file, the store windows, the image CRC and the faulting guest address, and Unicorn reports the same four words from a memory hook — so 16 bodies that used to be skipped for "the lifted code died on this synthetic state" are now verdicts (both sides fault at the identical address), and a translation that quietly stops faulting, or starts faulting where the guest does not, is a mismatch instead of nothing. Half the seeded words and half the arguments are pointers into a shared synthetic heap window both sides fill identically, which is what lets a body that dereferences a loaded pointer run at all rather than fault on both sides (`--no-heap` still agrees everywhere, but 11 tests become fault agreements instead of executed comparisons). `tools/pc_lift_emu_controls.sh` runs an 11-row control suite with it: four deliberate mis-translations (wrong load address, wrong store width, spurious register write, store to the wrong global) are each caught, a semantically equal rewrite is not, turning memory seeding off makes a caught bug pass clean — which is why every compared word is pre-seeded on both sides — turning the heap off costs coverage without changing a verdict, turning fault comparison off sends 16 tests back to untested, and two controls aimed at the fault path itself (aim the faulting dereference one page later, or remove the host-side fault while the guest still takes one) are caught. Per-function semantics only: no call graph beyond leaf closures, no API, no Android.
6. **Body/image anchoring (static audit)** — `tools/pc_lift_anchor_audit.py` re-disassembles the reconstructed section at every address each lifted body claims in its own per-instruction comments: **850 of 1,818 functions (46.8%) match instruction for instruction**, 863 match at their entry and drift later — and in 830 of those the only disagreement is a `call`/`jmp` immediate that names an import-bound target rather than the file's rel32, so counting them as anchored gives 1,635 (89.93%) — while 105 do not match even at their entry. Instruction level: 73,374 of 94,937 claimed (77.29%). Cross-checked against the differential: all 49 functions it compares are in the exactly-anchored class, and 801 exactly-anchored functions remain out of its reach. Anchored means anchored to this reconstruction — the packed original has no bytes at that section offset at all — and the audit shares capstone with the lift, so a capstone bug is invisible to it.
7. **Playable Android port** — 0% confirmed: no ARM64 game build, no Windows-API/D3D9 replacement for the lifted code, and no device launch test. A build study (`tools/pc_aarch64_portability.py`) does say the instruction set is not the blocker: all 207 generated + host translation units compile for `aarch64-linux-gnu` and `aarch64-linux-musl` with 0 errors, the spine links into an `AArch64` shared object with 0 unresolved lifted references, and the 96 symbols it still wants are POSIX/libc names, not Win32 or x86 ones — that is a compilation result, not a run, and not an NDK/Android-ABI build. A "20% ready" figure cannot be honestly stated while the total amount of game code has no denominator and only 49 of 1,818 lifted functions have been validated against an oracle; the measured numbers above are what exists.

Details, validation pass and open questions: [PC executable recompilation status](docs/PC_RECOMPILATION_STATUS.md).

| Area | Status |
|---|---|
| PC InstallShield header | User-provided metadata recorded; bounded prefix read only |
| InstallShield/CAB index | Under hardening; full Unshield parsing remains disabled in the UI |
| PC executable | Local static inspection confirms IA-32 PE32 at base `0x400000`, nonstandard `rr01`/`rr02` sections, no relocation or TLS directory, 19 import entries across 16 DLLs, dynamic `LoadLibraryA`+`GetProcAddress` lookups, and a heuristic partial lift of 1,822 candidate functions into a relocatable x86-64 object; no complete Windows-API replacement, no ARM64 game build, no launch test |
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
- [Local inventory tools](tools/tmnt_inventory.py), [BF inspector](tools/tmnt_bf_inspect.py), [PC lift verifier](tools/pc_lift_verify.py), [PC lift spine builder](tools/pc_lift_build.py) and [PC lift host harness](tools/pc_lift_harness.c)
- [Build guide](docs/BUILD_GUIDE.md)
- [Testing](docs/TESTING.md)
- [Agent continuity notes](agent.md)

## Legal and licensing

This is an independent fan research project, not affiliated with Ubisoft or the TMNT rights holders. Review third-party licenses before adapting code. Do not add original game executables, proprietary assets, extracted data, or copyrighted source material to this repository.
