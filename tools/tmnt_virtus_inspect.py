#!/usr/bin/env python3
"""TMNT 2007 — data.virtus inspector (reverse-engineering helper).

data.virtus is the real TMNT 2007 PC archive (Virtus engine container).
No public format spec exists. This script is a diagnostic-only probe:
it dumps the header, scans for known container signatures, and reports
sizes/offsets. It NEVER invents a layout — findings are marked
verified / probable / unknown.

Usage:
    python3 tools/tmnt_virtus_inspect.py <path-to-data.virtus>

Only reads the file; never modifies or uploads anything.
"""

import os
import sys
import struct

HEADER_BYTES = 512  # how much of the file to hexdump at the start

# Known container signatures — checked as *candidates* only.
SIGNATURES = [
    ("PE MZ",        b"MZ"),
    ("BIG\\0 v37",   b"BIG\x00"),
    ("ZLIB default", b"\x78\x9c"),
    ("ZLIB best",    b"\x78\xda"),
    ("ZLIB nowrap",  b"\x78\x01"),
    ("Ubisoft RDA",  b"Resource File V1.0"),
    ("FORGE scimitar", b"scimitar\x00"),
    ("Jade marker",  b"jade"),
    ("VIRTUS",       b"VIRTUS"),
]


def hexdump(data: bytes, limit: int = HEADER_BYTES) -> str:
    out = []
    n = min(len(data), limit)
    for i in range(0, n, 16):
        chunk = data[i:i + 16]
        hex_part = " ".join(f"{b:02X}" for b in chunk)
        ascii_part = "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)
        out.append(f"{i:08X}  {hex_part:<47}  |{ascii_part}|")
    if len(data) > n:
        out.append(f"... ({len(data)} bytes total)")
    return "\n".join(out)


def scan_signatures(data: bytes) -> list[tuple[str, str]]:
    hits = []
    for name, sig in SIGNATURES:
        if data.startswith(sig):
            hits.append((name, "probable"))
    return hits


def probe(path: str) -> None:
    size = os.path.getsize(path)
    with open(path, "rb") as f:
        head = f.read(HEADER_BYTES)

    print(f"file:        {path}")
    print(f"size:        {size} bytes ({size / 1024 / 1024:.2f} MiB)")
    print()
    print("--- header hexdump (first 512 bytes) ---")
    print(hexdump(head))
    print()
    print("--- signature scan (offset 0) ---")
    hits = scan_signatures(head)
    if hits:
        for name, conf in hits:
            print(f"  [{conf:8}] {name}")
    else:
        print("  [unknown] no known container signature at offset 0")
    print()
    print("--- LE 32-bit values at fixed offsets (diagnostic) ---")
    for off in (0, 4, 8, 12, 16, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64, 68, 72, 76, 80):
        if off + 4 <= len(head):
            v = struct.unpack_from("<I", head, off)[0]
            if v:
                print(f"  @0x{off:02X}  {v}  (0x{v:08X})")
    print()
    print("--- conclusion ---")
    if hits:
        print("  Header matches a known signature candidate; the container layout is")
        print("  still UNKNOWN until the real file is inspected and cross-checked")
        print("  against setup.exe strings / extracted resources.")
    else:
        print("  No known signature. data.virtus layout is UNKNOWN — reverse-engineering")
        print("  from the real file is required (setup.exe strings, extracted blobs,")
        print("  known engine patterns from the Virtus/Jade family).")
    print()
    print("Marker rule: anything printed here is a diagnostic hint only; do not")
    print("treat offsets/entries as verified without cross-checks on the real file.")


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    path = sys.argv[1]
    if not os.path.isfile(path):
        print(f"error: not a file: {path}", file=sys.stderr)
        return 1
    probe(path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
