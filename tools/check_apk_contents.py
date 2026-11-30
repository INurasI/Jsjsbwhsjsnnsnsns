#!/usr/bin/env python3
"""Check the contents of a built Android APK without a device or the Android SDK.

It proves what the package carries, not how it behaves: the manifest, dex, resources and the arm64
native library are present, no other ABI is packaged, and no proprietary game data (BIG archives, resource
files, game executables or the level manifest derived from the archive) is packaged. It also reports the signature scheme.

Usage: check_apk_contents.py APK [--require-signature]
Exit status 0 when every check passes, 1 otherwise. Each failed check prints one line on stderr.
"""
import re
import sys
import zipfile

REQUIRED_ENTRIES = ("AndroidManifest.xml", "classes.dex", "resources.arsc")
REQUIRED_ASSETS = ()
# The level manifest is derived from the game archive (names, sizes, indices), so it is not packaged either.
FORBIDDEN_ENTRIES = ("assets/pc_big42_levels.json",)
# Game data must never ship in the package. These suffixes cover the BIG archive, the resources
# the reader decodes, and the object formats the original game uses.
FORBIDDEN_SUFFIXES = (".bf", ".big", ".bin", ".wow", ".gao", ".gro", ".fat", ".iso", ".exe", ".dll")
ALLOWED_ABI = "arm64-v8a"
APK_SIG_BLOCK_MAGIC = b"APK Sig Block 42"
LIB_PATTERN = re.compile(r"^lib/([^/]+)/[^/]+\.so$")


def check_apk(path, require_signature=False):
    """Return (ok, failures, facts) for the APK at path."""
    failures = []
    facts = {}
    try:
        zf = zipfile.ZipFile(path)
    except (OSError, zipfile.BadZipFile) as error:
        return False, [f"not a readable zip archive: {error}"], facts
    with zf:
        bad = zf.testzip()
        if bad is not None:
            failures.append(f"corrupt entry: {bad}")
        names = zf.namelist()
        facts["entries"] = len(names)
        for required in REQUIRED_ENTRIES + REQUIRED_ASSETS:
            if required not in names:
                failures.append(f"missing required entry: {required}")
        abis = set()
        libs = []
        for name in names:
            match = LIB_PATTERN.match(name)
            if match:
                abis.add(match.group(1))
                libs.append(name)
        facts["abis"] = sorted(abis)
        if not libs:
            failures.append("no native library (lib/<abi>/*.so)")
        for abi in sorted(abis - {ALLOWED_ABI}):
            failures.append(f"unexpected ABI packaged: {abi}")
        if ALLOWED_ABI in abis and not any(l.startswith(f"lib/{ALLOWED_ABI}/") for l in libs):
            failures.append("arm64-v8a directory without a library")
        facts["native_libraries"] = sorted(libs)
        forbidden = [n for n in names if n.lower().endswith(FORBIDDEN_SUFFIXES) or n in FORBIDDEN_ENTRIES]
        for name in forbidden:
            failures.append(f"game data packaged: {name}")
        signing_blocks = [n for n in names if n.startswith("META-INF/") and n.endswith((".RSA", ".DSA", ".EC"))]
        facts["v1_signature_files"] = len(signing_blocks)
    with open(path, "rb") as handle:
        data = handle.read()
    # The APK Signing Block (v2 and later) carries this magic string just before the central directory.
    facts["v2_or_later_signing_block"] = APK_SIG_BLOCK_MAGIC in data
    if require_signature and not (facts["v1_signature_files"] or facts["v2_or_later_signing_block"]):
        failures.append("APK carries no signature")
    return not failures, failures, facts


def main(argv):
    if len(argv) < 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    require = "--require-signature" in argv[2:]
    ok, failures, facts = check_apk(argv[1], require_signature=require)
    print(f"entries={facts.get('entries', 0)} abis={','.join(facts.get('abis', [])) or '-'} "
          f"native={len(facts.get('native_libraries', []))} "
          f"v1_signature_files={facts.get('v1_signature_files', 0)} "
          f"v2_signing_block={facts.get('v2_or_later_signing_block', False)}")
    for failure in failures:
        print(f"FAIL: {failure}", file=sys.stderr)
    if ok:
        print("APK contents check: every check passed")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
