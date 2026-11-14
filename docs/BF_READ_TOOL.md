# TMNT BF read-only report tool

**Status:** implemented and tested with synthetic fixtures only.  
**Important:** this tool does **not** prove that the local TMNT PC `turtles.bf` uses BIG v37. It recognizes the observed BIG v37 contract as a candidate and refuses to guess other layouts.

## What it does

- Reads the 68-byte header and reports its hex representation.
- Computes the archive SHA-256 using a streaming read.
- Reads the numeric index at byte 68 only for BIG version 37 when the index range is bounded by the file size.
- Reads 84-byte metadata records only when the observed descriptor matches: word at offset 36 is `1`, and the declared index offset at 52 is `68`.
- Keeps invalid block ranges, duplicate IDs and overlaps as diagnostics.
- Retains the raw metadata words at relative offsets 4, 8, 12 and 16 without interpreting them.
- Does not extract, decompress, rename, modify or upload any game data.

If the header is a BUG variant, an unknown BIG version, or an unfamiliar descriptor, the report explains the limitation rather than assuming it is compatible.

## Usage

JSON report:

```sh
python tools/read_bf_tmnt.py "/path/to/TMNT/turtles.bf" --format json --output tmnt-bf-report.json
```

CSV entry list:

```sh
python tools/read_bf_tmnt.py "/path/to/TMNT/turtles.bf" --format csv --output tmnt-bf-entries.csv
```

Limit output to the first 100 entries:

```sh
python tools/read_bf_tmnt.py "/path/to/TMNT/turtles.bf" --limit 100
```

Exit code is `0` when the BIG v37 numeric index was safely listed, `1` when the format/layout is unsupported or malformed, and `2` for command/input errors.

## Synthetic tests

Run from the repository root:

```sh
python -m unittest discover -s tests -p "test_*.py" -v
```

The tests create temporary synthetic files. They do not use or include TMNT assets. Passing these tests verifies parser bounds/diagnostics against the fixtures; it does not validate the TMNT PC archive format.

## Privacy

The report includes the input file path and SHA-256. Before sharing the JSON, remove or redact local path details if needed. Never commit the original archive or extracted game resources.
