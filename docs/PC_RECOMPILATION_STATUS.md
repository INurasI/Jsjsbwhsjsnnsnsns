# PC executable recompilation feasibility — static status

**Date:** 2026-11-15  
**Target:** the user's authorized Windows PC installation of TMNT (2007).  
**Scope:** static PE/lift analysis only. The original game or installer was not executed; no proprietary binary or extracted asset is stored in this repository.

## Progress labels (keep these separate)

- **Selected lift batch:** 1,822/1,822 chosen candidate functions translated and compiled into host object code. This is 100% of the selected batch only, not 100% of the game's code.
- **Heuristic byte coverage.** The first classification pass reported 668,937 of 89,989,120 code-range bytes (0.74%). Recomputing coverage from the walked ranges gives 45.34% of the walked slice, but 1,267 of 1,489 walked ranges overlap each other and 31 claim more than 64 KiB (largest 722,493 bytes), so that number is inflated by function-boundary error; after removing the >64 KiB outliers the deduped union is 364,518 bytes, i.e. 8.4% of the slice.
- **Function-start denominator (heuristic).** 6,808 padding-delimited candidate function starts exist in the reconstructed code section; 540 of them (7.9%) are inside the lifted set.
- **Executed lifted code.** 18 leaf functions run correctly on a Linux x86-64 host through the pcrecomp host spine (`tools/pc_lift_harness.c`, 18/18 checks, 500-iteration stability loop). This is a semantics check on individual translations, not a call-graph or gameplay run.
- **Lifted code checked against an emulator.** In the strongest configuration the rig supports (whole-image CRC comparison, local branches, lifted callees, faults compared as part of the state): 49 of 1,818 lifted functions are comparable, **147 tests generated, 147 compared against Unicorn on the guest's own bytes, 0 mismatches, 0 left untested**. The 16 cases that used to be skipped because the lifted code crashed on synthetic pointers are verdicts now: both sides have to fault at the same guest address, and a fault appearing or disappearing on one side is a difference. `sh tools/pc_lift_emu_controls.sh` runs an 11-row control suite in which four deliberate mis-translations are each caught, a semantically equal rewrite is not, disabling memory seeding makes a caught bug pass — the evidence that the test has signal — disabling the synthetic heap costs 11 executed tests without changing any verdict, disabling fault comparison sends the 16 back to untested, and two controls aimed at the fault path itself (move the fault by one page; remove the fault on the host only) are caught. Per-function semantics only: no call graph beyond leaf closures, no API, no Android.
- **arm64 build portability (compilation only).** 207 of 207 translation units — the 203 generated lift files, the three hand-written host units and the generated dispatch table — compile with 0 errors for `aarch64-linux-gnu`, `x86_64-linux-gnu` and `aarch64-linux-musl`, and link into a shared object per target with 0 unresolved lifted references; aarch64 then needs 96 POSIX/libc symbols and no Win32 or x86 ones (`tools/pc_aarch64_portability.py`). This is evidence that the instruction set is not the blocker; it is not an Android-ABI build, and nothing was executed on arm64.
- **Body/image anchoring (static).** Of the 1,818 lifted functions, **850 (46.8%) match the reconstructed image instruction for instruction**, 863 match at their entry and drift later (in 830 of those the only disagreement is a bound-import call/jmp immediate), and 105 do not match at their entry at all; counting the import-immediate cases as anchored gives 1,635 (89.93%). Instruction level: 73,374 of 94,937 claimed (77.29%). Every function the emulator differential compares is in the exactly-anchored class, and 801 exactly-anchored functions are still out of its reach. `tools/pc_lift_anchor_audit.py`.
- **Port readiness / playability.** 0% confirmed. The app installs and launches on one Android device, and the decoded-PC-level viewer has opened there, which is execution evidence and not gameplay evidence; there is no complete Android game executable or runtime.

Do not convert the selected-batch count, either byte-coverage figure, or the candidate-start percentage into a percentage of the port. A defensible "percent of the game recompiled" needs the real function/code denominator plus per-function execution validation, neither of which exists yet.

## Binary identity and PE facts

The inspected `TMNTGame.exe` is outside Git under the temporary analysis workspace. Its SHA-256 is `d6d011c2bec03b1fc506d86b182b0e8d97e6dcb743aa36f581c329ac931c83c1` (7,266,304 bytes). The matching copy under the temporary install directory has the same hash.

PE parsing reports:

- IA-32 / PE32 (`Machine = 0x014c`), preferred image base `0x00400000`.
- The packed file's PE entry RVA resolves to `0x055d23f0`; its nonstandard `rr01` / `rr02` sections are not an ordinary on-disk `.text` layout.
- No PE base-relocation directory and no TLS directory were present in the parsed header.
- A separate, heuristic static unpacked-image reconstruction uses a candidate original entry VA `0x0076b59f`. This is an analysis artifact, **not** a runtime-verified OEP or a proof the reconstruction exactly matches Windows loader behavior.

The no-relocation result matters for a native port: absolute addresses and loader assumptions need to be accounted for; it does not alone prove the image cannot be relocated or lifted.

## Windows imports and dynamic API lookup

The reconstructed PE import directory contains **19 import entries from 16 DLLs**:

| DLL | Imported item(s) |
|---|---|
| `KERNEL32.DLL` | `LoadLibraryA`, `GetProcAddress`, `VirtualProtect`, `ExitProcess` |
| `ADVAPI32.dll` | `RegCloseKey` |
| `binkw32.dll` | `_BinkOpen@8` |
| `d3d9.dll` | `Direct3DCreate9` |
| `d3dx9_32.dll` | `D3DXVec4Transform` |
| `DINPUT8.dll` | `DirectInput8Create` |
| `DSOUND.dll` | ordinal 11 |
| `EAX.DLL` | ordinal 6 |
| `GDI32.dll` | `GetDIBits` |
| `ole32.dll` | `CoInitialize` |
| `OLEAUT32.dll` | ordinal 6 |
| `SHELL32.dll` | `ShellExecuteA` |
| `USER32.dll` | `GetDC` |
| `WINMM.dll` | `waveOutGetDevCapsA` |
| `WS2_32.dll` | ordinal 57 |
| `XINPUT1_3.dll` | ordinal 2 |

Static disassembly also shows module/name lookup patterns, including:

- Around `0x007704ed`, code obtains `KERNEL32.dll` and requests `FlsAlloc`, `FlsGetValue`, `FlsSetValue`, and `FlsFree` by name.
- Around `0x0076b8a1`, code looks for `CorExitProcess` in `mscoree.dll`.
- Around `0x019b9b1d`, a path requests `Direct3DCreate9` from `d3d9.dll` through helper calls.

These observations support the dynamic-lookup interpretation, but the obfuscated helpers and their pointer-table initialization have not been fully reconstructed or observed at runtime. They are not yet a complete API call inventory.

The separate launcher `TMNT.exe` is also IA-32, imports 603 entries across 14 DLLs (MSVCR71/MSVCP71 → Visual Studio .NET 2003 toolchain), and `base.dll` / `local.dll` are separate modules. Static disassembly of its `.text` finds 15 references to the interesting import slots:

| Launcher site | Import | Observation |
|---|---|---|
| `0x00401C16`, `0x00404298` | `GetModuleFileNameA` | obtains its own path, used to build the game path |
| `0x00404809` | — | `push 0x0041C9F8`, the string `"\\TMNTGame.exe"` (append to module directory) |
| `0x00404378`–`0x00404383` | — | string fragments `hardware.ini` / `ware.ini` / `.ini` (the `%APPDATA%\TMNT\Hardware.ini` config path) |
| `0x004055B0` | — | `"%s\system32\dxdiag.exe"` (DirectX diagnostic path) |
| `0x00405DA9` | `CreateProcessA` | STARTUPINFOA with `cb = 0x44` (68), `dwFlags = 1` (`STARTF_USESHOWWINDOW`), `wShowWindow = 1`; `lpProcessSecurity`/`lpThreadSecurity`/handles pushed as 0; two arguments come from `std::string::c_str` via `[0x0041B75C]` (`MSVCP71.dll`) |
| `0x00405DB3` | `GetLastError` | error branch after a failed `CreateProcessA` |
| `0x004072A7`, `0x004073B0` | `LoadLibraryA`, `ShellExecuteA` | help/association region: nearby strings `"\\winhlp32.exe"`, `"%1"`, `"...ll\open\command"` |
| `0x00407464` | `WinExec` | same help/association region (separator string `' '` at `0x0041CC6C`), not the game launch |
| `0x00417F38`–`0x00418268` | thunks | `jmp [import]` thunks for the APIs above |

Reading: the launcher resolves its own directory, appends `\TMNTGame.exe`, and `CreateProcessA`s it with a `std::string`-built command line and a `STARTUPINFOA`; the hardware/DirectX probing and `Hardware.ini` handling live in the same module. The `WinExec`/`ShellExecuteA` sites belong to the help and file-association code, not to starting the game. **Not established:** the data flow from the `"\\TMNTGame.exe"` push to the `CreateProcessA` arguments is inferred from the same function region and has not been traced instruction-by-instruction, and no command-line arguments, environment or handle inheritance that the game relies on have been recovered. Whether `TMNTGame.exe` can be started without launcher setup therefore remains an open question.

## Lift/compile experiment

The current partial object was built from candidate functions in three heuristic regions:

| Lift input | Functions | Decoded instructions |
|---|---:|---:|
| Segment 0 post-bound walk | 1,578 | 90,119 |
| Segment 1 reached walk | 234 | 4,318 |
| Segment 3 seeded walk | 10 | 242 |
| **Selected total** | **1,822** | **94,679** |

All selected functions were emitted as C and compiled into the partial object. The result, `/tmp/tmnt_pc/lifted_combined/tmnt_candidate_hle_spine.o`, is an **ELF64 x86-64 relocatable Linux object** (14,667,800 bytes), not an executable and not an Android ARM64 object. `nm -u` reports 36 unresolved host libc/pthread/math symbols. Control flow, function boundaries, API semantics, and runtime state are not fully validated. The additional DLLs and the Windows API bridges are not implemented in this object.

The temporary object and all temporary binaries are intentionally excluded from the repository; the selected-function count can be reproduced only from the corresponding authorized local game files and analysis tools.

## Validation pass (2026-11-15)

Checks run against the existing analysis artifacts, with no game execution:

| Check | Result | Reading |
|---|---|---|
| Dispatch table integrity | 1,822 records in `.data.rel.ro`; 1,822/1,822 keys match the `sub_<VA>` symbol they point to, 0 mismatches | Every spine entry is wired to a lifted function that exists in the object |
| Direct call wiring | 4,582 static `RECOMP_CALL` sites in the source; 4,581 `R_X86_64_PLT32` relocations to in-set `sub_*` symbols in the object | Intra-set calls are real host calls, not stubs (1,687 further call sites stay register/indirect and resolve at runtime) |
| Dangling references | `nm -u` on the object: 36 symbols, all host libc/pthread/math; 0 `recomp_sub_*` | The object is linkable against a host libc; the runtime resolvers are supplied by the host shim |
| Source/object reproducibility | `recomp_candidates.c` as saved: 0 errors but **1,505** `-Wimplicit-function-declaration` warnings for `recomp_sub_*`; after `sed 's/\brecomp_sub_/sub_/g'`: **0 errors, 0 warnings** | The saved C is **not** the exact input that produced the object; a name rewrite was applied. Root cause found (below) |
| Whole-TU compile | `gcc -O0 -c` on the 22.7 MB combined source was killed by memory (`cc1` OOM) | Only per-segment translation units build in this sandbox; the combined file is a counting artifact |
| Function-boundary health of the seeded walk | 1,489 ranges; 1,267 starts fall inside another range; 31 ranges exceed 64 KiB (largest 722,493 bytes); dedup union 1,966,871 bytes (45.3% of the 4,337,664-byte slice); after dropping the >64 KiB outliers: 364,518 bytes (**8.4%** of the slice, 8.9% of non-padding bytes) | Per-function sizes are unusable as a coverage measure; only the outlier-filtered figure is defensible |
| Denominator probe | `0xCC` padding runs >=8 bytes: 10,145 in the 89,981,101-byte code section, 6,808 followed by a plausible first instruction = **candidate function starts**; 3,116 hits of `55 8B EC` (`push ebp; mov ebp, esp`) | A heuristic denominator, so coverage can be stated: 540 of 6,808 candidates (**7.9%**) are in the lifted set |
| Image-mapping sanity from the lifted code | 336,916 immediate sites reference addresses inside the image, 336,857 of them in the code section; the 59 remaining point into the 4 KiB header blob (`0x400000`–`0x401000`); **0** of them are `RECOMP_CALL`/`ICALL`/`ITAIL`/`RET_JUMP` targets (they are data immediates inside 30 functions) | No lifted call or jump target lands in the PE headers, so the call-fix rewrite did not produce header-pointing control flow; the 30 functions that read header-blob addresses still need review |
| Independent rebuild | `tools/pc_lift_build.py` rebuilt the spine from the three segment sources: 11 TUs (segment 0 split into 8 chunks, the failing chunk retried as 192 one-function TUs, 191 built), then dispatch + pcrecomp `host_lite.c`/`guest_mem.c` + `gcc -r` | The same metrics reappear from a single scripted command: **1,822 defined lifted functions, 1,822/1,822 dispatch keys matched, 4,581 direct call relocations, 36 undefined host symbols, 0 dangling `recomp_sub_*`** |
| Oversized single function | `sub_0077FB64` (13.65 MB of emitted C, 2,931 labels × 112 indirect jumps) is killed by `cc1` even as its own TU; the scoped-lifter variant object is linked in with `--extra-object` | Confirms the earlier scoped-lift finding: the unscoped emitter is not buildable in a small sandbox; scoped bodies are required |
| Reconstructed PE consistency | `SizeOfImage = 0x55db000` covers `rr01` (VA `0x401000`, size `0x55d00ad`) and `.rsrc` (VA `0x59d3000`), `SizeOfHeaders = 0x1000`, file alignment `0x200`; no relocation and no TLS directory in **both** the packed original and the reconstruction | The reconstructed layout is self-consistent on these header invariants; it is still not a claim that the decoded bytes are the true original image |

Root cause of the naming mismatch: pcrecomp's `tools/lift/lift32.py:1603` emits
`RECOMP_CALL(recomp_{func_names[target]})` whenever the callee is in the caller-supplied `func_names`
map, while our generator names the definitions `sub_<VA>`. Either pass `func_names=None` (the emitter then
writes `RECOMP_CALL(sub_<VA>)` directly) or rename the definitions to `recomp_sub_<VA>`. The rewrite
verification and metrics are reproducible with `tools/pc_lift_verify.py`, and the whole
rebuild is scripted in `tools/pc_lift_build.py`.

Consequence: the spine object is internally consistent (table, direct calls, no dangling refs), but the
lift **input** is regenerated by `tools/pc_lift_build.py`, which applies the rename as a first pass
(reporting `rewritten_references` per segment: 4,406 in segment 0, 0 in segments 1 and 3), compiles each
chunk, and links the spine; that rebuild reproduces the dispatch and call-wiring numbers above. What is
still missing is semantic validation: no lifted function has been observed executing, guest state
(`fs:[0]` SEH chain, x87/SSE state, flags), the Windows API HLE layer and an ARM64 build are all absent.
These remain code-translation metrics only.

## First execution check of lifted code (host, no game run)

`tools/pc_lift_harness.c` maps the reconstructed image into the pcrecomp win32hle guest
memory model and calls five lifted functions through `recomp_lookup` / `hle_call_guest`.
All 16 checks pass on Linux x86-64 (`gcc -O1`, based memory, no `-DRECOMP_MEM_BASE` so the
lift and the shim agree on `g_mem_base`):

| Lifted function | Guest code | What the check asserts |
|---|---|---|
| `0x00412880`, `0x00428510` | `mov eax, [abs32]; ret` | returns the mapped word; re-reads after a host write and after restore |
| `0x006EAE40` | `mov eax, [esp+8]; ret` | returns the caller's second stack argument, and follows a changed argument |
| `0x006FF980`, `0x006FF9A0` | `mov eax, [esp+4]; mov eax, [eax+ofs]; ret` | reads a field (0x24 / 0xC) from a `hle_alloc` guest heap block, 500 iterations, every result correct |
| mapping | — | 16 guest code bytes at `0x00412880` equal the raw section bytes; absolute-word probes equal the file |
| dispatch | 1,822 entries | table is sorted as `recomp_lookup`'s binary search requires |

Findings from wiring it up, both worth remembering:

* The host and the lifted code must be compiled with the **same** memory-model flags. With
  `-DRECOMP_MEM_BASE` only on the harness, its `MEM32()` used the constant base while the
  lift used the `g_mem_base` global, and the first run segfaulted inside the loader.
* `hle_call_guest` enters through `mach_enter()`, so **registers set by the host before the
  call are not the calling convention**: values reach the guest only as stack arguments. A
  `mov eax, ecx` test returned 0 for exactly this reason — the harness expectation was
  wrong, not the lift; a direct call to the same lifted body produced the expected `ecx`.

`tools/pc_lift_gen_getter_table.py` then widens the same idea into a generated differential:
it finds every lifted body of the form `mov eax, [abs32]; ret`, keeps only those that an
independent capstone disassembly of the guest bytes confirms with the same `abs32`, and emits
a table the harness walks. Result: **13 of 13 candidates confirmed and executed, 0 wrong
results**. All 13 target words are zero in the mapped image, so the "returns the mapped word"
comparison alone would be weak; the two strong tests are the live-write check (each getter is
re-called after the host writes a distinct value to its own address: 13/13 reflect it) and the
cross-talk check (all 13 targets loaded with distinct values at once, each getter must return
its own: 0 mismatches). Harness total: 18/18 checks pass.

This validates translation semantics for 18 leaf functions (5 hand-picked + 13 generated) and
the host/dispatch/memory plumbing around them. It does not validate the 1,817 others, does not touch D3D9/audio/input,
and is not an Android run: playability stays 0% confirmed.

### Differential check against the guest's own bytes (Unicorn)

`tools/pc_lift_harness.c` proves that lifted code compiles, links and returns plausible values; it
cannot say whether the translation is *correct*. `tools/pc_lift_emu_diff.py` closes that gap for the
subset of lifted functions whose machine state can be reproduced exactly on both sides.

Both sides get the same machine, not just the same inputs:

* at entry `[esp]` holds the return address and `[esp+4*(i+1)]` the i-th argument — the frame
  `RECOMP_CALL` leaves behind;
* the stack page at ESP is preloaded with a fixed pattern (`0xC0FFEE00 + (addr >> 2)`), so a body
  touching `[esp+k]`, or pushing, reads the same bytes on both sides;
* every absolute data word the body touches is pre-loaded with a unique random value;
* with `--heap` (on by default) both sides additionally fill `0x05000000..0x05040000` — a window of
  mapped guest memory that no lifted function's code or globals live in — with pointer-shaped words:
  the word at VA `a` holds `a & ~0x1F`, so it names an address inside the window. Half the seeded
  words and half the arguments are then pointers into it, which is what lets a body that chases a
  loaded pointer run at all instead of faulting. `--no-heap` reproduces the earlier baseline (120
  compared, 12 skipped) exactly, so the window is the only variable.
* EFLAGS starts at `0x46` on the emulator side, which is what `recomp_eflags()` means by a fresh
  frame (`FK_NONE` with `a = b = 0` → ZF=1, PF=1, CF=SF=OF=AF=0). Anything else and every body that
  branches before its first flag-writing instruction diverges for a reason that is an artefact;
* with `--fault-equiv` (on by default) a *fault* is part of that machine state rather than the end of
  the test — see "Fault equivalence" below.

What is compared: EAX, the other seven GPRs, the ESP delta, the 16-byte windows around every store
the analysis could name, a CRC-32 of the whole 89 MB mapped image taken immediately before *and*
after the call (`--memhash`), and — since the fault-equivalence round — the four words that say how the
body ended: whether it returned or faulted, and at which guest address. The pre-call hash is the precondition of the whole method:
if the two sides do not agree before the call, nothing after it is evidence (reported separately as
`pre_state_mismatches`, measured 0). `hashonly` mode on the host and the driver's own memory build
produce the same value (`0xD8D0B99A`), which is how the emulator-side model was checked against the
loader rather than assumed.

Selection is narrow on purpose and every rejection is counted. Full configuration
(`--functions 2000 --vectors 3 --min-insns 1 --branches --calls --memhash --max-bytes 128
--dag-jumps 5 --dispatch recomp_dispatch.c --heap`, one runner process per test, ~110 s per run;
147 generated, **147 compared, 0 mismatches, 0 skipped**):

| bucket | lifted functions |
| --- | --- |
| selected for comparison | **49** (6 of them write guest memory) |
| indirect call / trap in body (needs runtime pointer targets) | 769 |
| branchy body is not a bounded loop-free DAG in the window | 581 |
| guest bytes are not straight-line to a plain `ret` | 302 |
| trap / coprocessor / rep string op in body | 117 |

Controls, `docs/artifacts/pc_lift_emu_diff*.json` (11 rows, `sh tools/pc_lift_emu_controls.sh
<work-dir>`, ~23 min for the suite; every row now compares all 147 tests, so `compared` no longer
discriminates between rows and `mismatches` plus `fault_verdicts` carry the meaning):

| run | mismatches | match | why this row exists |
| --- | --- | --- | --- |
| clean spine | 0 | 100.0% (147 compared, 0 skipped) | the result itself: 131 both-returned, 16 both-faulted, nothing untested |
| `load_addr`: getter reads `[0x82458c]` instead of `[0x824588]` | 3 | 97.96% | caught via EAX |
| `store_width`: byte store lifted as a dword store | 3 | 97.96% | EAX identical — the store window sees it |
| `reg_clobber`: body also zeroes ECX, which the guest never touches | 3 | 97.96% | EAX identical — the GPR set sees it |
| `far_store`: stores to a different global than the guest does | 3 | 97.96% | the store window sees it; `--memhash` also reports the image CRC |
| `equiv`: `esp += 4` rewritten as `esp = esp + 4u` | 0 | 100.0% | an equal rewrite must not be reported |
| `unseeded`: `load_addr` with `--no-seed` | 0 | 100.0% | without seeding, a wrong getter passes clean; 132 both-returned / 15 both-faulted |
| `heap_off`: clean spine with `--no-heap` | 0 | 100.0% | identical verdicts on all 147, but 120 both-returned and 27 both-faulted: the heap's contribution is now visible as *11 tests that actually run instead of both sides agreeing on where they die* |
| `fault_move`: the faulting dereference aimed one page later | 3 | 97.96% | the fault address alone catches the test that really faults — the control that keeps compared faults from being two sides agreeing to give up |
| `fault_hide`: pointer load replaced by a live heap address so the host returns while the guest faults | 3 | 97.96% | absence of a fault as a signal: `fault_verdicts` records `emu-only-fault: 1` |
| `no_fault`: clean spine with `--no-fault-equiv` | 0 | 100.0% (131 compared, 16 skipped) | isolates what the fault path added: the same 131 verdicts, and the 16 back to untested |

Two traps found wiring this up, both general:

* `recomp_types.h` has `#define esp g_esp` / `#define eax g_eax` (outside `RECOMP_LOCAL_REGS`), so a
  host-side local named `esp` or `eax` is silently renamed — the first runner declared `uint32_t esp`
  and read back its own local, reporting ESP delta 0 for every test.
* Regex-parsing the lift's emitted C is not safe: `MEM8(0x141A71C) = (uint8_t)(0)` was missed by a
  `MEM\d\([^;]*\)=` style pattern because of the nested parens, and a missed store silently drops
  that store from the comparison. `accesses()` is a balanced-paren scanner, and the per-rule counters
  above are what makes a silently shrinking test set visible.

#### What the widening experiments measured

So the numbers below do not have to be guessed again:

* allowing local branches alone bought **+1** function (32 → 33): the branchy bodies are mostly also
  the ones that store through registers or call out.
* whole-image hashing bought **+9** (35 → 44) and removed the class of bug where an unmodelled store
  hides outside the dumped windows.
* the shared synthetic heap bought **+5 tests** at the old `--max-bytes 48` configuration (120 → 125
  compared, skips 12 → 7) and **+11 tests** in the shipped wide one (120 → 131, skips 27 → 16). Both
  numbers are kept deliberately: they show the mechanism pays more the longer the body is, which is
  also why widening the window without the heap would have been a worse trade, not a better one. The
  four mutants are still caught at the same rate (3 mismatches each), so the coverage did not buy
  vacuity. With faults compared (next section) the same control reads better still: `heap_off` and
  `clean` now both compare 147 tests with 0 mismatches, and the heap's contribution is that 131 tests
  are *executed* verdicts instead of 120 — the other 11 move from "both sides die at the same address"
  to "both sides ran the body". More knowledge, same verdicts.
* two further pointer widenings were tried and **rejected on measurement**: relocating the stack-page
  filler into the heap bought +0 (the same 125/7), and aiming the entry registers at the heap instead
  of at image data lost one test (124/8). `gptr()`/`STACK_PATTERN` therefore stay as they were — the
  heap window only earns its keep for values that are *loaded and then dereferenced*.
* widening the DAG shape rules was measured over a grid (`--max-bytes` 48/64/96/128/192/256 ×
  `--dag-jumps` 3/5/8, selection only, seconds per cell): it **saturates at `--max-bytes 128
  --dag-jumps 5`**, +5 functions and +6 compared tests over 48/3, with nothing further at 192 or 256.
  Adopted as the shipped configuration because the new selection is a strict superset of the old one
  (checked by set comparison: 0 functions lost), and verified against the audit: every function it
  lets in is also exactly anchored. The honest price was **9 more skips** (7 → 16) — longer bodies
  chase more pointers and still fault — and those 16 are compared verdicts now, not skips, because of
  the fault-equivalence round below. The window is not where the coverage is hiding: 801 exactly
  anchored functions stay unreachable, which is a shape-and-API problem, not a decoding one.
* the real blocker is still the 769 bodies with `RECOMP_ICALL`/tail jumps — indirect targets depend on
  runtime memory, i.e. on a vtable and code-address model that does not exist yet. There are no
  leftover skips to blame: with faults compared, every test the selection generates gets a verdict.

#### Fault equivalence: comparing the crashes instead of skipping them

The wide configuration ended the previous round with 16 tests that could not be judged: a body chases a
pointer that the rig cannot synthesise, the host dies before printing anything, the driver reports
`host-faulted-on-synthetic-state`. That framing threw information away twice over. A crash is a
machine-state outcome, so "the lifted code faulted at guest address X" is comparable; and because the
host's death was invisible, a translation that *stopped* faulting — dropping a dereference, hoisting a
load, quietly returning early — would also have produced no line and been counted as a skip, i.e. as
nothing at all. Absence of a fault was not a signal.

Both sides now report the same four words about how the body ended:

* **host.** The runner installs an async-signal-safe `SIGSEGV`/`SIGBUS` handler (`SA_SIGINFO`,
  `SA_NODEFER`, re-armed to `SIG_DFL` on entry so a second fault inside the handler terminates instead
  of recursing). It writes the same line a normal return would produce — registers, ESP delta, the dump
  windows, the image CRC — plus `kind=1`, the faulting guest address, `access kind`, `access size`. No
  stdio and no `printf` in there: the result `FILE*` is made unbuffered with `setvbuf(_IONBF)` and the
  line goes out through a hand-rolled hex writer to the raw fd, then `_exit(0)`, because the line is
  the whole point and a nonzero exit would make the driver distrust the file. The guest address is
  recovered as `si_addr - g_mem_base` (the mapping is one host page per guest byte, so `si_addr` is
  `guest VA + base`), and the *pre-call* image CRC is stashed in a global before the call so a fault
  line carries a real precondition instead of a zero.
* **emulator.** Unicorn does not raise a usable fault address, so the driver installs
  `UC_HOOK_MEM_UNMAPPED | UC_HOOK_MEM_PROT`, records the same four words from the hook and returns
  `False` to stop the run; the registers and the CRC are then read after the stop. A hook that fires
  also suppresses the old `emu-did-not-return` skip, which would otherwise hide the result.
* **comparison.** `states_equal()` compares every state field as before, then requires the fault kind
  and the faulting guest address to be equal. Access kind and access width are compared *only when the
  host knows them*: x86-64 `siginfo_t` carries the address but not whether the access was a read or a
  write or how wide it was, so the host writes 0 and the driver treats 0 as "unknown". That asymmetry
  is stated rather than papered over — it is the one part of the fault this method cannot check, and an
  arm64 host (or a `ptrace`/`sigaction` variant that reads the CR2-equivalent) could close it.
* **normal returns** carry `0,0,0,0`, so "returned" is compared too, not assumed.

Measured at the shipped configuration (seed 20261115, `docs/artifacts/pc_lift_emu_diff_clean.json`):
147 generated, **147 compared, 0 skipped, 0 mismatches**, `fault_verdicts = {both-returned: 131,
both-faulted: 16}` — all 16 agreeing on the faulting guest address — and the 8 functions that used to
crash the host now exit 0 with a line. `--no-fault-equiv` on the same binaries reproduces the previous
131 compared / 16 skipped / 0 mismatches exactly — checked key by key against the report from *before*
this change existed, where the only difference in the whole JSON is the explanatory `crash_means`
sentence and the three new fault keys, and the same 8 functions are still listed as having crashed the
host. So the delta is the mechanism and nothing else. `tools/pc_lift_controls_compare.py` is what does
that comparison (whole report, every key, two suite directories); 10 of the 11 rows have been run twice
and agree on all 30 keys.

The addresses are specific, which is the part that has to be checked before "both sides faulted" means
anything: `fault_examples` in the report pairs each side's number, e.g. `0x4284e0` dying at `251382A3`
(a seeded word read as a pointer), `0x4284e0` at `0FB8F845`, `0x60b4d0` at `5F30589F`, `0x60a1b0` at
`1390E173` — and `0x4285a0` three times at `0000000C`, a null-ish base plus a field offset, which is
the lift reproducing the guest's own habit of dereferencing an uninitialised object. Unicorn also says
what kind of access it was (`1@4` = read of 4, `1@2` = read of 2); the host cannot, and that is the one
field left out of the comparison.

Two controls were built for this specifically, because "both sides agreed" is worthless if both sides
agreed to give up. Both are one-sentence edits of `sub_0060A1B0`, which loads a pointer from
`[esp+4]` and dereferences it — the first lifted body where the fault *is* the result:

* `fault_move` retargets the dereference one page later (`MEM32(eax + 0x58)` → `MEM32(eax + 0x158)`,
  both the load and the store, so the mutant cannot be caught by accident). 3 mismatches. On test 0,
  where the pointer really is unmapped, both sides fault and **the only differing compared field is
  `fault_va`** (`1390E273` vs the guest's `1390E173`) — no register, no store window, no image CRC can
  move, because the body stops before it writes anything on either side; `fault_verdicts` adds
  `both-faulted-different-VA: 1`. Tests 1 and 2 of the same body never fault at all (their seeded
  pointer lands inside the heap window), and they are caught the ordinary way — `ecx` differs, and the
  moved store shows up in `image_crc_after_call`. That split is the honest picture: the same mutation is
  a fault-only difference on one input and a normal memory difference on two others.
* `fault_hide` replaces the pointer *load* with a constant inside the synthetic heap window
  (`eax = MEM32(esp + 0x4)` → `eax = 0x05001000`), so the lifted body runs to completion while the
  guest bytes still die on the unmapped target. 3 mismatches, and `fault_verdicts` classifies the
  interesting one as `emu-only-fault: 1`, with `fault_kind` among the differing fields next to the
  registers the replacement also changes. A rig whose only fault signal was "did it crash" would have
  reported this as 2 skips and 1 mismatch; it reports 0 skips and 3 mismatches.

A protocol guard came out of wiring this. The four fault words lengthen the state tuple, so a runner
built without the flag and a driver with it disagree about field count — and the first version of that
comparison silently truncated/shifted fields, which is how an earlier round manufactured 73 fake
"mismatches" out of a shape error. Now `len(h) != len(res)` is reported as
`protocol:tuple-length-mismatch` and never compared. The runner's option words (`memhash`, `heap`,
`faultcmp`) were positional for the same reason and are now order-insensitive: the driver only appends
`heap` when the heap is on, so `--no-heap` slid `faultcmp` into the wrong slot and disarmed the fault
reporter for the `heap_off` row — 120 tests came back as protocol mismatches. Found by the control
suite failing, not by the numbers looking wrong.

What this does *not* buy: it does not make the guest's crash meaningful. The guest bytes fault under
Unicorn because the rig has nothing mapped there, not because the game would have died; what the
comparison establishes is that the translation fails in exactly the same place as the original, which is
the strongest available statement while no heap/vtable model exists. Selection is still 49 of 1,818
functions — 769 bodies stay out for indirect-call reasons that fault equivalence does not touch.

Scope of the claim: 49 functions, each a few instructions, on one host. Nothing is said about the
other 1,769 lifted functions, about control flow across a real call graph, about D3D9/audio/input,
and it is not an Android run. Playability stays 0% confirmed.

### Compiling the same spine for arm64 (build study, nothing executed)

The port plan has always assumed that the obstacle is the Windows API layer rather than the
instruction set. That is checkable without a device, and had never been checked:
`tools/pc_aarch64_portability.py` compiles every generated translation unit for aarch64 with clang
(via the `ziglang` wheel, which bundles libc headers for several targets) and compares against the
x86-64 build of the same sources.

Method, exactly: 207 units = the 203 generated lift files (11 spine parts plus the 192 per-function
solo-retry files) + the three hand-written host units (`host_lite.c`, `guest_mem.c`, `pe_loader.c`) +
the generated `recomp_dispatch.c`. Targets `aarch64-linux-gnu`, `x86_64-linux-gnu`,
`aarch64-linux-musl`, flags `-O0 -fPIC -std=gnu11 -DRECOMP_GENERATED_CODE`. Compile-only, and then the
15 non-solo objects per target are linked into one shared object so that the *undefined* symbol set
can be diffed across targets — that diff is what separates "needs a libc that provides `mmap`" from
"needs an x86 facility".

| target | units compiled | errors | link rc | `.so` bytes | platform symbols still needed | unresolved lifted `sub_*` |
|---|---|---|---|---|---|---|
| `aarch64-linux-gnu` | 207/207 | 0 | 0 | 33 999 424 | 96 | 0 |
| `x86_64-linux-gnu` | 207/207 | 0 | 0 | 30 176 192 | 103 | 0 |
| `aarch64-linux-musl` | 207/207 | 0 | 0 | 33 799 696 | 93 | 0 |

What the run says:

* **No unit fails on aarch64 that compiles on x86-64**, and none the other way. The generated code
  contains no inline asm, no x86 intrinsics and no `long double`; a token scan of the 207 units
  found exactly one architecture-flavoured construct, the four `__atomic_*` builtins in
  `host_lite.c`, which are portable and compiled fine. `recomp_types.h` guards its single x86 dependency (`__rdtsc`) with a
  `clock_gettime` fallback for non-x86 hosts, and that fallback really does compile.
* Consistent with that, x87/`cpuid` instructions appear **only** in the x86-64 shared object (582 of
  them, all host-side), never in the AArch64 one, whose `readelf` header says `AArch64`.
* The aarch64 link closes over the spine the way the x86-64 link does: **0 unresolved lifted `sub_*`
  references** on both, so the 1 822 dispatch entries and their callees need nothing
  architecture-specific to be reached.
* What aarch64 demands from the platform is 96 names, **all POSIX/libc/pthread** — `mmap64`,
  `openat64`, `pthread_cond_timedwait`, `statx`, and so on. No Win32 symbol appears in the list,
  because the lift never emits one: every OS call goes through the shim. The 103-vs-96 delta is libc
  spelling, not capability (`fopen`→`fopen64`, `fstat`→`__fxstat`, `nearbyint` inlined); musl, whose
  API shape is closer to bionic's, needs 93 and drops the LFS aliases in favour of plain
  `open`/`lseek`/`fstat`. 83 names are demanded by all three targets — that set, not an ISA, is the
  Android to-do list.

What this does **not** say, and must not be quoted as saying: it is not a build for the Android ABI.
zig ships no bionic headers, so `-target aarch64-linux-androideabi` dies at `stdio.h`, and no NDK is
installable in this sandbox — a real NDK `arm64-v8a` build is still outstanding. Nothing was executed:
there is no qemu-aarch64 and no device here, so there is no arm64 correctness result, and the
differential rig above has only ever been run on x86-64. Two portability caveats are worth carrying
forward: the x87 stack is emulated as host `double`s, which is *portable* but not 80-bit-faithful, so a
function that depends on extended precision would silently differ off x86; and `CPUID_impl` is
MSVC-only, so the three `cpuid` sites read zeros — already true on Linux x86-64, not a new arm64
problem. Reproduce with the command recorded in `docs/artifacts/pc_aarch64_portability.json`, which
also carries the three symbol lists.

### Are the lifted bodies the bytes they claim? (static audit of all 1,818)

Every emitted line of the lift carries the disassembly it was translated from, as a comment
(`/* 0x004284E0: mov cx, word ptr [esp + 4] */`). That is a claim about the image, and until now it
had never been checked in bulk — the emulator differential checks it, but only for the handful of
functions its shape rules can reach. `tools/pc_lift_anchor_audit.py` re-disassembles the
reconstructed section at each claimed VA and compares mnemonics and operands:

| class | functions | meaning |
| --- | --- | --- |
| anchored — every claimed instruction matches at its VA | **850** (46.8%) | the body is a faithful translation of those bytes |
| first-insn only — entry matches, body drifts | 863 (47.5%) | see the causes below |
| not anchored — even the entry disagrees | 105 (5.8%) | the address does not hold that code |
| (annotation) `RECOMP_ENTER` VA ≠ first claimed insn | 73 | the body is registered under one address and starts at another |

At instruction level, 73 374 of the 94 937 claimed instructions match exactly (77.29%). The
drift is not what it looks like, which is why the audit classifies *causes*:

* **control-flow immediate differs — 830 bodies.** The mnemonic agrees; the `call`/`jmp` target does
  not. At `sub_00402080 + 0x18` the lift says `call 0x402080` while the bytes hold
  `e8 8f 00 10 7c` → `call 0x7c50212c`. Targets in the `0x7c5xxxxx` range are ntdll-era system DLL
  addresses, i.e. the lift was produced from a view of the image whose imports had already been
  bound, and the reconstruction on disk keeps the loader-time displacement. Calling these
  "mis-anchored" would be wrong: they are anchored in shape. Counting them with the exact matches
  gives **1 635 structurally anchored bodies, 89.93% of the batch**.
* **no such instruction at that VA — 137 bodies.** The body claims an address that the audit's sweep
  does not visit. That is the whole of what the class says. Reading it as "the reconstruction lacks
  these bytes" was a leap, and the subsection after this one is what came from noticing.
* **same mnemonic, different operands — 1 body.**

The cross-check the audit exists for is the last one: `--against-selection` joins the audit with
the differential's own selection rules, and **all 49 functions the rig compares are in the exact
"anchored" class** — zero "first-insn only", zero "not anchored". Two independent methods
(static text comparison against capstone over the file, dynamic comparison of host code against
Unicorn running those same bytes) agree on the whole overlap, in both directions. And 801 exactly
anchored bodies are *not* comparable, which is the measure of how much room the shape rules — not
anchoring, not the image — are costing.

#### What "no such instruction" measures, and a bug that was hiding inside it

The audit builds its picture of a body as **one linear capstone sweep** from the body's first claimed
address, and calls a claim "no such instruction at that VA" when the claim is not a key in that map.
Three different things produce that, and only one of them is an image problem:

* one instruction between two claims decodes to a different length than the lift spaced its comments by
  → the sweep walks past the rest of the body, which is all still there;
* the body is longer than the sweep window (`--max-insns` bytes, default 4 000) → the window stops, the
  code does not;
* nothing at or near the claimed address yields that instruction → *only here* is "absent from this
  reconstruction" the right sentence.

So the 137 count off-sweep claims, not image coverage, and the ranking of open work below is rewritten
accordingly. `tools/pc_lift_hole_survey.py` separates the three per body. It re-anchors the sweep at the
last claim that *did* match and reports `re-synced-here` (the audit's own window or method), `shifted`
(address attribution in the provenance comments, with the delta) or `not-in-sweep`; it reports
`length_disagreement`, the index, VA, both lengths and the raw bytes of the first instruction whose size
disagrees with the lift's own spacing, which is the line someone would actually go and fix; it checks
whether the claim and its neighbours replay at a constant delta somewhere else in the section (a second
copy, found by searching for a 32-bit immediate out of the claim, with constants occurring more than 60
times rejected as noise); whether the claimed VA falls inside another lifted body's claimed range (the
function-boundary problem that made the byte-coverage numbers untrustworthy, and fixed in the lifter
rather than in the image); and how the addresses cluster over 64-byte and 4 KiB buckets, since a hundred
holes inside one span and a hundred spread over 90 MB are different amounts of work.

Building it turned up a bug in the audit, which is the more important half of this section. The sweep was
*read* from the file offset of `v0` (the first claimed instruction) but *labelled* from `va` (the entry
VA in `RECOMP_ENTER`). For the 73 bodies where those two disagree, every decoded address was shifted by
`va - v0`, so no claim in the body could match and the verdict was determined by the annotation mismatch
rather than by the bytes: those bodies could not come out "anchored" whatever the image said. The fix is
one word (`cap.disasm(image[off:...], v0)`), and `tests/test_pc_lift_anchor_audit.py` pins it with a
fixture whose two VAs are two bytes apart — that test reports `matched: 0, class: not anchored` against
the old code and `anchored` against the fixed tool, which is the only reason to believe it tests
anything.

**Consequence for the numbers on this page:** the table above (850 / 863 / 105, the 77.29% instruction
rate, the 1 635 structural count) and `docs/artifacts/pc_lift_anchor_audit.json` were measured with the
pre-fix base, so the class counts for up to 73 bodies are wrong in the direction of pessimism and
`first_mismatch_kind` — including the 137 and the 830 — contains their share. Only a re-run over the
reconstructed image moves them. That image is not in the sandbox any more (see "Analysis environment"
below), so the re-run is pending and nothing here has been restated as though it had been measured. The
survey has likewise never seen the real batch: what ships is the tool plus six branch tests on synthetic
fixtures, which is a claim about the tool, not about the 137.

Two caveats. The audit shares capstone with the lift, so a capstone bug is invisible to it. And
"anchored" is anchored **to this reconstruction**: auditing against the packed original is not
even measurable, since that file has no bytes at the section offset the lift was built from
(`SEC_RAW 0x6EE000 + SEC_LEN 0x55D00AD` exceeds its 7 266 304 bytes), so all 1 818 come back as
"start VA outside the section". The reconstruction is the only anchor available, which is also why
the section constants are duplicated between the two tools and have to stay in step.

## Analysis environment: what is in git and what is not

Every PC-lift number on this page was measured on files that are **not in the repository**, in one
scratch tree. That is deliberate — the game binary is proprietary and user-supplied, and the repo keeps
`*.exe`, `*.bf` and the rest out — but it makes the sandbox filesystem part of the toolchain. When the
sandbox was rebuilt and `/tmp` was cleared, the analysis line stopped dead while the *results* survived
untouched, because every measured report had been committed as JSON. Writing the split down is what
makes the next such gap a chore instead of a loss:

| Path | What it is | Rebuildable in a fresh sandbox? |
| --- | --- | --- |
| `TMNTGame_static_unpacked.exe` | the reconstructed image that the audit, the differential and the survey read their bytes from (`SEC_RAW 0x6EE000`, `SEC_LEN 0x55D00AD`) | **no** — derived from the user's game binary, which cannot be fetched from here |
| `lifted_combined/recomp_candidates.c` | the 22.7 MB lift output: 1 822 bodies with their provenance comments, the input to the audit and the survey | **no** — same reason; it is what the lifter emitted from that image |
| `lift_spine_v2/` | `tmnt_lift_spine_partial.o` and `recomp_dispatch.c` | yes, from the two rows above, with `tools/pc_lift_build.py` |
| `harness3/` | the runner (compile of `tools/pc_lift_testrunner.c` + `pe_loader.o` + spine), the mutant binaries, the control-suite reports | yes — the recipe is the header of `tools/pc_lift_harness.c`, driven by `tools/pc_lift_emu_controls.sh` |
| `pcrecomp/runtime/{recomp32,win32hle}` | the host runtime headers plus `host_lite.c`/`guest_mem.c` that the runner and the spine compile against | only if that checkout still exists somewhere: nothing in the repo pins its revision, which is the one gap above still open |
| `tmnt-analysis-tools` | `capstone`, installed with `pip --target`; the audit, the survey and the differential's selection all exit immediately without it | yes: `python3 -m pip install --target=/tmp/tmnt-analysis-tools capstone` (5.0.7 is what these numbers used) |

One gap of that kind is closed, and one is open.

* **closed: the image now has a recorded hash, in every report.** `pc_lift_emu_diff.py` computes
  `image_fingerprint` before it generates a single test and writes it into the `--report` JSON: the byte
  length of the image file, its SHA-256, a CRC-32 of the *mapped span* (`mapped_span_crc`, a fold over
  the header page, the code section and `.rsrc` in address order — the bytes the emulator actually sees,
  not the file, because a rebuild that only moves file slack is not a change of machine) and the same CRC
  computed by the **runner's own loader** in a one-shot `hashonly` launch. If the two differ, the run
  stops with exit 3: the binary about to be tested and the process generating the expectations are
  looking at different images, which invalidates every verdict rather than weakening it
  (`--allow-image-mismatch` to override, `--expect-sha256` to pin a specific rebuild). Tests:
  `tests/test_pc_lift_image_fingerprint.py`, seven of them, including a check that the fold against the
  obvious materialise-the-whole-span implementation.

  The same run also writes an `environment` key — the driver's own SHA-256, the `python`/`capstone`/
  `unicorn` versions, and the digest of every input file by basename — and `pc_lift_anchor_audit.py` and
  `pc_lift_hole_survey.py` carry an equivalent block (the survey reuses the audit's helper, since the two
  have to stay in step on the section constants anyway). That is aimed at the specific way this project
  has been confused twice: a number that moved because the *tool* was edited, and a number that could not
  be re-measured because nobody knew which image the old one came from. Basenames and digests, never
  paths, because `pc_lift_controls_compare.py` diffs whole reports and a `/tmp/<random>` string would
  make two identical runs look different.

  What those tests cannot do is prove the fold reproduces `0xD8D0B99A`, because that number was measured
  on an image this sandbox no longer has: the three-way agreement is now a *contract* the tools check,
  and the first re-run over a rebuilt image is the first time the new fold meets the runner's loader. If
  they disagree there, the honest reading is "one of the two is wrong, find out which" — the number in
  this document is the tie-breaker, which is why it is repeated inside the fatal message rather than
  left here. The reports in `docs/artifacts/` predate the key entirely, which is the reason it exists.
* **still open: the runtime checkout is unpinned.** The runner's register globals, `RECOMP_RETADDR` and
  the line layout all come from `pcrecomp/runtime`, and the fault-equivalence round changed the runner's
  *field count*, so a silent runtime change arrives as `protocol:tuple-length-mismatch` skips rather
  than as a compile error. Pinning that revision, or vendoring the handful of headers the rig needs, is
  the remaining piece; the digest above bounds the damage but does not identify the cause.

`tools/pc_lift_emu_controls.sh` now refuses to start without its inputs: `preflight` names every missing
file at once, checks that `unicorn` and `capstone` are importable (and prepends `ANALYSIS_PY` to
`PYTHONPATH` when that directory exists), greps the runner's usage line for `faultcmp` so a stale runner
cannot quietly turn eleven rows into eleven rows of skips, and runs the `hashonly` probe over the image
it is about to test. The same checks the driver makes, made once, before twenty minutes of work.

The honest summary while the inputs stay outside git: the tools and the measurements are in git, the
inputs are in the user's hands, and a fresh sandbox can rebuild the first but not the second.

### The documents are checked against their artifacts, not proofread

Every number in `README.md` and in this document is hand-copied from `docs/artifacts/*.json`, and
those JSONs are the only surviving record of runs whose inputs no longer exist. A transcription has
no check, so `tools/pc_lift_report_check.py` supplies one that needs nothing but the repository: it
re-derives each quoted quantity from the report — counts, instruction rates, and derived percentages
such as `850/1,818` — and requires every sentence that states it to agree, alongside arithmetic
invariants inside each of the 13 reports. `tests/test_pc_lift_report_check.py` runs it from the
ordinary `unittest` suite, so a document out of step with its own data fails like a broken function
does.

Two design decisions matter more than the individual checks, because both are ways such a file
quietly stops checking anything. A claim whose regex no longer matches a sentence is a **failure,
not a skip**: an edited paragraph must not silently delete a check. And the artifact set is
enumerated rather than pattern-matched — the test asserts the 13 files by name and requires each to
be claimed by exactly one invariant set, so adding a report without a checker is a decision someone
had to make, and renaming a key inside a report cannot turn its checks into a no-op.

Writing it turned up one real defect in the shipped data. The audit's `first_mismatch_index_hist`
kept only its first twelve buckets and said so nowhere, so a reader adding the histogram up gets 483
bodies where 968 drifted: the tool now also emits `first_mismatch_index_hist_rest` and the checker
requires the two to sum to the mismatching count. `docs/artifacts/pc_lift_anchor_audit.json`
predates the field, which is carried as an explicit exemption — printed on every run, with a test of
its own that fails if it stops applying — rather than corrected by editing a committed measurement.
Regenerating that file is already required by the sweep-base fix above, so the exemption and the
stale counts expire together.

`tests/test_pc_lift_ci.py` is the companion for the parts a checkout can actually verify: the four
analysis-tool test modules must show up in a bare `unittest discover`, none may import capstone or
unicorn at module level outside a skip path, `pc_lift_emu_controls.sh` must parse and must *refuse*
to run without its inputs, and no committed report may contain an absolute path. It also carries the
session's least edifying lesson: the discovery test runs the suite in a subprocess, the suite
contains that test, and the first version therefore fork-bombed the sandbox (sixteen nested runs, a
900-second timeout, every level looking healthy) until `TMNT_CI_NESTED` told the inner run to stand
down from the checks that only mean something in the outer one. A test that spawns the suite it
belongs to needs a guard, and both behaviours it pins were confirmed by breaking them: moving a test
module out of `tests/` fails the discovery assertion, and commenting out the `preflight` call fails
the refusal assertion.

The checker also has the forward-looking half, because the audit is going to be re-measured and the
forgetting happens afterwards: `--preview new_report.json` runs a regenerated report through its own
invariants first (an inconsistent one is refused, with no edits proposed) and then prints every
sentence in either document that would go stale, with its line number, the quoted text and the
replacement rendered in that sentence's own spelling — `73 374` suggests `80 001`, not `80,001`. It
refuses to say "nothing to update" when the report's `tool` field names something no claim is tied
to, since that is what a silent miss would look like. It never edits a document: a number in prose
is a claim about a measurement, and the person making the claim has to read the sentence to know
whether it still means what it said.

The rig directory turned out to be a dependency of the *tests* as well, and that cost three red runs
to notice: five tests in `tests/test_pc_lift_image_fingerprint.py` drive `pc_lift_emu_diff.py` as a
subprocess, and the driver exits before writing a report unless capstone and unicorn import. In the
sandbox that wrote them `/tmp/tmnt-analysis-tools` exists, so they passed; on a runner, where it
does not, they failed, and `validate` had been red since `35b5429` with nothing to read but an exit
code. The module now asks the driver's own question — can the child import them, through its
`--pypath` fallback — and skips with that reason when it cannot, and `tests/test_pc_lift_ci.py`
refuses any future test module that spawns an analysis tool without a skip path. The suite is green
in both environments: 100 tests, 9 skips with the rig, 14 without it. That failing step now also
copies the `FAIL:`/`ERROR:` lines into the run's check annotations, because the job log is served
from a store not every reader can reach, and "a test failed on line 214" is not a diagnosis.

## Android port boundary

A native ARM64 implementation still needs, at minimum:

1. A validated game-code/control-flow and state model, or an independently implemented equivalent.
2. A complete, bounded inventory of statically imported and dynamically resolved services.
3. Android replacements for D3D9/D3DX, DirectInput/XInput, DirectSound/EAX, Bink, Win32 lifecycle/configuration, and any required threading/memory behavior.
4. An Android ABI build, integration with the existing resource/renderer code, and device launch tests. The first two are done for one resource path; the third is partial: the app has been installed and launched on a device and its viewer ran, but no gameplay acceptance has been observed.

No compatibility layer or Android link/run proof for the lifted game exists yet. The asset-reader/static-preview work in the app is a separate real milestone, but it is not evidence that PC game logic has been ported.

The app gained one gameplay-shaped capability on PC-decoded assets in the same round as this
document's re-measurement work: `game/pc_scene_collision.cpp` extracts near-horizontal faces from
the decoded level mesh, hands them to `CollisionWorld`, and the player starts on the largest floored
area with a placeholder body. It is host-tested and CI-built, and it is deliberately not evidence
about the lifted game code — it runs on `TmntPcSceneReader` output, not on any recompiled function,
and it has now executed on a device against three real decoded levels (2026-11-20, preview `android-preview-44690240869`: entries #11, #45 and #29 loaded, the viewer ran at ~120 FPS, two other resources were refused by a block-size bound that has since been measured rather than assumed). No run so far says what was drawn or whether the body stood on the floor. Its value to this document is that it
exercises the same reader whose geometry counts the anchoring audit quotes, and it produced two
checked seams in `tests/test_pc_load_sentinel.py` and `tests/test_pc_lift_ci.py` on the way.

## Next research step

Widening the differential, one exclusion at a time, is what turned this from "runs and looks
plausible" into "matches an oracle". Stores, local branches, lifted callees, whole-image memory
hashing, a shared synthetic heap and a widened DAG window are all in now; what is left is ranked by
what it actually buys, measured rather than estimated:

1. ~~Flag-setting bodies with a local branch~~ — done and measured: it buys one function, because
   branchy bodies are also the ones with indirect stores. Keep it on (`--branches`) for free coverage.
2. ~~A shared synthetic heap, so seeded pointers are representative~~ — done and measured: `--heap`
   fills a 256 KiB window that both sides write identically and seeds half the words / half the
   arguments with pointers into it, buying +5 tests at the old configuration (120 → 125, 4 functions
   out of 12 skips) and **+11 in the shipped wide one (120 → 131, skips 27 → 16 across 8 functions)**,
   without weakening any control row. The residual skips needed a pointer that names *code*, not data,
   and that gap is closed differently: **fault equivalence** is now in (`--fault-equiv`, on by
   default) — a `SIGSEGV`/`SIGBUS` handler in the runner that reports `g_eax..g_edi`, the dump windows,
   the image CRC and the faulting guest VA (`si_addr - g_mem_base`) and exits 0, matched against the
   same four words from a Unicorn memory hook. It turned all 16 residual skips into compared verdicts
   (0 skipped) and made a one-sided fault a mismatch; `fault_move`/`fault_hide` in the control suite
   exist to show that is evidence and not two sides agreeing to give up. What it does *not* do is reach
   the 769 indirect-call bodies: they are rejected at *selection*, before any test is generated, and
   the missing thing there is a model of what a code address points at, not a way to observe a crash.
   The access kind and width remain unchecked, because x86-64 `siginfo` does not carry them — the one
   field of the fault this method cannot compare, stated in the section above rather than hidden.
3. **Calls between lifted functions** — `--calls` is in: a body is selectable when every direct
   `RECOMP_CALL` target, transitively to depth 4, is itself lifted and call-clean, and the emulator
   just runs the guest bytes across the edge. It currently adds a handful of two- and three-function
   closures with 0 mismatches; the ceiling is bucket 1 above (769 bodies with indirect calls), not
   this mechanism.
4. ~~Is the arm64 obstacle the ISA?~~ — measured (build study): **no**. 207/207 units compile for
   `aarch64-linux-gnu` and `aarch64-linux-musl` with 0 errors, the spine links into an `AArch64`
   shared object with 0 unresolved lifted references, and the 96 remaining undefineds are POSIX/libc
   names, not Win32 or x86 ones. See the section above for what that does not cover. The real next
   step is therefore the part this sandbox cannot do: build the runner and spine with the Android NDK
   for `arm64-v8a` and run the *same* clean comparison on device or under `qemu-aarch64`, which turns a
   host-side semantics check into an Android-side one without needing the game to run. CPUID/`rdtsc`
   need the same treatment there (both are currently no-ops or `clock_gettime` off MSVC), and the x87
   `double` stack should be checked against a real 80-bit-dependent function before trusting
   float-heavy bodies.
5. **Sort the 137 before reconstructing anything, then reconstruct what survives the sorting.** This
   item used to read "reconstruct the 137 regions the audit finds missing, not the 830 it finds
   renamed". The second half was right — an 830-body disagreement in a `call`/`jmp` immediate alone is
   the reconstruction lacking the loader's IAT view, arguably correct as is, and the fix belongs in the
   audit's tolerance rather than in the image. The first half was too confident: "no such instruction at
   that VA" is an off-sweep claim, and one way to produce it is a defect in the audit's own method (fixed,
   see the subsection above). So the step is now: re-run the audit over the reconstructed image with the
   corrected base, run `tools/pc_lift_hole_survey.py` over the batch, and only then decide how much
   reconstruction the `not-in-sweep` residue really implies. Ranked by consequence, with the middle terms
   now conditional: 137 claims *sorted* > whatever turns out to be genuinely absent > 801
   shape-unreachable anchored functions > 769 indirect-call bodies (needs a code-address/vtable model;
   the fault-equivalence work in item 2 is done and does not substitute for it) > 830 renamed immediates.
   Until the audit is re-run, none of the anchoring counts on this page should be quoted as final.
6. Static work still open from the launcher trace: finish the `CreateProcessA`/`WinExec`
   argument construction path and keep unknown pointer-table slots explicit (do not execute the game).

## Recomp-Framework translation of the installed executable (CI, counts only)

Run `recomp_translate` (`[recomp-translate]`) on the installed `TMNTGame.exe` at Recomp-Framework `80ab744`:

- The image is IA-32 PE32, so the translator is `win32/tools/recomp_w32.py`. `tools/recomp64.py` (x86-64 only) fails on it with `KeyError`.
- The translator exits 0, but finds **2 functions** in the whole image (1 from data pointers, 1 from the entry point and calls), 0 imports referenced and one `function too large` refusal.
- The compile check of the 2 functions and the table file passes (2 of 2).

This is the expected result for a packed image: the code that a translator needs is not in the file in its original layout (see the `rr01`/`rr02` sections above). A static translator needs the unpacked image, and the one this repository's analysis produced is a heuristic reconstruction outside Git, not verified by execution. The counts are the measurement for the current input; they do not say that the game can be translated.

### Survey of the game's own modules (CI, counts only)

`docs/installed/recomp_survey.json` runs the same translator on the archive's game modules (not the redistributables, and not the copy-protection modules, which are not measured). Counts from the translator's own heuristic function discovery; compile counts are syntax-level only:

| module | functions | from data pointers / entry and calls | imports referenced | unsupported kinds | C files compiled (ok/attempted) |
|---|---|---|---|---|---|
| `base.dll` | 2329 | 1217 / 1112 | 104 | `pop` 128, `push` 2 | 7 / 7 |
| `DeviceMapper.exe` | 1526 | 663 / 863 | 254 | none | 5 / 5 |
| `TMNT.exe` | 1353 | 748 / 605 | 497 | none | 5 / 5 |
| `local.dll` | 41 | 15 / 26 | 24 | none | 2 / 2 |
| `TMNTGame.exe` | 2 | 1 / 1 | 0 | `function too large` 1; 8 instances of 6 other kinds | 2 / 2 |

The three modules with code are not packed in the way `TMNTGame.exe` is. What they call, and whether `TMNTGame.exe` loads any of them at run time, is not measured yet. The counts do not show that any of this runs correctly.

### Links between the modules (CI, counts and the game-module import names only)

- `TMNT.exe` imports three functions from `base.dll` (memory allocator, matrix identity, allocator malloc, all in the `ubi` namespace). It is the only module that imports from `base.dll` in the survey.
- `base.dll` exports 2077 functions, `TMNT.exe` 8, `local.dll` 1, `DeviceMapper.exe` 0, `TMNTGame.exe` 0.
- `TMNTGame.exe` imports 16 libraries, one entry each for most of them (Direct3D 9, DirectSound, DirectInput, XInput, Bink, EAX, Winsock, and others), and no game module. Its byte image contains no game module name, and it has `LoadLibraryA` and `GetProcAddress` names. How it reaches `base.dll`, if it does, is not visible statically.
- `TMNT.exe` names `TMNTGame.exe` in its bytes once, so it may start the packed executable. Not verified.

### What the launcher does (CI, linear disassembly, counts only)

- `TMNT.exe`: 939 calls through import slots, of which 8 are into `base.dll` (the `ubi` allocator and matrix functions); named launch calls: `CreateProcessA` 1, `WinExec` 1, `ShellExecuteA` 1, `LoadLibraryA` 2, `GetProcAddress` 1, `CreateFileA` 2.
- `TMNT.exe` refers to `local.dll` once from code (an immediate operand next to a `LoadLibraryA` call). It holds the text `TMNTGame.exe` (ASCII once, UTF-16 six times), but **no instruction operand points at that text**. How it starts `TMNTGame.exe` is not established by this measurement: the name may be built in pieces or read from data this sweep does not decode.
- `base.dll`: one reference to its own name, no code references to other game modules.
- `TMNTGame.exe`: one indirect call, no named calls and no game-module references in its code sections (its packed body is not decoded).

### Recursive reach from the entry point (CI, counts only)

| module | reached instructions | direct functions | named launch calls | indirect calls / jumps not followed |
|---|---|---|---|---|
| `TMNT.exe` | 224 | 12 | none | 3 / 6 |
| `TMNTGame.exe` | 188 | 0 | none | 5 / 0 |
| `base.dll` | 239 | 9 | none | 4 / 3 |
| `DeviceMapper.exe` | 6074 | 126 | `ExitProcess`, `GetProcAddress`, `LoadLibraryA` | 51 / 16 |
| `local.dll` | 196 | 9 | none | 4 / 3 |

From the entry point, `TMNT.exe` reaches little code. The launch calls (`CreateProcessA`, `WinExec`, `ShellExecuteA`) and the `base.dll` calls are not reached by direct transfers: they sit behind indirect calls or jumps (for example, message handlers and virtual methods). Resolving them needs the vtable and jump-table model, which is not built yet. Still no string reference to `TMNTGame.exe` in the reached code.

### Runtime gap for the game's modules (CI, counts only)

- Unique named imports of the game modules: 574. Plain names 421, of which 36 appear in the framework's Win32 runtime sources (about 8.5%). Mangled C++ names 153, not matched by this check.
- Largest uncovered groups: `msvcp71.dll` 129 of 129, `detectionapi.dll` 13 of 13, `comctl32.dll` 5, `advapi32.dll` 10, `user32.dll` 121 of 128 uncovered, `kernel32.dll` 157 of 165 uncovered, `gdi32.dll` 39 of 41 uncovered, `msvcr71.dll` 48 of 65 uncovered.
- Ordinal imports are not named and are not counted here (for example, most of `MFC71.dll` in `TMNT.exe`).
- The check is a presence test in the runtime sources, an upper bound on coverage. It says nothing about how a covered function behaves.
- The framework's runtime targets macOS (Cocoa, Metal); none of it is an Android runtime.

### Full recompilation of the game's modules (CI, counts only)

For every module in the archive, the translator writes C for each discovered function, every C unit compiles to an arm64 object, the objects are packed into one static library per module, and the Win32 runtime (Linux subset) plus the portable entry point link into a program with no undefined symbols (`docs/installed/recomp_survey.json`, fields `build`, `link`, `bad_insn`):

| module | functions | arm64 units compiled | static library | link | runtime traps (untranslated sites) |
|---|---|---|---|---|---|
| `base.dll` | 2329 | 7 / 7 | yes | ok, 0 undefined | 172 (`pop` 128, `int3` 42, `push` 2) |
| `DeviceMapper.exe` | 1526 | 5 / 5 | yes | ok, 0 undefined | 27 (`int3`) |
| `TMNT.exe` | 1353 | 5 / 5 | yes | ok, 0 undefined | 8 (`int3`) |
| `local.dll` | 41 | 2 / 2 | yes | ok, 0 undefined | 1 (`int3`) |
| `TMNTGame.exe` | 2 | 2 / 2 | yes | ok, 0 undefined | 9 (`arpl`, `enter`, `outsd`, `push`, `salc`, `sti`, and one `function too large`) |

What this is and is not:
- Every discovered function is translated and compiled. A trap site is a place the translator could not translate: the code is there, and it stops with a runtime error when reached.
- `int3` sites are probably padding or data decoded as code; this has not been checked against the bytes.
- Functions reached only through indirect calls are discovered only if they appear in data pointers, so coverage is not complete.
- `TMNTGame.exe` is packed; its 2 functions are the packer, not the game.
- The programs are one per module, not one combined program. Nothing runs: no launch, no device test, no Android runtime.

### Trap sites by their bytes (CI, counts only)

Each runtime trap site is read back from the image at its address (`docs/installed/recomp_survey.json`, field `bad_insn`). `int3` counts are split by the byte before it: a return, a jump, or another `int3` makes it padding; anything else is an `int3` inside code or in data decoded as code. Segment `push`/`pop` are counted by opcode.

| module | sites | `int3` after a terminator | `int3` other | segment `push`/`pop` by opcode |
|---|---|---|---|---|
| `base.dll` | 172 | 0 | 42 | `07` (`pop es`) 128, `06` (`push es`) 2 |
| `DeviceMapper.exe` | 27 | 2 | 25 | none |
| `local.dll` | 1 | 0 | 1 | none |
| `TMNT.exe` | 8 | 0 | 8 | none |
| `TMNTGame.exe` | 9 | not applicable | not applicable | `0e` (`push cs`) 1; the rest are `arpl` 2, `enter` 2, `outsd` 1, `salc` 1, `sti` 1, and one `function too large` |

What this shows:
- Almost no `int3` is padding after a terminator (2 of 78 `int3` sites). The rest are not padding, and the translator emitted a trap there. This is not yet explained.
- In `base.dll`, 128 of 130 segment-register instructions are `pop es` (`07`), and only 2 are `push es`. In 32-bit code compilers rarely emit `pop es`, so these sites are probably data (for example, tables or strings) decoded as code by the linear sweep. This is a hypothesis; it has not been checked against the bytes around each site.
- Next check, not run yet: list the byte windows of the `int3` and `pop es` sites and see whether they fall inside the discovered functions, in data sections, or in the packed regions.

### What the trap sites are (CI, counts only, instruction level)

The byte-level test above looked at the byte just before each `int3`. That test is weak: the last byte of a `call rel32` can be a terminator value. The next measurement uses the instruction the translator walked from (`docs/installed/recomp_survey.json`, fields `bad_insn.predecessors` and `bad_insn.references`):

| module | sites | what precedes them | the one long run | other |
|---|---|---|---|---|
| `base.dll` | 172 | `int3` after a direct call 27, after a conditional jump 12, after a direct jump 2 | 131 consecutive trap addresses in `.text`: 128 × `0x07`, 2 × `0x06`, 1 × `int3`. All bytes are from `{06, 07, CC}`: this is a data block that the walk decoded as code | traps with no branch reaching them: 169 of 172 |
| `DeviceMapper.exe` | 27 | `int3` right after a direct call 25; first instruction of a function 2 | none | all isolated |
| `TMNT.exe` | 8 | `int3` right after a call: direct 7, indirect 1 | none | all isolated |
| `local.dll` | 1 | `int3` right after an indirect call | none | isolated |
| `TMNTGame.exe` | 9 | packer | none | not analysed (packed) |

What this changes:
- Of the 78 `int3` sites in the four unpacked modules, 61 follow a call, and the translator kept walking into the padding after it. Most likely the callee never returns (MSVC padding after a no-return call), so the trap is never reached. This is a hypothesis: it is not checked against the callees.
- The 128 `pop es` sites in `base.dll` are one data block (131 bytes from `{06, 07, CC}`), not 128 instructions. A data block with only these byte values is very unlikely to be code.
- Real untranslated code would show as traps inside functions after non-call instructions. In `base.dll` there are 12 `int3` after a conditional jump, which should not occur in code and is not explained yet.
- The earlier reading (“2 of 78 are padding after a terminator, the rest are untranslated code”) is wrong and is replaced by this section.
- Next: check the 12 `int3` after conditional jumps against their function ends, and check the callees of the 61 call-followed traps for no-return behaviour.

### The int3 after a call, by callee (CI, counts only)

Measured on the same image (`docs/installed/recomp_survey.json`, field `bad_insn.predecessors.int3_after`). "After a call" means the `int3` starts exactly where the call ends. The other follower class is "not a call": a conditional jump or a direct jump.

| module | `int3` after a call | callee | after a non-call (conditional or direct jump) |
|---|---|---|---|
| `base.dll` | 27 | `_CxxThrowException` through a thunk 25; `std::terminate` (`?terminate@@YAXXZ`) through a thunk 1; internal, no `ret` 1 | 15 (conditional `jne` 7, `je` 4, `jb` 1, direct `jmp` 2, and the one inside the 131-byte data block) |
| `DeviceMapper.exe` | 25 | internal, no `ret` 10; internal, with `ret` 15 | none |
| `TMNT.exe` | 8 | `RaiseException` 1; `_CxxThrowException` through a thunk 2; `std::terminate` through a thunk 1; internal, no `ret` 1; thunk with no import name 3 | none |
| `local.dll` | 1 | `RaiseException` 1 | none |

What the table says:
- The C++ throw path is the largest group: 27 `int3` (`_CxxThrowException` 25 in `base.dll` and 2 in `TMNT.exe`) and 2 for `std::terminate`. These functions do not return, so the `int3` after the call cannot be reached. The translator missed that they are no-return. Reason: `noreturn_call` in `tools/recomp_w32.py` checks only a call through the import slot (`call [mem]`). A call to a thunk in `.text` (`jmp [IAT]`) is not checked. The list `NORETURN_IMPORTS` already names `_CxxThrowException` and `terminate`, so the list is right; the lookup misses the thunk form. The mangled name `?terminate@@YAXXZ` is not in that list at all.
- `RaiseException` (2) is not in `NORETURN_IMPORTS` (only `RaiseException__noreturn`, which is a placeholder). It is no-return only with the continuable flag clear, so it is not counted as such here.
- Three thunks in `TMNT.exe` have no import name (`?`). The name lookup in the measurement failed for them; not resolved.
- `internal, no ret` (12 in total) is a heuristic: a callee with no `ret` in its body up to the next function start. It is not a proof that the callee never returns.
- `DeviceMapper.exe`, 15 `int3` after internal callees with a `ret` in their body: the padding explanation does not cover these. Not resolved.
- Of the 15 after-jump `int3` in `base.dll`, 12 follow conditional jumps. A conditional jump is never followed by padding in code, so these may be the walk running into data or a desync. Not resolved.
- The earlier “61 after a call” is now split: 27 + 25 + 8 + 1. Of these, 27 are the C++ throw/terminate thunks (the translator's gap), 12 are the internal no-return heuristic, 15 are unexplained (`DeviceMapper.exe`), and the rest are the import and unnamed cases above.

Next step: make `noreturn_call` see calls through a thunk (this is a change to the framework, to be proposed, not patched in this repository). Then rerun the survey and check that the 27 traps are no longer emitted.

### Where the recompilation stands (CI, counts only)

Every module in the archive is translated, every generated unit compiles to an arm64 object, and every module links to an arm64 ELF with no undefined symbols (`docs/installed/recomp_survey.json`, fields `build` and `link`). None of these programs has been run: nothing has been executed on the device, and the Linux runtime subset is what the link uses.

The trap sites of the four unpacked modules (208 in total; `TMNTGame.exe` is packed and not counted) are classified as follows:

| class | sites | what it is | status |
|---|---|---|---|
| A. data decoded as code | 131 | one block in `base.dll`'s `.text`: 128 × `0x07`, 2 × `0x06`, 1 × `int3` | explained: data, not code |
| B. padding after a call to a no-return C++ runtime thunk | 29 | `_CxxThrowException` 27 (`base.dll` 25, `TMNT.exe` 2), `std::terminate` 2 (`base.dll` 1, `TMNT.exe` 1) | explained: the callee does not return; the translator misses thunk calls (framework gap, see below) |
| C. padding after an internal callee with no `ret` in its body | 12 | `base.dll` 1, `DeviceMapper.exe` 10, `TMNT.exe` 1 | likely no-return; a heuristic, not proven |
| D. not explained | 36 | `base.dll` 14 (after a conditional jump 12, after a direct jump 2); `DeviceMapper.exe` 17 (after an internal callee with `ret` 15, first instruction of a function 2); `TMNT.exe` 4 (`RaiseException` 1, unnamed thunks 3); `local.dll` 1 (`RaiseException`) | open |

Sum: 131 + 29 + 12 + 36 = 208.

What remains open, in order:
1. Class D (36 sites). Next measurement: the bytes of the enclosing function around each site, and whether the callee of the `DeviceMapper.exe` sites reaches a no-return call on every path. Do not guess; measure.
2. The framework gap behind class B: a call to a thunk in `.text` is not seen as no-return by `noreturn_call` in `win32/tools/recomp_w32.py` (`80ab744`). The fix belongs upstream, in the framework, not in this repository. Draft for an upstream report:
   - title: `win32 translator: calls through a jmp-thunk to a no-return import are not recognised`
   - body: `noreturn_call` checks only `call [slot]`. MSVC binaries call imports through a thunk in `.text` (`jmp [slot]`), so a call to `_CxxThrowException` through a thunk is treated as returning, and the translator emits the following bytes as code. Reproduction: any PE32 image whose code calls `_CxxThrowException` through a thunk; the sites are `bad_insn` after the call. Expected: the call ends the block.
3. Runtime. Nothing is run yet. Running the linked programs needs the Linux runtime subset to be checked against the game's behaviour; that is a separate step.

### Method check: what the documented framework supports (Recomp-Framework `80ab744`)

The method that other recompilation projects use is Recomp-Framework's pipeline (translate the PE to C, compile to arm64, link with a native runtime, package). Its documented scope, checked against the framework's own files:

| requirement for this game | what the framework says | this game |
|---|---|---|
| 64-bit Windows executable | `README.md` line 5: “Windows x86-64: the 64-bit Windows release”; line 259: “x86-64 executables only (no 32-bit Windows)” | 32-bit PE (`0x14c`) |
| no packers, no DRM | `README.md` line 261: “Code generated or modified at run time (JIT, packers, self-modifying code), DRM … are out of scope” | `TMNTGame.exe` is packed; `protect.*` present |
| a DRM-free executable as input | `win32/win32.mk` line 5: “the game's executable, DRM removed (32-bit PE)” | cannot be produced here; the rules forbid unpacking `protect.*` by hand |
| a runtime for the game's APIs | `README.md`, “Windows platform layer”: about 1,400 functions for the 64-bit target | 574 unique named imports; 36 of 421 plain names found in the runtime sources (an upper bound, measured earlier) |
| a build machine | `README.md`, Requirements: Apple Silicon Mac with macOS 26 | this sandbox is Linux; only the CI runs here |

- The 32-bit Windows code exists only as `win32/` (commits `4a99133`, `0b8941a`, `5a5c133`). It is not described in the README, and it builds for macOS (`ARCH = -arch arm64`, `MACOS_MIN`). It cannot be built or run in this sandbox.
- The `mac32/` target is for i386 Mach-O, not PE; it does not apply to this game.
- Conclusion: a full recompilation of this game by the documented method is not possible. Two inputs are missing (a DRM-free 32-bit executable, which is not ours to produce, and a macOS build machine), and the runtime for DirectX 9, DirectInput and the other APIs is far from complete.
- Open question for the user: whether to continue on the undocumented `win32/` path with a DRM-free executable the user supplies, or to stop recompilation here. The translation counts and the trap analysis above stay valid either way.

## AntiStatic Recomp Toolkit translation of the unpacked modules (CI, counts only)

Method: AntiStatic Recomp Toolkit, pinned at `d25ba47` (v0.2.65). Its GUIDE scopes it to 32-bit MSVC
programs of the late 1990s to the mid 2000s that are not packed and do not decrypt code at run time.
`TMNT.exe`, `base.dll`, `local.dll` and `DeviceMapper.exe` fit that scope. `TMNTGame.exe` and `protect.*`
are outside it and are not listed in any build config. Its self-test passed (55 of 55 cases; pcrecomp
419 of 419). The runner is `tools/antistatic_translate.py`; its report is `docs/installed/antistatic_translate.json`
(numbers only). The addresses of undecodable runs are in `docs/installed/antistatic_sites.txt` (addresses and
mnemonics; no bytes). Both come from CI run `46720226576` (`[antistatic-translate]`).

| module set | functions | discovery errors | generator warnings | C files compiled (gcc -c, no link) | runtime imports (distinct) | between modules |
|---|---|---|---|---|---|---|
| `DeviceMapper.exe` | 1528 | 0 | 0 | 8 of 8 | 277 | 0 |
| `TMNT.exe` + `base.dll` + `local.dll` | 8241 | 130 | 130 | 19 of 19 | 816 (685) | 3 |

- The 130 undecodable instructions in the core set are `pop es` (128) and `push es` (2). They form one run of
  130 bytes in `base.dll`, starting at `0x1003547c`, inside the function at `0x10035290`. The instruction before
  the run is a `pop` without a memory operand. The function therefore runs into data. Every other function
  decodes. The bytes `06 07` repeated are data, not code (see the earlier analysis in this file).
- The `int3` traps in these modules are not counted as errors; the translator keeps them as trap sites (see
  the sections above).
- Compiling the generated C is not linking. The link needs the toolkit's runtime (its Win32 and DirectX stand-ins)
  and the game's libraries, which this repository does not yet have. Nothing has been run.
- Not checked: DirectInput, DirectSound, Direct3D 9 (the toolkit maps it through DXVK), and Android (neither
  `README.md` nor `docs/GUIDE.md` mentions it). The port's target stays Android: a Linux or Windows executable
  from this toolkit is not an Android build.
- The data-run fix from the GUIDE (add the callee to `NORETURN_ADDRS`, or the entry to `NOT_ENTRIES`) does not
  apply here: the preceding instruction is not a call. The next step is to find out which code reaches the run
  (a jump, a pointer, or a fall-through), and only then to change the build config.

## Emulated unpacking of TMNTGame.exe (CI `46812042035`, counts and mnemonics only)

- Коммиты `217c290` (плоские сегменты, заполнение IAT, таблица аргументов stdcall) и `5261a79` (счётчики). CI success.
- Зонд доходит до секции `rr01` (нулевой размер в файле, заполняется рантайм-декодером): остановка `entered_unpack_section` на `0x76b59f`, 266 чанков, 42,7 с, 0 ошибок выполнения.
- Вызовы API: `GetProcAddress` 218, `LoadLibraryA` 16, `VirtualProtect` 2; неизвестных имён 0. Распаковщик сам разрешает импорты по имени.
- Слоты IAT, переписанные распаковщиком: 0 из 19 заполненных. Значит, таблица адресов распаковщика лежит в другом месте, а не в IAT. Гипотеза «ключ строится из адресов IAT» в этом виде не подтверждается.
- В `rr01` на момент остановки 15 760 809 ненулевых байт из примерно 82,7 млн (около 19%).
- Первые мнемоники в точке остановки: push, push, call, mov, mov, call, mov, mov, mov, push, call, mov.
- Образ дампа (90 025 984 байта, SHA-256 `17a7143e…8538d`) создаётся и удаляется в CI; в Git не попадает.
- Не сделано: восстановление PE из дампа, поиск места записи таблицы адресов, перевод распакованного модуля. Это следующий шаг.

### Continuation past the unpack section (CI `46821588421`, counts and names only)

- Режим `--continue-after-rr`: после входа в `rr01` зонд продолжает работу до `ExitProcess`, адреса `eip 0`, бюджета или ошибки; 532 млн инструкций, 266 чанков, ошибок выполнения 0.
- Модель API дополнена: `HeapCreate`, `GetVersionExA`, `GetModuleFileNameA`, `GetProcessWindowStation`, `GetUserObjectInformationA`, `Fls*`, `Tls*` (значения TRUE и индексы), `Encode/DecodePointer` (тождественная пара), `GetEnvironmentStrings(W)`, `GetCommandLineA`, `WideCharToMultiByte` (ASCII), число байт у декорированных имён `name@N`. Каждая недостающая модель давала ранний выход в сообщение CRT: `R6009` (окружение) и т.п.
- Текст сообщения CRT (`Runtime Error!`, `R6009`) не содержит данных игры; в отчёт попадает только начало текста.
- После старта CRT игровой код работает: `CreateMutexA` 17, `WaitForSingleObject` 51, `ReleaseMutex` 51, `VirtualAlloc` 9, `TlsAlloc`, `RaiseException` 1 (один раз).
- Остановка: импорты по порядковым номерам `#12`, `#52`, `#57`, `#115` через `GetProcAddress` из DLL, загруженных во время работы (`LoadLibraryA` 16–17 раз). Их аргументы неизвестны, поэтому стек не восстанавливается и управление уходит на адрес 0.
- Вывод: блокер — таблицы экспорта и число аргументов у DLL времени выполнения (порядковые импорты). Без них эмуляция дальше старта не идёт. Следующий шаг: смоделировать экспорты DLL, которые игра загружает по номеру (их имена видны в `api_trace`), или явно отметить их как «заглушка без аргументов».

### Public export lists for the start that follows the unpacking (CI `46886160354`, counts and names only)

- Источники публичных списков: `ws2_32` — номера и типы аргументов из `ws2_32.spec` (Wine, публичный файл; сам Wine не запускался); `binkw32.dll` — `binkw32.def` из репозитория `1dot13/source` (номера 1–85). Таблицы в `tools/ws2_32_exports.txt` и `tools/binkw32_exports.txt`.
- Номера `binkw32.dll` не сверены с DLL, которая поставляется с игрой: два публичных списка расходятся почти по всем номерам, и ни один не покрывает номера выше 85. Для Bink пока заглушки не нужны: игра не вызвала Bink по номеру.
- Порядковые импорты, которые раньше давали остановку (`#12`, `#52`, `#57`, `#115`), оказались из `ws2_32.dll` (Winsock). Теперь они модели: `WSAStartup`, `gethostname`, `gethostbyname` (только `localhost`, 127.0.0.1), `inet_ntoa`.
- Дальше по порядку вызовов: `DirectInput8Create` → `E_FAIL` (не модель), `GetLogicalDriveStringsA` → один диск `C:\`, `GetFileAttributesA` → файла нет, реестр (`RegOpenKeyExA`, `RegQueryValueExA`) → ключа нет, `SetCurrentDirectoryA` → каталога нет, `CreateFileA` → `INVALID_HANDLE_VALUE`, `DeleteFileA` → отказ.
- Текущая остановка: чтение по адресу 0x18 в `rr01` (`mov eax, [ecx+…]` при `ecx = 0`) после `HeapAlloc`; вызовы API на этот момент — 2581, распознанных имён 61, неизвестных 0. Причина не выяснена; проверить, почему `HeapAlloc` вернул 0.
- Следующие блокеры для полного старта: модели DirectX (`Direct3DCreate9`, D3DX), DirectInput, DirectSound, файловой системы с данными игры, реестра установки. Без них эмуляция дальше начальной загрузки не идёт.

### Pending verification (CI blocked at the archive download)

- Коммит `7d11d83`: слоты TLS и FLS хранят значение, которое записал `TlsSetValue`/`FlsSetValue`. До этого `TlsGetValue` всегда возвращал 0, блок данных потока CRT был `NULL`, и эмуляция падала на чтении по адресу 0x18. Локально на `cli-32.exe` старт проходит до `ExitProcess` без ошибок. На `TMNTGame.exe` ещё не проверено.
- CI `46901422382` и `46901994378` упали на шаге загрузки архива с Google Drive (gdown, не код). Файл на месте: не в корзине, 1 332 998 187 байт, изменён 30.11.2026. Вероятная причина — лимит Google на частые загрузки одного файла. Перезапуск прогона через `gh run rerun` не работает. Проверку продолжить после сброса лимита.

### Archive download in CI and the fault after the TLS fix (CI `46905866859`, `46906851474`)

- Архив скачивается в CI: ID копии файла задан в `ci.yml` по решению владельца (не через секрет). Лимит Google Drive на первый файл к этому не относится.
- Падение остаётся: чтение по адресу 0x18 в `rr01` (eip 0x76bbb1), `ecx = 0`. Трасса последних инструкций (`fault_tail`): CRT получает блок из `HeapAlloc` (`0x202c6000`), затем читает из него поле, которое равно 0, и разыменовывает его. Либо структура не инициализирована так, как ожидает CRT, либо значение должно прийти из функции, которую эмуляция ещё не моделирует. Следующий шаг — определить, какой вызов должен был заполнить поле.
- Ошибок API нет: неизвестных имён 0; вызовов API 1678, распознанных имён 61.

### Protection identified (web search, PCGamingWiki, after CI `46906851474`)

- PCGamingWiki (страница игры, розничный выпуск): защита SecuROM v7 (проверка диска). Это коммерческая DRM с проверками против отладки и эмуляции, а не открытый упаковщик. Стоп на чтении по адресу 0x18 после `HeapAlloc` относится к ветке этой защиты, а не к ошибке CRT.
- Снятие этого слоя с `TMNTGame.exe` обходит защиту от копирования. Разрешение владельца было дано до того, как защита определена. Продолжение эмуляции проверок SecuROM требует отдельного решения владельца с учётом правовой стороны. До такого решения работа по `TMNTGame.exe` приостановлена.
- Модули без обёртки (`TMNT.exe`, `base.dll`, `local.dll`, `DeviceMapper.exe`, MFC/MSVC) идут через AntiStatic и от этого решения не зависят.
- `protect.dll` и `protect.exe` не трогались.

### Fault analysis after the SecuROM finding (CI `46931304859`, `46932076676`)

- Владелец выбрал продолжить снятие обёртки и подтвердил законность копии и риск обхода (ask_user). `protect.*` не трогались.
- Точная причина стопа: `mov ecx, dword ptr [esp + #]` в `0x76bbad` даёт 0; затем `mov eax, dword ptr [ecx + #]` в `0x76bbb1` читает по адресу 0x18. То есть ноль пришёл как параметр функции со стека, а не из кучи.
- Стек в момент падения содержит адреса возврата внутри образа (`0x76df7e`, `0x414f23`, `0x641349`). Чтобы понять, какой вызов передал ноль, нужна дизассемблированная карта этой функции. В отчётах её нет (только мнемоники с замаскированными числами), поэтому вывод пока не сделан.
- Следующий шаг: найти вызов, который передаёт ноль, по адресу возврата `0x76df7e`, и смоделировать результат этого API. Каждая итерация через CI занимает около 6–7 минут, и число итераций неизвестно.

## Methods compared for the port (checked against their own documents, not run on this game)

| method | input it needs | targets | APIs in the documents | fit for this game |
|---|---|---|---|---|
| AntiStatic Recomp Toolkit `d25ba47` (Unlicense) | unpacked 32-bit PE, build config with addresses | Linux, Windows (no Android in its documents) | Win32 stand-ins, DirectDraw, D3D6–7 on Vulkan, D3D9 through DXVK | measured here: the unpacked modules translate and compile; not linked, not run |
| recomp-kit `4a7da07` (MIT; `veritr1x/recomp-kit`) | the game's disc or files, Ghidra 12.1.3 listings (`tools/setup.py`), a game repository with `game.toml` | macOS, iOS, Android (NDK arm64, API 29), Linux, Windows | kernel32/user32 shims, DirectDraw, Direct3D 2 and 8, Direct3D 9 (Metal, Vulkan, WebGPU), DirectSound, DirectInput | the only one of these with an Android target and the APIs this game uses; not tried: it needs Ghidra analysis of the unpacked modules first, and it has only one game (Populous) as an example |
| Recomp-Framework `80ab744` (MIT) | a DRM-free executable | macOS (64-bit and i386 Mach-O) | Metal, DXVK | excluded (see above) |

- The `TMNTGame.exe` file is packed; the game code is in the unpacked modules. Whichever method is chosen, the
  question of which module starts the game still has to be answered from the unpacked files.
- Next step for the Android goal: a Ghidra analysis of the unpacked modules in CI, following recomp-kit's own
  `tools/setup.py` with the same pinned version. This is not started.

### Why the recompilation is not finished (CI run `46722943367`, counts only)

- Imports of the translated modules and what the toolkit's runtime has for them (upper bound: a name counts if it
  appears in the runtime sources). `DeviceMapper.exe`: 277 imports, 264 by name, 5 by ordinal, 8 without a name.
  `TMNT.exe` + `base.dll` + `local.dll`: 685 distinct imports, 190 by name, 290 by ordinal only, 205 without a name.
- In the core set, the largest groups are `MFC71` (289 imports, all by ordinal or with no name), `MSVCP71` (129)
  and `MSVCR71` (65). The runtime has none of them. Their export tables are not in this repository, and the
  ordinal names cannot be mapped without them.
- The game's main code is in `TMNTGame.exe`, which is packed and outside the scope of the method. From the
  entry points, the unpacked modules reach little code (see the reachability table above).
- So the recompilation cannot be finished under the current rules: the translated code compiles, but it does not
  link to a runnable program, and the game's entry code is packed. Finishing needs a decision on `TMNTGame.exe`
  and on the MFC/MSVC runtime, not more translation work.

### The undecodable run in base.dll: what refers to it (CI, addresses and mnemonics only)

- `tools/antistatic_run_refs.py` (CI step, output `docs/installed/antistatic_refs.txt`): the run at `0x1003547c`–`0x100354fd`
  has one reference: a direct `jmp` at `0x10035428` in the same module. No 32-bit data word in the image holds
  its address, and no instruction names it as an operand.
- Reading: the translator follows that `jmp` into the 130 bytes, which decode as `pop es` / `push es` / `int3`. So
  either this jump is never executed, or the code before it is misread (a wrong function boundary). The
  translator cannot tell these apart; the next check is the bytes of the jump's own function, which need the
  game files and so run only in CI. Not resolved.
- The site is one function among 8241, so this is a single gap, not the cause of the unfinished port.

### Shipped runtime libraries (archive member names, from `installed_copy_metadata.json`)

- The game's archive includes `MFC71.dll` and `MFC71u.dll` (Microsoft redistributables). The 289 `MFC71` imports of the core
  set resolve to these, not to the toolkit. A translation of them, or a stand-in for MFC, is a separate, large piece of
  work, and it is a question of licence and of what the APK may contain (no archive-derived code or data). This is a
  decision for the owner, not a step to take silently.

## Reference project: phys-winner/pc_decomp_cdre (Crashday Redline Edition, Android, GPL-3.0)

Read from its `ca8f2f7` (version 0.3-dev). Facts only; no game data was downloaded.

- Same class of method. Its x86-to-C generation is `reference/pcrecomp` (MIT, sp00nz, "The Void"). Our CI
  translator is AntiStatic Recomp Toolkit, which vendors the same lineage. Both are x86-to-C per function, with
  one build config per exact file.
- Pinning: `config/modules.json` lists every module with its SHA-256, its load base and its jump-table checks.
  The translated images are checked against canonical reports before a build. This is the step we already have
  in the build configs (SHA-256 and explicit bases), and it should stay.
- System runtime libraries are translated from the original files, not stubbed: `msvcr120`, `msvcp120`, `msvcrt`,
  `d3dx9_43`, `d3dx9_31`, `d3dcompiler_43`, `d3dcompiler_41`, each with its own base, hash and function catalogue.
  This is the answer to the open question about the MFC71, MSVCP71 and MSVCR71 imports of TMNT. The same route is
  open for them (they are in the archive; see `installed_copy_metadata.json`).
- Graphics: their Direct3D 9 renderer is their own port layer (OpenGL ES on Android; Vulkan/DXVK kept for
  developers only). Not AntiStatic's DXVK route.
- Build: Python tools, the Android NDK (arm64, API 29 or later), no Gradle. APK signing uses the owner's existing
  key and certificate, validated before packaging; they never generate a key.
- Their known limitations are listed honestly in the readme (a full career not tested, multiplayer unavailable,
  physical controllers not tested).

### Where the example conflicts with this project's rules

1. **Wrapper removal.** `tools/extract_steam_wrapper.py` decodes the game's executable wrapper: a header of XOR-chained
   words with signature `0xC0DEC0DF`, and an XTEA-CBC body. That is protection removal. Our rule forbids unpacking
   `protect.*` by hand, and `TMNTGame.exe` is in the same class (packed). We do not do this for TMNTGame.exe unless
   the owner changes the rule explicitly. The example's method does not reach the game code without it.
2. **Shipped derived data.** The example commits the canonical generated C, its headers, dispatch and reports, and
   bundles "eight prepared program images" in the APK. Our rules forbid committing or packaging anything derived from
   the game's files, and the APK may contain only code. So the example's layout cannot be copied as it stands. Only the
   method (the pipeline and the checks) can be taken: generation is done in CI, and only counts and hashes are kept.
3. **Original binaries are needed on the player's side.** Their build expects the owner's own copies at the paths in
   `config/modules.json`. The port here would follow the same rule: the translation runs in CI from the archive, and no
   game file leaves the CI job.

### What this project takes from the example now

- The runtime DLLs of the game archive (`msvcr71.dll`, `msvcp71.dll`, `MFC71.dll`) are extracted in CI with the executables.
  Their SHA-256 and size are recorded in `docs/installed/antistatic_modules.txt` (no content). The next step is to pin
  them in the build config and translate them with the game, as the example does with its runtime.
- Not taken: the wrapper removal (conflicts with the rules), committed generated C, and images in the APK.

### Core set with the Microsoft runtime DLLs (CI `46795421299`, counts only)

Modules in `tmnt_core`: TMNT.exe, base.dll, local.dll, and now MFC71.dll, msvcp71.dll, msvcr71.dll (pinned by SHA-256;
`docs/installed/antistatic_modules.txt`).

| measure | before (3 modules) | now (6 modules) |
|---|---|---|
| functions | 8241 | 22442 |
| C files compiled (gcc -c, no link) | 19 of 19 | 59 of 59 |
| runtime imports (distinct) | 685 | 593 |
| imports between modules | 3 | 773 |
| imports found by name in the toolkit's runtime (upper bound) | 190 | 545 |
| imports not found by name | 205 | 47 |
| undecodable runs (sites) | 1 | 42 |
| warnings (the translator stops the function if it runs) | 130 | 318 |

What the warnings are:
- 141 `exception handler goes on at ...: not translated`. The C++ exception funclets whose continuation the translator
  does not handle. This is the largest translator gap in this set. The toolkit's GUIDE calls the same message a
  translator limitation to fix in `codegen.py` with a self-test case.
- 128 `pop es`, 2 `push es`, 1 `push ss` and 2 `mov gs`: the `base.dll` data run (see above), and data inside
  `MFC71.dll`/`msvcr71.dll`.
- 16 `int 6` runs in msvcr71.dll, and port-I/O forms (`in`, `out`, `insd`, `outsb`) and `arpl`, `bound`, `les`: these are
  not valid in user-mode code. They are data decoded as code (for example, constants or tables in the code section).
  They need the same classification as the base.dll run: find the function that reaches them. Not done.
- 47 imports still have no name in the toolkit's runtime (DETECTIONAPI 13, GDI32 19, KERNEL32 6, USER32 3, others).

Status: the pipeline now covers the game's executables and the Microsoft runtime it imports, and the C compiles. It does
not yet link, and it has not run. The remaining blockers are unchanged in kind: the translator's exception-funclet gap
(141), the data-in-code runs (42), the runtime names (47), and the packed `TMNTGame.exe`, which is out of scope.

### TMNTGame.exe structure (CI, `docs/installed/tmnt_game_pe.json`, counts and names only)

- 7266304 bytes, i386 PE, image base `0x400000`, entry RVA `0x55d23f0` in section `rr02`.
- Sections: `rr01` virtual 82751488, raw 0, flags execute and write; `rr02` virtual 7237632, raw 7235072, execute and
  write; `.rsrc` 32768. A section that is executable and writable, with almost no raw data and a very large virtual
  size, is filled while the program runs. This is runtime unpacking.
- Import directory: 16 DLLs and 19 entries. The real import table is not in the header.
- The wrapper signature of the reference project (`0xC0DEC0DF`) does not occur. Its unwrapper does not apply here.

Consequence: the code of the game is not in the file. A static recovery needs the unpacking routine to run (emulating
it executes the executable, which README forbids) or a manual decode of the routine. The AntiStatic scope excludes
runtime-decrypted executables (GUIDE), so the method cannot take this file as it stands.

### Owner decision (recorded)

- The owner wrote "Все разрешаю ради рекомпиляции" (all allowed, for the recompilation). This is read as permission to
  emulate the unpacking of `TMNTGame.exe` in the CPU emulator (Unicorn), overriding the README rule against running the
  executable for this file only. `protect.*` is not touched by this step; if it is needed, the owner is asked first.
- The emulation runs in CI only (`tools/unpack_probe.py`). It writes counts, API names and addresses to
  `docs/installed/tmnt_game_unpack_probe.json`. The unpacked image is kept in the job's temporary folder and removed; it
  is never committed or published.

### Emulated unpacking of TMNTGame.exe: where it stops (CI, counts and names only)

Tool: `tools/unpack_probe.py` (Unicorn, x86-32). It models the thread environment the start-up code reads: `fs:` through a
GDT entry, a TEB with the exception list, stack limits and the PEB, and flat code and data segments. Windows calls are
stubs with a bump allocator.

- The start-up runs about 530 million instructions in one place (the entry page in section `rr02`). The first 5 million, by
  mnemonic: `add` 1.15 M, `mov` 0.65 M, `jne` 0.65 M, `adc` 0.46 M, `inc` 0.25 M, `jae` 0.22 M, `sub` 0.24 M, `jb` 0.32 M,
  `xor` 0.12 M, `shl`/`sar` 0.05 M each. No `cpuid`, `rdtsc`, `in`/`out`, or interrupt. No Windows call was made in this run.
- The loop then runs into an invalid write pointer (`add [eax], al` with `eax` about 0x3FD8735E, far outside the image) while
  `esi` is at the start of the unpack section. The state of the decoder does not match what the packer expects.
- Not yet known: the cause. Candidates: the packer reads a value the emulator does not supply (a Windows call that returns
  nothing here, or the file's own data), or an instruction behaves differently in the emulator. The next check is to
  compare the decoder's output with the packer's own checks, which needs a longer trace. Each step costs one CI run.
- Consequence: the image is not yet recovered. Continuing this way may reveal more protection layers.
