import struct
import tempfile
import unittest
from pathlib import Path

from tools.read_bf_tmnt import read_archive


def make_big(path: Path, *, version=37, count=2, capacity=2,
             word36=1, index_offset=68, offsets=None, ids=None,
             payloads=None, names=None):
    if offsets is None:
        offsets = []
    if ids is None:
        ids = list(range(count))
    if payloads is None:
        payloads = [b"ABCD" for _ in range(count)]
    if names is None:
        names = [f"entry_{i}".encode("ascii") for i in range(count)]

    metadata_base = 68 + capacity * 8
    metadata_end = metadata_base + count * 84
    cursor = metadata_end
    if not offsets:
        offsets = []
        for payload in payloads:
            offsets.append(cursor)
            cursor += 4 + len(payload)
    block_end = max(
        (offsets[i] + 4 + len(payloads[i]) for i in range(count)),
        default=0,
    )
    size = max(cursor, block_end, 68 + count * 8, 68)
    blob = bytearray(size)
    blob[0:4] = b"BIG\x00"
    struct.pack_into("<I", blob, 4, version)
    struct.pack_into("<I", blob, 8, count)
    struct.pack_into("<I", blob, 32, capacity)
    struct.pack_into("<I", blob, 36, word36)
    struct.pack_into("<I", blob, 52, index_offset)

    for i in range(count):
        struct.pack_into("<II", blob, 68 + i * 8, offsets[i], ids[i])
        if metadata_base + (i + 1) * 84 <= size:
            rec = metadata_base + i * 84
            struct.pack_into("<I", blob, rec, len(payloads[i]))
            name = names[i]
            blob[rec + 20:rec + 20 + len(name)] = name
            blob[rec + 20 + len(name)] = 0
        if offsets[i] + 4 + len(payloads[i]) <= size:
            struct.pack_into("<I", blob, offsets[i], len(payloads[i]))
            blob[offsets[i] + 4:offsets[i] + 4 + len(payloads[i])] = payloads[i]
    path.write_bytes(blob)
    return path


class ReadBigTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_valid_v37_lists_numeric_and_names(self):
        report = read_archive(make_big(self.root / "valid.bf"))
        self.assertTrue(report["supported_for_entry_listing"])
        self.assertEqual(report["format"], "BIG_v37_candidate")
        self.assertEqual(len(report["entries"]), 2)
        self.assertEqual(report["entries"][0]["name"], "entry_0")
        self.assertEqual(report["entries"][1]["stored_size"], 4)
        self.assertEqual(len(report["sha256"]), 64)

    def test_unknown_version_is_refused(self):
        report = read_archive(make_big(self.root / "v38.bf", version=38))
        self.assertFalse(report["supported_for_entry_listing"])
        self.assertEqual(report["entries"], [])
        self.assertTrue(any("unsupported BIG version" in d for d in report["diagnostics"]))

    def test_descriptor_mismatch_keeps_numeric_entries_but_no_names(self):
        report = read_archive(make_big(self.root / "descriptor.bf", word36=0))
        self.assertTrue(report["supported_for_entry_listing"])
        self.assertEqual(len(report["entries"]), 2)
        self.assertIsNone(report["entries"][0]["name"])
        self.assertTrue(any("descriptor mismatch" in d for d in report["diagnostics"]))

    def test_bad_declared_index_offset_does_not_change_numeric_index_location(self):
        report = read_archive(make_big(self.root / "index-offset.bf", index_offset=80))
        self.assertTrue(report["supported_for_entry_listing"])
        self.assertEqual(report["entries"][0]["id"], 0)
        self.assertIsNone(report["entries"][0]["name"])

    def test_count_exceeding_capacity_is_refused(self):
        report = read_archive(make_big(self.root / "count.bf", count=2, capacity=1))
        self.assertFalse(report["supported_for_entry_listing"])
        self.assertTrue(any("exceeds capacity" in d for d in report["diagnostics"]))

    def test_out_of_range_block_is_reported_not_read(self):
        path = make_big(self.root / "range.bf")
        blob = bytearray(path.read_bytes())
        struct.pack_into("<I", blob, 68, 99999)
        path.write_bytes(blob)
        report = read_archive(path)
        self.assertTrue(report["supported_for_entry_listing"])
        self.assertIsNone(report["entries"][0]["stored_size"])
        self.assertTrue(any("outside file" in d for d in report["diagnostics"]))

    def test_overlapping_blocks_are_reported_and_metadata_skipped(self):
        report = read_archive(make_big(self.root / "overlap.bf", offsets=[252, 252]))
        self.assertTrue(any("overlapping blocks" in d for d in report["diagnostics"]))
        self.assertIsNone(report["entries"][0]["name"])
        self.assertTrue(any("metadata is not decoded" in d for d in report["diagnostics"]))

    def test_block_intersecting_metadata_disables_name_decode(self):
        path = make_big(self.root / "metadata-overlap.bf")
        blob = bytearray(path.read_bytes())
        struct.pack_into("<I", blob, 68, 100)
        struct.pack_into("<I", blob, 100, 1)
        blob[104] = 0x7F
        path.write_bytes(blob)
        report = read_archive(path)
        self.assertTrue(any("intersects metadata table" in d for d in report["diagnostics"]))
        self.assertIsNone(report["entries"][0]["name"])

    def test_truncated_header_is_refused(self):
        path = self.root / "short.bf"
        path.write_bytes(b"BIG\x00" + b"\x00" * 20)
        report = read_archive(path)
        self.assertFalse(report["supported_for_entry_listing"])
        self.assertTrue(any("truncated header" in d for d in report["diagnostics"]))

    def test_non_big_magic_is_refused(self):
        path = self.root / "bug.bf"
        path.write_bytes(b"BUG\x00" + b"\x00" * 128)
        report = read_archive(path)
        self.assertFalse(report["supported_for_entry_listing"])
        self.assertEqual(report["format"], "unknown")

    def test_zero_entry_index_is_supported(self):
        path = self.root / "empty.bf"
        blob = bytearray(68)
        blob[:4] = b"BIG\x00"
        struct.pack_into("<I", blob, 4, 37)
        struct.pack_into("<I", blob, 8, 0)
        struct.pack_into("<I", blob, 32, 0)
        struct.pack_into("<I", blob, 36, 1)
        struct.pack_into("<I", blob, 52, 68)
        path.write_bytes(blob)
        report = read_archive(path)
        self.assertTrue(report["supported_for_entry_listing"])
        self.assertEqual(report["entries"], [])

    def test_limit_is_respected(self):
        path = make_big(
            self.root / "limit.bf", count=2, capacity=2,
            offsets=[252, 260], payloads=[b"AAAA", b"BBBB"],
        )
        report = read_archive(path, limit=1)
        self.assertEqual(len(report["entries"]), 1)
        self.assertTrue(any("limited to 1 of 2" in d for d in report["diagnostics"]))


if __name__ == "__main__":
    unittest.main()
