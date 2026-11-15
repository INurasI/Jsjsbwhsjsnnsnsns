# PS2 version: initial input inspection

## Scope and evidence

The user supplied `Данные.zip` (1,840,769 compressed bytes). It was inspected outside the repository and is not included in Git. It contains only:

- `SLUS_215.95` — 8,516,404 bytes
- `SOUNDPS2.FAT` — 15,299 bytes
- `SYSTEM.CNF` — 58 bytes

The ZIP does **not** contain `SOUNDPS2.BIG` or the `DATA`, `MODULES`, and `VIDEO` directories. The ELF contains paths such as `cdrom0:\\MODULES\\` and `\\DATA\\TURTLES.BF;1`, which corroborates that those files are runtime inputs, not resources inside this ZIP.

## Verified executable header

`SLUS_215.95` is an ELF32 little-endian MIPS executable (`e_machine=8`), with entry address `0x00100008`. `SYSTEM.CNF` points to `cdrom0:\\SLUS_215.95;1`, version `1.01`, video mode `NTSC`. The application must never execute this PS2 ELF; its current use is static metadata inspection only.

## Observed SOUNDPS2.FAT record layout

The supplied FAT was parsed exactly to EOF as 398 variable-length records (15,299 bytes total). Each observed record is:

1. `u32` record's own byte offset in the FAT
2. `u32` data offset in `SOUNDPS2.BIG`
3. `u32` data length
4. `u32` reserved/unknown field (observed zero; not assigned semantics)
5. `u32` path length, including terminal NUL
6. path bytes

Offsets/ranges are consistent with adjacent entries in the supplied sample. The highest required byte in the corresponding BIG file is 369,298,465 (about 352 MiB), but the BIG was not supplied, so no payload access or audio decoding was validated.

The native reader added in `resources/ps2_fat_reader.*` validates bounds, record self-offsets, path termination and traversal; it lists metadata only and does not decode audio. Tests use synthetic tables and do not embed the user's game data.

## Next requirements for a real PS2 game port

1. Obtain the user's corresponding `SOUNDPS2.BIG` plus `DATA`, `MODULES`, and `VIDEO` trees through SAF or another user-authorized local source.
2. Inventory module/data formats and dependencies; identify one representative level asset and its actual decoder.
3. Implement PS2-to-Android replacement runtime systems incrementally; the MIPS PS2 executable cannot be launched as an Android native library.
4. Add real assets to runtime loading only after their format is verified. No PS2 gameplay/rendering has yet been implemented.
