"""The run now says which image it looked at, and refuses to compare two different ones.

Three properties, all of them things that went wrong somewhere in this project's history and were found
late: an image model that hashes more than it maps; a runner rebuilt against different inputs while the
driver kept generating tests for the old machine; and measurements from two "identical" runs that were
actually taken on two differently-rebuilt copies of the reconstructed image.

The fixture is a 7.3 MB sparse file laid out at the real section offset (`SEC_RAW`), which is all the
driver needs to read an image; nothing is executed and no lifted function has to exist in it. The
stub runner is a shell script that prints a digest, because the point of the check is the *agreement*
between two independently computed numbers, not the value of either.

Five of the seven tests run the driver as a subprocess, and the driver needs capstone and unicorn to
disassemble anything. Those live outside the repository, so `needs_analysis` asks the driver's own question
— can the child import them, through its `--pypath` fallback included — and skips with that reason when it
cannot. Without the gate these five failed on a clean machine that simply has no rig, which is the one
environment the suite is supposed to tolerate.
"""
from __future__ import annotations

import hashlib
import json
import os
import stat
import subprocess
import sys
import tempfile
import unittest
import zlib
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
DRIVER = REPO / "tools" / "pc_lift_emu_diff.py"
SEC_RAW = 0x006EE000
FIXTURE = SEC_RAW + 0x1000

sys.path.insert(0, str(REPO / "tools"))
try:
    from pc_lift_emu_diff import DEFAULT_PYPATH            # noqa: E402
except Exception:                                          # pragma: no cover - a missing driver skips below
    DEFAULT_PYPATH = None


def _driver_can_disassemble() -> bool:
    """Whether `python3 tools/pc_lift_emu_diff.py` can import capstone and unicorn.

    This cannot be answered by importing them here: the driver prepends its own --pypath (the rig
    directory, if it exists) before importing, so an interpreter with neither can still drive it. Asking
    the driver's own question — the same path, the same imports — is the only probe that tracks what the
    child will actually do.
    """
    if DEFAULT_PYPATH is None:
        return False
    probe = "import sys; sys.path.insert(0, %r); import capstone, unicorn" % DEFAULT_PYPATH
    return subprocess.run([sys.executable, "-c", probe], capture_output=True).returncode == 0


ANALYSIS_READY = _driver_can_disassemble()
needs_analysis = unittest.skipIf(
    not ANALYSIS_READY,
    "the driver cannot disassemble here: capstone/unicorn are importable neither by this interpreter nor "
    f"through its --pypath fallback ({DEFAULT_PYPATH}), so pc_lift_emu_diff.py exits before writing a "
    "report. Rebuild the rig (docs/PC_RECOMPILATION_STATUS.md, 'Analysis environment') or run in an "
    "environment that has them; the pure-Python fingerprint tests in this file still run.")


def make_image(td: Path, patches=()) -> Path:
    img = td / "unpacked.exe"
    with img.open("wb") as f:
        f.truncate(FIXTURE)
        for off, blob in patches:
            f.seek(off)
            f.write(blob)
    return img


def make_stub(td: Path, body: str, name: str = "runner") -> Path:
    p = td / name
    p.write_text("#!/bin/sh\n" + body + "\n")
    p.chmod(p.stat().st_mode | stat.S_IEXEC | stat.S_IXGRP | stat.S_IXOTH)
    return p


def run_driver(td: Path, image: Path, runner: Path | None, *extra: str):
    cmd = [sys.executable, str(DRIVER), "--lift", str(td / "lift.c"), "--image", str(image),
           "--runner", str(runner) if runner else str(td / "no-such-runner"),
           "--work", str(td / "work"), "--select-only", *extra]
    (td / "lift.c").write_text("void sub_00401000(void) {\n    RECOMP_ENTER(0x00401000u);\n}\n")
    env = dict(os.environ)
    try:
        import capstone
        env["PYTHONPATH"] = os.pathsep.join(
            x for x in (str(Path(capstone.__file__).resolve().parent.parent),
                        env.get("PYTHONPATH", "")) if x)
    except Exception:                                     # pragma: no cover
        pass
    return subprocess.run(cmd, capture_output=True, text=True, env=env, cwd=str(REPO))


@unittest.skipUnless(DRIVER.exists(), "the differential driver is not present")
class ImageFingerprintTests(unittest.TestCase):
    def setUp(self):
        self._td = tempfile.TemporaryDirectory()
        self.td = Path(self._td.name)
        self.addCleanup(self._td.cleanup)

    def call(self, **kwargs):
        sys.path.insert(0, str(REPO / "tools"))
        import pc_lift_emu_diff as drv                     # noqa: E402
        image = Path(kwargs["image"])
        full = image.read_bytes()
        img = {"raw": full,
               "sec": full[drv.SEC_RAW:drv.SEC_RAW + len(full) - drv.SEC_RAW],
               "rsrc": full[drv.RSRC_RAW:drv.RSRC_RAW + drv.RSRC_LEN]}
        return drv.mapped_span_crc(img)

    def test_the_digest_covers_exactly_what_the_emulator_maps(self):
        # the header page, the code section: mapped. Anything between them in the *file* is not.
        base = self.call(image=make_image(self.td))
        self.assertEqual(base, self.call(image=make_image(self.td, [(0x2000, b"\xff" * 64)])),
                         "bytes between the header page and the section are not mapped, so they must "
                         "not change the image the two sides are checked against")
        self.assertEqual(base, self.call(image=make_image(self.td, [(0x1000 + 0x400, b"\xff" * 64)])),
                         "the file's own slack between the header page and the section is not mapped")
        self.assertNotEqual(base, self.call(image=make_image(self.td, [(0x10, b"\x90" * 16)])),
                            "the header page is mapped at IMAGE_BASE")
        self.assertNotEqual(base, self.call(image=make_image(self.td, [(SEC_RAW + 0x40, b"\xc3" * 16)])),
                            "the code section is mapped at SEC_VA")

    def test_the_fold_is_the_mapping_and_nothing_else(self):
        # mapped_span_crc hashes the span in five runs to avoid building a 90 MB buffer; this checks it
        # against the obvious implementation that does build one, on a shrunk mapping. If the two ever
        # disagree, the digest in every report and the hashonly number in the runner describe a different
        # machine than the one the emulator maps, which is the failure the whole key exists to catch.
        sys.path.insert(0, str(REPO / "tools"))
        import pc_lift_emu_diff as drv
        names = ("IMAGE_BASE", "IMAGE_SPAN", "HDR_LEN", "SEC_VA", "SEC_LEN", "RSRC_VA", "RSRC_LEN")
        saved = {n: getattr(drv, n) for n in names}
        try:
            drv.IMAGE_BASE, drv.IMAGE_SPAN = 0x00400000, 0x00900000
            drv.HDR_LEN = 0x1000
            drv.SEC_VA, drv.SEC_LEN = 0x00401000, 0x00400000      # spans the 1 MiB fold boundary
            drv.RSRC_VA, drv.RSRC_LEN = 0x00801000, 0x2000
            raw = bytes(bytearray(range(256))) * 32768             # 8 MiB of non-repeating-ish bytes
            image = {"raw": raw, "sec": raw[0x100:0x100 + drv.SEC_LEN],
                     "rsrc": raw[0x9000:0x9000 + drv.RSRC_LEN]}
            buf = bytearray(drv.IMAGE_SPAN)
            buf[0:len(raw[:drv.HDR_LEN])] = raw[:drv.HDR_LEN]
            at = drv.SEC_VA - drv.IMAGE_BASE
            buf[at:at + len(image["sec"])] = image["sec"]
            at = drv.RSRC_VA - drv.IMAGE_BASE
            buf[at:at + len(image["rsrc"])] = image["rsrc"]
            self.assertEqual(f"{drv.mapped_span_crc(image):08X}",
                             f"{zlib.crc32(bytes(buf)) & 0xFFFFFFFF:08X}")
            # and a blob that does not reach its nominal length hashes what is there, not the padding:
            # the fixtures in this file are exactly that case
            short = {"raw": raw, "sec": image["sec"][:0x10], "rsrc": image["rsrc"][:0x10]}
            self.assertNotEqual(drv.mapped_span_crc(short), drv.mapped_span_crc(image))
        finally:
            for n, v in saved.items():
                setattr(drv, n, v)

    @needs_analysis
    def test_the_report_names_the_code_and_inputs_it_read(self):
        # a run is only comparable to another run if both say what they ran on: the digest of the driver
        # itself, the capstone whose spelling the decode text is compared against, and the lift file.
        # No path may appear, because pc_lift_controls_compare.py compares whole reports key by key.
        img = make_image(self.td, [(SEC_RAW, b"\x90" * 512)])
        cp = run_driver(self.td, img, None, "--report", str(self.td / "env.json"))
        self.assertEqual(cp.returncode, 0, cp.stdout + cp.stderr)
        rep = json.loads((self.td / "env.json").read_text())
        env = rep["environment"]
        self.assertEqual(len(env["driver_sha256"]), 16)
        try:
            want = __import__("capstone").__version__
        except ImportError:
            want = None
        if want is not None:
            self.assertEqual(env["capstone"], want)
        else:
            # this interpreter has no capstone but the child ran anyway, because the driver adds its own
            # --pypath (default /tmp/tmnt-analysis-tools) before importing: the fallback that lets a
            # fresh sandbox run the rig with no environment variables set. A version string in the report
            # is the evidence that the fallback, not a stub, decoded the bytes.
            self.assertRegex(env["capstone"] or "", r"^\d+\.\d+",
                             "the child could not have found capstone either, so the run is not real")
        self.assertEqual(list(env["inputs"]), ["lift.c"], "inputs are named by basename only")
        lift = (self.td / "lift.c").read_bytes()
        self.assertEqual(env["inputs"]["lift.c"][:8],
                         __import__("hashlib").sha256(lift).hexdigest()[:8])
        # the report is the artefact the comparator diffs, so it must not know where it was written; the
        # stdout echo of `config` is the one place the real argv does appear, deliberately, for a human
        self.assertNotIn(str(self.td), json.dumps(rep), "a temp path leaked into the report")
        self.assertIn(str(self.td), cp.stdout, "the human-facing echo should still show the argv used")

    @needs_analysis
    def test_a_disagreement_about_the_image_stops_the_run(self):
        img = make_image(self.td, [(SEC_RAW, b"\x90" * 512)])
        stub = make_stub(self.td, 'echo 12345678\nexit 0')
        cp = run_driver(self.td, img, stub)
        self.assertEqual(cp.returncode, 3, cp.stdout + cp.stderr)
        out = json.loads(cp.stdout)
        self.assertEqual(out["fatal"], "the runner and the driver do not agree on the image they map")
        self.assertEqual(out["runner_hashonly"], "12345678")
        self.assertIn("stale", " ".join(out["likely_causes"]))
        # ...and the override is real, with the disagreement recorded rather than swallowed
        cp2 = run_driver(self.td, img, stub, "--allow-image-mismatch",
                         "--report", str(self.td / "r.json"))
        self.assertEqual(cp2.returncode, 0, cp2.stdout + cp2.stderr)

    @needs_analysis
    def test_agreement_is_recorded_after_the_fact_not_assumed(self):
        img = make_image(self.td, [(SEC_RAW, b"\x90" * 512)])
        # first find the driver's own number, then hand it back through a "loader" and require the
        # loop to notice: this checks the comparison, not either implementation of the hash
        probe = run_driver(self.td, img, None, "--report", str(self.td / "a.json"))
        self.assertEqual(probe.returncode, 0, probe.stdout + probe.stderr)
        mine = json.loads((self.td / "a.json").read_text())["image_fingerprint"]
        self.assertIsNone(mine["agree"], "no runner, nothing to agree with")
        stub = make_stub(self.td, f"echo {mine['driver_crc32_mapped_span']}\nexit 0")
        cp = run_driver(self.td, img, stub, "--report", str(self.td / "b.json"))
        self.assertEqual(cp.returncode, 0, cp.stdout + cp.stderr)
        fp = json.loads((self.td / "b.json").read_text())["image_fingerprint"]
        self.assertTrue(fp["agree"])
        self.assertEqual(fp["image_sha256"], hashlib.sha256(img.read_bytes()).hexdigest())

    @needs_analysis
    def test_a_runner_without_the_probe_mode_is_unverifiable_rather_than_wrong(self):
        img = make_image(self.td)
        stub = make_stub(self.td, 'echo "usage: runner <image> <in> <out> [mode]" >&2\nexit 2')
        cp = run_driver(self.td, img, stub, "--report", str(self.td / "c.json"))
        self.assertEqual(cp.returncode, 0, cp.stdout + cp.stderr)
        fp = json.loads((self.td / "c.json").read_text())["image_fingerprint"]
        self.assertIsNone(fp["agree"])
        self.assertIsNone(fp["runner_hashonly"])

    @needs_analysis
    def test_a_stated_digest_that_does_not_match_is_fatal_before_any_work(self):
        img = make_image(self.td)
        cp = run_driver(self.td, img, None, f"--expect-sha256={'0' * 64}")
        self.assertEqual(cp.returncode, 3, cp.stdout + cp.stderr)
        out = json.loads(cp.stdout)
        self.assertEqual(out["fatal"], "the image is not the one this run was asked to use")
        self.assertEqual(out["found_sha256"], hashlib.sha256(img.read_bytes()).hexdigest())


if __name__ == "__main__":
    unittest.main()
