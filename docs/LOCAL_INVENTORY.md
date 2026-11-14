# Local installation inventory

The first technical step is to identify the exact PC release without sharing copyrighted game data.

## Requirements

- Python 3.9 or newer
- A local copy of the TMNT (2007) **Windows PC** installation

## Run

From the repository root:

```powershell
python tools/tmnt_inventory.py "C:\Games\TMNT" --output tmnt-inventory.json
```

Linux/macOS example:

```sh
python3 tools/tmnt_inventory.py "/path/to/TMNT" --output tmnt-inventory.json
```

The report includes relative file paths and sizes for the installation, plus SHA-256 hashes for files named `turtles.bf`, `sound.big`, `sound.fat`, and likely TMNT executables. For candidate EXEs it also records PE machine type, sections, and imported DLL names.

The tool uses only Python's standard library. It does **not** extract or modify archives, execute the game, or upload any files. Review the generated JSON before sharing it; it may contain local directory names. You can remove the `root_directory` value before posting the report.

## What to send back

Share the generated JSON (or paste its contents after removing personal paths). Do not send the EXE, archives, extracted textures/models/audio/video, or other proprietary game data.

## Limits

- File extensions are only used to locate likely candidates; they do not prove a format.
- The PE parser reports basic executable metadata, not a full disassembly.
- The inventory is a reconnaissance step. It does not demonstrate that static recompilation or a Jade reimplementation is feasible.
