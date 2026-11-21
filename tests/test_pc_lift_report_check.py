"""The documentation's numbers are checked against the JSON they came from — including in this file.

`tools/pc_lift_report_check.py` exists because every headline figure in `docs/PC_RECOMPILATION_STATUS.md`
and `README.md` is a hand-copied number from `docs/artifacts/*.json`, from runs whose inputs are not in the
repository. That is a transcription with no check, and one of those numbers (the anchoring classes) has
already been invalidated by a tool fix while the prose still quotes it. The first test below is the one
that matters for that: it runs the real checker over the real documents, so a document that drifts from
its own data fails the suite.

Everything else here checks the checker, because a coupling test can rot in two directions: the regex can
stop matching the sentence (which must be an error, not a pass) and an invariant can be satisfied by
nothing (a report whose keys were renamed). Those are the two failure modes a green run would hide, so
both get a test, along with the two real data shapes that nearly fooled the checker when it was written:
a fault-verdict category that *subdivides* another (`fault_move`) and a `host_results` that counts kept
results rather than attempted runs (`no_fault_equiv`).
"""
from __future__ import annotations

import contextlib
import io
import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))

import pc_lift_report_check as rc                                    # noqa: E402

ART = REPO / "docs" / "artifacts"


def copy_tree(td: Path) -> tuple[Path, dict]:
    """A private copy of the artifacts and documents, so a test can edit one number."""
    art = td / "artifacts"
    art.mkdir()
    shutil.copytree(ART, art, dirs_exist_ok=True)
    docs = {}
    for key, path in rc.DOCS.items():
        dst = td / path.name
        shutil.copyfile(path, dst)
        docs[key] = dst
    return art, docs


class RealRepoTests(unittest.TestCase):
    def test_the_documents_agree_with_their_artifacts(self):
        fails, exemptions = rc.check()
        self.assertEqual(fails, [], "the docs quote numbers that do not match docs/artifacts:\n  "
                                    + "\n  ".join(fails))
        self.assertTrue(exemptions, "the checker is expected to be carrying one labelled deviation "
                                    "(the shipped audit report predates hist_rest); if it is empty, the "
                                    "artifacts were regenerated and EXEMPT needs pruning")

    def test_every_artifact_is_recognised(self):
        # a report shape that no invariant set claims is the silent-pass case; enumerate the files here so
        # adding an artifact without a checker is a decision, not an oversight
        files = sorted(p.name for p in ART.glob("*.json"))
        expected = {"pc_aarch64_portability.json", "pc_lift_anchor_audit.json",
                    "pc_lift_emu_diff_clean.json", "pc_lift_emu_diff_control_equivalent.json",
                    "pc_lift_emu_diff_control_far_store.json", "pc_lift_emu_diff_control_fault_hide.json",
                    "pc_lift_emu_diff_control_fault_move.json", "pc_lift_emu_diff_control_heap_off.json",
                    "pc_lift_emu_diff_control_load_addr.json", "pc_lift_emu_diff_control_no_fault_equiv.json",
                    "pc_lift_emu_diff_control_reg_clobber.json", "pc_lift_emu_diff_control_store_width.json",
                    "pc_lift_emu_diff_control_unseeded.json"}
        # This pinned `len(files) == 13` until a runner job started committing a report of its own, which
        # made the delivery step itself fail the suite. That is the wrong shape of canary: the useful rule
        # is that every artifact here is *recognised* (checked per file below) and that the reports the docs
        # quote numbers from are all present. A hard count only noticed that a file had been added.
        self.assertTrue(expected.issubset(set(files)),
                        f"the artifacts the documents quote are missing: {sorted(expected - set(files))}")
        for name in files:
            a = json.loads((ART / name).read_text())
            claimed = [n for n, _f, keys in rc.INVIARIANTS if all(k in a for k in keys)]
            self.assertEqual(len(claimed), 1, f"{name} claimed by {claimed}")

    def test_the_claim_table_covers_non_empty_lists_and_real_artifacts(self):
        whats = [c[4] for c in rc.CLAIMS]
        self.assertGreaterEqual(len(whats), 15)
        self.assertEqual(len(whats), len(set(whats)), "two claims with the same description: one of them "
                                                      "is probably a stale copy of the other")
        for doc, rx, art, expect, what in rc.CLAIMS:
            self.assertIn(doc, rc.DOCS, what)
            self.assertTrue((ART / f"{art}.json").exists(), f"{what}: no such artifact {art}.json")
            self.assertGreaterEqual(len(rx.split("(")), 2, f"{what}: captures nothing")


class PreviewTests(unittest.TestCase):
    """The work list a re-measurement leaves behind, computed before anyone has to discover it.

    Regenerating an artifact is the easy half; the documents then quote the old run in a dozen places. The
    preview mode prints that list, and these tests are mostly about it *not* being vacuously empty — a
    "nothing to update" that means "my mapping found nothing" would be worse than no tool at all.
    """

    def setUp(self):
        self._td = tempfile.TemporaryDirectory()
        self.td = Path(self._td.name)
        self.addCleanup(self._td.cleanup)

    def remeasured(self):
        d = json.loads((ART / "pc_lift_anchor_audit.json").read_text())
        d["classes"] = {"anchored": 905, "first-insn only": 808, "not anchored": 105,
                        "entry VA != first claimed insn": 73}
        d["instruction_level"] = {"claimed": 94937, "matching": 80001, "pct": 84.27}
        d["structurally_anchored"] = 1690
        d["structurally_anchored_pct"] = 92.96
        d["first_mismatch_kind"] = {"control-flow immediate differs": 776,
                                    "no such instruction at that VA in the section": 136,
                                    "same mnemonic, different operands": 1}
        d["first_mismatch_index_hist_rest"] = 430
        d["against_selection"]["fully_anchored_not_compared"] = 856
        d["against_selection"]["not_selected_classes"] = {"anchored": 856, "first-insn only": 808,
                                                           "not anchored": 105}
        return d

    def test_a_remeasurement_lists_every_sentence_that_would_go_stale(self):
        todo = rc.sentences_to_update(self.remeasured(), "pc_lift_anchor_audit")
        self.assertGreaterEqual(len(todo), 15, f"only {len(todo)} of the quoted numbers were found")
        self.assertTrue(all(e.get("sentence") for e in todo),
                        "an entry without the sentence to edit is not a work list")
        by = {(e["doc"], e["claim"], e["says"]): e["should_say"] for e in todo}
        self.assertEqual(by[("docs", "headline anchoring rate", "850")], "905")
        self.assertEqual(by[("readme", "front-page anchoring rate", "850")], "905")
        # the space-separated and comma-separated spellings each keep their own, so the diff touches
        # digits and not formatting
        self.assertEqual(by[("docs", "instruction-level agreement", "73 374")], "80 001")
        self.assertEqual(by[("readme", "front-page instruction counts", "73,374")], "80,001")

    def test_a_report_that_matches_the_documents_previews_to_nothing(self):
        # the negative control for the test above: with the shipped numbers the same code finds no work,
        # so "nothing to update" means the documents agree rather than that the lookup missed them
        d = json.loads((ART / "pc_lift_anchor_audit.json").read_text())
        self.assertEqual(rc.sentences_to_update(d, "pc_lift_anchor_audit"), [])

    def test_the_suggested_text_keeps_the_printed_precision(self):
        self.assertEqual(rc.render(80001, "73 374"), "80 001")
        self.assertEqual(rc.render(80001, "73,374"), "80,001")
        self.assertEqual(rc.render(80001, "73374"), "80001")
        self.assertEqual(rc.render(84.2699, "77.29"), "84.27")
        self.assertEqual(rc.render(100 * 905 / 1818, "46.8"), "49.8")
        self.assertEqual(rc.render(1690, "1 635"), "1 690")

    def test_an_unsound_report_is_refused_before_any_edit_is_proposed(self):
        art, docs = copy_tree(self.td)
        d = self.remeasured()
        d["functions_seen"] = 1            # internally inconsistent on purpose
        (self.td / "rerun.json").write_text(json.dumps(d))
        seen = io.StringIO()
        with contextlib.redirect_stdout(seen):
            rc_ = rc.preview([self.td / "rerun.json"], art_dir=art)
        self.assertEqual(rc_, 1)
        self.assertIn("not internally consistent", seen.getvalue())
        self.assertNotIn("change ", seen.getvalue(), "it must not propose edits from a broken report")

    def test_a_report_no_claim_is_tied_to_is_an_error_not_a_pass(self):
        art, docs = copy_tree(self.td)
        d = self.remeasured()
        d["tool"] = "tools/some_new_script.py"
        (self.td / "rerun.json").write_text(json.dumps(d))
        seen = io.StringIO()
        with contextlib.redirect_stdout(seen):
            rc_ = rc.preview([self.td / "rerun.json"], art_dir=art)
        self.assertEqual(rc_, 1)
        self.assertIn("no document claim is tied to", seen.getvalue())


class ClaimFailureTests(unittest.TestCase):
    def setUp(self):
        self._td = tempfile.TemporaryDirectory()
        self.td = Path(self._td.name)
        self.addCleanup(self._td.cleanup)
        self.art, self.docs = copy_tree(self.td)

    def run_check(self, **kw):
        # the module's own exemption table stays in force: this file tests claim coupling, and the one
        # labelled deviation in the shipped audit artifact is not what these three tests are about
        return rc.check(art_dir=kw.get("art", self.art), docs=kw.get("docs", self.docs))

    def test_a_stale_number_in_the_prose_is_a_failure_that_names_the_claim(self):
        p = self.docs["docs"]
        txt = p.read_text()
        self.assertIn("Of the 1,818 lifted functions, **850 (46.8%)", txt)
        p.write_text(txt.replace("Of the 1,818 lifted functions, **850 (46.8%)",
                                 "Of the 1,818 lifted functions, **861 (47.4%)"))
        fails, _ = self.run_check()
        # both numbers in that one sentence are checked, and each gets its own line: 850 is the count and
        # 46.8% is derived from it, so an edit to either half has to be caught
        self.assertEqual(len(fails), 2, fails)
        self.assertTrue(all("headline anchoring rate" in f for f in fails), fails)
        self.assertIn("says 861, the artifact says 850", fails[0])
        self.assertIn("says 47.4", fails[1])

    def test_a_deleted_sentence_is_a_failure_not_a_pass(self):
        # the property that separates a coupling check from a grep: if the sentence goes away, the claim
        # has to say so, or the checker would quietly check one fewer thing every time someone edited prose
        p = self.docs["docs"]
        txt = p.read_text()
        i = txt.index("At instruction level, 73 374")
        j = txt.index("\n", i)
        p.write_text(txt[:i] + "At instruction level, most claimed instructions match exactly" + txt[j:])
        fails, _ = self.run_check()
        self.assertEqual(len(fails), 1, fails)
        self.assertIn("instruction-level agreement", fails[0])
        self.assertIn("not a pass", fails[0])

    def test_a_number_that_only_differs_by_thousands_separator_is_not_a_failure(self):
        # the docs write `73 374` and `73,374` in different places for the same value; normalising the
        # separator is what lets one claim cover both spellings instead of one per spelling
        p = self.docs["docs"]
        txt = p.read_text()
        p.write_text(txt.replace("At instruction level, 73 374 of the 94 937",
                                 "At instruction level, 73,374 of the 94,937"))
        fails, _ = self.run_check()
        self.assertEqual(fails, [])


class InvariantTests(unittest.TestCase):
    def setUp(self):
        self._td = tempfile.TemporaryDirectory()
        self.td = Path(self._td.name)
        self.addCleanup(self._td.cleanup)

    def mutate(self, name, fn):
        """One artifact, with a single field edited, in a private copy of docs/artifacts."""
        art = self.td / "artifacts"
        art.mkdir(exist_ok=True)
        for src in ART.glob("*.json"):
            shutil.copyfile(src, art / src.name)
        p = art / name
        d = json.loads(p.read_text())
        fn(d)
        p.write_text(json.dumps(d))
        return d

    def test_a_rate_over_nothing_compared_is_rejected(self):
        # the exact bug this exists for: `match_rate_pct` of 100.0 when nothing was compared reads as a
        # perfect result in a table and means "no data"
        def m(d):
            d["compared"] = 0
            d["skipped"] = d["tests_generated"]
            d["host_results"] = 0
        self.mutate("pc_lift_emu_diff_clean.json", m)
        # only the invariant is under test here: the docs are untouched, so the claim check would fail too
        seen = []
        rc.check_diff(json.loads((self.td / "artifacts/pc_lift_emu_diff_clean.json").read_text()),
                      seen.append)
        self.assertIn("match_rate_pct", " ".join(seen))

    def test_class_counts_must_partition_the_functions_seen(self):
        def m(d):
            d["classes"]["anchored"] += 1
        self.mutate("pc_lift_anchor_audit.json", m)
        seen = []
        rc.check_audit(json.loads((self.td / "artifacts/pc_lift_anchor_audit.json").read_text()),
                       seen.append)
        self.assertTrue(any("functions_seen" in s for s in seen), seen)

    def test_the_annotation_key_is_not_part_of_the_partition(self):
        # `entry VA != first claimed insn` counts bodies that are *also* in another class, so summing all
        # four keys would overcount by 73; the checker has to know that or it fails on correct data
        d = json.loads((ART / "pc_lift_anchor_audit.json").read_text())
        self.assertEqual(sum(v for k, v in d["classes"].items() if k not in rc.AUDIT_ANNOTATIONS),
                         d["functions_seen"])
        self.assertEqual(sum(d["classes"].values()), d["functions_seen"] + 73)

    def test_a_subdivision_may_not_exceed_its_parent(self):
        def m(d):
            d["fault_verdicts"]["both-faulted-different-VA"] = 99
        self.mutate("pc_lift_emu_diff_control_fault_move.json", m)
        seen = []
        rc.check_diff(json.loads((self.td / "artifacts/pc_lift_emu_diff_control_fault_move.json")
                                 .read_text()), seen.append)
        self.assertTrue(any("parent category" in s for s in seen), seen)

    def test_the_fault_move_row_is_not_a_bug(self):
        # the counter-case that mattered most when writing this: summing every fault_verdicts value gives
        # 148 for compared=147, because one test is labelled both-faulted *and* different-VA. Calling that
        # an inconsistency would have made the checker wrong about real data.
        d = json.loads((ART / "pc_lift_emu_diff_control_fault_move.json").read_text())
        seen = []
        rc.check_diff(d, seen.append)
        self.assertEqual(seen, [], seen)

    def cross_resource(self, mutate=None):
        """A schema-4 report with a consistent resolver block, optionally edited."""
        def m(d):
            d["schema"] = 5
            d.setdefault("bounds", {})["cross_resource_max_resources_per_level"] = 64
            d["bounds"]["cross_resource_max_decoded_bytes_per_level"] = 64 * 1024 * 1024
            # The copied artifact carries the real file-key census (53 levels). It has to be dropped here: the
            # census check ties its level count to this block, and a test that edits only this block would
            # otherwise compare a fixture's 3 against the archive's 53. A test that wants a census sets its own.
            d.pop("cross_resource_by_file_key", None)
            d["cross_resource"] = {
                "levels_attempted": 3, "levels_assembled": 1, "levels_grounded": 1,
                "records_resolved": 4, "records_refused": 1, "external_decoded_bytes": 1024,
                "external_resources_read": 3, "keys_absent_from_archive": 1, "keys_ambiguous": 1,
                "refusals_from_cache": 0, "empty_records": 0,
                "unique_holder_without_that_record_type": 0, "that_type_held_under_another_key": 0,
                "resources_unusable": 0, "key_map_keys": 5000, "key_map_ambiguous_keys": 2,
                "key_map_refused_resources": 7,
            }
            if mutate:
                mutate(d)
        self.mutate("pc_big42_walk_host.json", m)
        d = json.loads((self.td / "artifacts/pc_big42_walk_host.json").read_text())
        seen = []
        rc.check_walk_host(d, seen.append)
        return d, seen

    def test_a_consistent_resolver_block_is_accepted(self):
        # the control: the rules below have to be silent on data that adds up, or a red line in CI means
        # nothing about the measurement it is attached to
        _, seen = self.cross_resource()
        self.assertEqual(seen, [], seen)

    def colour_at_normals(self, mutate=None):
        def edit(d):
            d["colour_at_normals"] = {
                "geometry_records_with_colour_count": 10, "accepted_plain_as_is": 4,
                "accepted_after_cutting_4_bytes_per_colour": 7,
                "accepted_by_bytes_per_colour": {"4": 7, "8": 0, "12": 1, "16": 0}}
            if mutate:
                mutate(d["colour_at_normals"])
        return self.cross_resource(edit)

    def test_a_consistent_colour_at_normals_block_is_accepted(self):
        # the control: a table that carries all four sizes and agrees with its headline is silent
        _, seen = self.colour_at_normals()
        self.assertEqual(seen, [], seen)

    def test_a_cut_count_above_its_population_is_refused(self):
        _, seen = self.colour_at_normals(lambda c: c["accepted_by_bytes_per_colour"].update({"8": 11}))
        self.assertTrue(any("outside its population" in m for m in seen), seen)

    def test_a_table_that_disagrees_with_its_headline_is_refused(self):
        _, seen = self.colour_at_normals(lambda c: c["accepted_by_bytes_per_colour"].update({"4": 6}))
        self.assertTrue(any("headline" in m for m in seen), seen)

    def test_a_table_without_its_controls_is_refused(self):
        _, seen = self.colour_at_normals(lambda c: c.update(accepted_by_bytes_per_colour={"4": 7}))
        self.assertTrue(any("sizes" in m for m in seen), seen)

    def file_key_census(self, mutate=None):
        def edit(d):
            d["cross_resource_by_file_key"] = {
                "levels_attempted": 3, "geometry_keys_named": 5, "named_keys_not_file_keys": 2,
                "named_keys_ambiguous_file_keys": 1, "named_keys_unique_file_keys": 2,
                "unique_file_holder_geometry": {"none": 1, "one": 1, "many": 0, "unreadable": 0},
                "index_keys": 1800, "index_keys_duplicated": 3,
            }
            if mutate:
                mutate(d["cross_resource_by_file_key"])
        return self.cross_resource(edit)

    def test_a_consistent_file_key_census_is_accepted(self):
        # the control: a census that adds up is silent, so a red line means the census is wrong
        _, seen = self.file_key_census()
        self.assertEqual(seen, [], seen)

    def test_a_named_key_that_no_class_claims_is_a_failure(self):
        _, seen = self.file_key_census(lambda c: c.update(named_keys_unique_file_keys=1))
        self.assertTrue(any("no class claims" in s for s in seen), seen)

    def test_a_census_of_a_different_level_bucket_is_a_failure(self):
        _, seen = self.file_key_census(lambda c: c.update(levels_attempted=9))
        self.assertTrue(any("must agree" in s for s in seen), seen)

    def test_a_link_pass_that_asked_the_resolver_nothing_is_a_failure(self):
        # the shape this repo has already been bitten by: a pass that runs, reports a count of levels touched,
        # and never reaches the thing it was written to measure. Every level in the absent-key bucket has an
        # unresolved link by definition, so the ask count cannot be below the level count.
        def edit(d):
            d["cross_resource"]["records_resolved"] = 0
            d["cross_resource"]["records_refused"] = 0
        _, seen = self.cross_resource(edit)
        self.assertTrue(any("not reaching the resolver" in s for s in seen), seen)

    def test_the_resolver_cannot_spend_more_than_its_own_budget(self):
        # the report and the header have to describe one budget: if the walk reads 5,000 resources for 3
        # levels while the app allows 64 per level, one of those two numbers is a fiction
        def edit(d):
            d["cross_resource"]["external_resources_read"] = 5000
        _, seen = self.cross_resource(edit)
        self.assertTrue(any("no longer describe one budget" in s for s in seen), seen)

    def test_a_refused_link_no_class_claims_is_a_failure(self):
        # the tie that makes the resolver's number readable: every refused link has to belong to one of the
        # classes, or the report says "it failed" without knowing how, which is the shape the first
        # cross-resource run was in (476 refused, 348 classified) and had to be re-measured to explain
        def edit(d):
            d["cross_resource"]["records_refused"] = 5
        _, seen = self.cross_resource(edit)
        self.assertTrue(any("no class claims" in s for s in seen), seen)

    def test_a_recovery_candidate_must_be_a_refused_level(self):
        # the counter that decides whether a new rule is worth writing cannot count a level the current rule
        # already assembled, and cannot exceed the links whose holder keeps that type under another key
        def edit(d):
            d["cross_resource"]["levels_recoverable_by_file_link_rule"] = 9
        _, seen = self.cross_resource(edit)
        self.assertTrue(any("the counter is counting something else" in s for s in seen), seen)

    def test_a_ground_set_needs_geometry_first(self):
        def edit(d):
            d["cross_resource"]["levels_grounded"] = 4
        _, seen = self.cross_resource(edit)
        self.assertTrue(any("a ground set needs geometry first" in s for s in seen), seen)

    def test_an_unrecognised_report_is_a_failure(self):
        art, docs = copy_tree(self.td)
        (art / "something_new.json").write_text(json.dumps({"a": 1}))
        fails, _ = rc.check(art_dir=art, docs=docs, exempt={})
        self.assertTrue(any("no invariant set recognises" in f and "something_new.json" in f
                            for f in fails), fails)

    def test_an_exemption_that_no_longer_applies_is_a_failure(self):
        # a key that matches no failure is either a deviation that has been fixed (so the entry must go)
        # or a check that stopped running; both are worth a red line, or the table only ever grows
        fails, exemptions = rc.check(exempt={"pc_lift_anchor_audit.json": {
            "hist_rest_field_is_absent": "an excuse that no longer describes anything"}})
        self.assertEqual(exemptions, [])
        self.assertTrue(any("no longer matches any failure" in f for f in fails), fails)
        self.assertTrue(any("first_mismatch_index_hist" in f for f in fails),
                        "with the exemption not applying, the underlying deviation must surface")

    def test_an_environment_block_must_not_leak_paths(self):
        def m(d):
            d["environment"] = {"python": "3.11", "capstone": "5.0.7", "driver_sha256": "0" * 16,
                                "inputs": {"/tmp/secret/lift.c": "1" * 16}}
        self.mutate("pc_lift_emu_diff_clean.json", m)
        seen = []
        rc.check_diff(json.loads((self.td / "artifacts/pc_lift_emu_diff_clean.json").read_text()),
                      seen.append)
        self.assertTrue(any("basename" in s for s in seen), seen)

    def test_the_portability_report_cannot_say_two_different_things(self):
        def m(d):
            d["units_clean_on_every_target"] = 200          # while no target failed anything
        self.mutate("pc_aarch64_portability.json", m)
        seen = []
        rc.check_portability(json.loads((self.td / "artifacts/pc_aarch64_portability.json").read_text()),
                             seen.append)
        self.assertTrue(any("units_selected" in s for s in seen), seen)


    # --- the level manifest, and the naming counts it is built from --------------------------------------
    def sample_manifest(self):
        """What the walk writes for a two-level archive, with the control asserted first: the rules below
        mean nothing if a consistent manifest does not pass them."""
        m = {
            "tool": "pc_big42_levels", "schema": 1, "source_sha256": "0" * 64,
            "archive_bytes": 757573632, "levels_grounded": 1, "levels_refused": 1,
            "levels": [{"index": 12, "name": "0301_wow_ff01.bin", "triangles": 7, "ground_triangles": 3}],
            "refused": [{"index": 13, "name": "0302_wow_ff02.bin", "stage": "geometry",
                         "geometry_records_here": 2, "geometry_records_named_here": 0}],
        }
        seen = []
        rc.check_levels_manifest(m, seen.append)
        self.assertEqual(seen, [], seen)
        return m

    def test_a_manifest_that_lists_one_level_twice_is_refused(self):
        m = self.sample_manifest()
        m["levels"].append(dict(m["levels"][0]))
        m["levels_grounded"] = 2
        seen = []
        rc.check_levels_manifest(m, seen.append)
        self.assertTrue(any("appears twice" in s for s in seen), seen)

    def test_a_ground_count_that_is_not_its_own_rows_is_refused(self):
        m = self.sample_manifest()
        m["levels_grounded"] = 40
        seen = []
        rc.check_levels_manifest(m, seen.append)
        self.assertTrue(any("grounded rows against a count" in s for s in seen), seen)

    def test_a_refused_row_cannot_name_more_records_than_it_holds(self):
        m = self.sample_manifest()
        m["refused"][0]["geometry_records_named_here"] = 5
        seen = []
        rc.check_levels_manifest(m, seen.append)
        self.assertTrue(any("names more geometry records" in s for s in seen), seen)

    def test_a_manifest_for_no_particular_archive_is_refused(self):
        m = self.sample_manifest()
        m["archive_bytes"] = 0
        seen = []
        rc.check_levels_manifest(m, seen.append)
        self.assertTrue(any("which archive" in s for s in seen), seen)

    def test_a_consistent_naming_block_is_accepted(self):
        def m(d):
            d["schema"] = 10
            d["geometry_naming"] = {"levels_refused": 3, "levels_with_unnamed_geometry_records": 1,
                                    "refused_levels_geometry_records_here": 9,
                                    "refused_levels_geometry_records_named": 2}
            # the histogram block has to cover the same population the naming counts do, so a consistent
            # control keeps them tied rather than tripping the tie rule for an unrelated reason
            d["refused_record_types"] = {"record_types_are_top_eight_samples": True, "shapes": {
                "version-13 GAOs whose geometry key has no single geometry record here": {
                    "levels": 3, "gao_records": 6, "gao_records_version13": 6,
                    "record_types": {"1": 9}, "gao_versions": {"13": 6}}}}
        _, seen = self.cross_resource(m)
        self.assertEqual(seen, [], seen)

    def test_naming_counts_cannot_exceed_the_refusals_they_are_drawn_from(self):
        def m(d):
            d["geometry_naming"] = {"levels_refused": 3, "levels_with_unnamed_geometry_records": 4,
                                    "refused_levels_geometry_records_here": 9,
                                    "refused_levels_geometry_records_named": 2}
        _, seen = self.cross_resource(m)
        self.assertTrue(any("subset of the refusals" in s for s in seen), seen)

    def test_a_naming_block_that_blames_the_reader_is_refused(self):
        # every refused level holding geometry that nothing names, with no link ever resolving, is the
        # signature of a reader that stopped reading its own links — not a fact about the format
        def m(d):
            d["geometry_naming"] = {"levels_refused": 3, "levels_with_unnamed_geometry_records": 3,
                                    "refused_levels_geometry_records_here": 9,
                                    "refused_levels_geometry_records_named": 0}
        _, seen = self.cross_resource(m)
        self.assertTrue(any("never reads its own links" in s for s in seen), seen)

    def naming_block(self, mutate=None):
        """A schema-7 walk report with a consistent record-type block, optionally edited.

        The control comes first: rules that never pass on good data are not guarding a measurement, they are
        just loud.
        """
        def m(d):
            d["schema"] = 10
            d["geometry_naming"] = {"levels_refused": 5, "levels_with_unnamed_geometry_records": 2,
                                    "refused_levels_geometry_records_here": 9,
                                    "refused_levels_geometry_records_named": 4}
            d["refused_record_types"] = {"record_types_are_top_eight_samples": True, "shapes": {
                "FileEntry chain without a version-13 GAO": {
                    "levels": 3, "gao_records": 0, "gao_records_version13": 0, "record_types": {},
                    "gao_versions": {}},
                "version-13 GAOs whose links name no resource at all": {
                    "levels": 2, "gao_records": 6, "gao_records_version13": 6, "record_types": {"1": 4},
                    "gao_versions": {"13": 6}},
            }}
            if mutate:
                mutate(d)
        self.mutate("pc_big42_walk_host.json", m)
        d = json.loads((self.td / "artifacts/pc_big42_walk_host.json").read_text())
        seen = []
        rc.check_walk_host(d, seen.append)
        return d, seen

    def test_a_record_type_bucket_may_not_lose_levels(self):
        # the empty bucket is the finding — a resource with no records at all is what "not a level" means —
        # so dropping it from the histogram while the naming counts still include it has to be visible
        _, seen = self.naming_block(lambda d: d["refused_record_types"]["shapes"].pop(
            "FileEntry chain without a version-13 GAO"))
        self.assertTrue(any("a bucket is missing" in s for s in seen), seen)

    def test_a_consistent_record_type_block_is_accepted(self):
        # the control for the two rules below, and for the truncation label: the sample flag has to be present,
        # because a top-eight histogram quoted as a census is the failure this repo has been bitten by
        _, seen = self.naming_block()
        self.assertEqual(seen, [], seen)

    def test_a_truncated_histogram_must_say_so(self):
        _, seen = self.naming_block(lambda d: d["refused_record_types"].pop("record_types_are_top_eight_samples"))
        self.assertTrue(any("top-eight" in s for s in seen), seen)

    def test_a_gao_version_count_cannot_exceed_its_gao_count(self):
        _, seen = self.naming_block(lambda d: d["refused_record_types"]["shapes"][
            "version-13 GAOs whose links name no resource at all"].update({"gao_records_version13": 9}))
        self.assertTrue(any("more version-13 GAO records" in s for s in seen), seen)

    def palette_block(self, mutate=None):
        """A grounded baseline and a palette measurement that add up; the control asserts that first."""
        def m(d):
            d["schema"] = 10
            ground = d.get("stages", {}).get("ground", 0)   # the report's own count: stages must keep summing
            d["grounded_record_types"] = {"record_types_are_top_eight_samples": True, "levels": ground,
                                         "gao_records": 12, "record_types": {"1": 9}, "gao_versions": {"13": 12}}
            d["palette_channels"] = {"candidates_retained": 5, "candidates_fully_populated": 4,
                                     "entries": 1024, "zero": [0, 0, 0, 0], "ff": [0, 0, 0, 1000],
                                     "only_constant_channel_at": [0, 0, 0, 4],
                                     "mean": [12.0, 13.0, 14.0, 250.0]}
            if mutate:
                mutate(d)
        self.mutate("pc_big42_walk_host.json", m)
        d = json.loads((self.td / "artifacts/pc_big42_walk_host.json").read_text())
        seen = []
        rc.check_walk_host(d, seen.append)
        return d, seen

    def actor_block(self, mutate=None):
        """A schema-11 walk report whose actor census is consistent, optionally edited.

        `probed` is taken from the fixture's own stage count on purpose: the checker's rule is that the actor
        census covers *every* resource the name gate skipped, and inventing a number here would let the
        control pass while that tie stayed untested.
        """
        def m(d):
            d["schema"] = 11
            skipped = d["stages"]["skipped-not-bin"]
            d["not_bin_census"] = {"probed": skipped, "parsed": skipped - 1, "records": 5,
                                   "geometry_records": 2, "geometry_records_named": 1, "gao_records": 1,
                                   "decoded_bytes": 900, "outcomes": {"parsed": skipped - 1, "container": 1},
                                   "gao_versions": {"13": 1}, "record_types": {"1": 2}}
            d["not_bin_reject_causes"] = {
                "parse_failures": 2,
                "causes": {k: (1 if k in ("group_count", "metadata") else 0)
                           for k in ("header_too_short", "type_or_revision", "vertex_count", "colors",
                                     "uv_count", "group_count", "metadata")}}
            d["not_bin_reject_values"] = {"group": {"sentinel": 1, "zero": 0, "other": 0},
                                          "metadata": {"one": 1, "other": 0},
                                          "colors": {"flag_one": 0, "other": 0}}
            if mutate:
                mutate(d)
        self.mutate("pc_big42_walk_host.json", m)
        d = json.loads((self.td / "artifacts/pc_big42_walk_host.json").read_text())
        seen = []
        rc.check_walk_host(d, seen.append)
        return d, seen

    def test_a_consistent_actor_census_is_accepted(self):
        _, seen = self.actor_block()
        self.assertEqual(seen, [], seen)

    def test_an_actor_census_that_leaves_resources_unprobed_fails(self):
        # the census is only worth its claim of covering the skipped population; one short is a blind spot
        # wearing a result's clothes, which is the exact mistake this block was added to undo
        _, seen = self.actor_block(lambda d: d["not_bin_census"].update({"probed": d["not_bin_census"]["probed"] - 1}))
        self.assertTrue(any("unexplained remainder" in x for x in seen), seen)

    def test_actor_buckets_that_lose_members_fail(self):
        _, seen = self.actor_block(lambda d: d["not_bin_reject_values"]["group"].update({"sentinel": 0}))
        self.assertTrue(any("not_bin group buckets" in x for x in seen), seen)

    def test_a_schema_11_walk_without_the_entry_index_fails(self):
        # a promise the emitter stopped keeping has to be an error, not an empty directory entry
        def m(d):
            d["schema"] = 11
        self.mutate("pc_big42_walk_host.json", m)
        (self.td / "artifacts/pc_big42_entries.json").unlink()  # the state under test: promised, not shipped
        fails, _ = rc.check(art_dir=self.td / "artifacts", docs=rc.DOCS)
        self.assertTrue(any("pc_big42_entries.json" in x for x in fails), fails)

    def test_an_entry_index_whose_flags_disagree_with_the_names_fails(self):
        # the walk's stages are decided by two string tests on the name; if the index says something else, a
        # device report and the census are about different populations while both look fine
        seen = []
        rc.check_entries_index({"schema": 1, "entries": [{"index": 0, "name": "level_wow.bin", "wow": True,
                                                          "bin": False, "stage": "geometry"}]}, seen.append)
        self.assertTrue(any("bin=False" in x for x in seen), seen)

    def test_an_entry_index_that_is_not_the_archive_order_fails(self):
        seen = []
        rc.check_entries_index({"schema": 1, "entries": [{"index": 5, "name": "a.bin", "wow": False,
                                                          "bin": True, "stage": "geometry"},
                                                          {"index": 3, "name": "b.bin", "wow": False,
                                                           "bin": True, "stage": "geometry"}]}, seen.append)
        self.assertTrue(any("not the archive's own order" in x for x in seen), seen)

    def combination_block(self, mutate=None):
        """A schema-12 walk report whose cause-combination census adds up, optionally edited.

        Three refused records: one that trips only `colors`, one that trips only `group_count`, one that trips
        `group_count | metadata`. So the cause counts are 2/2/1 while the single-cause counts are 1/1/0 — the
        whole point of the block, and the reason the controls below edit one view at a time.
        """
        rc_names = ("header_too_short", "type_or_revision", "vertex_count", "colors", "uv_count",
                    "group_count", "metadata")

        def m(d):
            d["schema"] = 14
            d["geometry_reject_causes"] = {
                "parse_failures": 3, "rejected_geometry_records_total": 3,
                "causes": {k: v for k, v in (("colors", 2), ("group_count", 2), ("metadata", 1))}}
            d["geometry_reject_causes"]["causes"].update(
                {k: 0 for k in ("header_too_short", "type_or_revision", "vertex_count", "uv_count")})
            d["geometry_reject_signatures"] = {"8": 1, "32": 1, "96": 1}
            d["geometry_reject_alone"] = {k: v for k, v in (("colors", 1), ("group_count", 1))}
            d["geometry_reject_alone"].update({k: 0 for k in rc_names if k not in ("colors", "group_count")})
            d["geometry_reject_values"] = {"group": {"sentinel": 0, "zero": 2, "other": 0},
                                           "metadata": {"one": 0, "other": 1},
                                           "colors": {"flag_one": 2, "other": 0}}
            # two of the three refusals declare a colour section and one of them has no count behind it
            d["colors_reject_reasons"] = {"flag_with_no_count": 1, "flag_one_colour_per_vertex": 1,
                                          "flag_other_count": 0, "count_invalid_without_flag": 0}
            d["link_pass_colors_reasons"] = {k: 0 for k in d["colors_reject_reasons"]}
            d["not_bin_colors_reasons"] = {k: 0 for k in d["colors_reject_reasons"]}
            # The colour-array probe, schema 14: asked once, of the one record that refuses for colours alone
            # and declares a per-vertex count, and it found the array in the tail as three floats. The other
            # two populations were asked nothing, which is what the bounds below check.
            zero_sections = {"probed": 0, "accepted": 0, "ambiguous": 0, "refused": 0,
                             "accepted_places": {"before_positions": 0, "before_groups": 0, "tail": 0},
                             "accepted_widths": {"rgb_float3": 0, "rgba_float4": 0},
                             "would_parse": 0, "recovery_shortfalls": 0,
                             "would_parse_triangles": 0, "would_parse_source_vertices": 0}
            d["color_sections"] = {"probed": 1, "accepted": 1, "ambiguous": 0, "refused": 0,
                                   "accepted_places": {"before_positions": 0, "before_groups": 0, "tail": 1},
                                   "accepted_widths": {"rgb_float3": 1, "rgba_float4": 0},
                                   "would_parse": 1, "recovery_shortfalls": 0,
                                   "would_parse_triangles": 1, "would_parse_source_vertices": 3}
            d["link_pass_color_sections"] = {k: (dict(v) if isinstance(v, dict) else v)
                                             for k, v in zero_sections.items()}
            d["not_bin_color_sections"] = {k: (dict(v) if isinstance(v, dict) else v)
                                           for k, v in zero_sections.items()}
            # the other two populations exist in the shipped report and are empty here; the presence rule below
            # does not care which population is empty, so all three have to carry the pair
            d["link_pass_reject_signatures"] = {}
            d["link_pass_reject_alone"] = {k: 0 for k in rc_names}
            d["not_bin_reject_signatures"] = {}
            d["not_bin_reject_alone"] = {k: 0 for k in rc_names}
            if mutate:
                mutate(d)
        self.mutate("pc_big42_walk_host.json", m)
        d = json.loads((self.td / "artifacts/pc_big42_walk_host.json").read_text())
        seen = []
        rc.check_walk_host(d, seen.append)
        return d, seen

    def test_colours_reasons_that_do_not_account_for_the_cause_fail(self):
        # the split is a partition of the colours cause, so a bucket count that does not add up means a record
        # was assigned twice or not at all — and the "how many could a colour section recover" number inherits it
        _, seen = self.combination_block(
            lambda d: d["colors_reject_reasons"].update({"flag_other_count": 1}))
        self.assertTrue(any("colors_reject_reasons sums to" in x for x in seen), seen)

    def test_a_schema_13_report_with_no_colours_split_fails(self):
        _, seen = self.combination_block(lambda d: d.pop("colors_reject_reasons"))
        self.assertTrue(any("no colors_reject_reasons block" in x for x in seen), seen)

    def test_a_consistent_combination_census_is_accepted(self):
        _, seen = self.combination_block()
        self.assertEqual(seen, [], seen)

    def test_a_probe_that_invents_records_beyond_its_population_fails(self):
        # the probe is only ever asked of records the header already named: one that reports having asked more
        # questions than there were per-vertex colours refusals is counting records it was not given
        _, seen = self.combination_block(lambda d: d["color_sections"].update({"probed": 5, "refused": 4}))
        self.assertTrue(any("more than the" in x and "one colour per vertex" in x for x in seen), seen)

    def test_a_probe_that_drops_an_outcome_fails(self):
        # accepted + ambiguous + refused is the whole answer to one question; a block that reports an outcome
        # it did not record is a block whose counts cannot be turned into a plan
        _, seen = self.combination_block(lambda d: d["color_sections"].update({"refused": 1}))
        self.assertTrue(any("but its outcomes sum to" in x for x in seen), seen)

    def test_a_probe_whose_places_do_not_add_up_to_its_accepted_count_fails(self):
        # the place and the width are two views of the same accepted readings, so each view has to total the
        # accepted count; this reports one accepted record and two places, which is a record counted twice
        _, seen = self.combination_block(
            lambda d: d["color_sections"]["accepted_places"].update({"tail": 2}))
        self.assertTrue(any("accepted_places sums to 2 against 1 accepted" in x for x in seen), seen)

    def test_a_located_array_the_reader_would_not_build_fails(self):
        # the probe and the colour-aware parse are two looks at the same records: located-but-unbuildable is
        # allowed as a number (it is what a shortfall *is*) but located-and-accounted-for-something-else is not
        _, seen = self.combination_block(
            lambda d: d["color_sections"].update({"recovery_shortfalls": 2}))
        self.assertTrue(any("the colour-aware parse would build" in x for x in seen), seen)

    def schema15_block(self, mutate=None):
        """The schema-14 combination fixture, re-stamped as schema 15 with the census beside it.

        The one probed record is asked six questions: the tail at 12 bytes a vertex is accepted, the four
        in-body candidates (two placements at each width) end body_out_of_bounds, and the tail at 16 leaves
        trailing bytes (it wants 48 where 36 are left). Its tail leftover is 12 per vertex, so the single width
        bucket is 12. The level and link populations were
        asked nothing, so their census is empty and must still be present.
        """
        names = ("accepted", "not_probeable", "body_out_of_bounds", "group_table_invalid", "trailing_bytes",
                 "coordinates_not_finite", "colors_out_of_range", "face_indices_out_of_range")

        def empty():
            return {"verdicts": {n: 0 for n in names}, "tail_widths": {}, "stages": {}}

        def shape(records=0, fits=None, uv=None, vertex=None, group=None, normal=None):
            return {"records": records,
                    "fits_by_width": {w: (fits or {}).get(w, 0) for w in ("0", "4", "8", "12", "16", "20", "24")},
                    "uv_buckets": {k: (uv or {}).get(k, 0) for k in ("none", "per_vertex", "other")},
                    "vertex_log2": {str(i): (vertex or {}).get(str(i), 0) for i in range(17)},
                    "group_buckets": {k: (group or {}).get(k, 0) for k in ("0", "1", "2", "3_4", "5_16", "17_256", "more")},
                    "normal_flag": {k: (normal or {}).get(k, 0) for k in ("0", "1", "other")}}

        def m(d):
            d["schema"] = 17
            # the block is built on the committed artifact, whose sweep counts 1300 records; this fixture has one
            d.pop("color_refusal_sweep", None)
            d.pop("color_refusal_headers", None)
            # the one level record is the 12-byte tint record: 3 vertices, 3 UVs, 1 group, no normals
            d["color_refusal_shape"] = shape(1, {"12": 1}, {"per_vertex": 1}, {"1": 1}, {"1": 1}, {"0": 1})
            d["not_bin_color_refusal_shape"] = shape()
            d["link_pass_color_census"] = empty()
            d["not_bin_color_census"] = empty()
            d["color_census"] = {
                "verdicts": {"accepted": 1, "not_probeable": 0, "body_out_of_bounds": 0,
                             "body_out_of_bounds": 4, "trailing_bytes": 1, "coordinates_not_finite": 0,
                             "colors_out_of_range": 0, "face_indices_out_of_range": 0},
                "tail_widths": {"12": 1},
                # the same probes, the step each one ended at: tail_12 is accepted; the in-body candidates and the
                # control reach the face table; tail_16 leaves trailing bytes at the face table
                "stages": {"before_positions_12": {"faces": 1}, "before_positions_16": {"faces": 1},
                           "before_groups_12": {"faces": 1}, "before_groups_16": {"faces": 1},
                           "tail_12": {"accepted": 1}, "tail_16": {"faces": 1},
                           "no_colour_array": {"faces": 1}}}
            if mutate:
                mutate(d)
        return self.combination_block(m)

    def test_a_consistent_census_is_accepted(self):
        _, seen = self.schema15_block()
        self.assertEqual(seen, [], seen)

    def test_a_census_whose_verdicts_do_not_total_six_per_probe_fails(self):
        # one record cannot be judged by five candidates: a count that is not six times the probed records is
        # either a candidate that went unscored or one counted twice
        _, seen = self.schema15_block(
            lambda d: d["color_census"]["verdicts"].update({"body_out_of_bounds": 3}))
        self.assertTrue(any("color_census verdicts sum to 5" in x for x in seen), seen)

    def test_a_census_whose_width_buckets_do_not_partition_the_records_fails(self):
        # the width buckets are one per record, so their total is the probed count, and a second bucket for
        # the same record is the double count a per-candidate tally would silently produce
        _, seen = self.schema15_block(
            lambda d: d["color_census"]["tail_widths"].update({"12": 2}))
        self.assertTrue(any("color_census tail_widths sum to 2" in x for x in seen), seen)

    def test_fewer_accepted_verdicts_than_accepted_records_fails(self):
        # an accepted record must have been accepted by at least one candidate, so a census that shows fewer
        # accepted verdicts than the accepted count has lost an accepted reading
        _, seen = self.schema15_block(
            lambda d: d["color_census"]["verdicts"].update({"accepted": 0, "body_out_of_bounds": 5}))
        self.assertTrue(any("counts 0 accepted verdicts" in x for x in seen), seen)

    def test_a_schema_15_report_with_no_census_block_fails(self):
        _, seen = self.schema15_block(lambda d: d.pop("color_census"))
        self.assertTrue(any("no color_census block" in x for x in seen), seen)

    def test_a_census_whose_probe_steps_do_not_total_the_probed_records_fails(self):
        # every probe ends at exactly one step, so a row that totals other than the probed count has lost or
        # doubled a probe
        _, seen = self.schema15_block(
            lambda d: d["color_census"]["stages"]["tail_12"].update({"faces": 1}))
        self.assertTrue(any("stages.tail_12 sums to 2 against 1 probed" in x for x in seen), seen)

    def test_a_group_step_that_the_verdicts_do_not_show_fails(self):
        # group_values is the only step that produces group_table_invalid; a probe counted at that step with no
        # such verdict is one of the two counters being wrong
        _, seen = self.schema15_block(
            lambda d: d["color_census"]["stages"].update({"before_groups_16": {"group_values": 1}}))
        self.assertTrue(any("probes at 'group_values'" in x for x in seen), seen)

    def test_an_accepted_step_that_the_verdicts_do_not_show_fails(self):
        _, seen = self.schema15_block(
            lambda d: d["color_census"]["verdicts"].update({"accepted": 0, "trailing_bytes": 2}))
        self.assertTrue(any("probes at 'accepted'" in x for x in seen), seen)

    def test_an_invented_step_name_fails(self):
        # the probe has a fixed set of steps; a name outside it is a step the probe never walked
        _, seen = self.schema15_block(
            lambda d: d["color_census"]["stages"]["tail_12"].update({"accepted": 0, "widths": 1}))
        self.assertTrue(any("names step 'widths'" in x for x in seen), seen)

    def test_a_shape_that_measures_other_records_than_the_probe_fails(self):
        # the shape and the probe are read from the same colour-refused records; a shape over a different count is a
        # second population wearing the first one's name
        _, seen = self.schema15_block(lambda d: d["color_refusal_shape"].update({"records": 2}))
        self.assertTrue(any("measured 2 records against 1 probed" in x for x in seen), seen)

    def test_a_shape_bucket_that_does_not_partition_the_records_fails(self):
        _, seen = self.schema15_block(lambda d: d["color_refusal_shape"]["vertex_log2"].update({"1": 2}))
        self.assertTrue(any("vertex_log2 sums to 2 against 1" in x for x in seen), seen)

    def test_a_sweep_count_above_the_measured_records_fails(self):
        def bad(d):
            d["color_refusal_sweep"] = {"group_bytes_8": {"uv_bytes_8": {"12": 2}}}
        _, seen = self.schema15_block(bad)
        self.assertTrue(any("fits 2 at width 12, more than the 1 records" in x for x in seen), seen)

    def test_the_recount_of_the_tint_record_fits_the_twelve_byte_width_at_eight_byte_entries(self):
        # the tint record: 164 bytes, 3 vertices, 3 UVs, 1 group, no normals; words 4, 7, 8, 10 and the size.
        # Other cells also fit this one record (a single record fits some cell by chance), so the cell the
        # native fixture pins is the claim here, not the whole table.
        words = [0] * 11
        words[4], words[7], words[8], words[10] = 3, 3, 1, 0
        counts = rc.recount_refusal_sweep([words + [164]])
        self.assertEqual(counts.get((8, 8, 12)), 1)
        self.assertEqual(counts.get((8, 8, 0), 0), 0)

    def test_a_recount_that_disagrees_with_the_emitted_sweep_fails(self):
        words = [0] * 11
        words[4], words[7], words[8], words[10] = 3, 3, 1, 0
        d = self.schema15_block()[0]
        d["color_refusal_headers"] = [words + [164]]
        d["color_refusal_sweep"] = {f"group_bytes_{g}": {f"uv_bytes_{u}": {str(w): 0 for w in (0, 4, 8, 12, 16, 20, 24)}
                                                       for u in (0, 4, 8, 12, 16)} for g in (0, 4, 8, 12, 16)}
        seen = []
        rc.check_walk_host(d, seen.append)
        self.assertTrue(any("group 8 uv 8 width 12 is 0, but the 1 headers recount to 1" in x for x in seen), seen)

    def test_a_schema_17_report_with_no_shape_block_fails(self):
        _, seen = self.schema15_block(lambda d: d.pop("color_refusal_shape"))
        self.assertTrue(any("no color_refusal_shape block" in x for x in seen), seen)

    def test_a_schema_16_census_with_no_stages_fails(self):
        _, seen = self.schema15_block(lambda d: d["color_census"].pop("stages"))
        self.assertTrue(any("has no stages block" in x for x in seen), seen)

    def test_a_schema_14_report_with_no_probe_block_fails(self):
        _, seen = self.combination_block(lambda d: d.pop("color_sections"))
        self.assertTrue(any("no color_sections block" in x for x in seen), seen)

    def test_a_probe_asked_beyond_the_records_it_may_ask_fails(self):
        # the probe is asked of one shape only: a record that refuses for the colour requirement and for
        # nothing else, with one colour declared per vertex. Two bounds say the same census from the other
        # side — against the reason bucket and against the alone count — because a probe wired to the wrong
        # rows would pass a single check and still be measuring a different population than the doc claims.
        _, seen = self.combination_block(lambda d: d["color_sections"].update({"probed": 2, "refused": 1}))
        self.assertTrue(any("more than the" in x and "one colour per vertex" in x for x in seen), seen)
        self.assertTrue(any("refused for the colour requirement and nothing else" in x for x in seen), seen)

    def test_signatures_that_do_not_account_for_every_refusal_fail(self):
        # the histogram is one row per refused record; a sum that is not the failure count means a record was
        # counted under two combinations or under none, and the alone numbers inherit the error
        _, seen = self.combination_block(lambda d: d["geometry_reject_signatures"].pop("96"))
        self.assertTrue(any("reject_signatures sums to" in x for x in seen), seen)

    def test_alone_counts_that_are_invented_fail(self):
        _, seen = self.combination_block(lambda d: d["geometry_reject_alone"].update({"colors": 2}))
        self.assertTrue(any("reject_alone.colors" in x for x in seen), seen)

    def test_a_schema_12_population_with_causes_but_no_combinations_fails(self):
        # a cause block without the combination block is the census quietly reverting to what it was before
        _, seen = self.combination_block(lambda d: d.pop("geometry_reject_signatures"))
        self.assertTrue(any("no reject_signatures" in x or "reject_signatures/reject_alone pair" in x
                            for x in seen), seen)

    def test_a_consistent_palette_block_is_accepted(self):
        _, seen = self.palette_block()
        self.assertEqual(seen, [], seen)

    def census_block(self, mutate=None):
        """A schema-10 walk report with a consistent cause-and-value census; the control asserts the checker
        passes it. The values block is written here rather than left at the shipped one because the shipped
        numbers describe the archive and this census describes four parse failures — a control that inherits
        real values under synthetic causes is the inconsistency the rule exists to catch."""
        def m(d):
            d["schema"] = 10
            d["geometry_reject_causes"] = {"parse_failures": 4, "rejected_geometry_records_total": 5,
                                          "causes": {k: 1 for k in ("header_too_short", "type_or_revision",
                                                                    "vertex_count", "colors", "uv_count",
                                                                    "group_count", "metadata")}}
            d["geometry_reject_values"] = {"group": {"sentinel": 1, "zero": 0, "other": 0},
                                           "metadata": {"one": 1, "other": 0},
                                           "colors": {"flag_one": 1, "other": 0}}
            if mutate:
                mutate(d)
        self.mutate("pc_big42_walk_host.json", m)
        d = json.loads((self.td / "artifacts/pc_big42_walk_host.json").read_text())
        seen = []
        rc.check_walk_host(d, seen.append)
        return d, seen

    def test_a_consistent_cause_census_is_accepted(self):
        _, seen = self.census_block()
        self.assertEqual(seen, [], seen)

    def test_causes_cannot_fire_without_a_parse_failure_behind_them(self):
        _, seen = self.census_block(lambda d: d["geometry_reject_causes"].update({"parse_failures": 0}))
        self.assertTrue(any("parse failures" in s for s in seen), seen)

    def test_a_census_with_six_buckets_is_incomplete_not_concise(self):
        _, seen = self.census_block(lambda d: d["geometry_reject_causes"]["causes"].pop("metadata"))
        self.assertTrue(any("seven" in s for s in seen), seen)

    def test_value_buckets_that_lose_members_fail(self):
        def m(d):
            d["schema"] = 10
            d["geometry_reject_causes"] = {"parse_failures": 4, "rejected_geometry_records_total": 5,
                                           "causes": {k: 2 for k in ("header_too_short", "type_or_revision",
                                                                      "vertex_count", "colors", "uv_count",
                                                                      "group_count", "metadata")}}
            d["geometry_reject_values"] = {"group": {"sentinel": 1, "zero": 0, "other": 0},
                                           "metadata": {"one": 2, "other": 0},
                                           "colors": {"flag_one": 2, "other": 0}}
        self.mutate("pc_big42_walk_host.json", m)
        d = json.loads((self.td / "artifacts/pc_big42_walk_host.json").read_text())
        seen = []
        rc.check_walk_host(d, seen.append)
        self.assertTrue(any("group buckets" in s for s in seen), seen)

    def test_a_consistent_value_census_is_accepted(self):
        def m(d):
            d["schema"] = 10
            d["geometry_reject_causes"] = {"parse_failures": 4, "rejected_geometry_records_total": 5,
                                          "causes": {k: 2 for k in ("header_too_short", "type_or_revision",
                                                                     "vertex_count", "colors", "uv_count",
                                                                     "group_count", "metadata")}}
            d["geometry_reject_values"] = {"group": {"sentinel": 1, "zero": 0, "other": 1},
                                           "metadata": {"one": 1, "other": 1},
                                           "colors": {"flag_one": 1, "other": 1}}
        self.mutate("pc_big42_walk_host.json", m)
        d = json.loads((self.td / "artifacts/pc_big42_walk_host.json").read_text())
        seen = []
        rc.check_walk_host(d, seen.append)
        self.assertEqual(seen, [], seen)

    def test_the_denominator_of_a_stage_is_the_stage(self):
        _, seen = self.census_block(
            lambda d: d["geometry_reject_causes"].update({"parse_failures": 9,
                                                          "rejected_geometry_records_total": 2}))
        self.assertTrue(any("stage" in s for s in seen), seen)

    def test_a_baseline_must_cover_every_grounded_level(self):
        _, seen = self.palette_block(
            lambda d: d["grounded_record_types"].update({"levels": d["grounded_record_types"]["levels"] - 1}))
        self.assertTrue(any("leaves levels out" in s for s in seen), seen)

    def test_palette_entries_cannot_beaveraged_over_a_population_nobody_counted(self):
        _, seen = self.palette_block(lambda d: d["palette_channels"].update({"entries": 4096}))
        self.assertTrue(any("the entry count has to follow" in s for s in seen), seen)

    def test_a_palette_sample_must_stay_a_sample_in_the_prose(self):
        _, seen = self.palette_block(lambda d: d["grounded_record_types"].pop("record_types_are_top_eight_samples"))
        self.assertTrue(any("top-eight" in s for s in seen), seen)
if __name__ == "__main__":
    unittest.main()
