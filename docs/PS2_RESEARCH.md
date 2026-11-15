# PS2 version: ISO and asset-format research

## What is verified from the user's earlier archive

The provided `Данные.zip` (1,840,769 compressed bytes) contained only:

- `SLUS_215.95` — 8,516,404 bytes
- `SOUNDPS2.FAT` — 15,299 bytes
- `SYSTEM.CNF` — 58 bytes

It did not contain `SOUNDPS2.BIG` or the `DATA`, `MODULES`, and `VIDEO` directories. `SLUS_215.95` is ELF32 little-endian MIPS (`e_machine=8`, entry `0x00100008`). `SYSTEM.CNF` points at `cdrom0:\\SLUS_215.95;1`, version `1.01`, NTSC. The PS2 executable is inspected as data only and is never launched by Android.

The `SOUNDPS2.FAT` sample parses to EOF as 398 variable-length records in 15,299 bytes. Its observed record layout is five little-endian u32 fields (record self-offset, BIG payload offset, payload bytes, unknown/reserved value, path length including NUL), followed by the NUL-terminated path. The largest referenced payload end is 369,298,465 bytes. No audio payload was available for decoding tests.

## Online technical findings

- Open PS2 Loader's ISO9660 reader probes the primary volume descriptor at logical sector 16 and uses the root directory record from it; its USB documentation describes supported game images as ISO9660 images. The Android reader follows that filesystem path rather than unpacking an image ([reader implementation](https://github.com/ps2homebrew/Open-PS2-Loader/blob/master/modules/isofs/isofs.c), [USB ISO notes](https://github.com/ps2homebrew/Open-PS2-Loader/wiki/usb-mode)).
- Community reverse-engineering notes identify `TURTLES.BF` as a TMNT 2007 archive and link a QuickBMS script for its archive format. That is an extraction-format clue, not game source code or a ready Android engine ([format discussion](https://zenhax.com/viewtopic.php?t=2454)).

## Implemented in this iteration

`resources/ps2_iso_reader.*` reads a user-selected ISO directly through its open file descriptor. It checks the ISO9660 primary volume descriptor, walks directories within bounded limits, looks for `SYSTEM.CNF`, the SLUS executable, `TURTLES.BF`, and `DATA`/`MODULES`/`VIDEO` and PS2 sound files, then reports the `BOOT2` and `VER` lines from the small `SYSTEM.CNF`. It does not copy the 4 GB image, extract assets, or read large payloads. It currently requires a standard 2048-byte-sector ISO9660 image; raw 2352-byte BIN images, Joliet names, and multi-extent file reconstruction are not implemented.

Tests use a synthetic ISO fixture; the user's full-size image has not yet been supplied to the app or validated. SAF providers that expose a non-seekable pipe instead of a file descriptor may not support random-access ISO scanning.

## What remains before a playable native port

Reading a disc directory is only file access. Android cannot run the PS2 MIPS ELF as an ARM64 app. A genuine no-emulator port still needs verified parsers/decoders for game assets, scene and animation interpretation, replacement gameplay/rendering/audio systems, and repeated checks against the user's own image. No original PS2 gameplay is implemented by this ISO reader; the existing playable screen is still a synthetic prototype.
