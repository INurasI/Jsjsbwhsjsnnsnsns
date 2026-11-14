# resources — Stage 5 Resource loader

**Status:** 5.0 header + index done (DarkArshyn BIG v37 + panzi BGEBF). Metadata-only.

TMNT `turtles.bf` variant unknown — parser reports `BfType {BigV37,BgeBf,BugVariant,Unknown}` + diagnostics, never invents names.

Next:
- 5.1: metadata 84-byte name table (printable ASCII → name, else hex diagnostic)
- 5.2: LZO envelope (POP) — after header proven, `sound.big/.fat` FAT reader (FAT size vs entry 16/24/32)
- 5.3: SAF FD path for Android (currently POSIX for host test)

See `docs/DARKARSHYN_STUDY.md §3` and `docs/RESEARCH_FINDINGS.md §4.1`.
