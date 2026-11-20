"""The Kotlin↔C++ success sentinels, pinned to the strings the native side actually returns.

MainActivity decides whether an asset load produced something to look at by testing the opening words of the
string a JNI entry composed. Nothing in the toolchain links those two ends: the native message is built with
`ostringstream`, the Kotlin check is a string literal, and no compiler on either side can see the other. When
they drift there is no crash and no failed build — a successful load is shown to the user as a failure, with
the success text in the error dialog.

That is not a hypothetical. `nativeLoadPcBig42Scene` returns "Loaded PC static-geometry preview from BIG v42
#<index>: …", while the Kotlin check demanded "Loaded PC static-geometry preview:" — in the native message the
colon follows the entry number, so the prefix never matched, every successful PC level load opened
"Геометрию не удалось показать", and the viewer was skipped. The path a player would actually use looked
broken while working correctly, which is the worst shape this disagreement can take.

So the literals live in named Kotlin constants, and this file checks each one against the C++ source in both
directions: a sentinel that matches no native message is a failure, and a raw `"Loaded…"` literal in a Kotlin
`startsWith` is a failure, because it is a sentinel that escaped the check. Same shape as the doc-vs-artifact
checker in tools/, one level down: the coupling is between two source files instead of a document and a
report, and this test is the only thing holding them together.
"""
from __future__ import annotations

import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
KOTLIN = REPO / "app" / "src" / "main" / "java" / "com" / "tmnt2007" / "port" / "MainActivity.kt"
NATIVE = REPO / "app" / "src" / "main" / "cpp" / "tmnt_jni.cpp"

CONSTANT = re.compile(r'^\s*(?:private\s+)?const val (LOADED_[A-Z0-9_]+)\s*=\s*"((?:[^"\\]|\\.)*)"', re.M)
USED = re.compile(r"startsWith\((LOADED_[A-Z0-9_]+)\)")
RAW_STARTS_WITH = re.compile(r'startsWith\(\s*"([^"]*)"')
# what the native side can hand back as a whole-message opening: a success sentence, or the failure lead-in
# the Kotlin fallback strings imitate when an archive will not open at all
NATIVE_OPENING = re.compile(r'"((?:Loaded|PC scene preview failed|PC walkable level failed)[^"]*)"')


def read(path: Path) -> str:
    assert path.exists(), f"{path} is missing; the sentinels have nothing to be checked against"
    return path.read_text()


class SentinelTests(unittest.TestCase):
    @property
    def kotlin(self) -> str:
        return read(KOTLIN)

    @property
    def native(self) -> str:
        return read(NATIVE)


    def constants(self) -> dict:
        found = dict(CONSTANT.findall(self.kotlin))
        self.assertGreaterEqual(
            len(found), 5,
            f"only {len(found)} LOADED_* constants, and the loaders that need a sentinel are more than "
            "that; the pinning is being bypassed rather than maintained")
        return found

    def native_openings(self):
        return NATIVE_OPENING.findall(self.native)

    def test_every_constant_is_a_prefix_of_a_native_message(self):
        openings = self.native_openings()
        dead = {name: value for name, value in self.constants().items()
                if not any(message.startswith(value) for message in openings)}
        self.assertEqual(
            {}, dead,
            "these sentinels match nothing the native code can return, so the UI reports the load as a "
            "failure no matter what it decoded: " + "; ".join(
                f"{name} = {value!r}" for name, value in sorted(dead.items())))

    def test_no_raw_literal_left_in_a_startsWith_check(self):
        # every comparison has to go through a constant, or it opts out of the check above and becomes the
        # next drift bug; the error text is allowed to be inline because nothing branches on it
        offenders = [text for text in RAW_STARTS_WITH.findall(self.kotlin) if text.startswith("Loaded")]
        self.assertEqual([], offenders,
                         "these Kotlin checks compare a native message against an unpinned literal: "
                         + ", ".join(repr(text) for text in offenders))

    def test_every_constant_is_compared_somewhere(self):
        # an unused constant keeps the pair looking coupled while nothing depends on it: a dead claim in
        # the same sense tools/pc_lift_report_check.py treats one, so it fails rather than skips
        used = set(USED.findall(self.kotlin))
        declared = set(self.constants())
        self.assertEqual(set(), declared - used,
                         "declared but never compared: " + ", ".join(sorted(declared - used)))
        self.assertGreaterEqual(len(used), 5,
                                "fewer comparison sites than sentinels, so the viewer-opening branches are "
                                "not all pinned")

    def test_fallbacks_for_native_calls_use_a_lead_in_the_native_loaders_also_use(self):
        # when a content URI will not open, or the call throws, Kotlin synthesizes the message the native
        # loader would have returned for that same call. The native side may reword its lead-in, and then
        # the fallback stops looking like one of them and a reader cannot tell which layer failed. Scoped to
        # loader bodies that actually call into the JNI surface: a Log.w from the SAF enumerator, or a
        # Kotlin-only error string, is nobody else's contract, and pulling those in would teach the test to
        # be ignored.
        lines = self.kotlin.splitlines()
        call_sites = [i for i, line in enumerate(lines) if re.search(r"\bnative[A-Z]\w*\(", line)]
        self.assertGreaterEqual(len(call_sites), 20,
                                f"only {len(call_sites)} native call sites in {KOTLIN.name}; the coupling "
                                "being checked has mostly moved elsewhere and this test needs re-aiming")
        # a synthesized message belongs to the call it stands in for, which is within a few lines of it:
        # the Elvis fallback right after the descriptor block, or the string the catch block returns
        lead_ins = sorted({lead
                           for site in call_sites
                           for line in lines[site:site + 12]
                           for lead in re.findall(r'"([A-Z][^":]* failed): ', line)})
        self.assertGreaterEqual(len(lead_ins), 4,
                                f"found {lead_ins}: the loaders have stopped imitating native messages, "
                                "which is the drift this test exists to catch")
        literals = re.findall(r'"((?:[^"\\]|\\.)*)"', self.native)
        unbacked = [lead for lead in lead_ins
                    if not any(literal.startswith(f"{lead}:") for literal in literals)]
        self.assertEqual(
            {}, dict.fromkeys(unbacked),
            "Kotlin writes these error lead-ins for a native call, but no native message begins with them: "
            + "; ".join(unbacked) + f" (checked against the string literals of {NATIVE.name})")

if __name__ == "__main__":
    unittest.main()
