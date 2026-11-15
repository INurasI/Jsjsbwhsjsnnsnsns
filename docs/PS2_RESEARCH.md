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
- Community reverse-engineering notes identify `TURTLES.BF` as a TMNT 2007 archive ([format discussion](https://zenhax.com/viewtopic.php?t=2454)). A public QuickBMS script specifies the PS2 layout: `BIG\\0`, an entry count at byte 8, offset records beginning at `0x44`, and 124-byte name records beginning at `0x182670`; each resource size is the next offset minus its start ([script mirror](https://github.com/anderlli0053/quickbms_scripts/blob/Main/1/tmnt_2007.bms)). This documents extraction metadata, not the game's runtime or an Android engine.

## Implemented in this iteration

`resources/ps2_iso_reader.*` reads a user-selected ISO directly through its open file descriptor. It checks the ISO9660 primary volume descriptor, walks directories within bounded limits, and reports `SYSTEM.CNF`, the SLUS executable, `TURTLES.BF`, `DATA`/`MODULES`/`VIDEO`, and the PS2 sound files. It reads only the small `SYSTEM.CNF`, the small `SOUNDPS2.FAT` index, BF header/index metadata, and a 16-byte prefix from each indexed BF block inside the ISO. A range-based reader lets the BF/FAT parsers use an extent in the ISO without extracting it. It parses the documented PS2 `TURTLES.BF` offset/name tables and reports the full bounded index (up to 2,500 entries): each relative offset, byte size, plausible path-like name, first 16 bytes, the first little-endian word, whether that word plus four equals the indexed size, and the 32-byte metadata hash. The user's sample showed this length relation on the first 64 entries; the app reports it as an observation, not a proven codec or resource format. It reads only 16 bytes per BF entry and does not extract block contents. It checks FAT offsets against the `SOUNDPS2.BIG` length and shows up to 24 audio index paths. It never reads the hundreds-of-megabytes sound or BF payload blocks. It does not copy the 4 GB image or extract assets. It currently requires a standard 2048-byte-sector ISO9660 image; raw 2352-byte BIN images, Joliet names, and multi-extent file reconstruction are not implemented.

The user supplied an on-device report for their image: 4,677,795,840 bytes, 2,284,080 sectors, 7 directories, 58 file records; it contains `DATA/TURTLES.BF;1` (323,915,776 bytes), `SOUNDPS2.FAT;1` (15,299 bytes), `SOUNDPS2.BIG;1` (369,298,465 bytes), `MODULES`, and `VIDEO`. The sound index parses as 398 entries and exactly fits the BIG payload ranges. The old v37 BF probe saw `BIG\\0` but was the wrong variant; the QuickBMS script gives the PS2-specific layout now implemented. The user's latest phone report shows 1,847 BF entries and the first little-endian word plus four equals the indexed byte size for all 1,847 blocks. Each block begins with `FC` and its size-minus-four value; this relation is verified for this image but still does not identify the codec. The name fields are usually empty or implausible as paths; 32-byte metadata hashes often contain ASCII hex after a short binary prefix. Some payloads contain `MAGMA` at offsets 4–7 and the final record includes `Wii_`, but these are only observed signatures and do not establish a usable PS2 model/texture decoder. The parser enumerates all entries and exposes that metadata; automated tests use synthetic ISO/BF/FAT fixtures. SAF providers that expose a non-seekable pipe instead of a file descriptor may not support random-access ISO scanning.

## What remains before a playable native port

Reading a disc directory is only file access. Android cannot run the PS2 MIPS ELF as an ARM64 app. A genuine no-emulator port still needs verified parsers/decoders for game assets, scene and animation interpretation, replacement gameplay/rendering/audio systems, and repeated checks against the user's own image. No original PS2 gameplay is implemented by this ISO reader; the existing playable screen is still a synthetic prototype.
