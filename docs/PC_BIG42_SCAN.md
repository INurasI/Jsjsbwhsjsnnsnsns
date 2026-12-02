# Read-only PC BIG v42 archive probe

This is the historical bounded signature/metadata probe: it reads index metadata, payload prefixes and selected MGB/MFT content in memory; it does not decompress resources or execute game code. A separate PC-only LZO/FileEntry decoder was later validated against the original archive. See [PC resource decoding](PC_RESOURCE_DECODING.md) for its scope, limits and corpus results; neither workflow writes proprietary payloads.

## Index validation

- Archive bytes: 757573632
- Version: 42
- Entries listed: 1855 / 1855
- Complete index: yes
- Valid payload ranges: 1855
- Recorded sizes matching block prefixes: 1855
- Sum of stored payload lengths (not archive footprint): 714179332
- Largest stored payload: 10031100 bytes
- Prefix/range read errors: 0

## File extension counts

| Extension | Entries |
|---|---:|
|.bin|1709|
|.grs|1|
|.ico|1|
|.mft|40|
|.mgb|104|

- `.mgb` entries with `MAGM` prefix: 104/104
- `.mgb` entries with five-byte `MAGMA` prefix: 104/104
- `.mft` entries with `Magma Font` signature: 40/40

## MGB observed preamble (not a complete format decoder)

A Far Cry 2 Magma UI note shares the five-byte `MAGMA` magic and sentinel at +5, but describes a different build/version and a type-table count at +14. For TMNT, this probe correlates byte +14 with the internal-name length, bytes +15/+16 with zeros, locates the name by matching the locale-stripped archive basename, and checks the two following little-endian 16-bit values as dimensions. This is only a corpus-validated preamble hypothesis, not a full MGB decoder. [Reference](https://github.com/jbebe/farcry-sdk/blob/8cc0d69850aa8506c35e4cbe35236ae16a8892f8/docs/docs/file-formats/mgb.md).

- MGB entries with 128-byte prefixes read: 104/104
- Sentinel bytes `CD 00 00 AB` at +5: 104
- LE32 values at +9:
  - 0x16: 104
- Byte values at +13:
  - 0x0: 104
- Byte values at +14 (candidate internal-name lengths):
  - 4: 8
  - 5: 8
  - 6: 48
  - 8: 24
  - 10: 8
  - 14: 8
- Entries with zero bytes at +15, +16 and +17: 104
- Embedded name text matching locale-stripped archive basenames: 104
- Byte +14 equaling matched name length: 104
- Matched name offsets:
  - +18: 104
- Bounded name/dimension preambles parsed: 104
- Dimensions in range 1..4096 on both axes: 104
- Dimension pairs:
  - 640x360: 64
  - 640x480: 40
  - ROOT/ENG_EU_H_Tutorial_400.mgb: name=`H_Tutorial_400` at +18, 640x480, byte +14 matches name length
  - ROOT/FRE_EU_H_Tutorial_400.mgb: name=`H_Tutorial_400` at +18, 640x480, byte +14 matches name length
  - ROOT/SPA_EU_H_Tutorial_400.mgb: name=`H_Tutorial_400` at +18, 640x480, byte +14 matches name length
  - ROOT/ITA_H_Tutorial_400.mgb: name=`H_Tutorial_400` at +18, 640x480, byte +14 matches name length
  - ROOT/GER_H_Tutorial_400.mgb: name=`H_Tutorial_400` at +18, 640x480, byte +14 matches name length
  - ROOT/ENG_H_Tutorial_400.mgb: name=`H_Tutorial_400` at +18, 640x480, byte +14 matches name length
  - ROOT/FRE_H_Tutorial_400.mgb: name=`H_Tutorial_400` at +18, 640x480, byte +14 matches name length
  - ROOT/SPA_H_Tutorial_400.mgb: name=`H_Tutorial_400` at +18, 640x480, byte +14 matches name length
  - ROOT/ENG_EU_TRC_PC.mgb: name=`TRC_PC` at +18, 640x480, byte +14 matches name length
  - ROOT/FRE_EU_TRC_PC.mgb: name=`TRC_PC` at +18, 640x480, byte +14 matches name length
  - ROOT/SPA_EU_TRC_PC.mgb: name=`TRC_PC` at +18, 640x480, byte +14 matches name length
  - ROOT/ITA_TRC_PC.mgb: name=`TRC_PC` at +18, 640x480, byte +14 matches name length
  - ROOT/GER_TRC_PC.mgb: name=`TRC_PC` at +18, 640x480, byte +14 matches name length
  - ROOT/ENG_TRC_PC.mgb: name=`TRC_PC` at +18, 640x480, byte +14 matches name length
  - ROOT/FRE_TRC_PC.mgb: name=`TRC_PC` at +18, 640x480, byte +14 matches name length
  - ROOT/SPA_TRC_PC.mgb: name=`TRC_PC` at +18, 640x480, byte +14 matches name length
  - ROOT/ENG_EU__Pause.mgb: name=`_Pause` at +18, 640x360, byte +14 matches name length
  - ROOT/FRE_EU__Pause.mgb: name=`_Pause` at +18, 640x360, byte +14 matches name length
  - ROOT/SPA_EU__Pause.mgb: name=`_Pause` at +18, 640x360, byte +14 matches name length
  - ROOT/ITA__Pause.mgb: name=`_Pause` at +18, 640x360, byte +14 matches name length
  - ROOT/GER__Pause.mgb: name=`_Pause` at +18, 640x360, byte +14 matches name length
  - ROOT/ENG__Pause.mgb: name=`_Pause` at +18, 640x360, byte +14 matches name length
  - ROOT/FRE__Pause.mgb: name=`_Pause` at +18, 640x360, byte +14 matches name length
  - ROOT/SPA__Pause.mgb: name=`_Pause` at +18, 640x360, byte +14 matches name length
- MGB payload-size counts:
  - 4092 bytes: 16
  - 6140 bytes: 15
  - 8188 bytes: 9
  - 20476 bytes: 8
  - 24572 bytes: 8
  - 30716 bytes: 3
  - 32764 bytes: 5
  - 38908 bytes: 1
  - 40956 bytes: 7
  - 102396 bytes: 8
  - 106492 bytes: 8
  - 124924 bytes: 8
  - 133116 bytes: 8

The scan found embedded asset-path runs (`.mft`, `.mgb`, `.tga`); every detected run has an immediately preceding LE32 equal to its ASCII byte length. It also finds candidate UTF-16LE UI text, many runs of which have a preceding 32-bit value matching their code-unit count. These are strong length-prefix observations, not a complete record grammar: record boundaries, pointer semantics, compression, and the complete MGB layout remain unknown. The heuristics are not used by the runtime reader.

- Complete MGB payloads scanned in memory for ASCII path-like strings (not written/decompressed): 104
  - .mft: 80 strings
    - ROOT/ENG_EU__Credits.mgb: \Fonts\Huge_03.mft
    - ROOT/ENG_EU__Credits.mgb: \Fonts\TMNT_Narrow_24.mft
    - ROOT/ENG_EU__Credits.mgb: \Fonts\TMNT_Narrow_Russian.mft
    - ROOT/ENG_EU__Credits.mgb: \Fonts\TurtleScratch_Polish.mft
    - ROOT/ENG_EU__Credits.mgb: \Fonts\TurtleScratch_Russian.mft
    - ROOT/FRE_EU__Credits.mgb: \Fonts\Huge_03.mft
    - ROOT/FRE_EU__Credits.mgb: \Fonts\TMNT_Narrow_24.mft
    - ROOT/FRE_EU__Credits.mgb: \Fonts\TMNT_Narrow_Russian.mft
  - .mgb: 6568 strings
    - ROOT/ENG_EU_H_Tutorial_400.mgb: \F_Big.mgb
    - ROOT/ENG_EU_H_Tutorial_400.mgb: \H_Main.mgb
    - ROOT/ENG_EU_H_Tutorial_400.mgb: \H_Main.mgb
    - ROOT/ENG_EU_H_Tutorial_400.mgb: \H_Main.mgb
    - ROOT/ENG_EU_H_Tutorial_400.mgb: \H_Main.mgb
    - ROOT/ENG_EU_H_Tutorial_400.mgb: \H_Main.mgb
    - ROOT/ENG_EU_H_Tutorial_400.mgb: \H_Main.mgb
    - ROOT/ENG_EU_H_Tutorial_400.mgb: \H_Main.mgb
  - .tga: 2512 strings
    - ROOT/ENG_EU_H_Tutorial_400.mgb: ..\ManagedData\ROOT\EngineDatas\01 Texture Bank\Menu\Tutorials\Tut_Cornering.tga
    - ROOT/FRE_EU_H_Tutorial_400.mgb: ..\ManagedData\ROOT\EngineDatas\01 Texture Bank\Menu\Tutorials\Tut_Cornering.tga
    - ROOT/SPA_EU_H_Tutorial_400.mgb: ..\ManagedData\ROOT\EngineDatas\01 Texture Bank\Menu\Tutorials\Tut_Cornering.tga
    - ROOT/ITA_H_Tutorial_400.mgb: ..\ManagedData\ROOT\EngineDatas\01 Texture Bank\Menu\Tutorials\Tut_Cornering.tga
    - ROOT/GER_H_Tutorial_400.mgb: ..\ManagedData\ROOT\EngineDatas\01 Texture Bank\Menu\Tutorials\Tut_Cornering.tga
    - ROOT/ENG_H_Tutorial_400.mgb: ..\ManagedData\ROOT\EngineDatas\01 Texture Bank\Menu\Tutorials\Tut_Cornering.tga
    - ROOT/FRE_H_Tutorial_400.mgb: ..\ManagedData\ROOT\EngineDatas\01 Texture Bank\Menu\Tutorials\Tut_Cornering.tga
    - ROOT/SPA_H_Tutorial_400.mgb: ..\ManagedData\ROOT\EngineDatas\01 Texture Bank\Menu\Tutorials\Tut_Cornering.tga
- Path runs with immediately preceding LE32 equal to ASCII byte length:
  - .mft: 80/80
    - preceding 0x12: 16
    - preceding 0x19: 16
    - preceding 0x1e: 16
    - preceding 0x1f: 16
    - preceding 0x20: 16
    - byte immediately after run: 0x0=64 0x3=16
    - run start offsets modulo four: 0=40 2=40
    - byte before length prefix: 0x6e=32 0x33=16 0x34=16 0x68=16
    - LE32 beginning at path end: 0x0=64 0x3=16
  - .mgb: 6568/6568
    - preceding 0xa: 4624
    - preceding 0xb: 1840
    - preceding 0xd: 104
    - byte immediately after run: 0x0=3416 0x1=3152
    - run start offsets modulo four: 0=1378 1=1962 2=1430 3=1798
    - byte before length prefix: 0x0=2952 0xf1=984 0xc3=792 0x78=336 0x25=296 0x74=200
    - LE32 beginning at path end: 0x0=1896 0x8000000=720 0x1000000=320 0x1dfbcb01=264 0x3cc70d01=264 0x101=160
  - .tga: 2512/2512
    - preceding 0x4d: 376
    - preceding 0x4e: 224
    - preceding 0x51: 216
    - preceding 0x50: 192
    - preceding 0x4a: 152
    - byte immediately after run: 0x0=2512
    - run start offsets modulo four: 0=672 1=600 2=696 3=544
    - byte before length prefix: 0x66=56 0xd6=48 0x38=40 0x43=40 0x5c=40 0xd1=40
    - LE32 beginning at path end: 0x0=2512
- Basename correlations for embedded resource references (locale prefixes stripped):
  - .mft: 5/5 distinct names matched; 80 occurrences
  - .mgb: 4/4 distinct names matched; 6568 occurrences
  - .tga: 0/294 distinct names matched; 0 occurrences
  - huge_03.mft (16 occurrences) -> ROOT/ENG_EU_Huge_03.mft ROOT/FRE_EU_Huge_03.mft ROOT/SPA_EU_Huge_03.mft ROOT/ITA_Huge_03.mft ROOT/GER_Huge_03.mft ROOT/ENG_Huge_03.mft ROOT/FRE_Huge_03.mft ROOT/SPA_Huge_03.mft
  - tmnt_narrow_24.mft (16 occurrences) -> ROOT/ENG_EU_TMNT_Narrow_24.mft ROOT/FRE_EU_TMNT_Narrow_24.mft ROOT/SPA_EU_TMNT_Narrow_24.mft ROOT/ITA_TMNT_Narrow_24.mft ROOT/GER_TMNT_Narrow_24.mft ROOT/ENG_TMNT_Narrow_24.mft ROOT/FRE_TMNT_Narrow_24.mft ROOT/SPA_TMNT_Narrow_24.mft
  - tmnt_narrow_russian.mft (16 occurrences) -> ROOT/ENG_EU_TMNT_Narrow_Russian.mft ROOT/FRE_EU_TMNT_Narrow_Russian.mft ROOT/SPA_EU_TMNT_Narrow_Russian.mft ROOT/ITA_TMNT_Narrow_Russian.mft ROOT/GER_TMNT_Narrow_Russian.mft ROOT/ENG_TMNT_Narrow_Russian.mft ROOT/FRE_TMNT_Narrow_Russian.mft ROOT/SPA_TMNT_Narrow_Russian.mft
  - turtlescratch_polish.mft (16 occurrences) -> ROOT/ENG_EU_TurtleScratch_Polish.mft ROOT/FRE_EU_TurtleScratch_Polish.mft ROOT/SPA_EU_TurtleScratch_Polish.mft ROOT/ITA_TurtleScratch_Polish.mft ROOT/GER_TurtleScratch_Polish.mft ROOT/ENG_TurtleScratch_Polish.mft ROOT/FRE_TurtleScratch_Polish.mft ROOT/SPA_TurtleScratch_Polish.mft
  - turtlescratch_russian.mft (16 occurrences) -> ROOT/ENG_EU_TurtleScratch_Russian.mft ROOT/FRE_EU_TurtleScratch_Russian.mft ROOT/SPA_EU_TurtleScratch_Russian.mft ROOT/ITA_TurtleScratch_Russian.mft ROOT/GER_TurtleScratch_Russian.mft ROOT/ENG_TurtleScratch_Russian.mft ROOT/FRE_TurtleScratch_Russian.mft ROOT/SPA_TurtleScratch_Russian.mft
  - f_big.mgb (4624 occurrences) -> ROOT/ENG_EU_F_Big.mgb ROOT/FRE_EU_F_Big.mgb ROOT/SPA_EU_F_Big.mgb ROOT/ITA_F_Big.mgb ROOT/GER_F_Big.mgb ROOT/ENG_F_Big.mgb ROOT/FRE_F_Big.mgb ROOT/SPA_F_Big.mgb
  - h_boss.mgb (48 occurrences) -> ROOT/ENG_EU_H_Boss.mgb ROOT/FRE_EU_H_Boss.mgb ROOT/SPA_EU_H_Boss.mgb ROOT/ITA_H_Boss.mgb ROOT/GER_H_Boss.mgb ROOT/ENG_H_Boss.mgb ROOT/FRE_H_Boss.mgb ROOT/SPA_H_Boss.mgb
  - h_main.mgb (1792 occurrences) -> ROOT/ENG_EU_H_Main.mgb ROOT/FRE_EU_H_Main.mgb ROOT/SPA_EU_H_Main.mgb ROOT/ITA_H_Main.mgb ROOT/GER_H_Main.mgb ROOT/ENG_H_Main.mgb ROOT/FRE_H_Main.mgb ROOT/SPA_H_Main.mgb
  - h_messag.mgb (104 occurrences) -> ROOT/ENG_EU_H_Messag.mgb ROOT/FRE_EU_H_Messag.mgb ROOT/SPA_EU_H_Messag.mgb ROOT/ITA_H_Messag.mgb ROOT/GER_H_Messag.mgb ROOT/ENG_H_Messag.mgb ROOT/FRE_H_Messag.mgb ROOT/SPA_H_Messag.mgb
  - Matching is basename-only; it suggests a relation but does not prove a loader reference or resolve ambiguity.
- Per-MGB basename-only MGB/MFT reference groups: 80 source files
- Collapsed MGB source groups with identical basename/count signatures across variants: 10/10
  - _credits (8 variants; consistent) -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - _hud (8 variants; consistent) -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - _menus (8 variants; consistent) -> f_big.mgb(230)
  - _pause (8 variants; consistent) -> f_big.mgb(19)
  - f_big (8 variants; consistent) -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - h_boss (8 variants; consistent) -> f_big.mgb(22)
  - h_main (8 variants; consistent) -> f_big.mgb(37)
  - h_messag (8 variants; consistent) -> f_big.mgb(196) h_main.mgb(124)
  - h_tutorial (8 variants; consistent) -> f_big.mgb(68) h_main.mgb(72)
  - h_tutorial_400 (8 variants; consistent) -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/ENG_EU_F_Big.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/ENG_EU_H_Boss.mgb -> f_big.mgb(22)
  - ROOT/ENG_EU_H_Main.mgb -> f_big.mgb(37)
  - ROOT/ENG_EU_H_Messag.mgb -> f_big.mgb(196) h_main.mgb(124)
  - ROOT/ENG_EU_H_Tutorial.mgb -> f_big.mgb(68) h_main.mgb(72)
  - ROOT/ENG_EU_H_Tutorial_400.mgb -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/ENG_EU__Credits.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/ENG_EU__HUD.mgb -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - ROOT/ENG_EU__Menus.mgb -> f_big.mgb(230)
  - ROOT/ENG_EU__Pause.mgb -> f_big.mgb(19)
  - ROOT/ENG_F_Big.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/ENG_H_Boss.mgb -> f_big.mgb(22)
  - ROOT/ENG_H_Main.mgb -> f_big.mgb(37)
  - ROOT/ENG_H_Messag.mgb -> f_big.mgb(196) h_main.mgb(124)
  - ROOT/ENG_H_Tutorial.mgb -> f_big.mgb(68) h_main.mgb(72)
  - ROOT/ENG_H_Tutorial_400.mgb -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/ENG__Credits.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/ENG__HUD.mgb -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - ROOT/ENG__Menus.mgb -> f_big.mgb(230)
  - ROOT/ENG__Pause.mgb -> f_big.mgb(19)
  - ROOT/FRE_EU_F_Big.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/FRE_EU_H_Boss.mgb -> f_big.mgb(22)
  - ROOT/FRE_EU_H_Main.mgb -> f_big.mgb(37)
  - ROOT/FRE_EU_H_Messag.mgb -> f_big.mgb(196) h_main.mgb(124)
  - ROOT/FRE_EU_H_Tutorial.mgb -> f_big.mgb(68) h_main.mgb(72)
  - ROOT/FRE_EU_H_Tutorial_400.mgb -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/FRE_EU__Credits.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/FRE_EU__HUD.mgb -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - ROOT/FRE_EU__Menus.mgb -> f_big.mgb(230)
  - ROOT/FRE_EU__Pause.mgb -> f_big.mgb(19)
  - ROOT/FRE_F_Big.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/FRE_H_Boss.mgb -> f_big.mgb(22)
  - ROOT/FRE_H_Main.mgb -> f_big.mgb(37)
  - ROOT/FRE_H_Messag.mgb -> f_big.mgb(196) h_main.mgb(124)
  - ROOT/FRE_H_Tutorial.mgb -> f_big.mgb(68) h_main.mgb(72)
  - ROOT/FRE_H_Tutorial_400.mgb -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/FRE__Credits.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/FRE__HUD.mgb -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - ROOT/FRE__Menus.mgb -> f_big.mgb(230)
  - ROOT/FRE__Pause.mgb -> f_big.mgb(19)
  - ROOT/GER_F_Big.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/GER_H_Boss.mgb -> f_big.mgb(22)
  - ROOT/GER_H_Main.mgb -> f_big.mgb(37)
  - ROOT/GER_H_Messag.mgb -> f_big.mgb(196) h_main.mgb(124)
  - ROOT/GER_H_Tutorial.mgb -> f_big.mgb(68) h_main.mgb(72)
  - ROOT/GER_H_Tutorial_400.mgb -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/GER__Credits.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/GER__HUD.mgb -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - ROOT/GER__Menus.mgb -> f_big.mgb(230)
  - ROOT/GER__Pause.mgb -> f_big.mgb(19)
  - ROOT/ITA_F_Big.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/ITA_H_Boss.mgb -> f_big.mgb(22)
  - ROOT/ITA_H_Main.mgb -> f_big.mgb(37)
  - ROOT/ITA_H_Messag.mgb -> f_big.mgb(196) h_main.mgb(124)
  - ROOT/ITA_H_Tutorial.mgb -> f_big.mgb(68) h_main.mgb(72)
  - ROOT/ITA_H_Tutorial_400.mgb -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/ITA__Credits.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/ITA__HUD.mgb -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - ROOT/ITA__Menus.mgb -> f_big.mgb(230)
  - ROOT/ITA__Pause.mgb -> f_big.mgb(19)
  - ROOT/SPA_EU_F_Big.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/SPA_EU_H_Boss.mgb -> f_big.mgb(22)
  - ROOT/SPA_EU_H_Main.mgb -> f_big.mgb(37)
  - ROOT/SPA_EU_H_Messag.mgb -> f_big.mgb(196) h_main.mgb(124)
  - ROOT/SPA_EU_H_Tutorial.mgb -> f_big.mgb(68) h_main.mgb(72)
  - ROOT/SPA_EU_H_Tutorial_400.mgb -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/SPA_EU__Credits.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/SPA_EU__HUD.mgb -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - ROOT/SPA_EU__Menus.mgb -> f_big.mgb(230)
  - ROOT/SPA_EU__Pause.mgb -> f_big.mgb(19)
  - ROOT/SPA_F_Big.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/SPA_H_Boss.mgb -> f_big.mgb(22)
  - ROOT/SPA_H_Main.mgb -> f_big.mgb(37)
  - ROOT/SPA_H_Messag.mgb -> f_big.mgb(196) h_main.mgb(124)
  - ROOT/SPA_H_Tutorial.mgb -> f_big.mgb(68) h_main.mgb(72)
  - ROOT/SPA_H_Tutorial_400.mgb -> f_big.mgb(3) h_main.mgb(8)
  - ROOT/SPA__Credits.mgb -> huge_03.mft(1) tmnt_narrow_24.mft(1) tmnt_narrow_russian.mft(1) turtlescratch_polish.mft(1) turtlescratch_russian.mft(1)
  - ROOT/SPA__HUD.mgb -> f_big.mgb(3) h_boss.mgb(6) h_main.mgb(20) h_messag.mgb(13)
  - ROOT/SPA__Menus.mgb -> f_big.mgb(230)
  - ROOT/SPA__Pause.mgb -> f_big.mgb(19)
- Printable UTF-16LE string runs (heuristic candidates): 8115
- Runs with a preceding 32-bit length matching a tested UTF-16 rule: 1991
- Prefix length interpretations:
  - UTF-16 code-unit count: 1982
  - byte count plus UTF-16 terminator: 8
  - code-unit count plus terminator: 1
- MGB files with at least one length-prefixed text run: 69
  - ROOT/ENG_Common.mgb: 80 runs
  - ROOT/ENG_EU_Common.mgb: 84 runs
  - ROOT/ENG_EU_F_Big.mgb: 52 runs
  - ROOT/ENG_EU_H_Messag.mgb: 22 runs
  - ROOT/ENG_EU_H_Tutorial.mgb: 14 runs
  - ROOT/ENG_EU_H_Tutorial_400.mgb: 1 runs
  - ROOT/ENG_EU_TRC_PC.mgb: 15 runs
  - ROOT/ENG_EU__Credits.mgb: 4 runs
  - ROOT/ENG_EU__Menus.mgb: 63 runs
  - ROOT/ENG_EU__Pause.mgb: 4 runs
  - ROOT/ENG_F_Big.mgb: 52 runs
  - ROOT/ENG_H_Messag.mgb: 21 runs
  - ROOT/ENG_H_Tutorial.mgb: 14 runs
  - ROOT/ENG_H_Tutorial_400.mgb: 1 runs
  - ROOT/ENG_TRC_PC.mgb: 15 runs
  - ROOT/ENG__Credits.mgb: 4 runs
  - ROOT/ENG__Menus.mgb: 62 runs
  - ROOT/ENG__Pause.mgb: 5 runs
  - ROOT/FRE_Common.mgb: 73 runs
  - ROOT/FRE_EU_Common.mgb: 73 runs
  - ROOT/FRE_EU_F_Big.mgb: 59 runs
  - ROOT/FRE_EU_H_Messag.mgb: 27 runs
  - ROOT/FRE_EU_H_Tutorial.mgb: 18 runs
  - ROOT/FRE_EU_H_Tutorial_400.mgb: 1 runs
  - ROOT/FRE_EU_TRC_PC.mgb: 21 runs
  - ROOT/FRE_EU__Credits.mgb: 5 runs
  - ROOT/FRE_EU__Menus.mgb: 70 runs
  - ROOT/FRE_EU__Pause.mgb: 6 runs
  - ROOT/FRE_F_Big.mgb: 59 runs
  - ROOT/FRE_H_Messag.mgb: 27 runs
  - ROOT/FRE_H_Tutorial.mgb: 18 runs
  - ROOT/FRE_H_Tutorial_400.mgb: 1 runs
  - ROOT/FRE_TRC_PC.mgb: 21 runs
  - ROOT/FRE__Credits.mgb: 5 runs
  - ROOT/FRE__Menus.mgb: 70 runs
  - ROOT/FRE__Pause.mgb: 6 runs
  - ROOT/GER_Common.mgb: 89 runs
  - ROOT/GER_F_Big.mgb: 59 runs
  - ROOT/GER_H_Messag.mgb: 26 runs
  - ROOT/GER_H_Tutorial.mgb: 22 runs
  - ROOT/GER_H_Tutorial_400.mgb: 1 runs
  - ROOT/GER_TRC_PC.mgb: 21 runs
  - ROOT/GER__Credits.mgb: 5 runs
  - ROOT/GER__Menus.mgb: 77 runs
  - ROOT/GER__Pause.mgb: 5 runs
  - ROOT/ITA_F_Big.mgb: 18 runs
  - ROOT/ITA_H_Messag.mgb: 9 runs
  - ROOT/ITA__Menus.mgb: 12 runs
  - ROOT/ITA__Pause.mgb: 1 runs
  - ROOT/SPA_Common.mgb: 88 runs
  - ROOT/SPA_EU_Common.mgb: 88 runs
  - ROOT/SPA_EU_F_Big.mgb: 62 runs
  - ROOT/SPA_EU_H_Main.mgb: 1 runs
  - ROOT/SPA_EU_H_Messag.mgb: 25 runs
  - ROOT/SPA_EU_H_Tutorial.mgb: 14 runs
  - ROOT/SPA_EU_H_Tutorial_400.mgb: 1 runs
  - ROOT/SPA_EU_TRC_PC.mgb: 21 runs
  - ROOT/SPA_EU__Credits.mgb: 4 runs
  - ROOT/SPA_EU__Menus.mgb: 67 runs
  - ROOT/SPA_EU__Pause.mgb: 4 runs
  - ROOT/SPA_F_Big.mgb: 62 runs
  - ROOT/SPA_H_Main.mgb: 1 runs
  - ROOT/SPA_H_Messag.mgb: 25 runs
  - ROOT/SPA_H_Tutorial.mgb: 14 runs
  - ROOT/SPA_H_Tutorial_400.mgb: 1 runs
  - ROOT/SPA_TRC_PC.mgb: 21 runs
  - ROOT/SPA__Credits.mgb: 4 runs
  - ROOT/SPA__Menus.mgb: 66 runs
  - ROOT/SPA__Pause.mgb: 4 runs
  - ROOT/ENG_EU_H_Tutorial_400.mgb @ 1609 (UTF-16 code-unit count): Cornering
  - ROOT/FRE_EU_H_Tutorial_400.mgb @ 1609 (UTF-16 code-unit count): Cornering
  - ROOT/SPA_EU_H_Tutorial_400.mgb @ 1609 (UTF-16 code-unit count): Cornering
  - ROOT/GER_H_Tutorial_400.mgb @ 1609 (UTF-16 code-unit count): Cornering
  - ROOT/ENG_H_Tutorial_400.mgb @ 1609 (UTF-16 code-unit count): Cornering
  - ROOT/FRE_H_Tutorial_400.mgb @ 1609 (UTF-16 code-unit count): Cornering
  - ROOT/SPA_H_Tutorial_400.mgb @ 1609 (UTF-16 code-unit count): Cornering
  - ROOT/ENG_EU_TRC_PC.mgb @ 309 (UTF-16 code-unit count): Controller unplugged. Please insert a controller in port 1 and press start to continue
  - ROOT/ENG_EU_TRC_PC.mgb @ 489 (UTF-16 code-unit count): Do you want to save?
  - ROOT/ENG_EU_TRC_PC.mgb @ 537 (UTF-16 code-unit count): Insufficient free space on your hard drive. TMNT requires 276 KB of free space to save data.
  - ROOT/ENG_EU_TRC_PC.mgb @ 865 (UTF-16 code-unit count): Saved data error!
  - ROOT/ENG_EU_TRC_PC.mgb @ 1013 (UTF-16 code-unit count): Autosave has been disabled. You can re-enable it manually through the OPTIONS menu.
  - ROOT/ENG_EU_TRC_PC.mgb @ 1483 (UTF-16 code-unit count): Are you sure you wish to save to this game file?
  - ROOT/ENG_EU_TRC_PC.mgb @ 1587 (UTF-16 code-unit count): Do you wish to continue without saving?
  - ROOT/ENG_EU_TRC_PC.mgb @ 1673 (UTF-16 code-unit count): This TMNT game file already exists. Do you want to overwrite it?
  - ROOT/ENG_EU_TRC_PC.mgb @ 1809 (UTF-16 code-unit count): Save failed!
  - ROOT/ENG_EU_TRC_PC.mgb @ 1841 (UTF-16 code-unit count): Save successful
  - ROOT/ENG_EU_TRC_PC.mgb @ 1979 (UTF-16 code-unit count): Are you sure you wish to load this game file?
  - ROOT/ENG_EU_TRC_PC.mgb @ 2077 (UTF-16 code-unit count): This TMNT game file could not be found on your hard drive.
  - ROOT/ENG_EU_TRC_PC.mgb @ 2201 (UTF-16 code-unit count): Load failed! The data on this TMNT game file may be corrupted.
  - ROOT/ENG_EU_TRC_PC.mgb @ 2333 (UTF-16 code-unit count): Load successful
  - ROOT/ENG_EU_TRC_PC.mgb @ 2371 (UTF-16 code-unit count): Load failed!
  - ROOT/FRE_EU_TRC_PC.mgb @ 309 (UTF-16 code-unit count): La manette a été débranchée. Veuillez brancher la manette dans le port 1 et appuyer sur start pour continuer.
  - ROOT/FRE_EU_TRC_PC.mgb @ 535 (UTF-16 code-unit count): Voulez-vous vraiment sauvegarder?
  - ROOT/FRE_EU_TRC_PC.mgb @ 609 (UTF-16 code-unit count): Espace disque insuffisant. TMNT requiert 276 KB d'espace libre pour sauvegarde les données.
  - ROOT/FRE_EU_TRC_PC.mgb @ 799 (UTF-16 code-unit count): Vérification des données sauvegardées, ne pas réinitialiser ou éteindre le PC.
  - ROOT/FRE_EU_TRC_PC.mgb @ 963 (UTF-16 code-unit count): Erreur de sauvegarde!
  - ROOT/FRE_EU_TRC_PC.mgb @ 1013 (UTF-16 code-unit count): Auto-sauvegarde en cours. Ne pas réinitialiser ou éteindre le PC.
  - ROOT/FRE_EU_TRC_PC.mgb @ 1151 (UTF-16 code-unit count): L'Auto-sauvegarde a été désactivée. Il est possible de réactiver manuellement l'Auto-sauvegarde depuis le menu OPTIONS.
  - ROOT/FRE_EU_TRC_PC.mgb @ 1397 (UTF-16 code-unit count): La sauvegarde automatique a été activée. N'éteignez pas le PC quand l'icone en forme de disque apparaît.
  - ROOT/FRE_EU_TRC_PC.mgb @ 1613 (UTF-16 code-unit count): Sauvegarde en cours. Ne pas réinitialiser ou éteindre le PC.
  - ROOT/FRE_EU_TRC_PC.mgb @ 1741 (UTF-16 code-unit count): Voulez-vous vraiment sauvegarder sur ce fichier?
  - ROOT/FRE_EU_TRC_PC.mgb @ 1845 (UTF-16 code-unit count): Continuer sans sauvegarder?
  - ROOT/FRE_EU_TRC_PC.mgb @ 1907 (UTF-16 code-unit count): Ce fichier de jeu TMNT existe déjà. Écraser le fichier?
  - ROOT/FRE_EU_TRC_PC.mgb @ 2025 (UTF-16 code-unit count): Échec de la sauvegarde!
  - ROOT/FRE_EU_TRC_PC.mgb @ 2079 (UTF-16 code-unit count): Sauvegarde réussie
  - ROOT/FRE_EU_TRC_PC.mgb @ 2123 (UTF-16 code-unit count): Chargement des données. Ne pas réinitialiser ou éteindre le PC.
  - ROOT/FRE_EU_TRC_PC.mgb @ 2257 (UTF-16 code-unit count): Voulez-vous vraiment charger cette partie?
  - ROOT/FRE_EU_TRC_PC.mgb @ 2349 (UTF-16 code-unit count): Impossible de trouver le fichier de sauvegarde TMNT sur le disque dur.
  - ROOT/FRE_EU_TRC_PC.mgb @ 2497 (UTF-16 code-unit count): Échec du chargement! Les données de ce fichier TMNT sont peut-être corrompues.
  - ROOT/FRE_EU_TRC_PC.mgb @ 2661 (UTF-16 code-unit count): Chargement réussi
  - ROOT/FRE_EU_TRC_PC.mgb @ 2703 (UTF-16 code-unit count): Le chargement a échoué!
  - ROOT/FRE_EU_TRC_PC.mgb @ 2757 (UTF-16 code-unit count): Chargement des données. Ne pas réinitialiser ou éteindre le PC.
  - ROOT/SPA_EU_TRC_PC.mgb @ 309 (UTF-16 code-unit count): Mando desconectado. Inserta un mando en el puerto 1 y pulsa Start para continuar.
  - ROOT/SPA_EU_TRC_PC.mgb @ 479 (UTF-16 code-unit count): ¿Quieres guardar?
  - ROOT/SPA_EU_TRC_PC.mgb @ 521 (UTF-16 code-unit count): No hay suficiente espacio libre en tu disco duro. TMNT necesita 276 KB de espacio libre para guardar datos.
  - ROOT/SPA_EU_TRC_PC.mgb @ 743 (UTF-16 code-unit count): Comprobando coherencia de datos guardados, no reinicies ni apagues tu PC.
  - ROOT/SPA_EU_TRC_PC.mgb @ 897 (UTF-16 code-unit count): ¡Error en datos guardados!
  - ROOT/SPA_EU_TRC_PC.mgb @ 957 (UTF-16 code-unit count): Autoguardando datos. No reinicies ni apagues tu PC.
  - ROOT/SPA_EU_TRC_PC.mgb @ 1067 (UTF-16 code-unit count): Se ha desactivado el autoguardado. Si quieres volver a activarlo deberás hacerlo manualmente desde el menú de opciones.
  - ROOT/SPA_EU_TRC_PC.mgb @ 1313 (UTF-16 code-unit count): Se ha activado el guardado automático. No reinicies ni apagues tu PC mientras el icono de bloc y bolígrafo aparezca.
  - ROOT/SPA_EU_TRC_PC.mgb @ 1553 (UTF-16 code-unit count): Guardando datos. No reinicies ni apagues tu PC.
  - ROOT/SPA_EU_TRC_PC.mgb @ 1655 (UTF-16 code-unit count): ¿Seguro que quieres guardar este archivo de partida?
  - ROOT/SPA_EU_TRC_PC.mgb @ 1767 (UTF-16 code-unit count): ¿Quieres continuar sin guardar?
  - ROOT/SPA_EU_TRC_PC.mgb @ 1837 (UTF-16 code-unit count): Este archivo de partida de TMNT ya existe. ¿Deseas sobrescribirlo?
  - ROOT/SPA_EU_TRC_PC.mgb @ 1977 (UTF-16 code-unit count): ¡Los datos no se han guardado!
  - ROOT/SPA_EU_TRC_PC.mgb @ 2045 (UTF-16 code-unit count): Los datos se han guardado con éxito.
  - ROOT/SPA_EU_TRC_PC.mgb @ 2125 (UTF-16 code-unit count): Cargando datos. No reinicies ni apagues tu PC.
  - ROOT/SPA_EU_TRC_PC.mgb @ 2225 (UTF-16 code-unit count): ¿Seguro que quieres cargar este archivo de partida?
  - ROOT/SPA_EU_TRC_PC.mgb @ 2335 (UTF-16 code-unit count): No se ha podido encontrar este archivo de partida de TMNT en tu disco duro.
  - ROOT/SPA_EU_TRC_PC.mgb @ 2493 (UTF-16 code-unit count): ¡Error al cargar! Los datos de esta partida de TMNT pueden estar dañados.
  - ROOT/SPA_EU_TRC_PC.mgb @ 2647 (UTF-16 code-unit count): Carga completada
  - ROOT/SPA_EU_TRC_PC.mgb @ 2687 (UTF-16 code-unit count): ¡Error al cargar!
  - ROOT/SPA_EU_TRC_PC.mgb @ 2729 (UTF-16 code-unit count): Cargando datos. No reinicies ni apagues tu PC.
  - ROOT/GER_TRC_PC.mgb @ 309 (UTF-16 code-unit count): Der Controller wurde entfernt. Schließe einen Controller an Port 1 an und drücke START, um fortzufahren.
  - ROOT/GER_TRC_PC.mgb @ 525 (UTF-16 code-unit count): Speichern?
  - ROOT/GER_TRC_PC.mgb @ 553 (UTF-16 code-unit count): Ungenügender Speicherplatz auf deiner Festplatte. TMNT benötigt 276 KB freien Speicherplatz, um Daten speichern zu können.
  - ROOT/GER_TRC_PC.mgb @ 805 (UTF-16 code-unit count): Datenintegrität wird überprüft. PC nicht ausschalten oder neu starten.
  - ROOT/GER_TRC_PC.mgb @ 953 (UTF-16 code-unit count): Fehler bei gespeicherten Daten!
  - ROOT/GER_TRC_PC.mgb @ 1023 (UTF-16 code-unit count): Automatische Speicherung. PC nicht ausschalten oder neu starten.
  - ROOT/GER_TRC_PC.mgb @ 1159 (UTF-16 code-unit count): Die automatische Datenspeicherung wurde deaktiviert. Um die automatische Datenspeicherung wieder zu aktivieren, müssen Sie diese Option im Pausemenü auf EIN stellen.
  - ROOT/GER_TRC_PC.mgb @ 1497 (UTF-16 code-unit count): Die automatische Speicherung wurde aktiviert. Schalte den PC nicht aus und starte ihn nicht neu, solange ein Papier-und-Bleistift-Symbol erscheint.
  - ROOT/GER_TRC_PC.mgb @ 1799 (UTF-16 code-unit count): Speichere Daten. PC nicht ausschalten oder neu starten.
  - ROOT/GER_TRC_PC.mgb @ 1917 (UTF-16 code-unit count): Bist du sicher, dass du diesen Spielstand speichern möchtest?
  - ROOT/GER_TRC_PC.mgb @ 2047 (UTF-16 code-unit count): Möchtest du fortfahren, ohne zu speichern?
  - ROOT/GER_TRC_PC.mgb @ 2139 (UTF-16 code-unit count): Dieses TMNT-Spiel existiert bereits. Möchtest du es überschreiben?
  - ROOT/GER_TRC_PC.mgb @ 2279 (UTF-16 code-unit count): Speichern fehlgeschlagen!
  - ROOT/GER_TRC_PC.mgb @ 2337 (UTF-16 code-unit count): Speichern erfolgreich!
  - ROOT/GER_TRC_PC.mgb @ 2389 (UTF-16 code-unit count): Lade Daten. PC nicht ausschalten oder neu starten.
  - ROOT/GER_TRC_PC.mgb @ 2497 (UTF-16 code-unit count): Bist du sicher, dass du diesen Spielstand laden möchtest?

### MGB 128-byte prefix sample: `ROOT/ENG_EU_H_Tutorial_400.mgb` (4092 bytes)

```text
0000: 4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00
0010: 00 00 48 5f 54 75 74 6f 72 69 61 6c 5f 34 30 30
0020: 80 02 e0 01 00 00 00 00 01 00 00 00 01 00 00 00
0030: 9f e1 dd 24 50 00 00 00 2e 2e 5c 4d 61 6e 61 67
0040: 65 64 44 61 74 61 5c 52 4f 4f 54 5c 45 6e 67 69
0050: 6e 65 44 61 74 61 73 5c 30 31 20 54 65 78 74 75
0060: 72 65 20 42 61 6e 6b 5c 4d 65 6e 75 5c 54 75 74
0070: 6f 72 69 61 6c 73 5c 54 75 74 5f 43 6f 72 6e 65
```

### MGB 128-byte prefix sample: `ROOT/ENG_EU__Pause.mgb` (8188 bytes)

```text
0000: 4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00
0010: 00 00 5f 50 61 75 73 65 80 02 68 01 00 00 00 00
0020: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0030: 00 00 00 00 05 00 00 00 03 00 00 00 02 00 00 00
0040: 00 00 00 00 00 00 00 00 1c 00 00 00 05 00 00 00
0050: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0060: 20 00 00 00 0a 00 00 00 0e 00 00 00 00 00 00 00
0070: 12 00 00 00 12 00 00 00 06 00 00 00 06 00 00 00
```

### MGB 128-byte prefix sample: `ROOT/ENG_EU__Menus.mgb` (124924 bytes)

```text
0000: 4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00
0010: 00 00 5f 4d 65 6e 75 73 80 02 68 01 00 00 00 00
0020: 63 00 00 00 63 00 00 00 29 70 e8 56 4e 00 00 00
0030: 2e 2e 5c 4d 61 6e 61 67 65 64 44 61 74 61 5c 52
0040: 4f 4f 54 5c 45 6e 67 69 6e 65 44 61 74 61 73 5c
0050: 30 31 20 54 65 78 74 75 72 65 20 42 61 6e 6b 5c
0060: 4d 65 6e 75 5c 50 72 65 47 61 6d 65 5c 43 68 61
0070: 6c 6c 65 6e 67 65 73 5f 30 31 2e 74 67 61 00 00
```

### MGB 128-byte prefix sample: `ROOT/ENG_EU__HUD.mgb` (6140 bytes)

```text
0000: 4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00
0010: 00 00 5f 48 55 44 80 02 68 01 00 00 00 00 00 00
0020: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0030: 00 00 01 00 00 00 01 00 00 00 00 00 00 00 00 00
0040: 00 00 00 00 00 00 2d 00 00 00 00 00 00 00 00 00
0050: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 39 00
0060: 00 00 03 00 00 00 00 00 00 00 00 00 00 00 00 00
0070: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
```

### MGB 128-byte prefix sample: `ROOT/ENG_EU__Credits.mgb` (30716 bytes)

```text
0000: 4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00
0010: 00 00 5f 43 72 65 64 69 74 73 80 02 68 01 00 00
0020: 00 00 08 00 00 00 08 00 00 00 50 69 ed 26 53 00
0030: 00 00 2e 2e 5c 4d 61 6e 61 67 65 64 44 61 74 61
0040: 5c 52 4f 4f 54 5c 45 6e 67 69 6e 65 44 61 74 61
0050: 73 5c 30 31 20 54 65 78 74 75 72 65 20 42 61 6e
0060: 6b 5c 4d 65 6e 75 5c 43 72 65 64 69 74 73 5c 43
0070: 72 65 64 69 74 73 5f 4c 6f 67 6f 5f 34 4b 69 64
```

### MGB 128-byte prefix sample: `ROOT/FRE_EU__Credits.mgb` (32764 bytes)

```text
0000: 4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00
0010: 00 00 5f 43 72 65 64 69 74 73 80 02 68 01 00 00
0020: 00 00 08 00 00 00 08 00 00 00 50 69 ed 26 53 00
0030: 00 00 2e 2e 5c 4d 61 6e 61 67 65 64 44 61 74 61
0040: 5c 52 4f 4f 54 5c 45 6e 67 69 6e 65 44 61 74 61
0050: 73 5c 30 31 20 54 65 78 74 75 72 65 20 42 61 6e
0060: 6b 5c 4d 65 6e 75 5c 43 72 65 64 69 74 73 5c 43
0070: 72 65 64 69 74 73 5f 4c 6f 67 6f 5f 34 4b 69 64
```

### MGB 128-byte prefix sample: `ROOT/ENG_EU_H_Tutorial.mgb` (40956 bytes)

```text
0000: 4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00
0010: 00 00 48 5f 54 75 74 6f 72 69 61 6c 80 02 e0 01
0020: 00 00 00 00 25 00 00 00 25 00 00 00 7e d7 d2 dd
0030: 4f 00 00 00 2e 2e 5c 4d 61 6e 61 67 65 64 44 61
0040: 74 61 5c 52 4f 4f 54 5c 45 6e 67 69 6e 65 44 61
0050: 74 61 73 5c 30 31 20 54 65 78 74 75 72 65 20 42
0060: 61 6e 6b 5c 4d 65 6e 75 5c 54 75 74 6f 72 69 61
0070: 6c 73 5c 54 75 74 5f 42 69 72 64 46 6c 69 70 2e
```

### MGB 128-byte prefix sample: `ROOT/ITA_H_Tutorial.mgb` (38908 bytes)

```text
0000: 4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00
0010: 00 00 48 5f 54 75 74 6f 72 69 61 6c 80 02 e0 01
0020: 00 00 00 00 25 00 00 00 25 00 00 00 7e d7 d2 dd
0030: 4f 00 00 00 2e 2e 5c 4d 61 6e 61 67 65 64 44 61
0040: 74 61 5c 52 4f 4f 54 5c 45 6e 67 69 6e 65 44 61
0050: 74 61 73 5c 30 31 20 54 65 78 74 75 72 65 20 42
0060: 61 6e 6b 5c 4d 65 6e 75 5c 54 75 74 6f 72 69 61
0070: 6c 73 5c 54 75 74 5f 42 69 72 64 46 6c 69 70 2e
```

## MFT bounded header comparison

An external PC GOG corpus note reports LE32 at byte +11 as 110, but explicitly marks its MFT layout partial and not general. This section tests that one field only; it does not assume TMNT uses that layout. [Reference](https://github.com/DarkArshyn/OpenJade/blob/3ae325df70f597e0ba9b997384eee7a99cd191f9/docs/formats/MFT.md).

- MFT entries with at least 128 bytes read: 40/40
- Entries with LE32 at +11 equal to 110: 0
- LE32 values at +11:
  - 0xabcd0096: 40
- MFT payload-size counts:
  - 12284 bytes: 24
  - 14332 bytes: 8
  - 16380 bytes: 8
- Complete MFT payloads scanned in memory (not written or decompressed): 40
- Common SFNT byte-signature occurrences (not format confirmations):
  - TrueType 0x00010000: 40
  - ROOT/ENG_EU_TurtleScratch_Russian.mft: TrueType 0x00010000 at byte 96
  - ROOT/FRE_EU_TurtleScratch_Russian.mft: TrueType 0x00010000 at byte 96
  - ROOT/SPA_EU_TurtleScratch_Russian.mft: TrueType 0x00010000 at byte 96
  - ROOT/ITA_TurtleScratch_Russian.mft: TrueType 0x00010000 at byte 96
  - ROOT/GER_TurtleScratch_Russian.mft: TrueType 0x00010000 at byte 96
  - ROOT/ENG_TurtleScratch_Russian.mft: TrueType 0x00010000 at byte 96
  - ROOT/FRE_TurtleScratch_Russian.mft: TrueType 0x00010000 at byte 96
  - ROOT/SPA_TurtleScratch_Russian.mft: TrueType 0x00010000 at byte 96
  - ROOT/ENG_EU_TurtleScratch_Polish.mft: TrueType 0x00010000 at byte 98
  - ROOT/FRE_EU_TurtleScratch_Polish.mft: TrueType 0x00010000 at byte 98
  - ROOT/SPA_EU_TurtleScratch_Polish.mft: TrueType 0x00010000 at byte 98
  - ROOT/ITA_TurtleScratch_Polish.mft: TrueType 0x00010000 at byte 98
- MFT payloads with a TrueType marker: 40
- Markers passing basic SFNT directory/tag/range checks (relative or absolute table offsets): 0
  - ROOT/ENG_EU_TurtleScratch_Russian.mft: marker at byte 96 fails basic SFNT directory/tag/range checks
  - ROOT/FRE_EU_TurtleScratch_Russian.mft: marker at byte 96 fails basic SFNT directory/tag/range checks
  - ROOT/SPA_EU_TurtleScratch_Russian.mft: marker at byte 96 fails basic SFNT directory/tag/range checks
  - ROOT/ITA_TurtleScratch_Russian.mft: marker at byte 96 fails basic SFNT directory/tag/range checks
  - ROOT/GER_TurtleScratch_Russian.mft: marker at byte 96 fails basic SFNT directory/tag/range checks
  - ROOT/ENG_TurtleScratch_Russian.mft: marker at byte 96 fails basic SFNT directory/tag/range checks
  - ROOT/FRE_TurtleScratch_Russian.mft: marker at byte 96 fails basic SFNT directory/tag/range checks
  - ROOT/SPA_TurtleScratch_Russian.mft: marker at byte 96 fails basic SFNT directory/tag/range checks

### MFT 128-byte prefix sample: `ROOT/ENG_EU_TurtleScratch_Russian.mft` (14332 bytes)

```text
0000: 4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15
0010: 00 54 75 72 74 6c 65 53 63 72 61 74 63 68 5f 52
0020: 75 73 73 69 61 6e 32 00 00 00 44 3a 5c 54 4d 4e
0030: 54 5c 52 61 77 44 61 74 61 5c 4d 65 6e 75 5c 46
0040: 6f 6e 74 73 5c 54 75 72 74 6c 65 53 63 72 61 74
0050: 63 68 5f 52 75 73 73 65 2e 74 74 66 00 02 00 00
0060: 00 01 00 00 00 02 00 00 00 02 00 00 0f 00 00 00
0070: 01 36 03 03 03 03 00 00 00 00 39 01 7f 00 06 00
```

### MFT 128-byte prefix sample: `ROOT/ENG_EU_TurtleScratch_Polish.mft` (12284 bytes)

```text
0000: 4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14
0010: 00 54 75 72 74 6c 65 53 63 72 61 74 63 68 5f 50
0020: 6f 6c 69 73 68 35 00 00 00 44 3a 5c 54 4d 4e 54
0030: 5c 52 61 77 44 61 74 61 5c 4d 65 6e 75 5c 46 6f
0040: 6e 74 73 5c 54 75 72 74 6c 65 53 63 72 61 74 63
0050: 68 5f 50 6f 6c 6f 6e 61 69 73 2e 74 74 66 00 02
0060: 00 00 00 01 00 00 00 02 00 00 00 02 00 00 0f 00
0070: 00 00 01 36 03 03 03 03 00 00 00 00 05 01 7f 00
```

### MFT 128-byte prefix sample: `ROOT/ENG_EU_TMNT_Narrow_Russian.mft` (16380 bytes)

```text
0000: 4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13
0010: 00 54 4d 4e 54 5f 4e 61 72 72 6f 77 5f 52 75 73
0020: 73 69 61 6e 35 00 00 00 44 3a 5c 54 4d 4e 54 5c
0030: 52 61 77 44 61 74 61 5c 4d 65 6e 75 5c 46 6f 6e
0040: 74 73 5c 54 4d 4e 54 5f 4e 61 72 72 6f 77 5f 48
0050: 69 67 68 5f 52 75 73 73 65 2e 74 74 66 00 02 00
0060: 00 00 01 00 00 00 02 00 00 00 02 00 00 0f 00 00
0070: 00 01 18 01 01 01 01 00 00 00 00 7d 01 7f 00 02
```

## Little-endian header-word frequency snapshots

### All resources

| Little-endian word offset | Value | Count |
|---:|---:|---:|
|0|0x5c|748|
|0|0x20000|481|
|0|0x111|171|
|0|0x4d47414d|104|
|0|0x6d67614d|40|
|0|0x124|31|
|0|0x104|24|
|0|0xfc|22|
|0|0x114|20|
|0|0x10c|19|
|4|0x51|744|
|4|0xcd41|104|
|4|0x6f462061|40|
|4|0x83|26|
|4|0x86|15|
|4|0x87|15|
|4|0x85|14|
|4|0x9b|14|
|4|0x82|13|
|4|0xc8|13|
|8|0xd|747|
|8|0xb40f|516|
|8|0xb00f|230|
|8|0x16ab|104|
|8|0x9600746e|40|
|8|0x1180400|31|
|8|0xf80400|24|
|8|0xf00400|20|
|8|0x1080400|20|
|8|0x1000400|19|
|12|0xffc09900|1496|
|12|0xc0990000|206|
|12|0x60000|48|
|12|0x80000|24|
|12|0x40000|8|
|12|0x50000|8|
|12|0xa0000|8|
|12|0xe0000|8|
|12|0x7abcd00|8|
|12|0xeabcd00|8|

### `.bin` resources

| Little-endian word offset | Value | Count |
|---:|---:|---:|
|0|0x5c|748|
|0|0x20000|481|
|0|0x111|171|
|0|0x124|31|
|0|0x104|24|
|0|0xfc|22|
|0|0x114|20|
|0|0x10c|19|
|0|0x11c|16|
|0|0xd4|14|
|4|0x51|744|
|4|0x83|26|
|4|0x86|15|
|4|0x87|15|
|4|0x85|14|
|4|0x9b|14|
|4|0x82|13|
|4|0xc8|13|
|4|0x7c|12|
|4|0x7e|12|
|8|0xd|747|
|8|0xb40f|516|
|8|0xb00f|230|
|8|0x1180400|31|
|8|0xf80400|24|
|8|0xf00400|20|
|8|0x1080400|20|
|8|0x1000400|19|
|8|0x1100400|16|
|8|0xc80400|14|
|12|0xffc09900|1496|
|12|0xc0990000|206|
|12|0xff000000|2|
|12|0x0|1|
|12|0x400152c|1|
|12|0x72755400|1|
|12|0x746e6f43|1|
|12|0xcaefbead|1|

### Names containing `_wow`

| Little-endian word offset | Value | Count |
|---:|---:|---:|
|0|0x20000|481|
|0|0x111|171|
|0|0xfc|2|
|0|0xb6f|2|
|0|0x10fa|2|
|0|0xca82|2|
|0|0x100|1|
|0|0x2dc|1|
|0|0x57a|1|
|0|0xb6a|1|
|4|0x83|26|
|4|0x86|15|
|4|0x87|15|
|4|0x85|14|
|4|0x82|13|
|4|0x7c|12|
|4|0x7e|12|
|4|0x89|12|
|4|0x81|9|
|4|0x84|9|
|8|0xb40f|516|
|8|0xb00f|230|
|8|0xb40c|1|
|8|0xb00300|1|
|12|0xffc09900|747|
|12|0xc0990000|1|

## Low-24-bit key-suffix correlations (not a decoded relationship)

The following counts are exact suffix matches between unique LE32 0x5c candidates and unique `_wow`-named entries; this correlation alone does not establish a resource link.

- Unique one-to-one suffix matches: 0
- LE32 0x5c candidate payload-size counts:
  - 2044 bytes: 748

| Low 24 key bits | Candidate key | Candidate path | Candidate bytes | `_wow` key | `_wow` path | `_wow` bytes |
|---:|---:|---|---:|---:|---|---:|

## Bounded 128-byte prefix statistics for LE32 0x5c candidates

These are byte-pattern observations only; 0x5c is not asserted to be a header-size field.

- Entries with first little-endian word 0x5c: 748
- Candidates with at least 128 payload bytes read: 748
- Candidates shorter than 128 bytes: 0

| Offset | Little-endian value | Count |
|---:|---:|---:|
|0|0x5c|748|
|4|0x51|744|
|4|0x50|3|
|4|0x52|1|
|8|0xd|747|
|8|0xe|1|
|12|0xffc09900|748|
|16|0x14dee|2|
|16|0x7d0ee|2|
|16|0x1452ee|2|
|16|0x4ee|1|
|16|0x30ee|1|
|20|0x102e|195|
|20|0x10a8|109|
|20|0x102b|60|
|20|0x1028|55|
|20|0x1049|38|
|24|0x16c00|745|
|24|0x18c00|2|
|24|0x14c9900|1|
|28|0x103|745|
|28|0x2|2|
|28|0x10300|1|
|32|0x387a00|745|
|32|0x8300387a|2|
|32|0x387a0000|1|
|36|0x78742e83|745|
|36|0x6d78742e|2|
|36|0x742e8300|1|
|40|0x32dc6d|745|
|40|0x830032dc|2|
|40|0x32dc6d78|1|
|44|0x72622e83|745|
|44|0x6172622e|2|
|44|0x622e8300|1|
|48|0x3cc0e61|745|
|48|0x7c03cc0e|2|
|48|0xcc0e6172|1|
|52|0x60b027c|744|
|52|0x60b02|2|
|52|0x607027c|1|
|52|0xb027c03|1|
|56|0x43000000|745|
|56|0x6f430000|2|
|56|0x6|1|
|60|0x6f6d6d6f|745|
|60|0x6e6f6d6d|2|
|60|0x6d6d6f43|1|
|64|0x5f6e|744|
|64|0x5f|2|
|64|0x6556e|1|
|64|0x5f6e6f|1|
|68|0x6403e400|744|
|68|0x56403e4|3|
|68|0x3e40000|1|
|72|0x7036405|744|
|72|0x54070364|3|
|72|0x3640564|1|
|76|0x5f435254|744|
|76|0x505f4352|3|
|76|0x43525407|1|
|80|0x154350|744|
|80|0x1543|3|
|80|0x1543505f|1|
|84|0x110000|744|
|84|0x1100|3|
|84|0x11000000|1|
|88|0x0|748|
|92|0x0|748|
|96|0x0|748|
|100|0x0|748|
|104|0x0|748|
|108|0x0|748|
|112|0x0|748|
|116|0x0|748|
|120|0x0|748|
|124|0x0|748|

### Representative bounded prefix dumps

One initial 0x5c candidate and the first candidates deviating from the common words at offsets 4 or 8; 128 bytes each.

- Key `0xfd14152b`, 2044 bytes, `ROOT/_fd14152b.bin`

```text
0000: 5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff
0010: ee 2b 15 00 04 10 00 00 00 6c 01 00 03 01 00 00
0020: 00 7a 38 00 83 2e 74 78 6d dc 32 00 83 2e 62 72
0030: 61 0e cc 03 7c 02 0b 06 00 00 00 43 6f 6d 6d 6f
0040: 6e 5f 00 00 00 e4 03 64 05 64 03 07 54 52 43 5f
0050: 50 43 15 00 00 00 11 00 00 00 00 00 00 00 00 00
0060: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0070: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
```

- Key `0xfd181501`, 2044 bytes, `ROOT/_fd181501.bin`

```text
0000: 5c 00 00 00 50 00 00 00 0d 00 00 00 00 99 c0 ff
0010: ee 01 15 00 28 10 00 00 00 8c 01 00 02 00 00 00
0020: 7a 38 00 83 2e 74 78 6d dc 32 00 83 2e 62 72 61
0030: 0e cc 03 7c 02 0b 06 00 00 00 43 6f 6d 6d 6f 6e
0040: 5f 00 00 00 e4 03 64 05 64 03 07 54 52 43 5f 50
0050: 43 15 00 00 00 11 00 00 00 00 00 00 00 00 00 00
0060: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0070: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
```

- Key `0xfd1e4c48`, 2044 bytes, `ROOT/_fd1e4c48.bin`

```text
0000: 5c 00 00 00 52 00 00 00 0e 00 00 00 00 99 c0 ff
0010: ee 48 4c 02 2e 10 00 00 00 99 4c 01 00 03 01 00
0020: 00 00 7a 38 00 83 2e 74 78 6d dc 32 00 83 2e 62
0030: 72 61 0e cc 03 7c 02 0b 06 00 00 00 43 6f 6d 6d
0040: 6f 6e 5f 00 00 00 e4 03 64 05 64 03 07 54 52 43
0050: 5f 50 43 15 00 00 00 11 00 00 00 00 00 00 00 00
0060: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0070: 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 00
```


## First four payload-byte frequencies

| Bytes | Count |
|---|---:|
|00 00 00 fc|1|
|00 00 00 ff|2|
|00 00 01 00|1|
|00 00 02 00|481|
|00 01 00 00|1|
|01 01 01 01|1|
|03 52 00 00|1|
|04 01 00 00|24|
|04 7a 00 00|1|
|06 ae 00 00|1|
|07 be 01 00|1|
|0c 01 00 00|19|
|11 01 00 00|171|
|12 34 56 78|1|
|14 01 00 00|20|
|14 15 00 00|1|
|16 69 00 00|1|
|18 00 01 00|1|
|1c 01 00 00|16|
|1e 2e 00 00|1|
|21 cc 01 00|1|
|24 01 00 00|31|
|2a a7 00 00|1|
|2c 01 00 00|11|
|2d cd 01 00|1|
|34 01 00 00|3|
|34 52 00 00|1|
|37 42 00 00|1|
|38 8b 01 00|1|
|39 ca 00 00|1|
|3b 67 00 00|1|
|3b 75 00 00|1|
|3c 01 00 00|9|
|3d ab 00 00|1|
|3f 97 00 00|1|
|44 01 00 00|1|
|48 bc 00 00|1|
|4b 60 00 00|1|
|4d 41 47 4d|104|
|4d 61 67 6d|40|
|4e ff 01 00|1|
|4f 1b 00 00|1|
|51 1e 00 00|1|
|54 1a 01 00|1|
|55 7f 00 00|1|
|56 51 00 00|1|
|59 b1 01 00|1|
|5b 63 00 00|1|
|5c 00 00 00|748|
|5f 64 00 00|1|
|61 80 01 00|1|
|63 cc 00 00|1|
|64 5c 00 00|1|
|68 2f 00 00|1|
|6a 0b 00 00|1|
|6c 01 00 00|1|
|6d 09 01 00|1|
|6f 0b 00 00|2|
|70 12 01 00|1|
|70 dd 01 00|1|
|71 5f 00 00|1|
|72 b7 00 00|1|
|73 18 00 00|1|
|73 50 00 00|1|
|74 1d 00 00|1|
|78 27 00 00|1|
|7a 05 00 00|1|
|82 79 00 00|1|
|82 ca 00 00|2|
|83 15 00 00|1|
|83 3f 00 00|1|
|8a 13 00 00|1|
|8d 1d 00 00|1|
|93 a2 00 00|1|
|95 5d 00 00|1|
|97 39 00 00|1|
|9a 0f 00 00|1|
|9b 0f 00 00|1|
|a3 8c 00 00|1|
|a5 41 00 00|1|
|a6 13 01 00|1|
|a6 40 00 00|1|
|a7 e3 00 00|1|
|ab 4b 00 00|1|
|ab 86 00 00|1|
|ab 96 01 00|1|
|ab fc 00 00|1|
|ba 69 00 00|1|
|bd 77 01 00|1|
|c2 66 00 00|1|
|c4 00 00 00|1|
|c4 32 00 00|1|
|c6 31 00 00|1|
|c6 da 01 00|1|
|c7 1d 00 00|1|
|c9 09 01 00|1|
|cb 0c 01 00|1|
|cc 00 00 00|1|
|d0 7d 00 00|1|
|d2 0c 00 00|1|
|d2 58 00 00|1|
|d3 8b 01 00|1|
|d4 00 00 00|14|
|d6 37 00 00|1|
|db 3f 00 00|1|
|dc 00 00 00|10|
|dc 02 00 00|1|
|dd 94 01 00|1|
|e0 10 00 00|1|
|e4 00 00 00|4|
|e7 48 00 00|1|
|ec 00 00 00|7|
|ee 81 01 00|1|
|f0 2e 00 00|1|
|f4 00 00 00|14|
|f6 14 00 00|1|
|f9 46 00 00|1|
|fa 10 00 00|2|
|fc 00 00 00|22|
|fd 10 00 00|1|
|fe 56 00 00|1|
|ff ff ff ff|1|

## Rejected raw-prefix `.wow` probe

An earlier scan attempted the cross-game `.wow` v3 parser on stored BIG payload
prefixes selected by `_wow` filenames: 748 checks, zero apparent headers. This is
not a valid format test because those prefixes are stored resource envelopes, not
decoded bodies. The runtime index report no longer performs that parse or implies
that a filename establishes a resource type. The cross-game hypothesis remains
unconfirmed for TMNT; world parsing must begin after bounded resource decoding and
be supported by direct PC corpus evidence.

## Named geometry, material, and world candidates plus 0x5c-prefix samples (first 16 payload bytes only)

| Entry | Key | Bytes | Path | First 16 bytes | Probe |
|---:|---:|---:|---|---|---|
|7|0xff04152c|22524|ROOT/NinjaBond_Manager_wow_ff04152c.bin|2d cd 01 00 b3 56 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|8|0xfd14152b|2044|ROOT/_fd14152b.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|9|0xff0417cd|69628|ROOT/Weapons_wow_ff0417cd.bin|00 00 02 00 2a 08 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|10|0xfd1417cc|2044|ROOT/_fd1417cc.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|11|0xff04814f|1519612|ROOT/Enemy_PDragon_wow_ff04814f.bin|00 00 02 00 33 20 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|12|0xfd14814e|2044|ROOT/_fd14814e.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|13|0xff048bb2|761852|ROOT/Enemy_BlackGator_wow_ff048bb2.bin|00 00 02 00 97 28 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|14|0xfd148bb1|2044|ROOT/_fd148bb1.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|15|0xff048c30|1120252|ROOT/Enemy_JungleMilitia_wow_ff048c30.bin|00 00 02 00 1e 3d 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|16|0xfd148c2f|2044|ROOT/_fd148c2f.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|17|0xff044036|980988|ROOT/Enemy_Shredder_wow_ff044036.bin|00 00 02 00 07 27 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|18|0xfd144034|2044|ROOT/_fd144034.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|19|0xff044fe3|131068|ROOT/CH_VincentOuellet_wow_ff044fe3.bin|00 00 02 00 c6 ac 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|20|0xfd144fe1|2044|ROOT/_fd144fe1.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|21|0xff057f12|16380|ROOT/Enemies_Manager_wow_ff057f12.bin|ab fc 00 00 d5 3e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|22|0xfd157f11|2044|ROOT/_fd157f11.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|23|0xff0583c2|698364|ROOT/Boss_Bigfoot_wow_ff0583c2.bin|00 00 02 00 cc d6 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|24|0xfd1583c1|2044|ROOT/_fd1583c1.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|25|0xff05973d|38908|ROOT/0999_Yeti_GFX_wow_ff05973d.bin|48 bc 00 00 31 90 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|26|0xfd15973c|2044|ROOT/_fd15973c.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|27|0xff05a7e5|1173500|ROOT/Boss_Mono_wow_ff05a7e5.bin|00 00 02 00 56 4e 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|28|0xfd15a7e4|2044|ROOT/_fd15a7e4.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|29|0xff05b726|2078716|ROOT/2108_FinalBattle_wow_ff05b726.bin|00 00 02 00 fc 70 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|30|0xfd15b725|2044|ROOT/_fd15b725.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|31|0xff05f478|208892|ROOT/CH_JPHDavidR_wow_ff05f478.bin|00 00 02 00 e6 b5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|32|0xfd15f476|2044|ROOT/_fd15f476.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|33|0xff0527d8|4092|ROOT/Visual_Manager_wow_ff0527d8.bin|c6 31 00 00 ab 0c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|34|0xfd1527d6|2044|ROOT/_fd1527d6.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|35|0xff0737ef|747516|ROOT/Ccarl_wow_ff0737ef.bin|00 00 02 00 e9 3b 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|36|0xfd1737ee|2044|ROOT/_fd1737ee.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|37|0xff073dca|126972|ROOT/CH_FogOfWar_wow_ff073dca.bin|00 00 02 00 eb bc 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|38|0xfd173dc8|2044|ROOT/_fd173dc8.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|39|0xff096ad5|126972|ROOT/GameInterface_Manager_wow_ff096ad5.bin|00 00 02 00 e6 7c 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|40|0xfd196ad4|2044|ROOT/_fd196ad4.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|41|0xff0b47f6|243708|ROOT/CH_DropDownFrenzy_wow_ff0b47f6.bin|00 00 02 00 3e 6f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|42|0xfd1b47f4|2044|ROOT/_fd1b47f4.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|43|0xff0fe2d4|2430972|ROOT/StartMenu_wow_ff0fe2d4.bin|00 00 02 00 64 6e 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|44|0xfd1fe2d3|2044|ROOT/_fd1fe2d3.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|45|0xff000be7|1171452|ROOT/0708_Jungle_wow_ff000be7.bin|00 00 02 00 0b ae 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|46|0xfd100be6|2044|ROOT/_fd100be6.bin|5c 00 00 00 51 00 00 00 0d 00 00 00 00 99 c0 ff|LE32-at-zero-is-0x5c; bounded-prefix-stats|
|47|0xff000bed|1118204|ROOT/0709_Jungle_wow_ff000bed.bin|00 00 02 00 00 b5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|49|0xff000bf3|854012|ROOT/0710_Jungle_wow_ff000bf3.bin|00 00 02 00 e3 a1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|51|0xff000bff|1116156|ROOT/0707_Jungle_wow_ff000bff.bin|00 00 02 00 f9 bb 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|53|0xff000eff|1488892|ROOT/0711_Village_wow_ff000eff.bin|00 00 02 00 52 bc 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|55|0xff000f07|1273852|ROOT/0712_Village_wow_ff000f07.bin|00 00 02 00 5a 93 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|57|0xff000f0d|700412|ROOT/0713_Village_wow_ff000f0d.bin|00 00 02 00 49 ac 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|59|0xff00109d|227324|ROOT/0700_SkyBox_wow_ff00109d.bin|00 00 02 00 ba 1c 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|61|0xff001126|661500|ROOT/0706_Cave_wow_ff001126.bin|00 00 02 00 d5 f3 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|63|0xff00112e|380924|ROOT/0705_Cave_wow_ff00112e.bin|00 00 02 00 ba 30 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|65|0xff001134|489468|ROOT/0704_Cave_wow_ff001134.bin|00 00 02 00 12 4e 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|67|0xff0011cc|890876|ROOT/0701_Temple01_wow_ff0011cc.bin|00 00 02 00 19 8d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|69|0xff0011d2|700412|ROOT/0702_Temple02_wow_ff0011d2.bin|00 00 02 00 23 b7 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|71|0xff0011d8|1447932|ROOT/0703_Cliff_wow_ff0011d8.bin|00 00 02 00 44 ad 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|73|0xff04097d|4794364|ROOT/0901_Tracks_wow_ff04097d.bin|00 00 02 00 db 84 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|75|0xff0409b5|61436|ROOT/0900_Camera_wow_ff0409b5.bin|00 00 02 00 1e b9 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|77|0xff0416fc|9353212|ROOT/0900A_Tops_wow_ff0416fc.bin|00 00 02 00 f6 92 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|79|0xff0417b9|6166524|ROOT/0903A_Sewer_wow_ff0417b9.bin|00 00 02 00 43 9c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|81|0xff041a77|6604796|ROOT/0902A_Descent_wow_ff041a77.bin|00 00 02 00 bb 71 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|83|0xff041bd6|5187580|ROOT/0900B_ToTrack_wow_ff041bd6.bin|00 00 02 00 66 7b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|85|0xff042784|7452668|ROOT/0901A_ToRooftops_wow_ff042784.bin|00 00 02 00 ea 9a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|87|0xff042b60|501756|ROOT/CH_Rollers_wow_ff042b60.bin|00 00 02 00 05 8b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|89|0xff042bd1|145404|ROOT/CH_BigBen_wow_ff042bd1.bin|00 00 02 00 63 7c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|91|0xff042cee|145404|ROOT/CH_Spinners_wow_ff042cee.bin|00 00 02 00 2e a8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|93|0xff043061|194556|ROOT/CH_RisingWaters_wow_ff043061.bin|00 00 02 00 89 98 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|95|0xff043177|116732|ROOT/CH_BigBen_Easy_wow_ff043177.bin|00 00 02 00 12 a0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|97|0xff0b7b76|1028092|ROOT/Leonardo_wow_ff0b7b76.bin|00 00 02 00 27 3d 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|99|0xff0b9bc2|1067004|ROOT/Raphael_wow_ff0b9bc2.bin|00 00 02 00 a1 30 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|101|0xff0b9bc9|1198076|ROOT/Michelangelo_wow_ff0b9bc9.bin|00 00 02 00 7b 2a 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|103|0xff0b9bd0|1011708|ROOT/Donatello_wow_ff0b9bd0.bin|00 00 02 00 96 02 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|105|0xff0b9c00|305148|ROOT/Turtles_Manager_wow_ff0b9c00.bin|00 00 02 00 96 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|107|0xff0bbae9|182268|ROOT/Bandana_wow_ff0bbae9.bin|00 00 02 00 40 f8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|109|0xff0bda7f|30716|ROOT/CombatActor_wow_ff0bda7f.bin|00 00 02 00 c6 72 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|111|0xff0bda8e|671740|ROOT/Enemy_FootNinja_wow_ff0bda8e.bin|00 00 02 00 f6 df 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|113|0xff0be737|2044|ROOT/InvisibleWalls_wow_ff0be737.bin|e0 10 00 00 81 07 00 00 00 03 b0 00 00 00 99 c0|WOW magic mismatch|
|115|0xff0b7730|210940|ROOT/CH_ELandry_Platform_2_wow_ff0b7730.bin|00 00 02 00 9c a8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|117|0xff0b7738|49148|ROOT/CH_KOTH_2_wow_ff0b7738.bin|00 00 02 00 f1 6a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|119|0xff0b7740|129020|ROOT/CH_Spinners_2_wow_ff0b7740.bin|00 00 02 00 fe 94 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|121|0xff0b7751|120828|ROOT/CH_DStarnaud_Gears_2_wow_ff0b7751.bin|00 00 02 00 71 9a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|123|0xff0b7759|2044|ROOT/CH_BigBen_2_wow_ff0b7759.bin|11 01 00 00 c3 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|125|0xff0d5b0d|1071100|ROOT/Leonardo_Cloak_wow_ff0d5b0d.bin|00 00 02 00 40 23 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|127|0xff0e10ef|45052|ROOT/Camera_wow_ff0e10ef.bin|00 00 02 00 18 84 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|129|0xff010c26|6897660|ROOT/1005_Toystore_wow_ff010c26.bin|00 00 02 00 c3 c8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|131|0xff010d8c|280572|ROOT/1009_ParkingEntrance_wow_ff010d8c.bin|00 00 02 00 90 ea 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|133|0xff010da3|976892|ROOT/1009_Parking_wow_ff010da3.bin|00 00 02 00 68 75 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|135|0xff010e4d|6989820|ROOT/1001_Construction_wow_ff010e4d.bin|00 00 02 00 09 aa 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|137|0xff01107e|5232636|ROOT/1006_RooftopLoading_wow_ff01107e.bin|00 00 02 00 8f ac 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|139|0xff01113d|8812540|ROOT/1006_Rooftop_wow_ff01113d.bin|00 00 02 00 cf b8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|141|0xff011353|4284412|ROOT/1006_RooftopToStreet_wow_ff011353.bin|00 00 02 00 4b aa 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|143|0xff011453|7475196|ROOT/1007_Alley_wow_ff011453.bin|00 00 02 00 c2 98 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|145|0xff01167c|4829180|ROOT/1004_ToystoreLoading_wow_ff01167c.bin|00 00 02 00 de b5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|147|0xff0117b5|5613564|ROOT/1003_Park_wow_ff0117b5.bin|00 00 02 00 1a a0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|149|0xff011940|4868092|ROOT/1002_ParkLoading_wow_ff011940.bin|00 00 02 00 5e aa 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|151|0xff011a7f|5408764|ROOT/1008_AlleyToTower_wow_ff011a7f.bin|00 00 02 00 8a 94 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|153|0xff011bbc|1169404|ROOT/1008_TowerEntrance_wow_ff011bbc.bin|00 00 02 00 5a b6 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|155|0xff011c12|1433596|ROOT/1008_TowerGarden_wow_ff011c12.bin|00 00 02 00 34 9f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|157|0xff016b4f|2809852|ROOT/1601_Sewers_wow_ff016b4f.bin|00 00 02 00 c4 a5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|159|0xff016c34|3915772|ROOT/1602_Bridge_wow_ff016c34.bin|00 00 02 00 d5 ac 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|161|0xff016d1b|4804604|ROOT/1603_Foundry_wow_ff016d1b.bin|00 00 02 00 a8 71 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|163|0xff016e92|9392124|ROOT/1604_Rooftop_wow_ff016e92.bin|00 00 02 00 b6 b1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|165|0xff017024|9519100|ROOT/1605_BurningBuilding_wow_ff017024.bin|00 00 02 00 c2 bc 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|167|0xff0170bb|5081084|ROOT/1606_Alley_wow_ff0170bb.bin|00 00 02 00 6e bc 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|169|0xff01719e|7944188|ROOT/1607_RooftopToDiner_wow_ff01719e.bin|00 00 02 00 c7 ba 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|171|0xff017332|7325692|ROOT/1608_Diner_wow_ff017332.bin|00 00 02 00 17 af 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|173|0xff017b83|38908|ROOT/1604_SND_wow_ff017b83.bin|00 00 02 00 77 65 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|175|0xff017b8a|38908|ROOT/1605_SND_wow_ff017b8a.bin|00 00 02 00 a2 66 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|177|0xff017b91|38908|ROOT/1606_SND_wow_ff017b91.bin|00 00 02 00 52 67 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|179|0xff017b98|38908|ROOT/1607_SND_wow_ff017b98.bin|00 00 02 00 5f 66 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|181|0xff017b9f|38908|ROOT/1608_SND_wow_ff017b9f.bin|00 00 02 00 53 65 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|183|0xff020006|200700|ROOT/CH_JumpJumpRevolution_wow_ff020006.bin|00 00 02 00 34 cb 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|185|0xff052b6c|2379772|ROOT/1107_RitualRoom_wow_ff052b6c.bin|00 00 02 00 16 ae 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|187|0xff052de2|1601532|ROOT/1108_FGarden_wow_ff052de2.bin|00 00 02 00 0a 58 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|189|0xff052e11|747516|ROOT/1107_Transition08_wow_ff052e11.bin|00 00 02 00 ec a0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|191|0xff052e40|57340|ROOT/1100_Camera_wow_ff052e40.bin|00 00 02 00 ee b3 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|193|0xff0531fc|1224700|ROOT/1101_CargoFight_wow_ff0531fc.bin|00 00 02 00 7e 8c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|195|0xff053257|3452924|ROOT/1102_Inside_wow_ff053257.bin|00 00 02 00 1e b5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|197|0xff05329b|4136956|ROOT/1103_Outside_wow_ff05329b.bin|00 00 02 00 58 aa 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|199|0xff0532dc|1738748|ROOT/1101_02_wow_ff0532dc.bin|00 00 02 00 94 a6 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|201|0xff053334|1554428|ROOT/1104_GoingUp_wow_ff053334.bin|00 00 02 00 67 a0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|203|0xff053456|7630844|ROOT/0902_Rooftops_wow_ff053456.bin|00 00 02 00 14 82 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|205|0xff0534ff|2027516|ROOT/1105_Breakdown_wow_ff0534ff.bin|00 00 02 00 ad ac 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|207|0xff053564|3004412|ROOT/1106_Outside02_wow_ff053564.bin|00 00 02 00 e7 94 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|209|0xff053631|4626428|ROOT/0904_Foot_wow_ff053631.bin|00 00 02 00 be ac 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|211|0xff054729|817148|ROOT/1109_Rooftop_wow_ff054729.bin|00 00 02 00 5c 96 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|213|0xff057608|38908|ROOT/1109_SND_wow_ff057608.bin|00 00 02 00 fd 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|215|0xff05a077|2625532|ROOT/2101_Into_wow_ff05a077.bin|00 00 02 00 01 9f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|217|0xff05a18d|2041852|ROOT/2102_Acro_wow_ff05a18d.bin|00 00 02 00 54 82 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|219|0xff05aa52|51196|ROOT/2100_CAM_wow_ff05aa52.bin|00 00 02 00 2b a7 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|221|0xff05aa9e|2506748|ROOT/2103_OutRemix_wow_ff05aa9e.bin|00 00 02 00 46 73 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|223|0xff05ab3e|2252796|ROOT/2104_OverOffice_wow_ff05ab3e.bin|00 00 02 00 ef 5b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|225|0xff05ab82|1306620|ROOT/2105_HellC_wow_ff05ab82.bin|00 00 02 00 98 89 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|227|0xff05ab8e|40956|ROOT/2105_SND_wow_ff05ab8e.bin|00 00 02 00 aa 61 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|229|0xff05ac8c|2240508|ROOT/2106_RR2_wow_ff05ac8c.bin|00 00 02 00 1a aa 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|231|0xff05acd1|38908|ROOT/2106_SND_wow_ff05acd1.bin|00 00 02 00 71 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|233|0xff05acfd|868348|ROOT/2106T07_wow_ff05acfd.bin|00 00 02 00 1f b0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|235|0xff05ad09|36860|ROOT/2106T07_SND_wow_ff05ad09.bin|00 00 02 00 fd 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|237|0xff05ad36|1603580|ROOT/2107_FGarden2_wow_ff05ad36.bin|00 00 02 00 a5 9e 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|239|0xff05ad55|38908|ROOT/2107_FGarden2_SND_wow_ff05ad55.bin|00 00 02 00 74 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|241|0xff05cd20|40956|ROOT/2108_FinalBattle_SND_wow_ff05cd20.bin|00 00 02 00 a4 69 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|243|0xff05d572|118780|ROOT/CH_FrancisB_wow_ff05d572.bin|00 00 02 00 be b1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|245|0xff070618|3069948|ROOT/0301_wow_ff070618.bin|00 00 02 00 17 96 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|247|0xff07071e|2754556|ROOT/0302_wow_ff07071e.bin|00 00 02 00 9a 81 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|249|0xff070827|2574332|ROOT/0303_wow_ff070827.bin|00 00 02 00 8b 6c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|251|0xff070903|4411388|ROOT/0304_wow_ff070903.bin|00 00 02 00 9b 89 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|253|0xff070baf|2529276|ROOT/0305_wow_ff070baf.bin|00 00 02 00 b0 96 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|255|0xff070bf8|2226172|ROOT/0306_wow_ff070bf8.bin|00 00 02 00 55 74 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|257|0xff070c7d|2146300|ROOT/0307_wow_ff070c7d.bin|00 00 02 00 44 84 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|259|0xff070cf6|1441788|ROOT/0308_wow_ff070cf6.bin|00 00 02 00 2b 60 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|261|0xff0763f3|2379772|ROOT/0309_wow_ff0763f3.bin|00 00 02 00 20 83 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|263|0xff076fec|3844092|ROOT/0310_wow_ff076fec.bin|00 00 02 00 dc 98 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|265|0xff07aa08|153596|ROOT/CH_TeslaFred_wow_ff07aa08.bin|00 00 02 00 ac 6d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|267|0xff080c0f|2044|ROOT/1312_Shredder_NG_wow_ff080c0f.bin|00 01 00 00 78 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|269|0xff080f8e|2044|ROOT/1601_Sewers_NG_wow_ff080f8e.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|271|0xff080f95|2044|ROOT/1602_Bridge_NG_wow_ff080f95.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|273|0xff080f9c|2044|ROOT/1603_Foundry_NG_wow_ff080f9c.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|275|0xff080fa3|2044|ROOT/1604_Rooftop_NG_wow_ff080fa3.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|277|0xff080faa|2044|ROOT/1605_BurningBuilding_NG_wow_ff080faa.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|279|0xff080fb1|2044|ROOT/1606_Alley_NG_wow_ff080fb1.bin|11 01 00 00 80 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|281|0xff080fb8|2044|ROOT/1607_RooftopToDiner_NG_wow_ff080fb8.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|283|0xff080fbf|2044|ROOT/1608_Diner_NG_wow_ff080fbf.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|285|0xff080fc6|2044|ROOT/1702_Rooftops_NG_wow_ff080fc6.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|287|0xff080fcd|2044|ROOT/1703_DirtyFactory_NG_wow_ff080fcd.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|289|0xff080fd4|2044|ROOT/1704_TheDinner_NG_wow_ff080fd4.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|291|0xff080fdb|2044|ROOT/1705_TheChaseBegin_NG_wow_ff080fdb.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|293|0xff080fe2|2044|ROOT/1706_RooftopsChase_NG_wow_ff080fe2.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|295|0xff080fe9|2044|ROOT/1707_IndustrialChase_NG_wow_ff080fe9.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|297|0xff080ff0|2044|ROOT/1708_LeoCapture_NG_wow_ff080ff0.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|299|0xff080ff7|2044|ROOT/1709_IndustrialChaseReverse_NG_wow_ff080ff7.bin|11 01 00 00 8f 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|301|0xff080ffe|2044|ROOT/1710_RooftopsChaseReverse_NG_wow_ff080ffe.bin|11 01 00 00 8d 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|303|0xff081005|2044|ROOT/1711_TheChaseEnd_NG_wow_ff081005.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|305|0xff08100c|2044|ROOT/1712_Serpiente_NG_wow_ff08100c.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|307|0xff08142a|2044|ROOT/1801_ElevatorShaft_NG_wow_ff08142a.bin|11 01 00 00 88 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|309|0xff081431|2044|ROOT/1802_FirstCorridor_NG_wow_ff081431.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|311|0xff081438|2044|ROOT/1803_SecondCorridor_NG_wow_ff081438.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|313|0xff08143f|2044|ROOT/1804_Amphitheater_NG_wow_ff08143f.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|315|0xff081446|2044|ROOT/1805_ThirdCorridor_NG_wow_ff081446.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|317|0xff08144d|2044|ROOT/1806_FourthCorridor_NG_wow_ff08144d.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|319|0xff081454|2044|ROOT/1807_Ruins_NG_wow_ff081454.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|321|0xff08145b|2044|ROOT/1808_FifthCorridor_NG_wow_ff08145b.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|323|0xff081462|2044|ROOT/1809_Dungeon_NG_wow_ff081462.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|325|0xff081469|2044|ROOT/1810_SixthCorridor_NG_wow_ff081469.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|327|0xff081470|2044|ROOT/1811_Escape_NG_wow_ff081470.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|329|0xff081477|2044|ROOT/2001_OverTheGate_NG_wow_ff081477.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|331|0xff08147e|2044|ROOT/2012_TowerEntrance_NG_wow_ff08147e.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|333|0xff081485|2044|ROOT/2011_Walkway_NG_wow_ff081485.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|335|0xff08148c|2044|ROOT/2010_GardenMazeEntrance_NG_wow_ff08148c.bin|11 01 00 00 8b 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|337|0xff081493|2044|ROOT/2009_LockerRoom_NG_wow_ff081493.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|339|0xff08149a|2044|ROOT/2008_WaterPumps_NG_wow_ff08149a.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|341|0xff0814a1|2044|ROOT/2007_SmallDam_NG_wow_ff0814a1.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|343|0xff0814a8|2044|ROOT/2006_SmallWaterFall_NG_wow_ff0814a8.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|345|0xff0814af|2044|ROOT/2005_EnteringTheGarden_NG_wow_ff0814af.bin|11 01 00 00 8a 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|347|0xff0814b6|2044|ROOT/2004_GardenBalcony_NG_wow_ff0814b6.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|349|0xff0814bd|2044|ROOT/2003_ContainersStorage_NG_wow_ff0814bd.bin|11 01 00 00 8a 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|351|0xff0814c4|2044|ROOT/2002_ShippingDocks_NG_wow_ff0814c4.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|353|0xff0814cb|2044|ROOT/2101_Into_NG_wow_ff0814cb.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|355|0xff0814d2|2044|ROOT/2102_Acro_NG_wow_ff0814d2.bin|11 01 00 00 7f 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|357|0xff0814d9|2044|ROOT/2103_OutRemix_NG_wow_ff0814d9.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|359|0xff0814e0|2044|ROOT/2104_OverOffice_NG_wow_ff0814e0.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|361|0xff0814e7|2044|ROOT/2105_HellC_NG_wow_ff0814e7.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|363|0xff0814ee|2044|ROOT/2106_RR2_NG_wow_ff0814ee.bin|11 01 00 00 7f 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|365|0xff0814f5|2044|ROOT/2106T07_NG_wow_ff0814f5.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|367|0xff0814fc|2044|ROOT/2107_FGarden2_NG_wow_ff0814fc.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|369|0xff081503|2044|ROOT/2108_FinalBattle_NG_wow_ff081503.bin|11 01 00 00 8a 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|371|0xff08189f|2044|ROOT/1107_RitualRoom_NG_wow_ff08189f.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|373|0xff081bef|2044|ROOT/CH_ELandry_Platform_NG_wow_ff081bef.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|375|0xff081bf6|2044|ROOT/CH_ELandry_Platform_2_NG_wow_ff081bf6.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|377|0xff0b397a|184316|ROOT/0901_Tracks_GFX_wow_ff0b397a.bin|00 00 02 00 76 74 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|379|0xff0b3a04|165884|ROOT/1802_FirstCorridor_GFX_wow_ff0b3a04.bin|00 00 02 00 4f 8e 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|381|0xff0b3a28|106492|ROOT/0902_Rooftops_GFX_wow_ff0b3a28.bin|00 00 02 00 1c e7 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|383|0xff0b3b26|409596|ROOT/0903_Cheer_GFX_wow_ff0b3b26.bin|00 00 02 00 a8 18 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|385|0xff0b8105|8188|ROOT/1006_Rooftop_GFX_wow_ff0b8105.bin|1e 2e 00 00 80 1d 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|387|0xff0b8111|18428|ROOT/1006_RooftopToStreet_GFX_wow_ff0b8111.bin|d2 58 00 00 21 41 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|389|0xff0b8166|100348|ROOT/1804_Amphitheater_GFX_wow_ff0b8166.bin|00 00 02 00 b7 68 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|391|0xff0b8198|2044|ROOT/0904_Foot_GFX_wow_ff0b8198.bin|fc 00 00 00 73 00 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|393|0xff0b81ae|20476|ROOT/2004_GardenBalcony_GFX_wow_ff0b81ae.bin|04 7a 00 00 1a 4b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|395|0xff0b81d9|102396|ROOT/GFX_Gato_wow_ff0b81d9.bin|00 00 02 00 b2 4f 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|397|0xff0b8204|2044|ROOT/1801_ElevatorShaft_GFX_wow_ff0b8204.bin|fc 00 00 00 7f 00 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|399|0xff0b982a|24572|ROOT/GFX_Mono_wow_ff0b982a.bin|06 ae 00 00 60 5f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|401|0xff0b9830|174076|ROOT/GFX_CommonBoss_wow_ff0b9830.bin|00 00 02 00 f1 fd 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|403|0xff0b9836|69628|ROOT/GFX_Serpiente_wow_ff0b9836.bin|21 cc 01 00 12 0e 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|405|0xff0b9cb5|6140|ROOT/1806_FourthCorridor_GFX_wow_ff0b9cb5.bin|74 1d 00 00 a7 10 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|407|0xff0b9cc2|147452|ROOT/1808_FifthCorridor_GFX_wow_ff0b9cc2.bin|00 00 02 00 d9 a2 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|409|0xff0b9cdc|12284|ROOT/1809_Dungeon_GFX_wow_ff0b9cdc.bin|a5 41 00 00 13 2d 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|411|0xff0baecc|20476|ROOT/1811_GFX_wow_ff0baecc.bin|5b 63 00 00 47 4c 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|413|0xff0baf1a|102396|ROOT/1107_GFX_wow_ff0baf1a.bin|59 b1 01 00 90 8c 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|415|0xff0baf89|276476|ROOT/GFX_Aguila_wow_ff0baf89.bin|00 00 02 00 88 2a 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|417|0xff0bb89f|12284|ROOT/1003_GFX_wow_ff0bb89f.bin|03 52 00 00 37 2b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|419|0xff0bb8a8|12284|ROOT/1001_GFX_wow_ff0bb8a8.bin|fe 56 00 00 9c 2d 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|421|0xff0bb8b6|16380|ROOT/1002_GFX_wow_ff0bb8b6.bin|64 5c 00 00 ee 38 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|423|0xff0bb8d5|40956|ROOT/1007_GFX_wow_ff0bb8d5.bin|70 12 01 00 ca 9b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|425|0xff0bb90c|18428|ROOT/1008_GFX_wow_ff0bb90c.bin|3b 67 00 00 33 43 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|427|0xff0bb93f|16380|ROOT/1103_GFX_wow_ff0bb93f.bin|5f 64 00 00 0f 38 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|429|0xff0bbd04|18428|ROOT/1106_GFX_wow_ff0bbd04.bin|55 7f 00 00 70 41 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|431|0xff0bbd1a|32764|ROOT/1104_GFX_wow_ff0bbd1a.bin|00 00 02 00 46 65 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|433|0xff0bbd29|94204|ROOT/1105_GFX_wow_ff0bbd29.bin|00 00 02 00 c3 79 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|435|0xff0bbd79|2044|ROOT/1101_02_GFX_wow_ff0bbd79.bin|7a 05 00 00 5e 03 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|437|0xff0b5ff2|221180|ROOT/1601_GFX_wow_ff0b5ff2.bin|00 00 02 00 86 78 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|439|0xff0b7d4d|8188|ROOT/1005_GFX_wow_ff0b7d4d.bin|db 3f 00 00 d5 1a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|441|0xff0b7f97|2044|ROOT/1004_GFX_wow_ff0b7f97.bin|9a 0f 00 00 8d 07 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|443|0xff0b829e|4092|ROOT/1008A_GFX_wow_ff0b829e.bin|f6 14 00 00 12 0b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|445|0xff0b82b5|8188|ROOT/2001_GFX_wow_ff0b82b5.bin|68 2f 00 00 6d 1f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|447|0xff0b92b7|4092|ROOT/1006A_GFX_wow_ff0b92b7.bin|fd 10 00 00 0a 08 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|449|0xff0b9cc4|2044|ROOT/1706_GFX_wow_ff0b9cc4.bin|6f 0b 00 00 e1 05 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|451|0xff0b9ccc|14332|ROOT/1707_GFX_wow_ff0b9ccc.bin|e7 48 00 00 a2 37 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|453|0xff0b9cdd|2044|ROOT/1708_GFX_wow_ff0b9cdd.bin|d2 0c 00 00 14 06 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|455|0xff0b9ce8|14332|ROOT/1709_GFX_wow_ff0b9ce8.bin|37 42 00 00 81 35 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|457|0xff0b9cf4|2044|ROOT/1710_GFX_wow_ff0b9cf4.bin|6f 0b 00 00 e3 05 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|459|0xff0b9cfc|16380|ROOT/1711_GFX_wow_ff0b9cfc.bin|f9 46 00 00 f2 3b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|461|0xff0bba12|176124|ROOT/1605_GFX_wow_ff0bba12.bin|00 00 02 00 d5 54 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|463|0xff0bcd02|86012|ROOT/1302_GFX_wow_ff0bcd02.bin|00 00 02 00 0e d3 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|465|0xff0bd64c|75772|ROOT/1107A_GFX_wow_ff0bd64c.bin|ee 81 01 00 1a 25 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|467|0xff0bd660|77820|ROOT/2106_GFX_wow_ff0bd660.bin|00 00 02 00 24 b0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|469|0xff0bd69f|145404|ROOT/2106T07_GFX_wow_ff0bd69f.bin|00 00 02 00 f8 c2 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|471|0xff0bd6b5|4092|ROOT/1303_GFX_wow_ff0bd6b5.bin|14 15 00 00 8e 0a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|473|0xff0bd8f1|6140|ROOT/1306_GFX_wow_ff0bd8f1.bin|8d 1d 00 00 4d 10 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|475|0xff0bd8fc|122876|ROOT/1307_GFX_wow_ff0bd8fc.bin|00 00 02 00 c2 b1 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|477|0xff0bd934|8188|ROOT/1311_GFX_wow_ff0bd934.bin|97 39 00 00 1b 19 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|479|0xff0be55c|24572|ROOT/1308_GFX_wow_ff0be55c.bin|a3 8c 00 00 da 5c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|481|0xff0be801|133116|ROOT/2108_GFX_wow_ff0be801.bin|00 00 02 00 6e 40 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|483|0xff0be826|16380|ROOT/1603_GFX_wow_ff0be826.bin|16 69 00 00 cb 3d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|485|0xff0b0446|16380|ROOT/GFX_CH_Slide01_wow_ff0b0446.bin|ba 69 00 00 dc 39 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|487|0xff0b0471|16380|ROOT/GFX_CH_Wii_Slide02_wow_ff0b0471.bin|c2 66 00 00 8d 39 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|489|0xff0b0491|16380|ROOT/gfx_CH_Slide03_wow_ff0b0491.bin|4b 60 00 00 5b 3a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|491|0xff0b05a9|4092|ROOT/GFX_CH_Mike_wow_ff0b05a9.bin|78 27 00 00 21 0a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|493|0xff0b2646|18428|ROOT/1312_GFX_wow_ff0b2646.bin|95 5d 00 00 f5 46 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|495|0xff0b2d4c|473084|ROOT/StartMenu_Quad_GFX_wow_ff0b2d4c.bin|00 00 02 00 25 8f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|497|0xff0c9614|26620|ROOT/1703_GFX_wow_ff0c9614.bin|ab 86 00 00 12 65 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|499|0xff0d219d|1275900|ROOT/1301_DeliveryArea_wow_ff0d219d.bin|00 00 02 00 95 7b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|501|0xff0d237d|3643388|ROOT/1302_Alleyways_wow_ff0d237d.bin|00 00 02 00 49 8b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|503|0xff0d25bd|49148|ROOT/1300_Camera_wow_ff0d25bd.bin|00 00 02 00 54 ab 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|505|0xff0d35ad|4261884|ROOT/1307_Temple_wow_ff0d35ad.bin|00 00 02 00 a8 b6 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|507|0xff0d35b3|2359292|ROOT/1308_AlleyToHell_wow_ff0d35b3.bin|00 00 02 00 e6 91 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|509|0xff0d35b9|6617084|ROOT/1309_RoofsA_wow_ff0d35b9.bin|00 00 02 00 8a 95 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|511|0xff0d35bf|7735292|ROOT/1310_RoofsB_wow_ff0d35bf.bin|00 00 02 00 8f 9f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|513|0xff0d35c5|6739964|ROOT/1311_RoofsC_wow_ff0d35c5.bin|00 00 02 00 ed 98 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|515|0xff0d5cb9|7032828|ROOT/1303_ChinatownA_wow_ff0d5cb9.bin|00 00 02 00 05 b5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|517|0xff0d5cbf|6559740|ROOT/1304_ChinatownB_wow_ff0d5cbf.bin|00 00 02 00 9a aa 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|519|0xff0d5cc5|7718908|ROOT/1306_ChinatownC_wow_ff0d5cc5.bin|00 00 02 00 c6 c0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|521|0xff0d8f63|2142204|ROOT/CHWii_Don01_CityJump_wow_ff0d8f63.bin|00 00 02 00 5f 6a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|523|0xff0d8f6b|7679996|ROOT/CHWii_Don01_PartA_wow_ff0d8f6b.bin|00 00 02 00 42 76 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|525|0xff0d8f72|5199868|ROOT/CHWii_Don01_PartB_wow_ff0d8f72.bin|00 00 02 00 4b ae 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|527|0xff0d8f79|5574652|ROOT/CHWii_Don01_PartC_wow_ff0d8f79.bin|00 00 02 00 5a b1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|529|0xff0d8f87|122876|ROOT/CHWii_Don01_Accessories_wow_ff0d8f87.bin|00 00 02 00 26 6f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|531|0xff0d8f8e|14332|ROOT/CHWii_Don01_Camera_wow_ff0d8f8e.bin|82 ca 00 00 02 30 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|533|0xff0d9e2e|585724|ROOT/1312_Shredder_wow_ff0d9e2e.bin|00 00 02 00 eb cd 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|535|0xff0d9e5c|73724|ROOT/1312_SND_wow_ff0d9e5c.bin|00 00 02 00 7a 61 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|537|0xff0dc176|2142204|ROOT/CHWii_Don01_CityShort_wow_ff0dc176.bin|00 00 02 00 15 69 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|539|0xff0dc17d|5423100|ROOT/CHWii_Don01_ShortA_wow_ff0dc17d.bin|00 00 02 00 01 89 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|541|0xff0dc184|4831228|ROOT/CHWii_Don01_ShortB_wow_ff0dc184.bin|00 00 02 00 9b ad 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|543|0xff0dc18b|122876|ROOT/CHWii_Don01_Short_Accessories_wow_ff0dc18b.bin|00 00 02 00 18 6f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|545|0xff0dc192|14332|ROOT/CHWii_Don01_Short_Camera_wow_ff0dc192.bin|82 ca 00 00 0c 30 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|547|0xff0ebc66|5076988|ROOT/0903_Cheer_wow_ff0ebc66.bin|00 00 02 00 30 89 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|549|0xff0ed051|53244|ROOT/0100_Accessories_wow_ff0ed051.bin|00 00 02 00 2e 6d 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|551|0xff0ed057|30716|ROOT/0200_Accessories_wow_ff0ed057.bin|00 00 02 00 26 6e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|553|0xff0ed05d|2142204|ROOT/0300_Accessories_wow_ff0ed05d.bin|00 00 02 00 4a 6d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|555|0xff0ed063|1110012|ROOT/0400_Accessories_wow_ff0ed063.bin|00 00 02 00 c4 6b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|557|0xff0ed075|30716|ROOT/0700_Accessories_wow_ff0ed075.bin|00 00 02 00 67 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|559|0xff0ed07b|2140156|ROOT/0800_Accessories_wow_ff0ed07b.bin|00 00 02 00 25 6c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|561|0xff0ed081|30716|ROOT/0900_Accessories_wow_ff0ed081.bin|00 00 02 00 f1 6a 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|563|0xff0ed087|32764|ROOT/1000_Accessories_wow_ff0ed087.bin|00 00 02 00 d5 6d 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|565|0xff0ed08d|30716|ROOT/1100_Accessories_wow_ff0ed08d.bin|00 00 02 00 06 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|567|0xff0ed093|30716|ROOT/1200_Accessories_wow_ff0ed093.bin|00 00 02 00 c2 6e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|569|0xff0ed099|30716|ROOT/1300_Accessories_wow_ff0ed099.bin|00 00 02 00 18 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|571|0xff0ed0ab|30716|ROOT/1600_Accessories_wow_ff0ed0ab.bin|00 00 02 00 19 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|573|0xff0ed0b1|790524|ROOT/1700_Accessories_wow_ff0ed0b1.bin|00 00 02 00 f0 70 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|575|0xff0ed0b7|30716|ROOT/1800_Accessories_wow_ff0ed0b7.bin|00 00 02 00 51 6e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|577|0xff0ed0c3|30716|ROOT/2000_Accessories_wow_ff0ed0c3.bin|00 00 02 00 6c 6e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|579|0xff0ed0c9|28668|ROOT/2100_Accessories_wow_ff0ed0c9.bin|00 00 02 00 28 6a 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|581|0xff0edb0b|38908|ROOT/0301_SND_wow_ff0edb0b.bin|00 00 02 00 ec 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|583|0xff0edb11|40956|ROOT/0302_SND_wow_ff0edb11.bin|00 00 02 00 00 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|585|0xff0edb17|40956|ROOT/0303_SND_wow_ff0edb17.bin|00 00 02 00 05 60 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|587|0xff0edb1d|38908|ROOT/0304_SND_wow_ff0edb1d.bin|00 00 02 00 34 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|589|0xff0edb23|38908|ROOT/0305_SND_wow_ff0edb23.bin|00 00 02 00 c0 6a 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|591|0xff0edb29|40956|ROOT/0306_SND_wow_ff0edb29.bin|00 00 02 00 1e 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|593|0xff0edb2f|38908|ROOT/0307_SND_wow_ff0edb2f.bin|00 00 02 00 c3 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|595|0xff0edb35|40956|ROOT/0401_SND_wow_ff0edb35.bin|00 00 02 00 eb 59 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|597|0xff0edb3b|40956|ROOT/0402_SND_wow_ff0edb3b.bin|00 00 02 00 08 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|599|0xff0edb41|38908|ROOT/0403_SND_wow_ff0edb41.bin|00 00 02 00 39 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|601|0xff0edb47|40956|ROOT/0404_SND_wow_ff0edb47.bin|00 00 02 00 7c 63 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|603|0xff0edb4d|38908|ROOT/0405_SND_wow_ff0edb4d.bin|00 00 02 00 e2 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|605|0xff0edb53|38908|ROOT/0406_SND_wow_ff0edb53.bin|00 00 02 00 7e 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|607|0xff0edb59|40956|ROOT/0407_SND_wow_ff0edb59.bin|00 00 02 00 17 63 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|609|0xff0edb5f|38908|ROOT/0701_SND_wow_ff0edb5f.bin|00 00 02 00 03 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|611|0xff0edb65|38908|ROOT/0702_SND_wow_ff0edb65.bin|00 00 02 00 aa 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|613|0xff0edb6b|38908|ROOT/0703_SND_wow_ff0edb6b.bin|00 00 02 00 34 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|615|0xff0edb71|38908|ROOT/0704_SND_wow_ff0edb71.bin|00 00 02 00 29 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|617|0xff0edb77|38908|ROOT/0705_SND_wow_ff0edb77.bin|00 00 02 00 12 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|619|0xff0edb7d|36860|ROOT/0706_SND_wow_ff0edb7d.bin|00 00 02 00 80 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|621|0xff0edb83|38908|ROOT/0707_SND_wow_ff0edb83.bin|00 00 02 00 42 63 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|623|0xff0edb89|38908|ROOT/0708_SND_wow_ff0edb89.bin|00 00 02 00 41 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|625|0xff0edb8f|38908|ROOT/0709_SND_wow_ff0edb8f.bin|00 00 02 00 b1 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|627|0xff0edb95|38908|ROOT/0710_SND_wow_ff0edb95.bin|00 00 02 00 35 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|629|0xff0edb9b|38908|ROOT/0711_SND_wow_ff0edb9b.bin|00 00 02 00 c6 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|631|0xff0edba1|38908|ROOT/0712_SND_wow_ff0edba1.bin|00 00 02 00 05 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|633|0xff0edba7|38908|ROOT/0713_SND_wow_ff0edba7.bin|00 00 02 00 5b 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|635|0xff0edbad|40956|ROOT/0901_SND_wow_ff0edbad.bin|00 00 02 00 38 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|637|0xff0edbb3|40956|ROOT/0902_SND_wow_ff0edbb3.bin|00 00 02 00 d1 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|639|0xff0edbb9|38908|ROOT/0903_SND_wow_ff0edbb9.bin|00 00 02 00 18 5b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|641|0xff0edbbf|38908|ROOT/0904_SND_wow_ff0edbbf.bin|00 00 02 00 b3 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|643|0xff0edbc5|38908|ROOT/0999_SND_wow_ff0edbc5.bin|00 00 02 00 3a 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|645|0xff0edbcb|38908|ROOT/1001_SND_wow_ff0edbcb.bin|00 00 02 00 76 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|647|0xff0edbd1|36860|ROOT/1002_SND_wow_ff0edbd1.bin|00 00 02 00 3d 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|649|0xff0edbd7|38908|ROOT/1003_SND_wow_ff0edbd7.bin|00 00 02 00 6d 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|651|0xff0edbdd|4092|ROOT/1004_SND_wow_ff0edbdd.bin|4f 1b 00 00 5e 09 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|653|0xff0edbe3|40956|ROOT/1005_SND_wow_ff0edbe3.bin|00 00 02 00 f1 5e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|655|0xff0edbe9|40956|ROOT/1006_SND_wow_ff0edbe9.bin|00 00 02 00 aa 61 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|657|0xff0edbef|36860|ROOT/1006A_SND_wow_ff0edbef.bin|00 00 02 00 80 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|659|0xff0edbf5|38908|ROOT/1006B_SND_wow_ff0edbf5.bin|00 00 02 00 5d 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|661|0xff0edbfb|38908|ROOT/1007_SND_wow_ff0edbfb.bin|00 00 02 00 93 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|663|0xff0edc01|36860|ROOT/1008_SND_wow_ff0edc01.bin|00 00 02 00 36 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|665|0xff0edc07|38908|ROOT/1008A_SND_wow_ff0edc07.bin|00 00 02 00 11 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|667|0xff0edc0d|38908|ROOT/1008B_SND_wow_ff0edc0d.bin|00 00 02 00 7d 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|669|0xff0edc13|38908|ROOT/1009_SND_wow_ff0edc13.bin|00 00 02 00 2e 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|671|0xff0edc19|38908|ROOT/1009A_SND_wow_ff0edc19.bin|00 00 02 00 df 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|673|0xff0edc1f|38908|ROOT/1101_02_SND_wow_ff0edc1f.bin|00 00 02 00 2a 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|675|0xff0edc25|38908|ROOT/1101_SND_wow_ff0edc25.bin|00 00 02 00 cd 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|677|0xff0edc2b|38908|ROOT/1102_SND_wow_ff0edc2b.bin|00 00 02 00 12 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|679|0xff0edc31|40956|ROOT/1103_SND_wow_ff0edc31.bin|00 00 02 00 b8 5c 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|681|0xff0edc37|233468|ROOT/1104_SND_wow_ff0edc37.bin|00 00 02 00 88 a9 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|683|0xff0edc3d|38908|ROOT/1105_SND_wow_ff0edc3d.bin|00 00 02 00 e5 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|685|0xff0edc43|40956|ROOT/1106_SND_wow_ff0edc43.bin|00 00 02 00 0e 5c 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|687|0xff0edc49|38908|ROOT/1107_SND_wow_ff0edc49.bin|00 00 02 00 db 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|689|0xff0edc4f|38908|ROOT/1107A_SND_wow_ff0edc4f.bin|00 00 02 00 15 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|691|0xff0edc55|38908|ROOT/1108_SND_wow_ff0edc55.bin|00 00 02 00 b4 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|693|0xff0edc5b|40956|ROOT/1201_SND_wow_ff0edc5b.bin|00 00 02 00 df 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|695|0xff0edc61|630780|ROOT/1202_SND_wow_ff0edc61.bin|00 00 02 00 17 f1 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|697|0xff0edc67|40956|ROOT/1203_SND_wow_ff0edc67.bin|00 00 02 00 0f 60 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|699|0xff0edc6d|40956|ROOT/1204_SND_wow_ff0edc6d.bin|00 00 02 00 46 5b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|701|0xff0edc73|38908|ROOT/1205_SND_wow_ff0edc73.bin|00 00 02 00 30 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|703|0xff0edc79|40956|ROOT/1206_SND_wow_ff0edc79.bin|00 00 02 00 2d 5b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|705|0xff0edc7f|272380|ROOT/1207_SND_wow_ff0edc7f.bin|00 00 02 00 5d c9 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|707|0xff0edc85|40956|ROOT/1208_SND_wow_ff0edc85.bin|00 00 02 00 ec 5f 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|709|0xff0edc8b|40956|ROOT/1209_SND_wow_ff0edc8b.bin|00 00 02 00 5a 5c 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|711|0xff0edc91|40956|ROOT/1301_SND_wow_ff0edc91.bin|00 00 02 00 b6 60 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|713|0xff0edc97|38908|ROOT/1302_SND_wow_ff0edc97.bin|00 00 02 00 7f 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|715|0xff0edcaf|40956|ROOT/1801_SND_wow_ff0edcaf.bin|00 00 02 00 24 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|717|0xff0edcb5|38908|ROOT/1802_SND_wow_ff0edcb5.bin|00 00 02 00 d0 6a 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|719|0xff0edcbb|38908|ROOT/1803_SND_wow_ff0edcbb.bin|00 00 02 00 56 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|721|0xff0edcc1|174076|ROOT/1804_SND_wow_ff0edcc1.bin|00 00 02 00 d7 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|723|0xff0edcc7|38908|ROOT/1805_SND_wow_ff0edcc7.bin|00 00 02 00 42 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|725|0xff0edccd|40956|ROOT/1806_SND_wow_ff0edccd.bin|00 00 02 00 89 5f 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|727|0xff0edcd3|38908|ROOT/1807_SND_wow_ff0edcd3.bin|00 00 02 00 7d 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|729|0xff0edcd9|38908|ROOT/1808_SND_wow_ff0edcd9.bin|00 00 02 00 9e 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|731|0xff0edcdf|40956|ROOT/1809_SND_wow_ff0edcdf.bin|00 00 02 00 8b 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|733|0xff0edce5|40956|ROOT/1810_SND_wow_ff0edce5.bin|00 00 02 00 79 60 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|735|0xff0edceb|38908|ROOT/2001_SND_wow_ff0edceb.bin|00 00 02 00 ed 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|737|0xff0edcf1|38908|ROOT/2002_SND_wow_ff0edcf1.bin|00 00 02 00 eb 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|739|0xff0edcf7|38908|ROOT/2003_SND_wow_ff0edcf7.bin|00 00 02 00 09 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|741|0xff0edcfd|38908|ROOT/2004_SND_wow_ff0edcfd.bin|00 00 02 00 21 63 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|743|0xff0edd03|38908|ROOT/2005_SND_wow_ff0edd03.bin|00 00 02 00 7c 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|745|0xff0edd09|38908|ROOT/2006_SND_wow_ff0edd09.bin|00 00 02 00 82 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|747|0xff0edd0f|10236|ROOT/2007_SND_wow_ff0edd0f.bin|72 b7 00 00 d3 26 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|749|0xff0edd15|38908|ROOT/2008_SND_wow_ff0edd15.bin|00 00 02 00 21 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|751|0xff0edd1b|4092|ROOT/2009_SND_wow_ff0edd1b.bin|73 18 00 00 40 08 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|753|0xff0edd21|40956|ROOT/2010_SND_wow_ff0edd21.bin|00 00 02 00 99 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|755|0xff0edd27|40956|ROOT/1307_SND_wow_ff0edd27.bin|00 00 02 00 42 5f 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|757|0xff0edd2d|40956|ROOT/1308_SND_wow_ff0edd2d.bin|00 00 02 00 a9 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|759|0xff0edd33|38908|ROOT/1309_SND_wow_ff0edd33.bin|00 00 02 00 84 63 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|761|0xff0edd39|38908|ROOT/1310_SND_wow_ff0edd39.bin|00 00 02 00 94 63 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|763|0xff0edd3f|75772|ROOT/1311_SND_wow_ff0edd3f.bin|00 00 02 00 88 59 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|765|0xff0e44e5|40956|ROOT/0103_SND_wow_ff0e44e5.bin|00 00 02 00 a7 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|767|0xff0e44eb|40956|ROOT/0104_SND_wow_ff0e44eb.bin|00 00 02 00 4b 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|769|0xff0e44f1|38908|ROOT/0201_SND_wow_ff0e44f1.bin|00 00 02 00 b5 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|771|0xff0e44f7|38908|ROOT/0202_SND_wow_ff0e44f7.bin|00 00 02 00 5b 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|773|0xff0e44fd|38908|ROOT/0203_SND_wow_ff0e44fd.bin|00 00 02 00 1d 69 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|775|0xff0e4503|38908|ROOT/0204_SND_wow_ff0e4503.bin|00 00 02 00 7d 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|777|0xff0e4509|38908|ROOT/0205_SND_wow_ff0e4509.bin|00 00 02 00 2a 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|779|0xff0e450f|38908|ROOT/0206_SND_wow_ff0e450f.bin|00 00 02 00 6a 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|781|0xff0e4515|38908|ROOT/0207_SND_wow_ff0e4515.bin|00 00 02 00 dd 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|783|0xff0e451b|38908|ROOT/0208_SND_wow_ff0e451b.bin|00 00 02 00 00 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|785|0xff0e4521|38908|ROOT/0209_SND_wow_ff0e4521.bin|00 00 02 00 29 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|787|0xff0e4527|38908|ROOT/0210_SND_wow_ff0e4527.bin|00 00 02 00 33 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|789|0xff0e452d|38908|ROOT/0211_SND_wow_ff0e452d.bin|00 00 02 00 40 6a 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|791|0xff0e4533|38908|ROOT/0308_SND_wow_ff0e4533.bin|00 00 02 00 57 6a 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|793|0xff0e4539|331772|ROOT/0309_SND_wow_ff0e4539.bin|00 00 02 00 45 b1 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|795|0xff0e453f|49148|ROOT/0310_SND_wow_ff0e453f.bin|00 00 02 00 c3 3c 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|797|0xff0e4545|36860|ROOT/1304_SND_wow_ff0e4545.bin|00 00 02 00 b7 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|799|0xff0e454b|38908|ROOT/1306_SND_wow_ff0e454b.bin|00 00 02 00 b8 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|801|0xff0e4552|38908|ROOT/1601_SND_wow_ff0e4552.bin|00 00 02 00 98 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|803|0xff0e4558|38908|ROOT/1602_SND_wow_ff0e4558.bin|00 00 02 00 9b 63 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|805|0xff0e455e|38908|ROOT/1603_SND_wow_ff0e455e.bin|00 00 02 00 bd 61 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|807|0xff0e4564|38908|ROOT/2101_SND_wow_ff0e4564.bin|00 00 02 00 51 63 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|809|0xff0e456a|40956|ROOT/2102_SND_wow_ff0e456a.bin|00 00 02 00 10 5e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|811|0xff0e4570|36860|ROOT/2103_SND_wow_ff0e4570.bin|00 00 02 00 1e 58 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|813|0xff0e4576|38908|ROOT/2104_SND_wow_ff0e4576.bin|00 00 02 00 50 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|815|0xff0e459a|36860|ROOT/1303_SND_wow_ff0e459a.bin|00 00 02 00 b9 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|817|0xff0e4a56|36860|ROOT/0903A_SND_wow_ff0e4a56.bin|00 00 02 00 72 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|819|0xff0e4a5c|262140|ROOT/0903A_GFX_wow_ff0e4a5c.bin|00 00 02 00 5a bc 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|821|0xff0e4a62|36860|ROOT/0900A_SND_wow_ff0e4a62.bin|00 00 02 00 be 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|823|0xff0e4a68|6140|ROOT/0900A_GFX_wow_ff0e4a68.bin|51 1e 00 00 6e 16 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|825|0xff0e4b0f|219132|ROOT/0101_GFX_wow_ff0e4b0f.bin|00 00 02 00 78 87 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|827|0xff0e4b16|120828|ROOT/0102_GFX_wow_ff0e4b16.bin|4e ff 01 00 5f d3 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|829|0xff0e4b1d|71676|ROOT/0103_GFX_wow_ff0e4b1d.bin|00 00 02 00 e9 73 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|831|0xff0e4b24|110588|ROOT/0104_GFX_wow_ff0e4b24.bin|70 dd 01 00 6c af 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|833|0xff0e4b2b|2044|ROOT/0105_GFX_wow_ff0e4b2b.bin|11 01 00 00 7d 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|835|0xff0e4b39|135164|ROOT/0106_GFX_wow_ff0e4b39.bin|00 00 02 00 2a a8 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|837|0xff0e4b40|272380|ROOT/0107_GFX_wow_ff0e4b40.bin|00 00 02 00 0a 8e 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|839|0xff0e4b47|4092|ROOT/0201_GFX_wow_ff0e4b47.bin|fa 10 00 00 ee 09 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|841|0xff0e4b4e|40956|ROOT/0202_GFX_wow_ff0e4b4e.bin|a7 e3 00 00 a9 98 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|843|0xff0e4b55|4092|ROOT/0203_GFX_wow_ff0e4b55.bin|fa 10 00 00 4b 0a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|845|0xff0e4b5c|4092|ROOT/0204_GFX_wow_ff0e4b5c.bin|c7 1d 00 00 7d 0e 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|847|0xff0e4b63|12284|ROOT/0205_GFX_wow_ff0e4b63.bin|a6 40 00 00 15 29 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|849|0xff0e4b6a|2044|ROOT/0206_GFX_wow_ff0e4b6a.bin|11 01 00 00 7d 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|851|0xff0e4b71|8188|ROOT/0207_GFX_wow_ff0e4b71.bin|c4 32 00 00 57 19 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|853|0xff0e4b78|32764|ROOT/0208_GFX_wow_ff0e4b78.bin|63 cc 00 00 7e 7d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|855|0xff0e4b7f|8188|ROOT/0209_GFX_wow_ff0e4b7f.bin|f0 2e 00 00 68 1a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|857|0xff0e4b86|2044|ROOT/0210_GFX_wow_ff0e4b86.bin|6a 0b 00 00 df 05 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|859|0xff0e4b8d|2044|ROOT/0211_GFX_wow_ff0e4b8d.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|861|0xff0e4b94|194556|ROOT/0301_GFX_wow_ff0e4b94.bin|00 00 02 00 3f ac 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|863|0xff0e4b9b|194556|ROOT/0302_GFX_wow_ff0e4b9b.bin|00 00 02 00 5e b9 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|865|0xff0e4ba2|208892|ROOT/0303_GFX_wow_ff0e4ba2.bin|00 00 02 00 95 97 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|867|0xff0e4ba9|118780|ROOT/0304_GFX_wow_ff0e4ba9.bin|00 00 02 00 85 b3 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|869|0xff0e4bb0|100348|ROOT/0305_GFX_wow_ff0e4bb0.bin|ab 96 01 00 f8 80 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|871|0xff0e4bb7|184316|ROOT/0306_GFX_wow_ff0e4bb7.bin|00 00 02 00 01 cd 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|873|0xff0e4bbe|2044|ROOT/0307_GFX_wow_ff0e4bbe.bin|11 01 00 00 7f 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|875|0xff0e4bc5|2044|ROOT/0308_GFX_wow_ff0e4bc5.bin|11 01 00 00 7a 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|877|0xff0e4bcc|255996|ROOT/0309_GFX_wow_ff0e4bcc.bin|00 00 02 00 1a a8 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|879|0xff0e4bd3|264188|ROOT/0310_GFX_wow_ff0e4bd3.bin|00 00 02 00 05 7a 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|881|0xff0e4bda|135164|ROOT/0401_GFX_wow_ff0e4bda.bin|00 00 02 00 02 54 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|883|0xff0e4be1|368636|ROOT/0402_GFX_wow_ff0e4be1.bin|00 00 02 00 87 7f 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|885|0xff0e4be8|122876|ROOT/0403_GFX_wow_ff0e4be8.bin|00 00 02 00 cc a8 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|887|0xff0e4bef|124924|ROOT/0404_GFX_wow_ff0e4bef.bin|00 00 02 00 85 4b 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|889|0xff0e4bf6|2044|ROOT/0405_GFX_wow_ff0e4bf6.bin|11 01 00 00 7f 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|891|0xff0e4bfd|67580|ROOT/0406_GFX_wow_ff0e4bfd.bin|00 00 02 00 ea a3 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|893|0xff0e4c04|4092|ROOT/0407_GFX_wow_ff0e4c04.bin|8a 13 00 00 d5 0a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|895|0xff0e4c0b|53244|ROOT/0701_GFX_wow_ff0e4c0b.bin|cb 0c 01 00 2e cd 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|897|0xff0e4c12|16380|ROOT/0702_GFX_wow_ff0e4c12.bin|73 50 00 00 d1 3f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|899|0xff0e4c19|28668|ROOT/0703_GFX_wow_ff0e4c19.bin|3f 97 00 00 df 6d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|901|0xff0e4c20|2044|ROOT/0704_GFX_wow_ff0e4c20.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|903|0xff0e4c27|16380|ROOT/0705_GFX_wow_ff0e4c27.bin|ab 4b 00 00 bc 3c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|905|0xff0e4c2e|22524|ROOT/0706_GFX_wow_ff0e4c2e.bin|82 79 00 00 51 54 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|907|0xff0e4c35|120828|ROOT/0707_GFX_wow_ff0e4c35.bin|00 00 02 00 8a c1 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|909|0xff0e4c3c|2044|ROOT/0708_GFX_wow_ff0e4c3c.bin|11 01 00 00 7f 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|911|0xff0e4c43|20476|ROOT/0709_GFX_wow_ff0e4c43.bin|d0 7d 00 00 e0 4f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|913|0xff0e4c4a|2044|ROOT/0710_GFX_wow_ff0e4c4a.bin|11 01 00 00 7d 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|915|0xff0e4c51|45052|ROOT/0711_GFX_wow_ff0e4c51.bin|a6 13 01 00 bc af 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|917|0xff0e4c58|28668|ROOT/0712_GFX_wow_ff0e4c58.bin|3d ab 00 00 1a 6f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|919|0xff0e4c5f|18428|ROOT/0713_GFX_wow_ff0e4c5f.bin|71 5f 00 00 7e 47 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|921|0xff0e4c66|67580|ROOT/0801_GFX_wow_ff0e4c66.bin|00 00 02 00 7d d4 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|923|0xff0e4c6d|4092|ROOT/0802_GFX_wow_ff0e4c6d.bin|9b 0f 00 00 f7 09 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|925|0xff0e4c74|12284|ROOT/0803_GFX_wow_ff0e4c74.bin|34 52 00 00 42 29 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|927|0xff0e4c7b|10236|ROOT/0804_GFX_wow_ff0e4c7b.bin|83 3f 00 00 9d 23 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|929|0xff0e4c82|2044|ROOT/0805_GFX_wow_ff0e4c82.bin|11 01 00 00 7d 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|931|0xff0e4c89|16380|ROOT/0806_GFX_wow_ff0e4c89.bin|3b 75 00 00 80 3f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|933|0xff0e4c90|45052|ROOT/0807_GFX_wow_ff0e4c90.bin|c9 09 01 00 5d ab 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|935|0xff0e4c97|65532|ROOT/0808_GFX_wow_ff0e4c97.bin|dd 94 01 00 16 fb 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|937|0xff0b07ed|1568764|ROOT/1801_ElevatorShaft_wow_ff0b07ed.bin|00 00 02 00 63 ad 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|939|0xff0b0806|909308|ROOT/1802_FirstCorridor_wow_ff0b0806.bin|00 00 02 00 76 c1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|941|0xff0b080c|1085436|ROOT/1803_SecondCorridor_wow_ff0b080c.bin|00 00 02 00 e4 8d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|943|0xff0b085d|1353724|ROOT/1804_Amphitheater_wow_ff0b085d.bin|00 00 02 00 bd 99 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|945|0xff0b0872|1748988|ROOT/1805_ThirdCorridor_wow_ff0b0872.bin|00 00 02 00 73 a6 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|947|0xff0b08cb|1458172|ROOT/1806_FourthCorridor_wow_ff0b08cb.bin|00 00 02 00 23 b4 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|949|0xff0b08ff|2523132|ROOT/1807_Ruins_wow_ff0b08ff.bin|00 00 02 00 c2 c1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|951|0xff0b0917|1808380|ROOT/1808_FifthCorridor_wow_ff0b0917.bin|00 00 02 00 62 a8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|953|0xff0b093e|2043900|ROOT/1809_Dungeon_wow_ff0b093e.bin|00 00 02 00 44 aa 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|955|0xff0b09d7|1449980|ROOT/1810_SixthCorridor_wow_ff0b09d7.bin|00 00 02 00 5f 9b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|957|0xff0b1190|4157436|ROOT/0999_Yeti_wow_ff0b1190.bin|00 00 02 00 24 a8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|959|0xff0b148a|57340|ROOT/1800_CAM_wow_ff0b148a.bin|00 00 02 00 2a b4 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|961|0xff0b1638|71676|ROOT/1803_SecondCorridor_GFX_wow_ff0b1638.bin|bd 77 01 00 66 12 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|963|0xff04142b|4812796|ROOT/1209_Train_Fight_wow_ff04142b.bin|00 00 02 00 0c ae 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|965|0xff06edb0|200700|ROOT/CH_ELandry_Platform_wow_ff06edb0.bin|00 00 02 00 cf 9d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|967|0xff090770|1595388|ROOT/2001_OverTheGate_wow_ff090770.bin|00 00 02 00 2e a6 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|969|0xff090799|1671164|ROOT/2002_ShippingDocks_wow_ff090799.bin|00 00 02 00 ec 95 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|971|0xff0907d1|1019900|ROOT/2003_ContainersStorage_wow_ff0907d1.bin|00 00 02 00 97 b9 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|973|0xff0907f3|3252220|ROOT/2004_GardenBalcony_wow_ff0907f3.bin|00 00 02 00 13 b4 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|975|0xff09080f|1939452|ROOT/2005_EnteringTheGarden_wow_ff09080f.bin|00 00 02 00 d1 d2 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|977|0xff090829|1294332|ROOT/2006_SmallWaterFall_wow_ff090829.bin|00 00 02 00 1e c8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|979|0xff0908d9|989180|ROOT/2007_SmallDam_wow_ff0908d9.bin|00 00 02 00 68 b2 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|981|0xff0908eb|1290236|ROOT/2008_WaterPumps_wow_ff0908eb.bin|00 00 02 00 f2 b1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|983|0xff09090e|432124|ROOT/2009_LockerRoom_wow_ff09090e.bin|00 00 02 00 97 e6 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|985|0xff090d26|3293180|ROOT/2010_GardenMazeEntrance_wow_ff090d26.bin|00 00 02 00 34 a9 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|987|0xff091954|1544188|ROOT/2011_Walkway_wow_ff091954.bin|00 00 02 00 50 af 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|989|0xff091960|38908|ROOT/2011_SND_wow_ff091960.bin|00 00 02 00 e2 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|991|0xff091966|858108|ROOT/2012_TowerEntrance_wow_ff091966.bin|00 00 02 00 a0 b9 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|993|0xff091972|36860|ROOT/2012_SND_wow_ff091972.bin|00 00 02 00 b7 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|995|0xff092c88|55292|ROOT/1700_Camera_Leo_wow_ff092c88.bin|00 00 02 00 72 b3 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|997|0xff092c8e|28668|ROOT/1700_Camera_Raph_wow_ff092c8e.bin|61 80 01 00 59 6d 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|999|0xff092ed2|7653372|ROOT/1702_Rooftops_wow_ff092ed2.bin|00 00 02 00 0e 5d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1001|0xff092ed8|40956|ROOT/1702_SND_wow_ff092ed8.bin|00 00 02 00 6b 65 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1003|0xff0938a8|3371004|ROOT/1703_DirtyFactory_wow_ff0938a8.bin|00 00 02 00 a6 61 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1005|0xff0938ae|38908|ROOT/1703_SND_wow_ff0938ae.bin|00 00 02 00 3a 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1007|0xff093d38|5062652|ROOT/1704_TheDinner_wow_ff093d38.bin|00 00 02 00 49 6d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1009|0xff093d3e|38908|ROOT/1704_SND_wow_ff093d3e.bin|00 00 02 00 66 6e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1011|0xff093d44|10031100|ROOT/1705_TheChaseBegin_wow_ff093d44.bin|00 00 02 00 c9 d1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1013|0xff093d4a|38908|ROOT/1705_SND_wow_ff093d4a.bin|00 00 02 00 bc 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1015|0xff093f22|6246396|ROOT/1706_RooftopsChase_wow_ff093f22.bin|00 00 02 00 e9 b5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1017|0xff093f29|38908|ROOT/1706_SND_wow_ff093f29.bin|00 00 02 00 c8 65 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1019|0xff09404c|4605948|ROOT/1707_IndustrialChase_wow_ff09404c.bin|00 00 02 00 b0 ce 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1021|0xff094053|38908|ROOT/1707_SND_wow_ff094053.bin|00 00 02 00 3b 64 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1023|0xff094098|4534268|ROOT/1712_Serpiente_wow_ff094098.bin|00 00 02 00 47 6d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1025|0xff09409f|40956|ROOT/1712_SND_wow_ff09409f.bin|00 00 02 00 e4 65 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1027|0xff094109|3268604|ROOT/1708_LeoCapture_wow_ff094109.bin|00 00 02 00 f1 a2 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1029|0xff094110|38908|ROOT/1708_SND_wow_ff094110.bin|00 00 02 00 ae 64 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1031|0xff0941a5|5042172|ROOT/1709_IndustrialChaseReverse_wow_ff0941a5.bin|00 00 02 00 25 78 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1033|0xff0941ac|36860|ROOT/1709_SND_wow_ff0941ac.bin|00 00 02 00 de 68 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1035|0xff094245|5183484|ROOT/1710_RooftopsChaseReverse_wow_ff094245.bin|00 00 02 00 8d 76 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1037|0xff09424c|38908|ROOT/1710_SND_wow_ff09424c.bin|00 00 02 00 00 67 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1039|0xff094253|7419900|ROOT/1711_TheChaseEnd_wow_ff094253.bin|00 00 02 00 e8 6c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1041|0xff09425a|38908|ROOT/1711_SND_wow_ff09425a.bin|00 00 02 00 08 67 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1043|0xff0c9d93|962556|ROOT/Nightwatcher_wow_ff0c9d93.bin|00 00 02 00 dc 01 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1045|0xff0cb3aa|980988|ROOT/Boss_Gato_wow_ff0cb3aa.bin|00 00 02 00 64 4c 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1047|0xff0e36f4|954364|ROOT/Boss_Serpiente_wow_ff0e36f4.bin|00 00 02 00 88 89 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1049|0xff0f01f1|8188|ROOT/CheckPoint_Manager_wow_ff0f01f1.bin|2a a7 00 00 6b 1f 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1051|0xff0f0660|16380|ROOT/Projectiles_wow_ff0f0660.bin|6d 09 01 00 b5 3e 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1053|0xff0f076f|20476|ROOT/Input_Manager_wow_ff0f076f.bin|07 be 01 00 d5 4b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1055|0xff0f0844|630780|ROOT/Base_Slide_wow_ff0f0844.bin|00 00 02 00 53 21 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1057|0xff0f084a|628732|ROOT/Base_Jump_wow_ff0f084a.bin|00 00 02 00 29 21 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1059|0xff0f0850|632828|ROOT/Base_Fly_wow_ff0f0850.bin|00 00 02 00 25 21 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1061|0xff0f0856|636924|ROOT/Base_Shoot_wow_ff0f0856.bin|00 00 02 00 5a 21 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1063|0xff0f0b70|139260|ROOT/CH_TheHole_wow_ff0f0b70.bin|00 00 02 00 33 42 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1065|0xff0f17a4|49148|ROOT/CH_TheHole_Easy_wow_ff0f17a4.bin|00 00 02 00 1a 67 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1067|0xff0f17ab|49148|ROOT/CH_TheHole_Hard_wow_ff0f17ab.bin|00 00 02 00 8c 6a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1069|0xff001770|245756|ROOT/Generators_wow_ff001770.bin|00 00 02 00 99 8f 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1071|0xff001c49|1318908|ROOT/Boss_Aguila_wow_ff001c49.bin|00 00 02 00 31 7d 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1073|0xff003c4f|8188|ROOT/DialogEvents_wow_ff003c4f.bin|93 a2 00 00 9a 1f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1075|0xff024140|7747580|ROOT/0402_wow_ff024140.bin|00 00 02 00 df 79 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1077|0xff024146|7229436|ROOT/0403_wow_ff024146.bin|00 00 02 00 2e 85 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1079|0xff0241ba|8081404|ROOT/0401_wow_ff0241ba.bin|00 00 02 00 ad 78 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1081|0xff0241ff|5672956|ROOT/0404_wow_ff0241ff.bin|00 00 02 00 09 60 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1083|0xff024205|6268924|ROOT/0405_wow_ff024205.bin|00 00 02 00 bd 79 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1085|0xff02420b|5957628|ROOT/0406_wow_ff02420b.bin|00 00 02 00 3b 71 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1087|0xff024211|5875708|ROOT/0407_wow_ff024211.bin|00 00 02 00 fd 81 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1089|0xff0243cc|67580|ROOT/0400_CAM_wow_ff0243cc.bin|00 00 02 00 8b d3 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1091|0xff025e42|5445628|ROOT/0803_wow_ff025e42.bin|00 00 02 00 98 b6 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1093|0xff025ea9|53244|ROOT/0800_CAM_wow_ff025ea9.bin|00 00 02 00 e5 ad 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1095|0xff025ebb|40956|ROOT/0803_SND_wow_ff025ebb.bin|00 00 02 00 47 62 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1097|0xff02604e|5609468|ROOT/0801_wow_ff02604e.bin|00 00 02 00 01 c0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1099|0xff026054|47100|ROOT/0801_SND_wow_ff026054.bin|00 00 02 00 85 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1101|0xff0260c0|6293500|ROOT/0802_wow_ff0260c0.bin|00 00 02 00 a6 c9 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1103|0xff0260d9|45052|ROOT/0802_SND_wow_ff0260d9.bin|00 00 02 00 ed 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1105|0xff02611e|5580796|ROOT/0804_wow_ff02611e.bin|00 00 02 00 8b b0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1107|0xff026124|38908|ROOT/0804_SND_wow_ff026124.bin|00 00 02 00 11 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1109|0xff026165|6275068|ROOT/0805_wow_ff026165.bin|00 00 02 00 a8 b5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1111|0xff026187|206844|ROOT/0805_SND_wow_ff026187.bin|00 00 02 00 91 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1113|0xff02618d|4636668|ROOT/0806_wow_ff02618d.bin|00 00 02 00 cc a9 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1115|0xff026193|38908|ROOT/0806_SND_wow_ff026193.bin|00 00 02 00 dc 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1117|0xff0261e8|5492732|ROOT/0807_wow_ff0261e8.bin|00 00 02 00 a6 c0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1119|0xff0261ee|36860|ROOT/0807_SND_wow_ff0261ee.bin|00 00 02 00 e5 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1121|0xff026dda|5206012|ROOT/0808_wow_ff026dda.bin|00 00 02 00 33 b8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1123|0xff026de9|40956|ROOT/0808_SND_wow_ff026de9.bin|00 00 02 00 79 5a 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1125|0xff027c60|2863100|ROOT/CH_Mike_wow_ff027c60.bin|00 00 02 00 19 4a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1127|0xff040160|2044|ROOT/BackLight_wow_ff040160.bin|dc 02 00 00 e4 01 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1129|0xff0e0560|36860|ROOT/0900B_SND_wow_ff0e0560.bin|00 00 02 00 a5 67 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1131|0xff0e0567|36860|ROOT/0901A_SND_wow_ff0e0567.bin|00 00 02 00 a5 67 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1133|0xff0e056e|38908|ROOT/0902A_SND_wow_ff0e056e.bin|00 00 02 00 5f 67 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1135|0xff068e5e|63484|ROOT/Global_wow_ff068e5e.bin|00 00 02 00 26 74 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1137|0xff068e8a|1505276|ROOT/Base_wow_ff068e8a.bin|00 00 02 00 fc 84 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1139|0xff0c1dfe|69628|ROOT/1000_Camera_wow_ff0c1dfe.bin|00 00 02 00 54 bf 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1141|0xff0c24c8|45052|ROOT/0300_Camera_wow_ff0c24c8.bin|00 00 02 00 b1 a4 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1143|0xff0c24d0|112636|ROOT/2000_Camera_wow_ff0c24d0.bin|00 00 02 00 ea b3 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1145|0xff0c253d|49148|ROOT/0700_Camera_wow_ff0c253d.bin|00 00 02 00 de ae 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1147|0xff0c2554|63484|ROOT/1200_Camera_wow_ff0c2554.bin|00 00 02 00 09 c2 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1149|0xff0c3175|47100|ROOT/1600_Camera_wow_ff0c3175.bin|00 00 02 00 c0 a1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1151|0xff0a014e|5337084|ROOT/1207_Church_wow_ff0a014e.bin|00 00 02 00 59 c5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1153|0xff0a03d2|4159484|ROOT/1206_Toxic_wow_ff0a03d2.bin|00 00 02 00 7d c7 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1155|0xff0a05c4|3532796|ROOT/1205_Foot_wow_ff0a05c4.bin|00 00 02 00 9c c4 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1157|0xff0a0658|3432444|ROOT/1204_Underground_wow_ff0a0658.bin|00 00 02 00 25 c0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1159|0xff0a07c5|2607100|ROOT/1203_Shortcut_wow_ff0a07c5.bin|00 00 02 00 1d c4 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1161|0xff0a07cb|3061756|ROOT/1202_Subway_wow_ff0a07cb.bin|00 00 02 00 5c a9 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1163|0xff0a07d1|2207740|ROOT/1201_Lair_wow_ff0a07d1.bin|00 00 02 00 7a c6 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1165|0xff0a0939|4747260|ROOT/1208_Tunnel_wow_ff0a0939.bin|00 00 02 00 6b d4 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1167|0xff0ad4b8|100348|ROOT/CH_KOTH_wow_ff0ad4b8.bin|00 00 02 00 48 6c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1169|0xff0a1570|40956|ROOT/CH_Spinners_CAM_wow_ff0a1570.bin|00 00 02 00 be 7f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1171|0xff0a15d1|141308|ROOT/CH_Elandry_Plateform_CAM_wow_ff0a15d1.bin|00 00 02 00 4f 69 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1173|0xff0a15e0|124924|ROOT/CH_KOTH_CAM_wow_ff0a15e0.bin|00 00 02 00 a5 93 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1175|0xff0f0d40|3944444|ROOT/0201_FirstStreet_wow_ff0f0d40.bin|00 00 02 00 10 9e 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1177|0xff0f0d4a|2199548|ROOT/0202_FirstBackAlley_wow_ff0f0d4a.bin|00 00 02 00 53 df 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1179|0xff0f0d54|2424828|ROOT/0203_Basketball_wow_ff0f0d54.bin|00 00 02 00 f8 52 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1181|0xff0f0d5e|3473404|ROOT/0204_Backyard_wow_ff0f0d5e.bin|00 00 02 00 90 98 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1183|0xff0f0d68|3885052|ROOT/0205_SecondStreet_wow_ff0f0d68.bin|00 00 02 00 ea 9f 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1185|0xff0f0ecd|57340|ROOT/0200_CAM_wow_ff0f0ecd.bin|00 00 02 00 b6 9b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1187|0xff0f0f48|1767420|ROOT/0206_Dojo_wow_ff0f0f48.bin|00 00 02 00 53 c1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1189|0xff0f0f52|2693116|ROOT/0207_NewLevel_wow_ff0f0f52.bin|00 00 02 00 ac b7 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1191|0xff0f0f66|1384444|ROOT/0209_SecondRooftop_wow_ff0f0f66.bin|00 00 02 00 8d c9 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1193|0xff0f0f70|4227068|ROOT/0208_FirstRooftop_wow_ff0f0f70.bin|00 00 02 00 5b 9c 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1195|0xff0f0f7a|2465788|ROOT/0210_SwimPool_wow_ff0f0f7a.bin|00 00 02 00 aa 88 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1197|0xff0f0f84|3540988|ROOT/0211_FinalRooftop_wow_ff0f0f84.bin|00 00 02 00 21 8b 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1199|0xff0f3585|3358716|ROOT/CH_Slide01_wow_ff0f3585.bin|00 00 02 00 21 b4 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1201|0xff0f359b|18428|ROOT/CH_Slide01_CAM_wow_ff0f359b.bin|54 1a 01 00 d3 44 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1203|0xff0f5503|3899388|ROOT/CH_Wii_Slide02_wow_ff0f5503.bin|00 00 02 00 92 b2 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1205|0xff0f5518|14332|ROOT/CH_Wii_Slide02_CAM_wow_ff0f5518.bin|39 ca 00 00 58 30 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1207|0xff0f5ff6|5228540|ROOT/CH_Wii_Slide03_wow_ff0f5ff6.bin|00 00 02 00 1e 7a 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1209|0xff0f600c|81916|ROOT/CH_Wii_Slide03_CAM_wow_ff0f600c.bin|00 00 02 00 46 92 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1211|0xff021913|305148|ROOT/MinigameActor_wow_ff021913.bin|00 00 02 00 a4 af 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1213|0xff021b1d|3760124|ROOT/Gym_Shoot2_wow_ff021b1d.bin|00 00 02 00 bc a0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1215|0xff0a7f14|3583996|ROOT/CH_Shoot_Jungle_wow_ff0a7f14.bin|00 00 02 00 cd 96 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1217|0xff0a7f34|903164|ROOT/StartMenu_Quad_wow_ff0a7f34.bin|00 00 02 00 ca bc 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1219|0xff0a7fa1|1169404|ROOT/CH_Shoot_Sewer_wow_ff0a7fa1.bin|00 00 02 00 7b 8d 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1221|0xff0a7fb8|4728828|ROOT/CH_Shoot_ToyStore_wow_ff0a7fb8.bin|00 00 02 00 95 d2 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1223|0xff090330|73724|ROOT/1805_ThirdCorridor_GFX_wow_ff090330.bin|d3 8b 01 00 82 1b 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1225|0xff091ae9|221180|ROOT/1807_Ruins_GFX_wow_ff091ae9.bin|00 00 02 00 5b 15 01 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1227|0xff092687|14332|ROOT/1810_SixthCorridor_GFX_wow_ff092687.bin|56 51 00 00 62 32 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1229|0xff092bf4|1839100|ROOT/1811_Escape_wow_ff092bf4.bin|00 00 02 00 73 a1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1231|0xff092bfc|40956|ROOT/1811_Escape_SND_wow_ff092bfc.bin|00 00 02 00 a3 5f 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1233|0xff093d65|2035708|ROOT/0101_Entrance_wow_ff093d65.bin|00 00 02 00 50 e8 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1235|0xff093d9d|1290236|ROOT/0102_Slope_wow_ff093d9d.bin|00 00 02 00 14 d5 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1237|0xff093dc0|2156540|ROOT/0100_CAM_wow_ff093dc0.bin|00 00 02 00 03 a9 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1239|0xff093dc6|40956|ROOT/0101_Entrance_SND_wow_ff093dc6.bin|00 00 02 00 d5 66 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1241|0xff093dcc|38908|ROOT/0102_Slope_SND_wow_ff093dcc.bin|00 00 02 00 7c 6b 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1243|0xff093de4|2775036|ROOT/0103_MountainSide_wow_ff093de4.bin|00 00 02 00 97 d7 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1245|0xff093e95|2121724|ROOT/0104_Ascension_wow_ff093e95.bin|00 00 02 00 c8 cb 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1247|0xff094fec|1791996|ROOT/0105_TrainingGrounds_wow_ff094fec.bin|00 00 02 00 f8 e2 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1249|0xff094ff8|36860|ROOT/0105_TrainingGrounds_SND_wow_ff094ff8.bin|00 00 02 00 1d 64 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1251|0xff0952d0|1759228|ROOT/0106_Cliff_wow_ff0952d0.bin|00 00 02 00 33 f2 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1253|0xff0952e6|36860|ROOT/0106_Cliff_SND_wow_ff0952e6.bin|00 00 02 00 de 67 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1255|0xff095980|3803132|ROOT/0107_Temple_wow_ff095980.bin|00 00 02 00 9c f1 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1257|0xff09598e|36860|ROOT/0107_Temple_SND_wow_ff09598e.bin|00 00 02 00 8f 68 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1259|0xff0967d8|159740|ROOT/CH_DStarnaud_Gears_wow_ff0967d8.bin|00 00 02 00 7c 86 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1261|0xff09802a|1677308|ROOT/CH_Leo_wow_ff09802a.bin|00 00 02 00 c0 92 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1263|0xff02046e|6140|ROOT/Sound_Manager_wow_ff02046e.bin|d6 37 00 00 2f 12 00 00 0f b0 00 00 00 99 c0 ff|WOW magic mismatch|
|1265|0xff080045|2044|ROOT/0708_Jungle_NG_wow_ff080045.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1267|0xff08004c|2044|ROOT/0709_Jungle_NG_wow_ff08004c.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1269|0xff080053|2044|ROOT/0710_Jungle_NG_wow_ff080053.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1271|0xff08005a|2044|ROOT/0707_Jungle_NG_wow_ff08005a.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1273|0xff080061|2044|ROOT/0711_Village_NG_wow_ff080061.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1275|0xff080068|2044|ROOT/0712_Village_NG_wow_ff080068.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1277|0xff08006f|2044|ROOT/0713_Village_NG_wow_ff08006f.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1279|0xff080076|2044|ROOT/0706_Cave_NG_wow_ff080076.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1281|0xff08007d|2044|ROOT/0705_Cave_NG_wow_ff08007d.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1283|0xff080084|2044|ROOT/0704_Cave_NG_wow_ff080084.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1285|0xff08008b|2044|ROOT/0703_Cliff_NG_wow_ff08008b.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1287|0xff080092|2044|ROOT/0702_Temple02_NG_wow_ff080092.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1289|0xff080099|2044|ROOT/0701_Temple01_NG_wow_ff080099.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1291|0xff0800a0|2044|ROOT/0901_Tracks_NG_wow_ff0800a0.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1293|0xff0800a7|2044|ROOT/0900A_Tops_NG_wow_ff0800a7.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1295|0xff0800ae|2044|ROOT/0903A_Sewer_NG_wow_ff0800ae.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1297|0xff0800b5|2044|ROOT/0902A_Descent_NG_wow_ff0800b5.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1299|0xff0800bc|2044|ROOT/0900B_ToTrack_NG_wow_ff0800bc.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1301|0xff0800c3|2044|ROOT/0901A_ToRooftops_NG_wow_ff0800c3.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1303|0xff080102|2044|ROOT/1005_Toystore_NG_wow_ff080102.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1305|0xff080109|2044|ROOT/1009_ParkingEntrance_NG_wow_ff080109.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1307|0xff080110|2044|ROOT/1009_Parking_NG_wow_ff080110.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1309|0xff080117|2044|ROOT/1001_Construction_NG_wow_ff080117.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1311|0xff08011e|2044|ROOT/1006_RooftopLoading_NG_wow_ff08011e.bin|11 01 00 00 8a 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1313|0xff080125|2044|ROOT/1006_Rooftop_NG_wow_ff080125.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1315|0xff08012c|2044|ROOT/1006_RooftopToStreet_NG_wow_ff08012c.bin|11 01 00 00 8b 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1317|0xff080133|2044|ROOT/1007_Alley_NG_wow_ff080133.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1319|0xff08013a|2044|ROOT/1004_ToystoreLoading_NG_wow_ff08013a.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1321|0xff080141|2044|ROOT/1003_Park_NG_wow_ff080141.bin|11 01 00 00 7f 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1323|0xff080148|2044|ROOT/1002_ParkLoading_NG_wow_ff080148.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1325|0xff08014f|2044|ROOT/1008_AlleyToTower_NG_wow_ff08014f.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1327|0xff080156|2044|ROOT/1008_TowerEntrance_NG_wow_ff080156.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1329|0xff08015d|2044|ROOT/1008_TowerGarden_NG_wow_ff08015d.bin|11 01 00 00 88 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1331|0xff0801c6|2044|ROOT/1108_FGarden_NG_wow_ff0801c6.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1333|0xff0801cd|2044|ROOT/1107_Transition08_NG_wow_ff0801cd.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1335|0xff0801d4|2044|ROOT/1101_CargoFight_NG_wow_ff0801d4.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1337|0xff0801db|2044|ROOT/1102_Inside_NG_wow_ff0801db.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1339|0xff0801e2|2044|ROOT/1103_Outside_NG_wow_ff0801e2.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1341|0xff0801e9|2044|ROOT/1101_02_NG_wow_ff0801e9.bin|11 01 00 00 7d 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1343|0xff0801f0|2044|ROOT/1104_GoingUp_NG_wow_ff0801f0.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1345|0xff0801f7|2044|ROOT/0902_Rooftops_NG_wow_ff0801f7.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1347|0xff0801fe|2044|ROOT/1105_Breakdown_NG_wow_ff0801fe.bin|11 01 00 00 88 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1349|0xff080205|2044|ROOT/1106_Outside02_NG_wow_ff080205.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1351|0xff08020c|2044|ROOT/0904_Foot_NG_wow_ff08020c.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1353|0xff080213|2044|ROOT/1109_Rooftop_NG_wow_ff080213.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1355|0xff08027c|2044|ROOT/0301_NG_wow_ff08027c.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1357|0xff080283|2044|ROOT/0302_NG_wow_ff080283.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1359|0xff08028a|2044|ROOT/0303_NG_wow_ff08028a.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1361|0xff080291|2044|ROOT/0304_NG_wow_ff080291.bin|11 01 00 00 7a 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1363|0xff080298|2044|ROOT/0903_Cheer_NG_wow_ff080298.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1365|0xff08029f|2044|ROOT/0305_NG_wow_ff08029f.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1367|0xff0802a6|2044|ROOT/0306_NG_wow_ff0802a6.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1369|0xff0802ad|2044|ROOT/0307_NG_wow_ff0802ad.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1371|0xff0802b4|2044|ROOT/0308_NG_wow_ff0802b4.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1373|0xff0802bb|2044|ROOT/0309_NG_wow_ff0802bb.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1375|0xff0802c2|2044|ROOT/0310_NG_wow_ff0802c2.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1377|0xff08031d|2044|ROOT/1301_DeliveryArea_NG_wow_ff08031d.bin|11 01 00 00 8a 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1379|0xff080324|2044|ROOT/1302_Alleyways_NG_wow_ff080324.bin|11 01 00 00 88 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1381|0xff08032b|2044|ROOT/1307_Temple_NG_wow_ff08032b.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1383|0xff080332|2044|ROOT/1308_AlleyToHell_NG_wow_ff080332.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1385|0xff080339|2044|ROOT/1309_RoofsA_NG_wow_ff080339.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1387|0xff080340|2044|ROOT/1310_RoofsB_NG_wow_ff080340.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1389|0xff080347|2044|ROOT/1311_RoofsC_NG_wow_ff080347.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1391|0xff08034e|2044|ROOT/1303_ChinatownA_NG_wow_ff08034e.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1393|0xff080355|2044|ROOT/1304_ChinatownB_NG_wow_ff080355.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1395|0xff08035c|2044|ROOT/1306_ChinatownC_NG_wow_ff08035c.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1397|0xff0803e8|2044|ROOT/0999_Yeti_NG_wow_ff0803e8.bin|11 01 00 00 80 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1399|0xff0803ef|2044|ROOT/1209_Train_Fight_NG_wow_ff0803ef.bin|11 01 00 00 86 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1401|0xff080490|32764|ROOT/0402_NG_wow_ff080490.bin|00 00 02 00 f9 65 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1403|0xff080497|1581052|ROOT/0403_NG_wow_ff080497.bin|00 00 02 00 f2 f7 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1405|0xff08049e|2044|ROOT/0401_NG_wow_ff08049e.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1407|0xff0804a5|83964|ROOT/0404_NG_wow_ff0804a5.bin|00 00 02 00 3c 13 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1409|0xff0804ac|2044|ROOT/0405_NG_wow_ff0804ac.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1411|0xff0804b3|2044|ROOT/0406_NG_wow_ff0804b3.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1413|0xff0804ba|2044|ROOT/0407_NG_wow_ff0804ba.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1415|0xff0804c1|2044|ROOT/0802_NG_wow_ff0804c1.bin|11 01 00 00 7a 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1417|0xff0804c8|2044|ROOT/0803_NG_wow_ff0804c8.bin|11 01 00 00 7b 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1419|0xff0804cf|2044|ROOT/0805_NG_wow_ff0804cf.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1421|0xff0804d6|2044|ROOT/0801_NG_wow_ff0804d6.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1423|0xff0804dd|2044|ROOT/0804_NG_wow_ff0804dd.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1425|0xff0804e4|2044|ROOT/0806_NG_wow_ff0804e4.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1427|0xff0804eb|2044|ROOT/0807_NG_wow_ff0804eb.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1429|0xff0804f2|2044|ROOT/0808_NG_wow_ff0804f2.bin|11 01 00 00 7c 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1431|0xff0804f9|2044|ROOT/1207_Church_NG_wow_ff0804f9.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1433|0xff080500|2044|ROOT/1206_Toxic_NG_wow_ff080500.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1435|0xff080507|2044|ROOT/1205_Foot_NG_wow_ff080507.bin|11 01 00 00 7e 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1437|0xff08050e|2044|ROOT/1204_Underground_NG_wow_ff08050e.bin|11 01 00 00 88 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1439|0xff080515|2044|ROOT/1201_Lair_NG_wow_ff080515.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1441|0xff08051c|2044|ROOT/1202_Subway_NG_wow_ff08051c.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1443|0xff080523|2044|ROOT/1203_Shortcut_NG_wow_ff080523.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1445|0xff08052a|2044|ROOT/1208_Tunnel_NG_wow_ff08052a.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1447|0xff080538|2044|ROOT/0101_Entrance_NG_wow_ff080538.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1449|0xff08053f|2044|ROOT/0102_Slope_NG_wow_ff08053f.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1451|0xff080546|2044|ROOT/0103_MountainSide_NG_wow_ff080546.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1453|0xff08054d|2044|ROOT/0104_Ascension_NG_wow_ff08054d.bin|11 01 00 00 88 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1455|0xff080554|2044|ROOT/0105_TrainingGrounds_NG_wow_ff080554.bin|11 01 00 00 8b 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1457|0xff08055b|2044|ROOT/0106_Cliff_NG_wow_ff08055b.bin|11 01 00 00 82 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1459|0xff080562|2044|ROOT/0107_Temple_NG_wow_ff080562.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1461|0xff080569|2044|ROOT/0201_FirstStreet_NG_wow_ff080569.bin|11 01 00 00 84 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1463|0xff080570|2044|ROOT/0202_FirstBackAlley_NG_wow_ff080570.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1465|0xff080577|2044|ROOT/0203_Basketball_NG_wow_ff080577.bin|11 01 00 00 83 00 00 00 0c b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1467|0xff08057e|2044|ROOT/0204_Backyard_NG_wow_ff08057e.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1469|0xff080585|2044|ROOT/0205_SecondStreet_NG_wow_ff080585.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1471|0xff08058c|2044|ROOT/0206_Dojo_NG_wow_ff08058c.bin|11 01 00 00 83 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1473|0xff080593|2044|ROOT/0207_NewLevel_NG_wow_ff080593.bin|11 01 00 00 85 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1475|0xff08059a|2044|ROOT/0208_FirstRooftop_NG_wow_ff08059a.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1477|0xff0805a1|2044|ROOT/0209_SecondRooftop_NG_wow_ff0805a1.bin|11 01 00 00 89 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1479|0xff0805a8|2044|ROOT/0210_SwimPool_NG_wow_ff0805a8.bin|11 01 00 00 81 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1481|0xff0805af|2044|ROOT/0211_FinalRooftop_NG_wow_ff0805af.bin|11 01 00 00 87 00 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1483|0xff0203b2|114684|ROOT/CH_WallOfTruth_wow_ff0203b2.bin|00 00 02 00 b7 b0 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1485|0xff025cb5|129020|ROOT/CH_Carpet_wow_ff025cb5.bin|00 00 02 00 13 ac 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1487|0xff060032|303100|ROOT/2006_GFX_wow_ff060032.bin|00 00 02 00 5b 81 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1489|0xff0610b1|106492|ROOT/2008_GFX_wow_ff0610b1.bin|c6 da 01 00 c4 9e 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1491|0xff0614fb|198652|ROOT/2011_GFX_wow_ff0614fb.bin|00 00 02 00 94 c1 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1493|0xff061541|94204|ROOT/2010_GFX_wow_ff061541.bin|38 8b 01 00 0c 6e 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1495|0xff065d87|163836|ROOT/1203_GFX_wow_ff065d87.bin|00 00 02 00 3b a7 00 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1497|0xff065da7|206844|ROOT/1208_GFX_wow_ff065da7.bin|00 00 02 00 64 ba 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1499|0xff065dd3|186364|ROOT/1201_GFX_wow_ff065dd3.bin|00 00 02 00 75 d1 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1501|0xff065dfc|196604|ROOT/1206_GFX_wow_ff065dfc.bin|00 00 02 00 d7 ac 01 00 0f b4 00 00 00 99 c0 ff|WOW magic mismatch|
|1709|0xfc010000|14332|ROOT/ENG_EU_TurtleScratch_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15|prefix-only|
|1710|0xfc010001|14332|ROOT/FRE_EU_TurtleScratch_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15|prefix-only|
|1711|0xfc010002|14332|ROOT/SPA_EU_TurtleScratch_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15|prefix-only|
|1712|0xfc010003|14332|ROOT/ITA_TurtleScratch_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15|prefix-only|
|1713|0xfc010004|14332|ROOT/GER_TurtleScratch_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15|prefix-only|
|1714|0xfc010005|14332|ROOT/ENG_TurtleScratch_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15|prefix-only|
|1715|0xfc010006|14332|ROOT/FRE_TurtleScratch_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15|prefix-only|
|1716|0xfc010007|14332|ROOT/SPA_TurtleScratch_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 15|prefix-only|
|1717|0xfc010008|12284|ROOT/ENG_EU_TurtleScratch_Polish.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14|prefix-only|
|1718|0xfc010009|12284|ROOT/FRE_EU_TurtleScratch_Polish.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14|prefix-only|
|1719|0xfc01000a|12284|ROOT/SPA_EU_TurtleScratch_Polish.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14|prefix-only|
|1720|0xfc01000b|12284|ROOT/ITA_TurtleScratch_Polish.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14|prefix-only|
|1721|0xfc01000c|12284|ROOT/GER_TurtleScratch_Polish.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14|prefix-only|
|1722|0xfc01000d|12284|ROOT/ENG_TurtleScratch_Polish.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14|prefix-only|
|1723|0xfc01000e|12284|ROOT/FRE_TurtleScratch_Polish.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14|prefix-only|
|1724|0xfc01000f|12284|ROOT/SPA_TurtleScratch_Polish.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 14|prefix-only|
|1725|0xfc010010|16380|ROOT/ENG_EU_TMNT_Narrow_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13|prefix-only|
|1726|0xfc010011|16380|ROOT/FRE_EU_TMNT_Narrow_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13|prefix-only|
|1727|0xfc010012|16380|ROOT/SPA_EU_TMNT_Narrow_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13|prefix-only|
|1728|0xfc010013|16380|ROOT/ITA_TMNT_Narrow_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13|prefix-only|
|1729|0xfc010014|16380|ROOT/GER_TMNT_Narrow_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13|prefix-only|
|1730|0xfc010015|16380|ROOT/ENG_TMNT_Narrow_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13|prefix-only|
|1731|0xfc010016|16380|ROOT/FRE_TMNT_Narrow_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13|prefix-only|
|1732|0xfc010017|16380|ROOT/SPA_TMNT_Narrow_Russian.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 13|prefix-only|
|1733|0xfc010018|12284|ROOT/ENG_EU_TMNT_Narrow_24.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 0e|prefix-only|
|1734|0xfc010019|12284|ROOT/FRE_EU_TMNT_Narrow_24.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 0e|prefix-only|
|1735|0xfc01001a|12284|ROOT/SPA_EU_TMNT_Narrow_24.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 0e|prefix-only|
|1736|0xfc01001b|12284|ROOT/ITA_TMNT_Narrow_24.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 0e|prefix-only|
|1737|0xfc01001c|12284|ROOT/GER_TMNT_Narrow_24.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 0e|prefix-only|
|1738|0xfc01001d|12284|ROOT/ENG_TMNT_Narrow_24.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 0e|prefix-only|
|1739|0xfc01001e|12284|ROOT/FRE_TMNT_Narrow_24.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 0e|prefix-only|
|1740|0xfc01001f|12284|ROOT/SPA_TMNT_Narrow_24.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 0e|prefix-only|
|1741|0xfc010020|12284|ROOT/ENG_EU_Huge_03.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 07|prefix-only|
|1742|0xfc010021|12284|ROOT/FRE_EU_Huge_03.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 07|prefix-only|
|1743|0xfc010022|12284|ROOT/SPA_EU_Huge_03.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 07|prefix-only|
|1744|0xfc010023|12284|ROOT/ITA_Huge_03.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 07|prefix-only|
|1745|0xfc010024|12284|ROOT/GER_Huge_03.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 07|prefix-only|
|1746|0xfc010025|12284|ROOT/ENG_Huge_03.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 07|prefix-only|
|1747|0xfc010026|12284|ROOT/FRE_Huge_03.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 07|prefix-only|
|1748|0xfc010027|12284|ROOT/SPA_Huge_03.mft|4d 61 67 6d 61 20 46 6f 6e 74 00 96 00 cd ab 07|prefix-only|
|1749|0xfc010028|4092|ROOT/ENG_EU_H_Tutorial_400.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00|prefix-only|
|1750|0xfc010029|4092|ROOT/FRE_EU_H_Tutorial_400.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00|prefix-only|
|1751|0xfc01002a|4092|ROOT/SPA_EU_H_Tutorial_400.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00|prefix-only|
|1752|0xfc01002b|4092|ROOT/ITA_H_Tutorial_400.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00|prefix-only|
|1753|0xfc01002c|4092|ROOT/GER_H_Tutorial_400.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00|prefix-only|
|1754|0xfc01002d|4092|ROOT/ENG_H_Tutorial_400.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00|prefix-only|
|1755|0xfc01002e|4092|ROOT/FRE_H_Tutorial_400.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00|prefix-only|
|1756|0xfc01002f|4092|ROOT/SPA_H_Tutorial_400.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0e 00|prefix-only|
|1757|0xfc010030|4092|ROOT/ENG_EU_TRC_PC.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1758|0xfc010031|4092|ROOT/FRE_EU_TRC_PC.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1759|0xfc010032|4092|ROOT/SPA_EU_TRC_PC.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1760|0xfc010033|4092|ROOT/ITA_TRC_PC.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1761|0xfc010034|4092|ROOT/GER_TRC_PC.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1762|0xfc010035|4092|ROOT/ENG_TRC_PC.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1763|0xfc010036|4092|ROOT/FRE_TRC_PC.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1764|0xfc010037|4092|ROOT/SPA_TRC_PC.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1765|0xfc010038|8188|ROOT/ENG_EU__Pause.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1766|0xfc010039|8188|ROOT/FRE_EU__Pause.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1767|0xfc01003a|8188|ROOT/SPA_EU__Pause.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1768|0xfc01003b|8188|ROOT/ITA__Pause.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1769|0xfc01003c|8188|ROOT/GER__Pause.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1770|0xfc01003d|8188|ROOT/ENG__Pause.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1771|0xfc01003e|8188|ROOT/FRE__Pause.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1772|0xfc01003f|8188|ROOT/SPA__Pause.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1773|0xfc010040|124924|ROOT/ENG_EU__Menus.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1774|0xfc010041|124924|ROOT/FRE_EU__Menus.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1775|0xfc010042|124924|ROOT/SPA_EU__Menus.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1776|0xfc010043|124924|ROOT/ITA__Menus.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1777|0xfc010044|124924|ROOT/GER__Menus.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1778|0xfc010045|124924|ROOT/ENG__Menus.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1779|0xfc010046|124924|ROOT/FRE__Menus.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1780|0xfc010047|124924|ROOT/SPA__Menus.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1781|0xfc010048|6140|ROOT/ENG_EU__HUD.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00|prefix-only|
|1782|0xfc010049|6140|ROOT/FRE_EU__HUD.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00|prefix-only|
|1783|0xfc01004a|6140|ROOT/SPA_EU__HUD.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00|prefix-only|
|1784|0xfc01004b|6140|ROOT/ITA__HUD.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00|prefix-only|
|1785|0xfc01004c|6140|ROOT/GER__HUD.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00|prefix-only|
|1786|0xfc01004d|6140|ROOT/ENG__HUD.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00|prefix-only|
|1787|0xfc01004e|6140|ROOT/FRE__HUD.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00|prefix-only|
|1788|0xfc01004f|6140|ROOT/SPA__HUD.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 04 00|prefix-only|
|1789|0xfc010050|30716|ROOT/ENG_EU__Credits.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1790|0xfc010051|32764|ROOT/FRE_EU__Credits.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1791|0xfc010052|32764|ROOT/SPA_EU__Credits.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1792|0xfc010053|30716|ROOT/ITA__Credits.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1793|0xfc010054|32764|ROOT/GER__Credits.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1794|0xfc010055|30716|ROOT/ENG__Credits.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1795|0xfc010056|32764|ROOT/FRE__Credits.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1796|0xfc010057|32764|ROOT/SPA__Credits.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1797|0xfc010058|40956|ROOT/ENG_EU_H_Tutorial.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00|prefix-only|
|1798|0xfc010059|40956|ROOT/FRE_EU_H_Tutorial.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00|prefix-only|
|1799|0xfc01005a|40956|ROOT/SPA_EU_H_Tutorial.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00|prefix-only|
|1800|0xfc01005b|38908|ROOT/ITA_H_Tutorial.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00|prefix-only|
|1801|0xfc01005c|40956|ROOT/GER_H_Tutorial.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00|prefix-only|
|1802|0xfc01005d|40956|ROOT/ENG_H_Tutorial.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00|prefix-only|
|1803|0xfc01005e|40956|ROOT/FRE_H_Tutorial.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00|prefix-only|
|1804|0xfc01005f|40956|ROOT/SPA_H_Tutorial.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 0a 00|prefix-only|
|1805|0xfc010060|102396|ROOT/ENG_EU_H_Messag.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1806|0xfc010061|102396|ROOT/FRE_EU_H_Messag.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1807|0xfc010062|102396|ROOT/SPA_EU_H_Messag.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1808|0xfc010063|102396|ROOT/ITA_H_Messag.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1809|0xfc010064|102396|ROOT/GER_H_Messag.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1810|0xfc010065|102396|ROOT/ENG_H_Messag.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1811|0xfc010066|102396|ROOT/FRE_H_Messag.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1812|0xfc010067|102396|ROOT/SPA_H_Messag.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1813|0xfc010068|133116|ROOT/ENG_EU_H_Main.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1814|0xfc010069|133116|ROOT/FRE_EU_H_Main.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1815|0xfc01006a|133116|ROOT/SPA_EU_H_Main.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1816|0xfc01006b|133116|ROOT/ITA_H_Main.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1817|0xfc01006c|133116|ROOT/GER_H_Main.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1818|0xfc01006d|133116|ROOT/ENG_H_Main.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1819|0xfc01006e|133116|ROOT/FRE_H_Main.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1820|0xfc01006f|133116|ROOT/SPA_H_Main.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1821|0xfc010070|24572|ROOT/ENG_EU_H_CScene.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1822|0xfc010071|24572|ROOT/FRE_EU_H_CScene.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1823|0xfc010072|24572|ROOT/SPA_EU_H_CScene.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1824|0xfc010073|24572|ROOT/ITA_H_CScene.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1825|0xfc010074|24572|ROOT/GER_H_CScene.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1826|0xfc010075|24572|ROOT/ENG_H_CScene.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1827|0xfc010076|24572|ROOT/FRE_H_CScene.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1828|0xfc010077|24572|ROOT/SPA_H_CScene.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 08 00|prefix-only|
|1829|0xfc010078|20476|ROOT/ENG_EU_H_Boss.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1830|0xfc010079|20476|ROOT/FRE_EU_H_Boss.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1831|0xfc01007a|20476|ROOT/SPA_EU_H_Boss.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1832|0xfc01007b|20476|ROOT/ITA_H_Boss.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1833|0xfc01007c|20476|ROOT/GER_H_Boss.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1834|0xfc01007d|20476|ROOT/ENG_H_Boss.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1835|0xfc01007e|20476|ROOT/FRE_H_Boss.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1836|0xfc01007f|20476|ROOT/SPA_H_Boss.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1837|0xfc010080|106492|ROOT/ENG_EU_F_Big.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 05 00|prefix-only|
|1838|0xfc010081|106492|ROOT/FRE_EU_F_Big.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 05 00|prefix-only|
|1839|0xfc010082|106492|ROOT/SPA_EU_F_Big.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 05 00|prefix-only|
|1840|0xfc010083|106492|ROOT/ITA_F_Big.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 05 00|prefix-only|
|1841|0xfc010084|106492|ROOT/GER_F_Big.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 05 00|prefix-only|
|1842|0xfc010085|106492|ROOT/ENG_F_Big.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 05 00|prefix-only|
|1843|0xfc010086|106492|ROOT/FRE_F_Big.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 05 00|prefix-only|
|1844|0xfc010087|106492|ROOT/SPA_F_Big.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 05 00|prefix-only|
|1845|0xfc010088|6140|ROOT/ENG_EU_Common.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1846|0xfc010089|6140|ROOT/FRE_EU_Common.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1847|0xfc01008a|6140|ROOT/SPA_EU_Common.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1848|0xfc01008b|6140|ROOT/ITA_Common.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1849|0xfc01008c|8188|ROOT/GER_Common.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1850|0xfc01008d|6140|ROOT/ENG_Common.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1851|0xfc01008e|6140|ROOT/FRE_Common.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|
|1852|0xfc01008f|6140|ROOT/SPA_Common.mgb|4d 41 47 4d 41 cd 00 00 ab 16 00 00 00 00 06 00|prefix-only|

- SHA-256: `f7f8e7ec1b4f058f8a5cb583181c765f74e0d5eaf8877f02a691798274f0829d`
