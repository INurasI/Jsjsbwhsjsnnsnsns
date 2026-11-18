# Resource-code notes — active target: Windows PC

**Scope:** The Android port targets the Windows PC release; PS2 is out of scope. Existing PS2 readers/viewers listed below are legacy code and are not PC-port evidence or active milestones.

**Status:** Existing readers and scanners are implemented; their stated support is format-specific and is not proof of complete PC gameplay compatibility.

## Modules

| File | Stage | Purpose |
|---|---|---|
| `bf_reader.h/.cpp` | 5.0/5.1 | BIG v37 + BGEBF parser, 84-byte metadata names, diagnostics |
| `virtus_reader.h/.cpp` | 5.x | `data.virtus` probe-only reader — size, magic scan, signature candidates, RE diagnostics (layout unknown until real file) |
| `folder_scanner.h/.cpp` | scanner | Detect TMNT PC files (EXE/Virtus/BF/BIG/FAT/Jade), PE MZ magic probe |

## BF reader

Parses `turtles.bf` per DarkArshyn BIG v37 spec:
- Magic `BIG\0`, version 37, index offset 68, w36=1
- 8-byte index entries (offset + id)
- 84-byte metadata records (rawSize at 0, name at +20)
- BGEBF variant (panzi) also supported
- BugVariant/encrypted → diagnostic, not parsed

`BfType {BigV37, BgeBf, BugVariant, Unknown}` — never invents names.

## Virtus reader (data.virtus)

`data.virtus` is the real TMNT 2007 PC archive (Virtus engine container). No public
format spec exists — the layout must be reverse-engineered from the real file.
`VirtusReader` is a **probe-only** skeleton:

- `open(path)` — reads first 4KB + total size
- `probeHeader(header, diag)` — magic scan, known-signature candidates (PE MZ,
  BIG\0, ZLIB, Ubisoft RDA/FORGE, Jade, VIRTUS), header hex dump, file size
- Confidence marks on every probe (`verified` / `probable` / `unknown`)
- Never invents entries or names — only diagnostics; real parsing follows the RE
  of the actual file (user will supply a proper game download)

## Folder scanner

Scans a user-picked directory, classifies by extension:
- `.exe`/`.dll` → EXE (PE MZ magic probe)
- `data.virtus` / `.virtus` → Virtus engine data container (the real TMNT 2007 PC archive — no public format spec; decoding pending the user's actual file)
- `.bf` → BF archive (BIG v37 alternate)
- `.big` → sound data blob
- `.fat` → sound index
- `jade*` → Jade engine data

Lists name + size + kind only — never copies or embeds game files.

## JNI entry points

`nativeOnGameFolderPicked` (scanner report), `nativeOpenBfFromFolder` (scan → find .bf → parse), `nativeOpenSoundPair` (scan → find .big/.fat → parse).

## PS2 ISO / character resource path

The Android loader reads the user-selected ISO via its SAF file descriptor without copying it, then follows `TURTLES.BF` → LZO → FileEntry → GEO. For the known Black Gator keys it also resolves the model GAO's 33 bone references, reconstructs local bind transforms/parent links, validates them against the GEO inverse-bind matrices, and parses candidate ACT/EVE clips into memory. Per-expanded-vertex GEO bone IDs/weights are retained, and `Ps2CpuSkinner` can apply supplied skin matrices on CPU. `Ps2AnimationPoseEvaluator` is an experimental bridge that samples candidate 0x4010 quaternion / 0x0001 float3 tracks into local matrices under an explicit gizmo-to-bone/TRS assumption; it is host-tested against synthetic data and can be swept over original samples, but is not wired into Android playback. The static viewer now has an opt-in bind-skeleton line overlay for rig inspection. The parser remains sample-specific: the GLES draw path does not yet play animation, recover original textures/materials, or execute VU code.

See `docs/DARKARSHYN_STUDY.md`, `docs/RESEARCH_FINDINGS.md` and `docs/PS2_RESEARCH.md`.
