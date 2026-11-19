# TMNT PC resource decoding: direct-asset validation

**Scope:** Windows PC retail resource data only. PS2 is out of scope and was not used as evidence for this decoder. No proprietary asset bytes or decoded payloads are included in the repository.

## Source and verification

The user authorized private analysis of the supplied split `turtles` archive. Its six ZIP volumes were downloaded for this analysis and joined only in temporary storage. The contained `turtles.bf` was 757,573,632 bytes; its CRC-32 (`4a0f5f59`) matched the ZIP central-directory value, and its header was `BIG\0`, version 42. The reconstructed game file and all ZIP volumes were kept outside Git.

The existing bounded PC BIG v42 reader then validated the actual archive: 1,855/1,855 entries were indexed, all 1,855 resource ranges were valid, and all 1,855 stored-size prefixes matched the index records.

## Observed PC block envelope

The decoder is scoped to the byte pattern found in this PC archive. A resource consists of repeated little-endian pairs `(decodedBytes, storedBytes)`, followed by that block's bytes. Decoded blocks are at most 128 KiB. Equal sizes select a verbatim block; unequal sizes are passed to the vendored LZO1X decoder and accepted only when it returns a clean success and the exact declared output length. A short final block ends the decoded stream. Bytes after that block are returned as an opaque tail, not discarded or interpreted as zero padding. Unknown or partial framing is rejected.

`TmntPcResourceDecoder` enforces a 16 MiB stored-resource cap, 64 MiB decoded-output cap, 8,192-block cap, and the 128 KiB per-block output limit. It materializes one resource at a time. `TmntPcFileEntryReader` independently checks the decoded stream's 12-byte record headers and each payload range (maximum 250,000 entries) without copying payloads.

This is **validated support for the observed PC archive subset**, not a claim that all Jade games or all TMNT resource types use the same envelope.

## Result on the user's original PC `turtles.bf`

The read-only `tools/tmnt_pc_resource_probe` pass examined only `.bin` resources and wrote no payloads:

| Check | Result |
|---|---:|
| BIG v42 index entries | 1,855
| `.bin` entries | 1,709
| Block-envelope/LZO decodes accepted | 1,702
| `.bin` entries not accepted by this envelope | 7 (left unknown; not treated as corrupt)
| Decoded streams with complete bounded FileEntry framing | 1,702 / 1,702
| Decoded blocks | 9,761
| Decoded bytes (ephemeral, aggregate) | 1,089,786,353
| Opaque stored-tail bytes retained/reported | 2,753,716
| FileEntry records checked | 242,983
| Recognized FileEntry type tags | 748 `.wow`, 47,329 `.gao`

All decoded bytes were held transiently in memory and then discarded. The seven unaccepted `.bin` entries include metadata/non-level categories; the decoder deliberately does not guess an alternate layout. `.mgb`, `.mft`, audio, texture payloads, and actual geometry semantics are not decoded by this pass.

Reproduce against a locally available original PC archive (host compiler required):

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic \
  -Iapp/src/main/cpp -Iapp/src/main/cpp/vendor/lzokay \
  tools/tmnt_pc_resource_probe.cpp \
  app/src/main/cpp/resources/tmnt_big42_reader.cpp \
  app/src/main/cpp/resources/tmnt_pc_resource_decoder.cpp \
  app/src/main/cpp/resources/tmnt_pc_file_entry_reader.cpp \
  app/src/main/cpp/vendor/lzokay/lzokay.cpp \
  -o /tmp/tmnt_pc_resource_probe
/tmp/tmnt_pc_resource_probe /path/to/turtles.bf
```

Synthetic boundary, malformed-input, raw-block, compressed-block, tail-preservation, and FileEntry tests are `tests/test_tmnt_pc_resource_decoder.cpp` and `tests/test_tmnt_pc_file_entry_reader.cpp`. They do not require proprietary files.

## What this does not prove / next gate

This is a real decoder milestone, but **not** a playable-port milestone. It establishes bounded decompression and record framing on the PC archive only. It does not yet parse `.gao`/`.wow` internals into a level mesh, resolve materials/textures, render a real PC level, or connect gameplay. The next gate is to identify and parse the PC world/geometry records with direct corpus evidence, then render one original PC scene on-device. Do not revive the rejected PC `.wow` v3 header guess solely from extension/name, and do not use PS2 assets or coordinate assumptions for that work.
