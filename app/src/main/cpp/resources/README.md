# Resource-code notes — active target: Windows PC

**Scope:** The Android port targets the Windows PC release; PS2 is out of scope. Existing PS2 readers/viewers listed below are legacy code and are not PC-port evidence or active milestones.

**Status:** Existing readers and scanners are implemented; their stated support is format-specific and is not proof of complete PC gameplay compatibility.

## Modules

| File | Stage | Purpose |
|---|---|---|
| `bf_reader.h/.cpp` | 5.0/5.1 | BIG v37 + BGEBF parser, 84-byte metadata names, diagnostics |
| `virtus_reader.h/.cpp` | 5.x | `data.virtus` probe-only reader — size, magic scan, signature candidates, RE diagnostics (layout unknown until real file) |
| `folder_scanner.h/.cpp` | scanner | Detect TMNT PC files (EXE/Virtus/BF/BIG/FAT/Jade), PE MZ magic probe |
| `tmnt_big42_reader.h/.cpp` | PC bootstrap | Bounded BIG v42 candidate index: one descriptor, 8-byte listing records, 0x7c metadata records, folder chains, size-prefix validation and capped resource prefixes |
| `tmnt_pc_world_reader.h/.cpp` | isolated hypothesis/test only | Candidate cross-game `.wow` v3 header parser; not used by the PC archive UI/runtime because stored BIG payloads must first be decoded and the layout is unconfirmed for TMNT |
| `tmnt_pc_resource_decoder.h/.cpp` | PC resource decoder | Bounded 128 KiB block envelope and LZO1X decoding, validated against 1,702 original PC `.bin` resources; opaque stored tails are preserved |
| `tmnt_pc_file_entry_reader.h/.cpp` | PC resource reader | Bounds-checked 12-byte FileEntry framing in decoded PC resource streams; returns offsets/types without copying payload data |
| `tmnt_pc_geometry_reader.h/.cpp` | PC geometry preview | Parses the observed unskinned/uncolored payload type 1, revision 13 triangle subset; retains expanded UVs and raw ordered group ranges/slots |
| `tmnt_pc_scene_reader.h/.cpp` | PC static-geometry preview | Resolves unique version-13 GAO geometry candidates and finite affine placements; supported local type-4 packs provide provisional group keys and bounded local indexed-texture data; raw index/palette buffers are retained under an 8 MiB cap but not rendered |
| `tmnt_pc_material_reader.h/.cpp` | Bounded PC material-reference candidates | Recognizes narrow type-4/type-5/60-byte structural subsets and exposes observed reference words only; does not decode images or render materials |
| `tmnt_pc_indexed_texture_reader.h/.cpp` | Bounded PC indexed-texture subset | Validates exact 60-byte header + mip-index extent and a linked 1,028-byte palette candidate; retains palette bytes raw and does not decide channel order or render |

## BF reader

Parses `turtles.bf` per DarkArshyn BIG v37 spec:
- Magic `BIG\0`, version 37, index offset 68, w36=1
- 8-byte index entries (offset + id)
- 84-byte metadata records (rawSize at 0, name at +20)
- BGEBF variant (panzi) also supported
- BugVariant/encrypted → diagnostic, not parsed

`BfType {BigV37, BgeBf, BugVariant, Unknown}` — never invents names.

## Windows PC BIG v42 candidate index

`TmntBig42Reader` is a separate PC-target path for the observed `turtles.bf` header.
A public Jade-family QuickBMS script explicitly lists TMNT and the `0x2a` variant,
with 0x54-byte base file records extended by 0x28 bytes; this supplies a testable
candidate layout, not proof for this exact retail archive:
https://github.com/RetingencyPlan/le_quickbms_script_compendium/blob/master/sally_bf.bms

The reader validates repeated counts, the single-index descriptor, calculated
listing/file/folder table ranges and directory parent chains before listing up to
4,096 records. It reads only 4-byte resource-size prefixes for bounds checks.

The newest user report lists all 1,855 candidate entries and validates all 1,855
resource ranges; sample names and 0x800-aligned offsets are plausible, which is
strong evidence the index interpretation matches this archive, though keep it
labeled a candidate until the user confirms the current build's fresh report.

The index-only JNI report does not inspect payload prefixes as world headers.
The indexed name (including `_wow`) is not proof of an on-disk structure, and
BIG entries expose stored block envelopes until a bounded resource decoder has
run. The older cross-game `.wow` v3 header hypothesis (JadeView documents it for
BGE PC) failed to establish TMNT compatibility and remains isolated from runtime:
https://github.com/karozero/jadeview . Geometry, textures, and world semantics
remain unsupported by this index browser. A selected `.bin` can now be block-decoded
in memory and passed to the separate conservative static-geometry preview reader;
that preview is not a world loader or a playable port.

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
