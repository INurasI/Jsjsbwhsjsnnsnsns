# Vendored Unshield library

- Project: https://github.com/twogood/unshield
- Upstream revision: `3914dffb32ad05ebcb3e7f64a033e69b59127f47` (Unshield 1.6.2)
- License: MIT; see `LICENSE`.
- Included files are the upstream `lib/` implementation and in-tree MD5 implementation; the command-line program and tests are not included.
- `lib/unshield_config.h` and `lib/libunshield_export.h` are minimal Android build configuration files for this static-library build.

The upstream project warns that the parser has limited validation for malicious cabinets. This app runs the listing parser only after an explicit user action on the locally selected installer set. It copies only `data1.hdr` to a temporary app-private directory, rejects headers larger than 64 MiB, and removes the temporary copy after the report is generated. Cabinet volume payloads are not read or extracted at this listing stage. No installer executable is run.
