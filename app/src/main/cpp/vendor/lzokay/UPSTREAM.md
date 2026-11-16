# lzokay

Upstream: https://github.com/AxioDL/lzokay
Pinned source revision: `db2df1fcbebc2ed06c10f727f72567d40f06a2be`

The upstream MIT-licensed LZO1X implementation is used only for bounded block
compression/decompression. A local portability fix reads little-endian 16-bit
words with `memcpy` instead of potentially unaligned `uint16_t` pointer casts;
this avoids undefined behavior on arbitrary ISO block offsets. See the adjacent
`LICENSE` file. No game assets or proprietary data are included.
