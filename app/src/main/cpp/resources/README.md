# resources — Stage 5 (BF reader, folder scanner)

**Status:** 5.0 + 5.1 + 5.2 + scanner implemented. JNI-wired.

## Modules

| File | Stage | Purpose |
|---|---|---|
| `bf_reader.h/.cpp` | 5.0/5.1 | BIG v37 + BGEBF parser, 84-byte metadata names, diagnostics |
| `folder_scanner.h/.cpp` | scanner | Detect TMNT PC files (EXE/Virtus/BF/BIG/FAT/Jade), PE MZ magic probe |

## BF reader

Parses `turtles.bf` per DarkArshyn BIG v37 spec:
- Magic `BIG\0`, version 37, index offset 68, w36=1
- 8-byte index entries (offset + id)
- 84-byte metadata records (rawSize at 0, name at +20)
- BGEBF variant (panzi) also supported
- BugVariant/encrypted → diagnostic, not parsed

`BfType {BigV37, BgeBf, BugVariant, Unknown}` — never invents names.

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

See `docs/DARKARSHYN_STUDY.md` and `docs/RESEARCH_FINDINGS.md`.
