#!/usr/bin/env python3
"""Do the numbers in the documentation still agree with the JSON they came from?

Everything PC-lift claims on its front page is a copy of a number inside `docs/artifacts/*.json`,
made by hand, from a run whose inputs no longer exist. Nothing in the repo noticed when the audit
changed and the prose did not — the anchoring section now carries a "these counts are pre-fix"
warning, which is the right thing for a human and useless for a machine. This closes the gap in the
direction that is cheap: it never re-runs an analysis (no image, no capstone, no unicorn). It only
checks two things that are both true *because* a measurement produced them, and
`tests/test_pc_lift_report_check.py` runs it from the ordinary test suite, so a document out of step
with its own data fails like a broken function does.

1. **Internal arithmetic of each report.** The class counts must partition `functions_seen`; the
   instruction rate must equal matching/claimed; the structural count must equal its percentage;
   `compared + skipped == tests_generated`; the fault verdict categories must partition what was compared
   (a named subdivision such as `both-faulted-different-VA` sits *inside* its parent, not beside it); the
   cross-reference with the selection must subtract exactly the functions the differential took. None of these is
   impressive until you remember the failure it is aimed at: a report whose `match_rate_pct` was a number
   when `compared` was 0 (so "100.00%" of nothing), or a histogram that silently undercounts because the
   tool kept `[:12]` buckets and nobody labelled the truncation.

2. **Coupling between prose and artifact.** Each claim is a regex over a document with the number(s) in
   capture groups, next to a function that computes the same value from the JSON. Two rules make this more
   than decoration: every regex must *match at least once* (a claim that silently stops existing in the doc
   is a failure, not a pass — that is the difference between a coupling check and a search), and every
   occurrence must agree (so an edited sentence in one section cannot disagree with the table in another).

Run it before and after touching either side:

  python3 tools/pc_lift_report_check.py            # exit 1 and print every disagreement
  python3 tools/pc_lift_report_check.py --list     # what is checked, and by which sentence
  python3 tools/pc_lift_report_check.py --preview new_report.json
                                                   # after a re-run: which sentences the documents would
                                                   # have to update, without touching them

"""
from __future__ import annotations

import argparse
import json
import re
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
ART = REPO / "docs" / "artifacts"
DOCS = {"docs": REPO / "docs" / "PC_RECOMPILATION_STATUS.md", "readme": REPO / "README.md",
        "decoding": REPO / "docs" / "PC_RESOURCE_DECODING.md"}

# keys in `classes` that are annotations, not members of the partition: a body can be "anchored" *and*
# have its entry VA differ from its first claim, so summing all four keys overcounts by exactly 73
AUDIT_ANNOTATIONS = {"entry VA != first claimed insn"}


def pct(part, whole):
    return 100.0 * part / whole if whole else None


# ---------------------------------------------------------------- invariants
def check_audit(a, fail):
    """Shape and arithmetic of a pc_lift_anchor_audit report."""
    classes = a["classes"]
    seen = a["functions_seen"]
    partition = {k: v for k, v in classes.items() if k not in AUDIT_ANNOTATIONS}
    if sum(partition.values()) != seen:
        fail(f"classes {sorted(partition)} sum to {sum(partition.values())}, not functions_seen={seen}; "
             f"the annotation keys {sorted(AUDIT_ANNOTATIONS)} are deliberately excluded")
    if "anchored" not in partition:
        fail("no `anchored` class: the docs quote it as the headline number")
    il = a["instruction_level"]
    if il["matching"] > il["claimed"]:
        fail("instruction_level.matching exceeds claimed")
    if abs(pct(il["matching"], il["claimed"]) - il["pct"]) > 0.051:
        fail(f"instruction pct {il['pct']} is not {il['matching']}/{il['claimed']} "
             f"= {pct(il['matching'], il['claimed']):.2f}")
    if abs(pct(a["structurally_anchored"], seen) - a["structurally_anchored_pct"]) > 0.051:
        fail("structurally_anchored_pct does not follow from structurally_anchored/functions_seen")
    kinds = a.get("first_mismatch_kind")
    if kinds:
        drifters = partition.get("first-insn only", 0) + partition.get("not anchored", 0)
        total = sum(kinds.values())
        if total != drifters:
            fail(f"first_mismatch_kind sums to {total} but {drifters} bodies drift (entry-matching "
                 "bodies have no first mismatch to classify)")
        hist = a.get("first_mismatch_index_hist", {})
        rest = a.get("first_mismatch_index_hist_rest")
        if rest is None and sum(hist.values()) < total:
            fail(f"first_mismatch_index_hist covers {sum(hist.values())} of {total} mismatching bodies "
                 "and the remainder is not recorded: the tool keeps the first 12 buckets, so a reader "
                 "who sums the histogram gets a number that is wrong and unlabeled "
                 "(emit first_mismatch_index_hist_rest)")
        elif rest is not None and sum(hist.values()) + rest != total:
            fail("first_mismatch_index_hist + _rest must be exactly the mismatching bodies")
    sel = a.get("against_selection")
    if sel:
        for k, v in sel["not_selected_classes"].items():
            if v != classes.get(k, 0) - sel["selected_classes"].get(k, 0):
                fail(f"against_selection: {k} {classes.get(k, 0)} minus "
                     f"{sel['selected_classes'].get(k, 0)} is not {v}")
        if sel.get("fully_anchored_not_compared") != sel["not_selected_classes"].get("anchored"):
            fail("fully_anchored_not_compared must be the anchored class minus what was selected")


def check_diff(r, fail):
    """Shape and arithmetic of a pc_lift_emu_diff report (any configuration, clean or mutant).

    The field relations are the ones the producer actually has, established by running this over all
    eleven shipped rows rather than by reading one of them. `host_results` is the number of runner results
    the driver *kept*, so it equals `compared` even in the `--no-fault-equiv` row, where 147 tests were
    generated, 16 were never compared and 131 results were used (131/131) — while `tests_generated`
    counts what was written out. Getting this backwards is how a checker starts failing on correct data,
    which is worse than not checking at all.
    """
    if r["compared"] + r["skipped"] != r["tests_generated"]:
        fail("compared + skipped != tests_generated: some test has no verdict")
    if r["host_results"] != r["compared"]:
        fail(f"host_results {r['host_results']} != compared {r['compared']}: a result was parsed from the "
             "runner and then not compared, or a comparison happened with no result behind it")
    if sum(r.get("skip_reasons", {}).values()) != r["skipped"]:
        fail("every skip has to carry a reason: the count and the reason table disagree")
    if r["compared"] == 0 and r["match_rate_pct"] is not None:
        fail(f"match_rate_pct is {r['match_rate_pct']} while nothing was compared: a rate over zero "
             "tests must be null, not a number that reads like a result")
    if r["compared"]:
        want = pct(r["compared"] - r["mismatches"], r["compared"])
        if abs(want - r["match_rate_pct"]) > 0.051:
            fail(f"match_rate_pct {r['match_rate_pct']} != (compared-mismatches)/compared = {want:.2f}")
    fv = r.get("fault_verdicts")
    if r.get("fault_comparison"):
        if not fv:
            fail("fault comparison is on but no verdicts were recorded")
        else:
            # Two shapes, both present in the shipped rows: a category that *replaces* a partition member
            # (`emu-only-fault` in the fault_hide row, so the values still sum to `compared`) and a label
            # that *subdivides* one (`both-faulted-different-VA` in the fault_move row, which sits inside
            # both-faulted and pushes a naive sum to compared+1). The driver marks a subdivision by naming
            # it after its parent, so that is the rule applied here: strip keys that extend another key's
            # name, require the rest to sum to `compared`, and require each subdivision to fit inside its
            # parent. Summing all the values instead would have called the fault_move row a bug.
            parents = {k for k in fv if not any(o != k and k.startswith(o + "-") for o in fv)}
            if sum(fv[k] for k in parents) != r["compared"]:
                fail(f"the fault_verdicts partition {sorted(parents)} sums to "
                     f"{sum(fv[k] for k in parents)}, not compared={r['compared']}: a compared test that "
                     "belongs to no verdict category is unaccounted for")
            for k in fv:
                if k in parents:
                    continue
                par = next(o for o in parents if k.startswith(o + "-"))
                if fv[k] > fv[par]:
                    fail(f"{k} ({fv[k]}) exceeds its parent category {par} ({fv[par]})")
    if "environment" in r:
        env_fail(r["environment"], fail)
    if "image_fingerprint" in r:
        fp = r["image_fingerprint"]
        if fp["agree"] is True and fp["runner_hashonly"] != fp["driver_crc32_mapped_span"]:
            fail("image_fingerprint.agree is true over two different digests")
        if fp["agree"] is None and fp["runner_hashonly"] is not None:
            fail("a runner digest is present but `agree` is null: unverifiable must mean unverifiable")


def env_fail(env, fail):
    """The environment block has to be usable for cross-machine comparison, so: no paths."""
    named = list(env.get("inputs", {})) + [str(v) for v in env.values() if isinstance(v, str)]
    for name in named:
        if "/" in name:
            fail(f"environment names something by path ({name!r}) instead of a basename: whole-report "
                 "comparison would then report a difference that is only a different temp directory")
    if not re.fullmatch(r"[0-9a-f]{16}", env.get("driver_sha256") or env.get("tool_sha256") or ""):
        fail("environment does not carry a 16-hex-digit digest of the tool that ran")


def check_portability(r, fail):
    """Shape and arithmetic of the arm64 build study, which is the report most tempting to over-read.

    The whole point of this artifact is a negative result about *compilation*, so the checks are that its
    own numbers cannot drift apart from each other: a target that reports no failures must have compiled
    every unit it was given, and "clean on every target" must be the same population as "units selected"
    whenever no target failed anything. The sentence in the document that reads "207 of 207" is then tied
    to all three, so a study that ran a different number of units cannot leave the headline behind.
    """
    sel = r["units_selected"]
    per = r["per_target"]
    if not per:
        fail("no per-target results: the study compiled nothing")
        return
    for tgt, v in per.items():
        if v["compiled"] + v["failed"] != v["units"]:
            fail(f"{tgt}: compiled {v['compiled']} + failed {v['failed']} != units {v['units']}")
        if v["units"] != sel:
            fail(f"{tgt}: saw {v['units']} units, the study selected {sel}")
        if (v["failed"] == 0) != (v["compiled"] == v["units"]):
            fail(f"{tgt}: `failed` and `compiled == units` disagree")
    any_fail = any(v["failed"] for v in per.values())
    if not any_fail and r["units_clean_on_every_target"] != sel:
        fail(f"no target failed anything, so units_clean_on_every_target ({r['units_clean_on_every_target']}) "
             f"must equal units_selected ({sel})")
    if any_fail:
        clean_only = {t: sorted(v) for t, v in r.get("units_failing_only_on", {}).items()}
        failed = {t: v["failed"] for t, v in per.items() if v["failed"]}
        if set(clean_only) != set(failed):
            fail(f"units_failing_only_on covers {sorted(clean_only)} but the targets with failures are "
                 f"{sorted(failed)}")
        for t, names in clean_only.items():
            if len(names) != per[t]["failed"]:
                fail(f"{t}: {len(names)} units named but {per[t]['failed']} failed")


def bounds_cap(link, field):
    """A per-level cap the report carries alongside the usage it bounds."""
    value = link.get(field, 0)
    return value if isinstance(value, int) and value > 0 else 0


def check_value_buckets(causes, values, label, fail):
    """`label` is the census's own prefix, so one rule reads the level pass and the actor pass alike."""
    if not values:
        return
    g, md, cl = values.get("group", {}), values.get("metadata", {}), values.get("colors", {})
    trio = (g.get("sentinel", 0), g.get("zero", 0), g.get("other", 0))
    if sum(trio) != causes.get("group_count", 0):
        fail(f"{label}group buckets {trio} sum to {sum(trio)} but {causes.get('group_count', 0)} rejections "
             "fired group_count: a bucketed census that loses members is how one reading of the "
             "header gets mistaken for the population")
    if md.get("one", 0) + md.get("other", 0) != causes.get("metadata", 0):
        fail(f"{label}metadata buckets {md} do not explain the {causes.get('metadata', 0)} metadata causes")
    if cl.get("flag_one", 0) + cl.get("other", 0) != causes.get("colors", 0):
        fail(f"{label}colors buckets {cl} do not explain the {causes.get('colors', 0)} colors causes")


def check_entries_index(e, fail):
    """The ordered FileEntry list: the map from a device's "Entry N" to a name.

    Its whole value is that the two flags per row are what the walk's gates read off the same name, so the
    rules here re-derive the flags from the names rather than trusting the emitter.
    """
    rows = e.get("entries", [])
    if e.get("schema", 1) != 1:
        fail(f"the entry index reports schema {e.get('schema')} where the writer emits 1")
    if not rows:
        fail("the entry index holds no entries, so it cannot tie any device report to a resource")
        return
    if [row.get("index") for row in rows] != list(range(len(rows))):
        fail("the entry index is not the archive's own order 0..n-1; a device quoting entry #N would read a "
             "different resource off it than the one it dumped")
    for row in rows:
        name = row.get("name", "")
        if not name:
            fail("an entry carries no name, which is the only thing in this file a human can read")
        if bool(row.get("bin")) != name.endswith(".bin"):
            fail(f"`{name}` is flagged bin={bool(row.get('bin'))} while the gate that decides it reads the "
                 "extension; the census populations are then not what their names say")
        if bool(row.get("wow")) != ("_wow" in name.lower()):
            fail(f"`{name}` is flagged wow={bool(row.get('wow'))} while the gate looks for `_wow` in the name")
        if (row.get("stage") == "skipped-not-bin") != (not row.get("bin")):
            fail(f"`{name}` is stage {row.get('stage')!r} and bin={bool(row.get('bin'))}: the walk skips by "
                 "name, so a row where the two disagree means the gate moved and the artifacts are from "
                 "different runs")


WIDTH_BYTES = (0, 4, 8, 12, 16, 20, 24)
SWEEP_BYTES = (0, 4, 8, 12, 16)


def recount_refusal_sweep(headers):
    """The sweep of the refusal shape, recounted from the header words the walk host emits for each record.

    Words 4, 7, 8 and 10 are the vertex, UV and group counts and the normal-section flag; word 11 is the byte size.
    Each record is measured the way the reader measures it: positions are three floats per vertex, twice that when
    the normal section is present, and the sweep takes a UV entry size and a group entry size from the swept lists.
    A record whose flag is above one, or whose size is under the 44 header bytes, is not measured, as in the reader.
    """
    counts = {}
    for h in headers:
        vc, uvc, gc, normal, size = h[4], h[7], h[8], h[10], h[11]
        if size < 44 or normal > 1:
            continue
        fixed = 44 + vc * 12 * (1 + normal)
        for g in SWEEP_BYTES:
            for u in SWEEP_BYTES:
                base = fixed + uvc * u + gc * g
                for w in WIDTH_BYTES:
                    spent = base + w * vc
                    if size >= spent and (size - spent) % 16 == 0:
                        counts[(g, u, w)] = counts.get((g, u, w), 0) + 1
    return counts


def check_colour_at_normals(c, fail):
    """The colour-at-normals measurement (`colour_at_normals`), over every geometry record of every `.bin` resource.

    `geometry_records_with_colour_count` is the population every cut is tried on. Each entry size's count is a
    number of those records, so none can exceed it. The 4-byte count is the claim under test, and the other sizes
    are its negative controls: they are only meaningful if the table carries all four and the 4 agrees with the
    headline field, so a table that drops a control or disagrees with its own headline is refused.
    """
    records = c.get("geometry_records_with_colour_count", 0)
    headline = c.get("accepted_after_cutting_4_bytes_per_colour", 0)
    if headline > records:
        fail(f"{headline} records accepted after the colour cut against {records} records that carry a colour "
             "count: the cut was counted on a record outside its population")
    if "accepted_by_bytes_per_colour" not in c:
        return  # a block written before the control table existed: only the headline can be checked
    table = c["accepted_by_bytes_per_colour"]
    if sorted(table) != ["12", "16", "4", "8"]:
        fail(f"the colour-cut table carries sizes {sorted(table)}, not the four sizes the control needs")
        return
    if table["4"] != headline:
        fail(f"the 4-byte cut count is {headline} in the headline and {table['4']} in its table")
    for size, count in table.items():
        if count > records:
            fail(f"{count} records accepted after a {size}-byte cut against {records} records that carry a colour "
                 "count: the cut was counted on a record outside its population")


def check_file_key_census(c, attempted, fail):
    """The FILE-key census (`cross_resource_by_file_key`), an optional block a schema-17+ walk writes.

    It covers the same refused levels as `cross_resource`, so its level count has to match, and each of its
    three answers partitions the thing it counts: a named key is a file key, ambiguous, or not one at all; a
    unique file key's holder has none, one, many or an unreadable geometry set. A partition that does not add
    up means a branch was dropped, which is the report saying the census did not see every key it asked about.
    """
    if c.get("levels_attempted") != attempted:
        fail(f"the file-key census covers {c.get('levels_attempted')} levels against {attempted} in the record-key "
             "pass: both walk the same refused bucket, so they must agree")
    named = c.get("geometry_keys_named", 0)
    split = (c.get("named_keys_not_file_keys", 0) + c.get("named_keys_ambiguous_file_keys", 0)
             + c.get("named_keys_unique_file_keys", 0))
    if split != named:
        fail(f"{named} geometry keys named against {split} classified as not-a-file-key, ambiguous or unique: "
             "a named key that no class claims")
    holders = c.get("unique_file_holder_geometry", {})
    holder_split = sum(holders.get(k, 0) for k in ("none", "one", "many", "unreadable"))
    if holder_split != c.get("named_keys_unique_file_keys", 0):
        fail(f"{c.get('named_keys_unique_file_keys', 0)} named keys resolve to one file each, but "
             f"{holder_split} holders were classified for geometry")
    if c.get("index_keys_duplicated", 0) > c.get("index_keys", 0):
        fail("more duplicated file keys than file keys")


def check_walk_host(r, fail):
    """Shape of a `tools/tmnt_pc_big42_walk_host.py` measurement over a real BIG v42 archive.

    This report is the first one whose subject is the *app's* bounds rather than the lift, so the invariants
    are about the accounting the bounds have to satisfy: every entry the archive lists lands in exactly one
    stage, no stage can contain more than the `.bin` population that reached it, the ground extracted cannot
    exceed the triangles it was drawn from, and the ceiling that decides whether an out-of-envelope block is
    accepted cannot be smaller than the envelope itself. A report that fails these did not measure what the
    app would have done, which is the only reason to run it on a runner instead of locally.
    """
    stages = r.get("stages", {})
    listed = r.get("entries_listed", 0)
    bins = r.get("bin_entries", 0)
    skipped = stages.get("skipped-not-bin", 0)
    if sum(stages.values()) != listed:
        fail(f"stages sum to {sum(stages.values())} but the archive listed {listed} entries; every entry "
             "gets exactly one row, so a difference is an entry that was counted twice or dropped")
    if bins != listed - skipped:
        fail(f"{bins} `.bin` entries + {skipped} skipped should account for all {listed} listed entries")
    if r.get("entries_with_valid_ranges", 0) > listed:
        fail("more validated data ranges than listed entries")
    totals = r.get("totals", {})
    if totals.get("ground_triangles", 0) > totals.get("triangles", 0):
        fail("the ground set is larger than the geometry it was extracted from")
    if totals.get("largest_payload_bytes", 0) > totals.get("stored_bytes", 0) and totals.get("stored_bytes", 0):
        fail("one payload exceeds the sum of all payloads")
    if len(r.get("levels", [])) > r.get("levels_total", 0):
        fail(f"{len(r.get('levels', []))} detail rows for {r.get('levels_total', 0)} levels: the detail cap "
             "is lying about the population it is a sample of")
    if sum(r.get("rejections", {}).values()) > bins:
        fail("more rejections than `.bin` entries to reject")
    kinds = r.get("stage_kinds", {})
    # The kind split only became a partition of every stage at schema 2; the schema-1 artifact a runner
    # committed before that left the skipped rows out on purpose. Judging it by the later rule would make the
    # report look wrong when it is only older, so the rule is gated and the stale shape stays readable.
    if r.get("schema", 1) >= 2:
        if set(kinds) != set(stages):
            fail(f"stage_kinds covers {sorted(kinds)} but the archive walk reported stages {sorted(stages)}: "
                 "the split is only usable if it partitions the same population the stages do")
    for stage, split in kinds.items():
        if r.get("schema", 1) < 2:
            break
        if stage in stages and split.get("wow", 0) + split.get("other", 0) != stages[stage]:
            fail(f"stage `{stage}` holds {stages[stage]} entries but its kind split sums to "
                 f"{split.get('wow', 0) + split.get('other', 0)}: the split is what separates 'a level the "
                 "reader cannot assemble' from 'not a level', so the two must not drift apart")
    for row in r.get("decode_failures", []):
        if row.get("stage") not in ("read", "decode"):
            fail(f"a `decode_failures` row has stage {row.get('stage')!r}; the section exists to name the "
                 "resources that never produced bytes, so it must not collect anything else")
    mult = r.get("key_multiplicity", {})
    if mult:
        for field in ("rows_with_duplicate_typed_keys", "rows_with_duplicate_geometry_keys",
                      "refused_levels_with_duplicate_geometry_keys"):
            if mult.get(field, 0) > bins:
                fail(f"{mult[field]} `{field}` exceeds the {bins} `.bin` resources the archive holds")
        if mult.get("rows_with_duplicate_geometry_keys", 0) > mult.get("rows_with_duplicate_typed_keys", 0):
            fail("more resources have duplicated geometry-type keys than duplicated typed keys at all: the "
                 "first is a subset of the second, so the tally is counting something else")
        refused = mult.get("refused_levels_with_duplicate_geometry_keys", 0)
        geometry_wow = kinds.get("geometry", {}).get("wow", 0) if kinds else 0
        if geometry_wow and refused > geometry_wow:
            fail(f"{refused} refused `_wow` levels with duplicate geometry keys against {geometry_wow} refused "
                 "`_wow` entries")
    link = r.get("cross_resource", {})
    # The pass that answers "does reading the rest of the archive recover the refused levels?". Its numbers are
    # only meaningful against the buckets they were drawn from and the caps the resolver carries, so both sides
    # are checked here: a run that measured nothing and a run that broke its own budget look the same apart.
    if link and r.get("schema", 1) >= 4:
        attempted = link.get("levels_attempted", 0)
        # A link whose key names only non-geometry records is not asked of the resolver's geometry path: it is
        # skipped and counted, so it is part of what the pass reached.
        resolved = (link.get("records_resolved", 0) + link.get("records_refused", 0) +
                    link.get("non_geometry_links_skipped", 0))
        if resolved < attempted:
            fail(f"{attempted} refused levels were re-walked against the archive's key map but only {resolved} "
                 "links were asked of the resolver: a level in that bucket has an unresolved link by "
                 "definition, so the pass is not reaching the resolver")
        if link.get("that_type_held_under_another_key", 0) > link.get("unique_holder_without_that_record_type", 0):
            fail(f"{link.get('that_type_held_under_another_key', 0)} links whose type is present in the holding "
                 "resource under another key, against "
                 f"{link.get('unique_holder_without_that_record_type', 0)} resources held the key without that "
                 "record type: the first is a subset of the second")
        explained = (link.get("keys_ambiguous", 0) + link.get("unique_holder_without_that_record_type", 0) +
                     link.get("refusals_from_cache", 0) + link.get("empty_records", 0))
        # Schema 5 is where the refusal classes add up to the refused count. The schema-4 artifact says 476
        # refused against 348 classified and is not wrong about the archive — the tool of that tree had no
        # counter for repeats of a refusal or for an empty record, so it could not close the sum.
        if r.get("schema", 1) >= 5 and link.get("records_refused", 0) != explained:
            fail(f"{link['records_refused']} refused links against {explained} classified refusals (several "
                 "holders, wrong type in the one holder, cached refusal, empty record): a refused link that no "
                 "class claims is the report saying the resolver failed without knowing why")
        accounted = (link.get("records_resolved", 0) + link.get("keys_ambiguous", 0) +
                     link.get("unique_holder_without_that_record_type", 0) +
                     link.get("non_geometry_links_skipped", 0))
        if link.get("levels_attempted", 0) and accounted < link["levels_attempted"]:
            fail(f"{link['levels_attempted']} levels were re-walked but only {accounted} links are accounted "
                 "for by resolved, ambiguous-or-missing-record and wrong-type refusals: every level in that "
                 "bucket has at least one link that went somewhere, so a shortfall means a refusal class was "
                 "dropped")
        candidates = link.get("levels_recoverable_by_file_link_rule", 0)
        if r.get("schema", 1) >= 5:
            if candidates > link.get("levels_attempted", 0) - link.get("levels_assembled", 0):
                fail(f"{candidates} levels are called recoverable by a file-link rule out of "
                     f"{link.get('levels_attempted', 0)} attempted, of which "
                     f"{link.get('levels_assembled', 0)} already assembled: a candidate has to be a level the "
                     "current rule refused, or the counter is counting something else")
            if candidates > link.get("that_type_held_under_another_key", 0):
                fail(f"{candidates} candidate levels need at least one link each whose holder keeps that "
                     f"record type under another key, but only "
                     f"{link.get('that_type_held_under_another_key', 0)} links are of that shape")
        if link.get("levels_grounded", 0) > link.get("levels_assembled", 0):
            fail(f"{link['levels_grounded']} levels grounded through the resolver against "
                 f"{link.get('levels_assembled', 0)} that assembled: a ground set needs geometry first")
        if link.get("key_map_refused_resources", 0) > bins:
            fail(f"the record-key scan refused {link['key_map_refused_resources']} resources for an archive "
                 f"with {bins} `.bin` entries")
        if link.get("cap_refusals", 0):
            fail(f"the resolver refused {link['cap_refusals']} link(s) for a per-level budget rather than for "
                 "the key: one of the caps in tmnt_pc_cross_resource_linker.h is below what this archive "
                 "contains, and a level is being lost to a number nobody retuned")
        if link.get("key_map_ambiguous_keys", 0) > link.get("key_map_keys", 0):
            fail("the key map reports more ambiguous keys than keys")
        if "cross_resource_by_file_key" in r:
            check_file_key_census(r["cross_resource_by_file_key"], attempted, fail)
        if "colour_at_normals" in r:
            check_colour_at_normals(r["colour_at_normals"], fail)
        link_bounds = r.get("bounds", {})
        for field, cap, unit in (
            ("external_resources_read", bounds_cap(link_bounds, "cross_resource_max_resources_per_level"),
             "resources per level"),
            ("external_decoded_bytes", bounds_cap(link_bounds, "cross_resource_max_decoded_bytes_per_level"),
             "decoded bytes per level"),
        ):
            if cap and link.get(field, 0) > attempted * cap:
                fail(f"the resolver spent {link[field]} {unit} across {attempted} level(s), above the "
                     f"{cap} per level the app allows: the report and the code no longer describe one budget")
        geom_absent = r.get("refusal_shapes", {}).get(
            "level: version-13 GAOs whose geometry key has no single geometry record here", 0)
        if geom_absent and attempted > geom_absent:
            fail(f"{attempted} levels were retried through the resolver against {geom_absent} levels refused "
                 "for an absent geometry key: the retry set must be a subset of the bucket that motivated it")
    shapes = r.get("refusal_shapes", {})
    # Schema 2 emitted `refusal_shapes` from diagnostics the scene reader zeroed on every refusal, so every
    # bucket in that report said "no FileEntry chain" whatever the bytes were. Classifying those numbers as
    # wrong about the archive would be as misleading as ignoring them; they are simply from before the fix.
    if shapes and r.get("schema", 1) >= 3:
        level_shapes = sum(c for k, c in shapes.items() if k.startswith("level: "))
        other_shapes = sum(c for k, c in shapes.items() if k.startswith("not a level: "))
        if level_shapes + other_shapes > bins:
            fail(f"{level_shapes + other_shapes} named refusal shapes for {bins} `.bin` entries: a shape is "
                 "assigned per row, so more shapes than rows means one row was counted twice")
        geometry_wow = kinds.get("geometry", {}).get("wow", 0) if kinds else 0
        if geometry_wow and level_shapes > geometry_wow:
            fail(f"{level_shapes} `_wow` refusal shapes against {geometry_wow} refused `_wow` entries; the "
                 "shape histogram and the stage split describe the same rows and must not disagree")
    bounds = r.get("bounds", {})
    totals = r.get("totals", {})
    # The point of walking the archive is that a cap has to be *seen* to cover it. These are the relations
    # that say so, and they fail if a number is retuned in only one of the two places.
    if bounds and totals:
        if bounds.get("decoder_chunk_bytes", 0) > bounds.get("decoder_max_stored_bytes", 0):
            fail("the observed-block envelope is larger than the per-resource stored budget, which no "
                 "resource can satisfy")
        if totals.get("largest_block_count", 0) > bounds.get("decoder_max_chunks", 0):
            fail(f"a resource needed {totals['largest_block_count']} blocks against a "
                 f"{bounds.get('decoder_max_chunks')} block limit")
        if bounds.get("decoder_has_block_size_ceiling"):
            fail("the decoder grew an absolute per-block bound again; totals.largest_block_bytes is the "
                 "measurement a new bound would have to be derived from, not a number to invent")
        if totals.get("levels_over_vertex_cap", 0) or totals.get("levels_over_instance_cap", 0):
            fail(f"{totals.get('levels_over_vertex_cap', 0)} level(s) over the expanded-vertex cap and "
                 f"{totals.get('levels_over_instance_cap', 0)} over the instance cap: the caps in "
                 "tmnt_pc_scene_reader.h are below what this archive contains, so a real level is refused "
                 "for a number nobody retuned")
        if totals.get("largest_level_triangles", 0) * 3 > bounds.get("scene_max_expanded_vertices", 0):
            fail(f"the largest level needs {totals['largest_level_triangles'] * 3} vertices against a "
                 f"{bounds.get('scene_max_expanded_vertices')} cap")
        ground = r.get("ground", {})
        if (ground.get("budget_truncated_levels", 0) == 0 and
                totals.get("largest_ground_triangles", 0) > bounds.get("ground_max_triangles", 0)):
            fail("no level reports truncation, yet the biggest ground set is above the budget: one of the two "
                 "numbers is wrong, and the budget is where a player's floor gets cut off")
    naming = r.get("geometry_naming", {})
    if naming:
        if naming.get("levels_with_unnamed_geometry_records", 0) > naming.get("levels_refused", 0):
            fail(f"{naming.get('levels_with_unnamed_geometry_records')} refused levels are said to hold "
                 f"unnamed geometry against only {naming.get('levels_refused')} refused levels: the naming "
                 "count is a subset of the refusals, never a population of its own")
        if naming.get("refused_levels_geometry_records_named", 0) > naming.get("refused_levels_geometry_records_here", 0):
            fail("the refused levels name more geometry records than they hold")
        if naming.get("levels_refused", 0) > r.get("wow_named_entries", 0):
            fail(f"{naming.get('levels_refused')} refused levels against {r.get('wow_named_entries')} "
                 "`_wow` entries in the archive")
        # The whole point of the counter: it has to be able to say zero, and a report that says every refused
        # level holds unnamed geometry describes a format nobody would ship links in.
        if naming.get("levels_refused", 0) and \
                naming.get("levels_with_unnamed_geometry_records", 0) == naming.get("levels_refused", 0) and \
                naming.get("refused_levels_geometry_records_named", 1) == 0:
            fail("every refused level holds geometry no GAO names and none of it is named: that is a reader "
                 "that never reads its own links, not a format finding")
    # The record-type histograms for the refused levels exist so "those resources are not level geometry" can
    # be said about records rather than about file names. Each rule keeps a bucket from being quoted without
    # the population it was summed over — and the empty buckets are the finding, so they must be present.
    refused_root = r.get("refused_record_types", {})
    refused = refused_root.get("shapes", {})
    if refused and naming:
        if not refused_root.get("record_types_are_top_eight_samples"):
            fail("`record_types` is a top-eight sample per resource and the report no longer says so: an "
                 "unlabelled truncated histogram is how a census gets invented from a sample")
        shapes_levels = sum(v.get("levels", 0) for v in refused.values())
        if shapes_levels != naming.get("levels_refused", 0):
            fail(f"refused_record_types covers {shapes_levels} levels but geometry_naming counts "
                 f"{naming.get('levels_refused')} refused levels: a bucket is missing, and the missing ones "
                 "are exactly the buckets whose resources hold no records at all")
        for shape, detail in refused.items():
            if detail.get("levels", 0) < 1:
                fail(f"`{shape}` is listed with {detail.get('levels')} levels")
            if detail.get("gao_records_version13", 0) > detail.get("gao_records", 0):
                fail(f"`{shape}` reports more version-13 GAO records than GAO records")
    # Schema 9: the reject-cause census. Each row carries its per-cause counts and the parse-failure count
    # they belong to; the report aggregates both over the same rows. The rule is what keeps the census from
    # becoming decoration: causes fire only for parse-stage rejections, so they cannot exceed
    # 7 per parse failure, and parse failures cannot exceed the rejections they are a part of.
    census = r.get("geometry_reject_causes")
    if census:
        causes = census.get("causes", {})
        if len(causes) != 7:
            fail(f"geometry_reject_causes lists {len(causes)} causes; the reader has seven, and an empty or "
                 "partial bucket list is how a census hides the class that should have been printed")
        pf = census.get("parse_failures", 0)
        if not (0 <= sum(causes.values()) <= 7 * pf):
            fail(f"{sum(causes.values())} cause counts against {pf} parse failures: each failure sets one to "
                 "seven bits, nothing more")
        if pf > census.get("rejected_geometry_records_total", 0):
            fail("parse failures exceed the rejections they are a stage of")
        check_value_buckets(causes, r.get("geometry_reject_values"), "", fail)
    # The census over the resources the name gate keeps from the level pass (schema 11). It exists because the
    # paragraph above was nearly closed by a reading of a population that never contained the actor resources,
    # so its arithmetic is checked with the same rules and its coverage is checked against the gate's own
    # count: a probed population smaller than the skipped one is the blind spot coming back.
    if r.get("schema", 1) >= 11:
        nb = r.get("not_bin_census")
        nb_causes = r.get("not_bin_reject_causes")
        if not nb:
            fail("schema 11 promises a census over the resources the `.bin` gate skips and the report carries "
                 "no not_bin_census: the whole reason the block exists is that the level census cannot speak "
                 "for them")
        else:
            skipped = r.get("stages", {}).get("skipped-not-bin", 0)
            if nb.get("probed", -1) != skipped:
                fail(f"{nb.get('probed')} of {skipped} skipped resources were probed: a census with an "
                     "unexplained remainder is how a blind spot reads as a result")
            if nb.get("parsed", 0) > nb.get("probed", 0):
                fail("the not-.bin census parsed more resources than it probed")
            if nb.get("geometry_records_named", 0) > nb.get("geometry_records", 0):
                fail("the skipped resources name more geometry records than they hold")
            if not nb_causes:
                fail("no not_bin_reject_causes block beside a not_bin_census")
            else:
                causes = nb_causes.get("causes", {})
                if len(causes) != 7:
                    fail(f"not_bin_reject_causes lists {len(causes)} causes where the reader has seven")
                pf = nb_causes.get("parse_failures", 0)
                if not (0 <= sum(causes.values()) <= 7 * pf):
                    fail(f"{sum(causes.values())} not-.bin cause counts against {pf} parse failures")
                check_value_buckets(causes, r.get("not_bin_reject_values"), "not_bin ", fail)
    # The combination census (schema 12): every refused record contributes exactly one mask, the single-bit
    # counts have to be recomputable from the masks, and no single-bit count may exceed the cause it names.
    # Without these three the `alone` numbers could be written by hand from the cause counts, which is exactly
    # the substitution that makes a census look like a plan.
    alone_names = ("header_too_short", "type_or_revision", "vertex_count", "colors", "uv_count",
                   "group_count", "metadata")
    reason_key = {"geometry_": "colors_reject_reasons", "link_pass_": "link_pass_colors_reasons",
                  "not_bin_": "not_bin_colors_reasons"}
    section_key = {"geometry_": "color_sections", "link_pass_": "link_pass_color_sections",
                   "not_bin_": "not_bin_color_sections"}
    census_key = {"geometry_": "color_census", "link_pass_": "link_pass_color_census",
                  "not_bin_": "not_bin_color_census"}
    for section, prefix, label in (("geometry_reject_causes", "geometry_", "the level "),
                                   ("link_pass_reject_causes", "link_pass_", "the link pass's "),
                                   ("not_bin_reject_causes", "not_bin_", "the skipped resources' ")):
        block = r.get(section)
        if not block or r.get("schema", 1) < 12:
            continue
        sigs = r.get(prefix + "reject_signatures")
        alone = r.get(prefix + "reject_alone")
        if sigs is None or alone is None:
            fail(f"schema 12 reports the cause *combinations* and {label}population has no "
                 "reject_signatures/reject_alone pair")
            continue
        if sum(sigs.values()) != block.get("parse_failures", 0):
            fail(f"{prefix}reject_signatures sums to {sum(sigs.values())} against "
                 f"{block.get('parse_failures', 0)} parse failures: each refused record belongs to exactly one "
                 "combination, so a difference is a record counted twice or dropped")
        singles = sum(v for k, v in sigs.items() if int(k) and (int(k) & (int(k) - 1)) == 0)
        if sum(alone.values()) != singles:
            fail(f"{prefix}reject_alone sums to {sum(alone.values())} but the histogram has {singles} "
                 "single-cause records: two views of one population have to be one number")
        for i, nm in enumerate(alone_names):
            want = sigs.get(str(1 << i), 0)
            if alone.get(nm, -1) != want:
                fail(f"{prefix}reject_alone.{nm} = {alone.get(nm)} while the signature histogram holds "
                     f"{want} records whose only cause is {nm}")
            if alone.get(nm, 0) > block.get("causes", {}).get(nm, 0):
                fail(f"{prefix}reject_alone.{nm} exceeds the {nm} cause count it is a subset of")
        # The colours split (schema 13): the two halves of that one requirement have to account for exactly the
        # records the cause counts, or "parsing a colour section would open N records" is a guess dressed as a
        # measurement.
        if r.get("schema", 1) >= 13:
            reasons = r.get(reason_key[prefix])
            if reasons is None:
                fail(f"schema 13 splits the colours requirement and {label}population has no "
                     "colors_reject_reasons block")
            elif sum(reasons.values()) != block.get("causes", {}).get("colors", 0):
                fail(f"{reason_key[prefix]} sums to {sum(reasons.values())} against "
                     f"{block.get('causes', {}).get('colors', 0)} colours causes: every record that fired that "
                     "cause is in exactly one of the four reasons")
            # The colour-array probe (schema 14). It is asked of records that refuse for the colour
            # requirement alone and declare one entry per vertex, so its three outcomes have to partition
            # what it was asked, its accepted readings have to be counted in both of the two views of those
            # readings, and it can never exceed the population it was drawn from. Without the last of
            # these, a probe wired to the wrong records would still print a self-consistent block.
            if r.get("schema", 1) >= 14:
                sections = r.get(section_key[prefix])
                if sections is None:
                    fail(f"schema 14 probes the colour array and {label}population has no "
                         f"{section_key[prefix]} block")
                    continue
                outcomes = (sections.get("accepted", 0) + sections.get("ambiguous", 0) +
                            sections.get("refused", 0))
                if sections.get("probed", -1) != outcomes:
                    fail(f"{section_key[prefix]} probed {sections.get('probed')} but its outcomes sum to "
                         f"{outcomes}: accepted, ambiguous and refused are the whole answer, not a sample")
                for view, want in (("accepted_places", sections.get("accepted", 0)),
                                   ("accepted_widths", sections.get("accepted", 0))):
                    got = sum(sections.get(view, {}).values())
                    if got != want:
                        fail(f"{section_key[prefix]}{view} sums to {got} against {want} accepted records: the "
                             "place and the width are two views of the same accepted readings")
                recovered = sections.get("would_parse", 0) + sections.get("recovery_shortfalls", 0)
                if recovered != sections.get("accepted", 0):
                    fail(f"{section_key[prefix]} reports {sections.get('accepted', 0)} located arrays but "
                         f"the colour-aware parse would build {recovered} meshes from them: every record the "
                         "probe confirmed is either recoverable or a shortfall, and the shortfall is the number "
                         "that says the reader's own walk disagrees with the probe")
                probed = sections.get("probed", 0)
                if reasons is not None and probed > reasons.get("flag_one_colour_per_vertex", 0):
                    fail(f"{section_key[prefix]} probed {probed} records, more than the "
                         f"{reasons.get('flag_one_colour_per_vertex', 0)} in {reason_key[prefix]} that declare "
                         "one colour per vertex: the probe is only asked of those")
                # The census (schema 15) is the same six probes counted instead of decided. Every refused record
                # gets six verdicts and exactly one width bucket, so the verdicts total six times the probed count
                # and the buckets total the probed count. An ambiguous record accepts at least twice, so accepted
                # verdicts can exceed the accepted records but never fall short of them.
                if r.get("schema", 1) >= 15:
                    census = r.get(census_key[prefix])
                    if census is None:
                        fail(f"schema 15 counts the colour probe and {label}population has no "
                             f"{census_key[prefix]} block")
                    else:
                        verdicts = census.get("verdicts", {})
                        total = sum(verdicts.values())
                        if total != 6 * probed:
                            fail(f"{census_key[prefix]} verdicts sum to {total} against six per probed record "
                                 f"({6 * probed}): every candidate reading gets exactly one verdict")
                        widths = sum(census.get("tail_widths", {}).values())
                        if widths != probed:
                            fail(f"{census_key[prefix]} tail_widths sum to {widths} against {probed} probed "
                                 "records: each record lands in exactly one width bucket")
                        acc = sections.get("accepted", 0)
                        amb = sections.get("ambiguous", 0)
                        if verdicts.get("accepted", 0) < acc + 2 * amb:
                            fail(f"{census_key[prefix]} counts {verdicts.get('accepted', 0)} accepted verdicts, "
                                 f"fewer than the {acc} accepted records plus two for each of {amb} ambiguous "
                                 "records")
                # The stage census (schema 16): each candidate row records the last step its probe entered, so
                # every row must total the probed count, and the steps that only one verdict can come from must
                # agree with that verdict across the six colour rows. The no-array control is a row of its own and
                # is not a colour candidate, so it is held to the probed count only.
                if r.get("schema", 1) >= 16 and census_key[prefix] in r and "stages" not in r[census_key[prefix]]:
                    fail(f"schema 16 reports the stage of every probe and {census_key[prefix]} has no stages block")
                elif r.get("schema", 1) >= 16 and census is not None and "stages" in census:
                    stages = census["stages"]
                    rows = ("before_positions_12", "before_positions_16", "before_groups_12", "before_groups_16",
                            "tail_12", "tail_16", "no_colour_array")
                    names = ("flag", "colour_before_positions", "positions", "normals", "uvs",
                             "colour_before_groups", "group_table", "group_values", "faces", "components",
                             "indices", "accepted")
                    for row in stages:
                        if row not in rows:
                            fail(f"{census_key[prefix]} stages names row {row!r}, which the probe does not run")
                    totals = {}
                    for row in rows:
                        cell = stages.get(row, {})
                        for name in cell:
                            if name not in names:
                                fail(f"{census_key[prefix]} stages.{row} names step {name!r}, which the probe does not have")
                            totals[(row, name)] = cell[name]
                        got = sum(cell.values())
                        if got != probed:
                            fail(f"{census_key[prefix]} stages.{row} sums to {got} against {probed} probed records: "
                                 "every probe ends at exactly one step")
                    colour = [row for row in rows[:6]]
                    def col(name):
                        return sum(stages.get(row, {}).get(name, 0) for row in colour)
                    verdicts = census.get("verdicts", {})
                    for step, verdict_names, label in (
                            ("accepted", ("accepted",), "accepted verdicts"),
                            ("group_values", ("group_table_invalid",), "group_table_invalid verdicts"),
                            ("components", ("coordinates_not_finite", "colors_out_of_range"),
                             "coordinate and colour verdicts"),
                            ("indices", ("face_indices_out_of_range",), "face_indices_out_of_range verdicts")):
                        want = sum(verdicts.get(v, 0) for v in verdict_names)
                        if col(step) != want:
                            fail(f"{census_key[prefix]} stages put {col(step)} probes at {step!r}, against {want} "
                                 f"{label}: the step a probe ends at and the verdict it gets are one fact, counted twice")
                # The refusal shape (schema 17): the same colour-refused records, read without the group table. Each
                # record lands in exactly one bucket of each axis, the records are the probed records, and no width
                # can fit more records than there are.
                shape_key = {"geometry_": "color_refusal_shape", "not_bin_": "not_bin_color_refusal_shape"}.get(prefix)
                if r.get("schema", 1) >= 17 and shape_key is not None:
                    shape = r.get(shape_key)
                    if shape is None:
                        fail(f"schema 17 measures the refusal shape and {label}population has no {shape_key} block")
                    else:
                        n = shape.get("records", -1)
                        if n != probed:
                            fail(f"{shape_key} measured {n} records against {probed} probed: the shape is read "
                                 "from the same records the probe is asked of")
                        for axis in ("uv_buckets", "vertex_log2", "group_buckets", "normal_flag"):
                            got = sum(shape.get(axis, {}).values())
                            if got != n:
                                fail(f"{shape_key}.{axis} sums to {got} against {n} records: each record is in "
                                     "exactly one bucket on that axis")
                        for width, fits in shape.get("fits_by_width", {}).items():
                            if fits > n:
                                fail(f"{shape_key} fits {fits} records at width {width}, more than the {n} measured")
                # The sweep over group and UV entry sizes (schema 17, geometry population): each count is a number of the
                # same records, so none can exceed the records measured.
                sweep = r.get("color_refusal_sweep") if prefix == "geometry_" else None
                headers = r.get("color_refusal_headers") if prefix == "geometry_" else None
                if headers is not None:
                    records = r.get("color_refusal_shape", {}).get("records", -1)
                    if len(headers) > records:
                        fail(f"color_refusal_headers lists {len(headers)} records against {records} measured")
                    if sweep is None:
                        fail("color_refusal_headers is present without the sweep it is recounted against")
                    else:
                        recount = recount_refusal_sweep(headers)
                        for g in SWEEP_BYTES:
                            for u in SWEEP_BYTES:
                                for w in WIDTH_BYTES:
                                    got = sweep.get(f"group_bytes_{g}", {}).get(f"uv_bytes_{u}", {}).get(str(w))
                                    want = recount.get((g, u, w), 0)
                                    if got != want:
                                        fail(f"color_refusal_sweep group {g} uv {u} width {w} is {got}, but the "
                                             f"{len(headers)} headers recount to {want}")
                if sweep is not None and r.get("color_refusal_shape"):
                    n = r["color_refusal_shape"].get("records", -1)
                    for group_key, uvs in sweep.items():
                        for uv_key, widths in uvs.items():
                            for width, fits in widths.items():
                                if fits > n:
                                    fail(f"color_refusal_sweep {group_key}/{uv_key} fits {fits} at width {width}, "
                                         f"more than the {n} records measured")
                alone = r.get(prefix + "reject_alone")
                if alone is not None and probed > alone.get("colors", 0):
                    fail(f"{section_key[prefix]} probed {probed} records, more than the {alone.get('colors', 0)} "
                         "that refused for the colour requirement and nothing else")
    # The grounded baseline and the palette measurement, both added so the refused-population finding has
    # something to be compared against and the texture claim has bytes behind it.
    grounded = r.get("grounded_record_types", {})
    if grounded:
        if not grounded.get("record_types_are_top_eight_samples"):
            fail("grounded `record_types` is a top-eight sample per resource and the report no longer says so")
        ground = r.get("stages", {}).get("ground", 0)
        if grounded.get("levels", 0) != ground:
            fail(f"grounded_record_types covers {grounded.get('levels')} levels but the walk grounded {ground}: "
                 "a baseline that leaves levels out is a sample being quoted as the comparison")
    pal = r.get("palette_channels", {})
    if pal:
        populated = pal.get("candidates_fully_populated", 0)
        if populated > pal.get("candidates_retained", 0):
            fail("more fully populated palettes than retained candidates")
        if pal.get("entries", 0) != populated * 256:
            fail(f"{pal.get('entries')} palette entries measured against {populated} populated candidates: "
                 "the entry count has to follow the candidates it was read from, or the per-channel means are "
                 "averaged over a population nobody counted")
        if sum(pal.get("only_constant_channel_at", []) or []) > populated:
            fail("`only_constant_channel_at` counts more textures than there are populated palettes to measure")
    sha = r.get("source_sha256")
    if sha and (len(sha) != 64 or any(c not in "0123456789abcdef" for c in sha)):
        fail(f"source_sha256 is not a lowercase sha256 hex digest ({sha[:12]}…); the report must name the "
             "bytes it measured or say nothing")


def check_levels_manifest(m, fail):
    # Each refused or grounded row carries the cause census it measured. A row may have lost `rows - k`
    # records to other stages, so the invariant per row is: causes between one and seven per parse failure,
    # none without one, and parse failures never exceeding the row's total rejections.
    for section in ("levels", "refused"):
        for row in m.get(section, []):
            causes = row.get("geometry_reject_causes")
            if causes is None:
                continue
            if len(causes) != 7:
                fail(f"row {row.get('name')}: {len(causes)} cause counts, not seven")
                continue
            pf = row.get("geometry_parse_failures", 0)
            if not (0 <= sum(causes) <= 7 * pf):
                fail(f"row {row.get('name')}: {sum(causes)} causes against {pf} parse failures")
            if pf > row.get("rejected_geometry_records", 0):
                fail(f"row {row.get('name')}: {pf} parse failures exceed the {row.get('rejected_geometry_records', 0)} "
                     "rejections they are a stage of")
    """Shape of the level manifest the app's picker is generated from.

    The same walk writes the manifest and the report, so the manifest can only be wrong by disagreeing with
    itself: a count that does not match its own array, one archive index listed twice, a level listed as both
    grounded and refused, or a refused row whose naming numbers are impossible. Every one of those puts a
    level in the app's list that the decoder refuses, which is the exact class of claim this checker exists to
    make expensive.
    """
    levels, refused = m.get("levels", []), m.get("refused", [])
    if len(levels) != m.get("levels_grounded", -1):
        fail(f"{len(levels)} grounded rows against a count of {m.get('levels_grounded')}: the count is what a "
             "reader quotes, so it has to be the rows")
    if len(refused) != m.get("levels_refused", -1):
        fail(f"{len(refused)} refused rows against a count of {m.get('levels_refused')}")
    indexes = [row.get("index") for row in levels + refused]
    if len(set(indexes)) != len(indexes):
        fail("an archive index appears twice in the manifest; the picker would offer one level as two")
    for row in levels + refused:
        name = str(row.get("name", ""))
        if "_wow" not in name or not name.endswith(".bin"):
            fail(f"`{name}` is in the level manifest without being a `_wow` `.bin` resource")
    for row in levels:
        if row.get("triangles", 0) <= 0:
            fail(f"`{row.get('name')}` is advertised as grounded with {row.get('triangles')} triangles")
        if row.get("index") is None:
            fail("a grounded level with no archive index cannot be loaded by anything")
    for row in refused:
        if row.get("stage") == "ground":
            fail(f"`{row.get('name')}` is listed as refused and as grounded")
        if row.get("geometry_records_named_here", 0) > row.get("geometry_records_here", 0):
            fail(f"`{row.get('name')}` names more geometry records than it holds")
    if m.get("archive_bytes", 0) <= 0:
        fail("the manifest does not say which archive it describes, so no device can tell whether it applies")


def check_ponderation_probe(p, fail):
    """The skinning census of PC geometry records (tools/tmnt_pc_big42_ponderation_probe.cpp).

    The counts must add up, and the layout the probe reads must hold on every flagged record: every weight
    names a vertex of its record, every vertex carries at least one influence, and the weights of a vertex sum
    to one within a percent. A violation is a failure of the layout claim, not a number to be quoted.
    """
    flagged = p.get("flagged_records", 0)
    if p.get("flagged_parsed", 0) + p.get("flagged_refused", 0) != flagged:
        fail("flagged_parsed + flagged_refused must equal flagged_records")
    if p.get("flagged_reader_accepted", 0) + p.get("flagged_reader_refused", 0) != flagged:
        fail("the reader's accept and refuse counts must add up to flagged_records")
    if p.get("flagged_resources", 0) > flagged:
        fail("flagged_resources cannot exceed flagged_records")
    if "reader_refusals" in p:
        reasons = sum(int(v) for v in p.get("reader_refusals", {}).values())
        if reasons != p.get("flagged_reader_refused", 0):
            fail("reader_refusals must add up to flagged_reader_refused")
    if "layout_fit" in p:
        if sum(int(v) for v in p.get("layout_fit", {}).values()) != flagged:
            fail("layout_fit must count every flagged record once")
    if "tail_fit" in p:
        if sum(int(v) for v in p.get("tail_fit", {}).values()) != flagged:
            fail("tail_fit must count every flagged record once")
    if "point_stats" in p:
        stats = p.get("point_stats", {})
        for verdict in ("accepted", "refused"):
            points = int(stats.get(verdict + ".points", 0))
            if int(stats.get(verdict + ".position_matched", 0)) > points:
                fail("point_stats: position_matched cannot exceed points")
    if "reader_refused_headers" in p:
        rows = p.get("reader_refused_headers", [])
        if len(rows) > p.get("flagged_reader_refused", 0):
            fail("reader_refused_headers cannot list more records than flagged_reader_refused")
        for row in rows:
            if int(row.get("colour_flag", 0)) == 0 or int(row.get("colours", 0)) >= int(row.get("vertices", 0)):
                fail("a refused header must have a colour flag and fewer colours than vertices, which is the reader's rule")
    vertices = p.get("vertices", 0)
    histogram = sum(int(v) for v in p.get("influences_per_vertex", {}).values())
    if histogram + p.get("vertices_without_influence", 0) != vertices:
        fail("influences_per_vertex plus vertices_without_influence must equal vertices")
    if p.get("sum_within_1pct_of_1", 0) + p.get("sum_outside_1pct", 0) != histogram:
        fail("the two weight-sum buckets must add up to the vertices that have an influence")
    if p.get("flagged_parsed", 0) == flagged and flagged > 0:
        if p.get("weight_index_out_of_range", 0) != 0:
            fail("a weight names a vertex outside its record, so the layout claim does not hold")
        if p.get("weight_non_finite", 0) or p.get("weight_negative", 0):
            fail("a weight is non-finite or negative, so the layout claim does not hold")
        if p.get("vertices_without_influence", 0):
            fail("a vertex has no influence, so the skinning would leave it unbound")
        if p.get("lists", 0) and p.get("bone_min", 0) < 0:
            fail("a bone index is negative, which no skeleton can hold")


def check_action_probe(p, fail):
    """The PS2 ActionKit reader run over the PC records (tools/tmnt_pc_big42_action_probe.cpp).

    Every candidate is either accepted or rejected, every rejection has a reason, and an accepted kit's counts
    cannot be negative or exceed what the reader reports per kit. The numbers are a claim about the reader's
    reach on the archive, so the checker holds them to their own arithmetic and nothing more.
    """
    candidates = p.get("candidates", 0)
    if p.get("accepted", 0) + p.get("rejected", 0) != candidates:
        fail("accepted + rejected must equal candidates")
    if sum(int(v) for v in p.get("reject_reasons", {}).values()) != p.get("rejected", 0):
        fail("the reject reasons must add up to the rejected count")
    if p.get("resources_decoded", 0) > p.get("entries_listed", 0):
        fail("more resources decoded than index entries listed")
    if p.get("accepted", 0) == 0 and (p.get("clips", 0) or p.get("tracks", 0) or p.get("keys", 0)):
        fail("clips, tracks or keys reported without an accepted kit")
    if p.get("accepted_resources", 0) > p.get("accepted", 0):
        fail("accepted_resources cannot exceed accepted kits")
    # The structural ACT_Action census: every act-shaped record is exact or longer, every reference is counted once,
    # the per-item-count histogram adds up, and every structural kit is either accepted or rejected.
    shaped = p.get("act_shaped", 0)
    if p.get("act_shaped_exact", 0) + p.get("act_shaped_longer", 0) != shaped:
        fail("act_shaped_exact and act_shaped_longer must add up to act_shaped")
    if sum(int(v) for v in p.get("act_item_counts", {}).values()) != shaped:
        fail("act_item_counts must add up to act_shaped")
    if p.get("act_refs_resolved", 0) > p.get("act_refs", 0):
        fail("act_refs_resolved cannot exceed act_refs")
    if p.get("act_resolved", 0) > shaped:
        fail("act_resolved cannot exceed act_shaped")
    if p.get("act_kit_accepted", 0) + p.get("act_kit_rejected", 0) != p.get("act_kits", 0):
        fail("act_kit_accepted and act_kit_rejected must add up to act_kits")
    if sum(int(v) for v in p.get("act_kit_reject_reasons", {}).values()) != p.get("act_kit_rejected", 0):
        fail("act_kit_reject_reasons must add up to act_kit_rejected")


def check_link_probe(p, fail):
    """Which .gao records name the accepted action kits (tools/tmnt_pc_big42_link_probe.cpp).

    Every kit word a record names is either in the record's own resource or in another one, and a record that names
    a kit is counted once. The prefix table is cut at 60 rows, so it can only be checked against the total.
    """
    if p.get("gao_kit_same_resource", 0) + p.get("gao_kit_other_resource", 0) != p.get("gao_kit_words", 0):
        fail("gao_kit_same_resource and gao_kit_other_resource must add up to gao_kit_words")
    if p.get("gao_naming_kit", 0) > p.get("gao_records", 0):
        fail("more .gao records name a kit than there are .gao records")
    # Bind pose against the kit's first keys. Checked only when the report carries them.
    if "bind_joints" in p:
        if p.get("bind_joints_with_kit", 0) > p["bind_joints"]:
            fail("bind_joints_with_kit cannot exceed bind_joints")
        if p.get("bind_joints_with_translation", 0) > p.get("bind_joints_with_kit", 0):
            fail("bind_joints_with_translation cannot exceed bind_joints_with_kit")
        if p.get("bind_joints_with_rotation", 0) > p.get("bind_joints_with_kit", 0):
            fail("bind_joints_with_rotation cannot exceed bind_joints_with_kit")
        if not (p.get("bind_translation_first_match", 0) <= p.get("bind_translation_any_match", 0)
                <= p.get("bind_joints_with_translation", 0)):
            fail("translation matches must nest: first <= any <= joints with translation")
        if not (p.get("bind_rotation_first_match", 0) <= p.get("bind_rotation_any_match", 0)
                <= p.get("bind_joints_with_rotation", 0)):
            fail("rotation matches must nest: first <= any <= joints with rotation")
        if "clips_in_skin_resources" in p:
            if p.get("clips_with_bind_rotation", 0) > p["clips_in_skin_resources"]:
                fail("clips_with_bind_rotation cannot exceed clips_in_skin_resources")
            if p.get("rest_clips_rotation", 0) > p.get("clips_with_bind_rotation", 0):
                fail("rest_clips_rotation cannot exceed clips_with_bind_rotation")
            if p.get("rest_clips_translation", 0) > p["clips_in_skin_resources"]:
                fail("rest_clips_translation cannot exceed clips_in_skin_resources")
            if p.get("joints_rotation_matched_any_clip", 0) > p.get("bind_joints_with_kit", 0):
                fail("joints_rotation_matched_any_clip cannot exceed bind_joints_with_kit")
            if p.get("joints_parent_rotation_any", 0) > p.get("joints_rotation_key", 0):
                fail("joints_parent_rotation_any cannot exceed joints_rotation_key")
            if p.get("control_joints_parent_rotation_any", 0) > p.get("joints_rotation_key", 0):
                fail("control_joints_parent_rotation_any cannot exceed joints_rotation_key")
            if p.get("joints_parent_translation_any", 0) > p.get("bind_joints_with_translation", 0):
                fail("joints_parent_translation_any cannot exceed bind_joints_with_translation")
            if p.get("joints_translation_matched_any_clip", 0) > p.get("bind_joints_with_kit", 0):
                fail("joints_translation_matched_any_clip cannot exceed bind_joints_with_kit")
        if p.get("first_translation_zero", 0) > p.get("bind_joints_with_translation", 0):
            fail("first_translation_zero cannot exceed bind_joints_with_translation")
        if p.get("first_rotation_identity", 0) > p.get("bind_joints_with_rotation", 0):
            fail("first_rotation_identity cannot exceed bind_joints_with_rotation")
        if p.get("bind_non_orthonormal", 0) > p["bind_joints"]:
            fail("bind_non_orthonormal cannot exceed bind_joints")
    # Joints: kit gizmos against skin bones. Checked only when the report carries them.
    if "skin_resources" in p:
        if p.get("skin_and_kit_resources", 0) > min(p["skin_resources"], p.get("kit_resources", 0)):
            fail("skin_and_kit_resources cannot exceed either the skin or the kit resource count")
        if p.get("skin_resources_fully_covered", 0) > p.get("skin_and_kit_resources", 0):
            fail("skin_resources_fully_covered cannot exceed skin_and_kit_resources")
        if p.get("skin_bones_covered_by_resource_kit", 0) > p.get("skin_bones_total", 0):
            fail("skin_bones_covered_by_resource_kit cannot exceed skin_bones_total")
        if p.get("skin_bones_covered_global", 0) > p.get("skin_bones_global_distinct", 0):
            fail("skin_bones_covered_global cannot exceed skin_bones_global_distinct")
        if p.get("kit_resources", 0) > 0 and p.get("kit_gizmos_distinct_total", 0) < p["kit_resources"]:
            fail("every kit resource has at least one gizmo")
    # File-level keys (FAT). Added after the first report; checked only when the report carries them.
    if "fat_keys" in p:
        if p["fat_keys"] != p.get("entries_listed"):
            fail("fat_keys must equal entries_listed: one FAT key per index entry")
        if p.get("fat_keys_unique", 0) > p["fat_keys"]:
            fail("fat_keys_unique cannot exceed fat_keys")
        if p.get("fat_keys_with_suffix", 0) > p["fat_keys"]:
            fail("fat_keys_with_suffix cannot exceed fat_keys")
        if p.get("fat_key_suffix_matches", 0) > p.get("fat_keys_with_suffix", 0):
            fail("fat_key_suffix_matches cannot exceed fat_keys_with_suffix")
        if p.get("act_refs_fat_key", 0) > p.get("act_refs", 0):
            fail("act_refs_fat_key cannot exceed act_refs")
        if p.get("act_shaped_fat_key_all", 0) > p.get("act_shaped", 0):
            fail("act_shaped_fat_key_all cannot exceed act_shaped")
    if p.get("gao_kit_words", 0) < p.get("gao_naming_kit", 0):
        fail("every .gao record that names a kit contributes at least one kit word")
    if p.get("accepted_kits", 0) > p.get("structural_kits", 0):
        fail("accepted_kits cannot exceed structural_kits")
    if p.get("accepted_kits", 0) == 0 and p.get("gao_naming_kit", 0):
        fail(".gao records name kits without any accepted kit")
    if p.get("act_refs_global_resolved", 0) > p.get("act_refs", 0):
        fail("act_refs_global_resolved cannot exceed act_refs")
    if p.get("act_shaped_all_global", 0) > p.get("act_shaped", 0):
        fail("act_shaped_all_global cannot exceed act_shaped")
    rows = p.get("gao_naming_kit_by_prefix", [])
    if len(rows) > 60:
        fail("the prefix table holds at most 60 rows")
    if sum(int(r.get("gao", 0)) for r in rows) > p.get("gao_naming_kit", 0):
        fail("the prefix table cannot count more records than gao_naming_kit")


def check_sound_probe(p, fail):
    """The RIFF/WAVE shape of the sound records (tools/tmnt_pc_big42_sound_probe.cpp).

    A WAVE record is one record; the subsets nest: WAVE records inside _SND_ resources, WAVE records with a readable
    fmt chunk, and WAVE records whose data chunk fits. The top-40 tables cannot be summed, so they are only bounded.
    """
    records = p.get("records", 0)
    waves = p.get("wave_records", 0)
    if p.get("snd_resource_records", 0) > records:
        fail("snd_resource_records cannot exceed records")
    if waves > records:
        fail("wave_records cannot exceed records")
    if p.get("wave_records_in_snd_resources", 0) > waves:
        fail("wave_records_in_snd_resources cannot exceed wave_records")
    if p.get("wave_with_format", 0) > waves or p.get("wave_data_fits", 0) > waves:
        fail("wave_with_format and wave_data_fits cannot exceed wave_records")
    if p.get("snd_resources", 0) > p.get("resources_decoded", 0):
        fail("snd_resources cannot exceed resources_decoded")
    if p.get("bank_entries_resolved", 0) > p.get("bank_entries", 0):
        fail("bank_entries_resolved cannot exceed bank_entries")
    if p.get("banks_prefixed", 0) + p.get("banks_bare", 0) and p.get("bank_entries", 0) == 0:
        fail("banks reported without entries")
    if sum(int(r.get("records", 0)) for r in p.get("resolved_wav_sizes", [])) > p.get("bank_entries_resolved", 0):
        fail("resolved_wav_sizes cannot count more targets than bank_entries_resolved")
    occurrences = p.get("sound_ext_occurrences", {})
    if any(int(v) < 0 for v in occurrences.values()):
        fail("sound_ext_occurrences cannot be negative")
    for key in ("head_at8", "snd_head_at8", "wave_chunk_ids", "wave_formats"):
        if len(p.get(key, [])) > 40:
            fail(f"{key} holds at most 40 rows")


def check_zip_listing(p, fail):
    """The member list of the split turtles.zip (.github/workflows/ci.yml, job zip_listing).

    The report is the central directory only: names, sizes and an extension census. Its counts must agree with
    the names it prints, and the parts must be the six the job downloads.
    """
    if p.get("parts") != 6:
        fail("turtles.zip is six parts (turtles.zip and .z01 to .z05)")
    names = p.get("names", [])
    if p.get("members") != len(names):
        fail("members must equal the number of names printed")
    if p.get("bf_members", 0) > p.get("members", 0):
        fail("bf_members cannot exceed members")
    if sum(p.get("extensions", {}).values()) != p.get("members"):
        fail("the extension census must add up to members")
    if sum(1 for n in names if n.lower().endswith(".bf")) != p.get("bf_members"):
        fail("bf_members must count the printed names that end in .bf")


INVIARIANTS = [("pc_lift_anchor_audit", check_audit, ("functions_seen", "classes", "instruction_level")),
               ("pc_lift_emu_diff", check_diff, ("tests_generated", "compared", "match_rate_pct")),
               ("pc_aarch64_portability", check_portability,
                ("units_selected", "per_target", "units_clean_on_every_target")),
               ("pc_big42_levels", check_levels_manifest,
                ("levels_grounded", "levels_refused", "levels", "refused")),
               ("pc_big42_entries", check_entries_index, ("schema", "entries")),
               ("pc_big42_walk_host", check_walk_host,
                ("entries_listed", "stages", "previous_bounds_would_have_rejected")),
               ("pc_big42_ponderation_probe", check_ponderation_probe,
                ("flagged_records", "flagged_parsed", "influences_per_vertex")),
               ("pc_big42_action_probe", check_action_probe,
                ("candidates", "accepted", "reject_reasons", "act_shaped", "act_kits", "act_item_counts")),
               ("pc_big42_link_probe", check_link_probe,
                ("gao_records", "gao_naming_kit", "gao_kit_words")),
               ("pc_turtles_zip_listing", check_zip_listing,
                ("members", "bf_members", "extensions", "names")),
               ("pc_big42_sound_probe", check_sound_probe,
                ("records", "wave_records", "wave_with_format"))]

# Deviations that are real, known, and not this checker's problem to fix. An exemption has to name the
# artifact, the check and why it is acceptable *now*, and it is reported on stdout every run, because a
# silent list of exceptions is how a checker ends up checking nothing.
EXEMPT = {
    "pc_lift_anchor_audit.json": {
        "first_mismatch_index_hist_rest":
            "the shipped artifact predates the field; the tool now emits it. The same file is already "
            "awaiting a re-run for the sweep-base fix, so this is repaired by regenerating it, not by "
            "editing the JSON",
    },
}



# ---------------------------------------------------------------- doc coupling
# (document, regex with captures in the order `expect` returns, artifact, expect, what it is)
CLAIMS = [
    ("decoding", r"([\d,]+) linked geometry\s+records are refused at the header stage across the ([\d,]+) `\.bin` resources, and the dominant\s+cause is\s+`colors` at ([\d,]+)",
     "pc_big42_walk_host",
     lambda a: [a["geometry_reject_causes"]["parse_failures"], a["bin_entries"],
                a["geometry_reject_causes"]["causes"]["colors"]],
     "the census with its own denominator: a .bin-gated walk refuses to be quoted as 'across the archive'"),
    ("decoding", r"those (\d+) are `groupCount == 0` and none of them is\s+the marker, and the (\d+) metadata words are neither 0 nor 1",
     "pc_big42_walk_host",
     lambda a: [a["geometry_reject_values"]["group"]["zero"], a["geometry_reject_values"]["metadata"]["other"]],
     "the value buckets: the levels' group_count rejections are empty headers, not the actor marker"),
    ("decoding", r"the walk probes all (\d+) of them and parses (\d+) as a record container",
     "pc_big42_walk_host",
     lambda a: [a["not_bin_census"]["probed"], a["not_bin_census"]["parsed"]],
     "the actor census's own answer: the skipped half of this archive holds no record containers"),
    ("decoding", r"the (\d+,?\d*) entries of this archive's index include (\d+) whose name ends `\.gao`",
     "pc_big42_entries",
     lambda a: [len(a["entries"]), sum(1 for x in a["entries"] if x["name"].lower().endswith(".gao"))],
     "there is no .gao-named actor half in the measured archive, which is the fact the capture could not be"),
    ("decoding", r"its decode is ([\d,]+) bytes and it reports no geometry refusal at\s+all",
     "pc_big42_levels",
     lambda a: [next(x["decoded_bytes"] for x in a["levels"] + a["refused"]
                    if x["name"] == "Enemy_BlackGator_wow_ff048bb2.bin")],
     "the archive's own BlackGator entry, which refuses nothing — the capture's markers are from another build"),
    ("decoding", r"of the ([\d,]+) header refusals, ([\d,]+) records refuse\s+for the colour requirement and nothing else",
     "pc_big42_walk_host",
     lambda a: [a["geometry_reject_causes"]["parse_failures"], a["geometry_reject_alone"]["colors"]],
     "the size of the colour section's prize, in the only unit where a reader change can reach it"),
    ("decoding", r"([\d,]+) `colors`\s+alone, and ([\d,]+) that trip `group_count` together with `vertex_count` "
                 r"\(the records whose\s+group count is zero\), with no record in any other bucket",
     "pc_big42_walk_host",
     lambda a: [a["geometry_reject_signatures"].get("8", 0), a["geometry_reject_signatures"].get("36", 0),
                sum(v for k, v in a["geometry_reject_signatures"].items() if k not in ("8", "36"))],
     "every histogram bucket the artifact holds, so no part of the population is quoted without its neighbours"),
    ("decoding", r"at ([\d,]+)% of the refusals, and they are\s+the open item the next census measures",
     "pc_big42_walk_host",
     lambda a: [round(100 * a["geometry_reject_alone"]["colors"] / a["geometry_reject_causes"]["parse_failures"])],
     "the percentage the prose rounds, recomputed from the two counts it divides"),
    ("decoding", r"`colors`, at ([\d,]+) of its ([\d,]+) header refusals",
     "pc_big42_walk_host",
     lambda a: [a["geometry_reject_causes"]["causes"]["colors"], a["geometry_reject_causes"]["parse_failures"]],
     "the blocker that is left once the actor question is closed, tied to its denominator"),
    ("decoding", r"`type_or_revision` fires (\d+) times over the same\s+population: every\s+geometry record any GAO in this archive links is revision 13",
     "pc_big42_walk_host",
     lambda a: [a["geometry_reject_causes"]["causes"]["type_or_revision"]],
     "no linked record in the archive refuses on version, which closes the accept-other-revision door for geometry"),
    ("decoding", r"the (\d+) labelled rows carry (\d+) linked objects and (\d+) rejected\s+geometry records",
     "pc_big42_levels",
     lambda a: [sum(1 for r in a["refused"] if "linked objects" in r.get("shape", "")),
                sum(r["linked_objects"] for r in a["refused"] if "linked objects" in r.get("shape", "")),
                sum(r["rejected_geometry_records"] for r in a["refused"] if "linked objects" in r.get("shape", ""))],
     "the 15-row reconciliation: every linked object in that class was rejected at expansion"),
    # (doc, regex over it, artifact, expected values, description) — the numbers prose quotes, tied to bytes.
    ("decoding", r"recovers (\d+) of the (\d+) it\s+re-attempts", "pc_big42_walk_host",
     lambda a: [a["cross_resource"]["levels_assembled"], a["cross_resource"]["levels_attempted"]],
     "the measured return of attaching the cross-resource resolver to level loads"),
    ("decoding", r"the grounded rows hold ([\d,]+) type-1 records\s+against ([\d,]+) across the whole refused",
     "pc_big42_walk_host",
     lambda a: [a["grounded_record_types"]["record_types"].get("1", 0),
                sum(v["record_types"].get("1", 0) for v in a["refused_record_types"]["shapes"].values())],
     "geometry-type abundance: the comparison that closes the hidden-geometry question"),
    ("decoding", r"of (\d+) retained candidates, (\d+) have a palette filling", "pc_big42_walk_host",
     lambda a: [a["palette_channels"]["candidates_retained"],
                a["palette_channels"]["candidates_fully_populated"]],
     "how many indexed textures the reader retained vs could be measured"),
    ("decoding", r"of those (\d+) have exactly one constant channel and it is at byte (\d), which is 0xFF in\s+([\d.]+)%",
     "pc_big42_walk_host",
     lambda a: [a["palette_channels"]["only_constant_channel_at"][3], 3,
                round(100.0 * a["palette_channels"]["ff"][3] / a["palette_channels"]["entries"], 1)],
     "the measured alpha-last fact the on-device palette cycle is cut down to"),
    ("docs", r"Of the ([\d,]+) lifted functions, \*\*([\d,]+) \(([\d.]+)%\)", "pc_lift_anchor_audit",
     lambda a: [a["functions_seen"], a["classes"]["anchored"],
                pct(a["classes"]["anchored"], a["functions_seen"])],
     "headline anchoring rate"),
    # the docs spell this pair both ways in different sections, so the pattern accepts either separator
    ("docs", r"At instruction level, ([\d, ]+) of the ([\d, ]+) claimed instructions match exactly "
             r"\(([\d.]+)%\)", "pc_lift_anchor_audit",
     lambda a: [a["instruction_level"]["matching"], a["instruction_level"]["claimed"],
                a["instruction_level"]["pct"]],
     "instruction-level agreement"),
    ("docs", r"\*\*([\d ]+) structurally anchored bodies, ([\d.]+)% of the batch\*\*", "pc_lift_anchor_audit",
     lambda a: [a["structurally_anchored"], a["structurally_anchored_pct"]],
     "structural anchoring including import immediates"),
    ("docs", r"\| anchored [^|]*\| \*\*(\d+)\*\* \(([\d.]+)%\)", "pc_lift_anchor_audit",
     lambda a: [a["classes"]["anchored"], pct(a["classes"]["anchored"], a["functions_seen"])],
     "the anchoring table's headline row, which the summary at the top of the document restates"),
    ("docs", r"control-flow immediate differs [^\d]{0,3}(\d+) bodies", "pc_lift_anchor_audit",
     lambda a: [a["first_mismatch_kind"]["control-flow immediate differs"]],
     "the renamed-immediate class, the one the front page discounts as an IAT view"),
    ("docs", r"no such instruction at that VA [^\d]{0,3}(\d+) bodies", "pc_lift_anchor_audit",
     lambda a: [a["first_mismatch_kind"]["no such instruction at that VA in the section"]],
     "the off-sweep class the hole survey exists to sort"),
    ("docs", r"the table above \((\d+) / (\d+) / (\d+), the ([\d.]+)% instruction", "pc_lift_anchor_audit",
     lambda a: [a["classes"]["anchored"], a["classes"]["first-insn only"], a["classes"]["not anchored"],
                a["instruction_level"]["pct"]],
     "the pending-re-run warning must quote the same three classes as the table"),
    ("docs", r"(\d+) generated, \*\*(\d+) compared, (\d+) mismatches, (\d+) skipped\*\*",
     "pc_lift_emu_diff_clean",
     lambda r: [r["tests_generated"], r["compared"], r["mismatches"], r["skipped"]],
     "the differential result, in the validation-pass table"),
    ("docs", r"(\d+) generated, \*\*(\d+) compared, (\d+) skipped, (\d+) mismatches\*\*",
     "pc_lift_emu_diff_clean",
     lambda r: [r["tests_generated"], r["compared"], r["skipped"], r["mismatches"]],
     "the same result restated with the fault work, where the column order differs"),
    ("docs", r"\| clean spine \| (\d+) \| ([\d.]+)% \((\d+) compared, (\d+) skipped\)",
     "pc_lift_emu_diff_clean",
     lambda r: [r["mismatches"], r["match_rate_pct"], r["compared"], r["skipped"]],
     "row 1 of the control table"),
    ("docs", r"both-returned: (\d+),\s*both-faulted: (\d+)\}", "pc_lift_emu_diff_clean",
     lambda r: [r["fault_verdicts"]["both-returned"], r["fault_verdicts"]["both-faulted"]],
     "the fault split of the 147"),
    ("docs", r"Selection is still (\d+) of ([\d,]+)", "pc_lift_emu_diff_clean",
     lambda r: [r["functions_selected"], r["lifted_functions_scanned"]],
     "selection size, stated where the exclusions are discussed"),
    ("readme", r"compares (\d+) eligible lifted functions", "pc_lift_emu_diff_clean",
     lambda r: [r["functions_selected"]], "front-page selection size"),
    ("readme", r"\*\*(\d+) of ([\d,]+) functions \(([\d.]+)%\) match instruction for instruction\*\*",
     "pc_lift_anchor_audit",
     lambda a: [a["classes"]["anchored"], a["functions_seen"],
                pct(a["classes"]["anchored"], a["functions_seen"])],
     "front-page anchoring rate"),
    ("readme", r"in (\d+) of those the only disagreement", "pc_lift_anchor_audit",
     lambda a: [a["first_mismatch_kind"]["control-flow immediate differs"]],
     "the renamed-immediate class, which the front page discounts and the audit does not"),
    ("readme", r"while (\d+) do not match even at their entry", "pc_lift_anchor_audit",
     lambda a: [a["classes"]["not anchored"]], "front-page not-anchored count"),
    ("readme", r"([\d,]+) of ([\d,]+) claimed \(([\d.]+)%\)", "pc_lift_anchor_audit",
     lambda a: [a["instruction_level"]["matching"], a["instruction_level"]["claimed"],
                a["instruction_level"]["pct"]],
     "front-page instruction level"),
    ("readme", r"\*\*(\d+) tests generated, (\d+) compared, (\d+) mismatches, none left untested\*\*",
     "pc_lift_emu_diff_clean",
     lambda r: [r["tests_generated"], r["compared"], r["mismatches"]],
     "the front-page differential result, including its claim that nothing was left untested"),
    ("readme", r"gives ([\d,]+) \(([\d.]+)%\)", "pc_lift_anchor_audit",
     lambda a: [a["structurally_anchored"], a["structurally_anchored_pct"]],
     "the same two numbers as written in item 6 of the front page"),
    ("readme", r"all (\d+) functions it compares are in the exactly-anchored class, and (\d+) "
               r"exactly-anchored functions remain out of its reach", "pc_lift_anchor_audit",
     lambda a: [a["against_selection"]["selected"], a["against_selection"]["fully_anchored_not_compared"]],
     "the cross-reference between the two tools"),
    ("readme", r"Instruction level: ([\d,]+) of ([\d,]+)", "pc_lift_anchor_audit",
     lambda a: [a["instruction_level"]["matching"], a["instruction_level"]["claimed"]],
     "front-page instruction counts"),
]
NUM = re.compile(r"^-?[\d][\d,. ]*$")


def num(text: str):
    """Parse a number as written in prose: thousands separators may be `,` or a space, and a decimal
    point makes it a float, which is what a percentage is."""
    clean = text.strip().replace(",", "").replace("\u202f", "").replace(" ", "")
    return float(clean) if "." in clean else int(clean)


def agree(doc_value, expected, printed=None):
    """Is the number in the sentence consistent with the artifact?

    Percentages are compared at the precision the *document* printed, which is a property of its text and
    not of the float: "46.8%" is a rounding of 850/1818 = 46.754675…, so it has to agree to the nearest
    0.1, while the audit's own `pct` field is stored to 0.01 and must agree to that. Guessing the digits
    from the float instead — "is this value equal to its own two-decimal rounding?" — is true for every
    short number and false for 46.8, which is how the first draft of this file flagged a correct document.
    """
    if expected is None:
        return doc_value is None
    if isinstance(expected, float) or isinstance(doc_value, float):
        digits = 0
        if printed is not None and "." in printed:
            digits = len(printed.split(".")[1])
        return abs(float(doc_value) - float(expected)) <= 0.5 * 10 ** -digits + 1e-9
    return int(doc_value) == int(expected)


def preview(paths, art_dir=ART) -> int:
    """Run the new report through its own invariants, then print the documents' work list."""
    rc = 0
    for path in paths:
        a = json.loads(Path(path).read_text())
        # which artifact this replaces is a fact the report carries (`tool`), not one to be guessed from
        # the filename: a run saved as /tmp/rerun-2.json still has to land on pc_lift_anchor_audit's claims
        name = Path(str(a.get("tool", ""))).stem or path.stem
        if name not in {c[2] for c in CLAIMS}:
            print(f"{path.name}: no document claim is tied to '{name}', so there is nothing to update. "
                  "Either the report's `tool` field is missing, the file is not named after the artifact "
                  "it replaces, or the claims for it were deleted — all three are worth noticing, so this "
                  "is an error and not a pass")
            rc = 1
            continue
        sets = [(n, fn) for n, fn, keys in INVIARIANTS if all(k in a for k in keys)]
        if not sets:
            print(f"{path.name}: no invariant set recognises it, so it cannot be previewed")
            rc = 1
            continue
        bad: list[str] = []
        for n, fn in sets:
            fn(a, bad.append)
        if bad:
            print(f"{path.name}: refusing to propose edits to the documents for a report that is not "
                  f"internally consistent ({len(bad)} problem(s)):")
            for b in bad:
                print(f"  - {b}")
            rc = 1
            continue
        todo = sentences_to_update(a, name)
        if not todo:
            print(f"{name}: the documents already state every number this report measures")
            continue
        print(f"{name}: {len(todo)} number(s) in {len({e['doc'] for e in todo})} document(s) still quote "
              f"the old run")
        for e in todo:
            print(f"  {e['doc']}:{e['line']}  {e['claim']}")
            print(f"      {e['sentence']}")
            print(f"      change {e['says']!r} to {e['should_say']!r}")
        print("  (no document was modified; the wording may need more than the number, e.g. a "
              "'pending re-run' caveat that should now go away)")
    return rc


def check(claims=CLAIMS, art_dir=ART, docs=DOCS, verbose=False, exempt=None):
    """Return `(failures, exemptions)`. No failures means the docs and the artifacts agree.

    `exempt` defaults to the module's EXEMPT table, and an exemption that turns out to match nothing is
    itself reported as a failure: a list of known deviations that never shrinks is a list nobody looked at.
    """
    fails: list[str] = []
    exempt = EXEMPT if exempt is None else exempt
    used: set[tuple[str, str]] = set()
    cache: dict[str, dict] = {}

    def artifact(name):
        if name not in cache:
            p = art_dir / f"{name}.json"
            if not p.exists():
                fails.append(f"artifact {p.name} is missing, so nothing can be checked against it")
                cache[name] = {}
            else:
                cache[name] = json.loads(p.read_text())
        return cache[name]

    # a caller may override one document (the tests do exactly that); the others still have to exist,
    # because a claim that silently stops being evaluated is the failure mode this whole file is about
    src = {**DOCS, **docs}
    missing = {k: p for k, p in src.items() if not p.exists()}
    if missing:
        return [f"document {k} ({p}) is unreadable, so its claims cannot be checked"
                for k, p in missing.items()], []
    text = {k: p.read_text() for k, p in src.items()}

    def fail_for(name):
        def fail(msg):
            for key, why in (exempt or {}).get(name, {}).items():
                if key in msg:
                    used.add((name, key))
                    if verbose:
                        print(f"  {name}: exempted ({key})")
                    return
            fails.append(f"{name}: {msg}")
        return fail

    # 1. artifacts must be internally consistent — and every artifact has to be *recognised*, because a
    # report whose keys were renamed would pass by matching no invariant set at all
    for path in sorted(art_dir.glob("*.json")):
        a = json.loads(path.read_text())
        claimed = [name for name, _fn, keys in INVIARIANTS if all(k in a for k in keys)]
        if not claimed:
            fail_for(path.name)("no invariant set recognises its keys — if this report's shape changed, "
                                "the checker has to change with it, otherwise it is quietly checking "
                                "nothing")
            continue
        for name, fn, _keys in INVIARIANTS:
            if name in claimed:
                if verbose:
                    print(f"  {path.name}: {name} invariants")
                fn(a, fail_for(path.name))
    for art_name, keys in (exempt or {}).items():
        for key, _why in keys.items():
            if (art_name, key) not in used:
                fails.append(f"{art_name}: the recorded exemption '{key}' no longer matches any failure "
                             "— either the deviation is gone (delete the exemption) or the check that "
                             "should have produced it stopped running")

    # 1b. the entry index and the walk report are two readings of one archive, so their counts have to be one
    # count — and a schema that promises the index without shipping it is the silent-absence case a `glob`
    # over the artifacts directory cannot see.
    walk = artifact("pc_big42_walk_host")
    has_index = (art_dir / "pc_big42_entries.json").exists()
    if has_index and walk:
        ent = artifact("pc_big42_entries")
        rows = ent.get("entries", [])
        for key, want in (("entries_listed", len(rows)),
                         ("bin_entries", sum(1 for x in rows if x.get("bin"))),
                         ("wow_named_entries", sum(1 for x in rows if x.get("wow")))):
            if walk.get(key) != want:
                fails.append(f"pc_big42_entries.json: the walk report says {key} is {walk.get(key)} and the "
                             f"index holds {want} such rows, so one of them is not the archive the other walked")
        manifest = art_dir / "pc_big42_levels.json"
        if manifest.exists():
            man = json.loads(manifest.read_text())
            by_index = {x.get("index"): x for x in rows}
            for row in list(man.get("levels", [])) + list(man.get("refused", [])):
                tied = by_index.get(row.get("index"))
                if not tied or tied.get("name") != row.get("name"):
                    fails.append(f"the manifest row {row.get('name')!r} is not what the archive calls entry "
                                 f"{row.get('index')} ({tied and tied.get('name')!r}); the index and the "
                                 "manifest would then point a device at different resources")
    elif walk.get("schema", 1) >= 11 and not has_index:
        fails.append("pc_big42_walk_host.json is schema 11, which emits an ordered entry index, and no "
                     "pc_big42_entries.json is beside it: without that map a phone report quoting "
                     "\"Entry 13\" cannot be tied to a resource, which is how a level and an actor got "
                     "confused for each other once")

    # 2. every claim must exist in the doc, and agree with the artifact
    for doc, rx, art_name, expect, what in claims:
        try:
            art = artifact(art_name)
        except Exception as exc:                                # pragma: no cover
            fail(f"{what}: cannot read {art_name}: {exc}")
            continue
        if not art:
            continue
        matches = list(re.finditer(rx, text[doc]))
        if not matches:
            fails.append(f"{doc}: no sentence matches the claim '{what}'. A coupling check whose regex has "
                 f"stopped matching is not a pass: rewrite it against the new wording, do not delete it. "
                 f"(pattern: {rx})")
            continue
        for m in matches:
            want = expect(art)
            got = [num(g) for g in m.groups()]
            for gv, ev, raw in zip(got, want, m.groups()):
                if not agree(gv, ev, raw):
                    fails.append(f"{doc} line {text[doc][:m.start()].count(chr(10)) + 1}: '{what}' says "
                         f"{gv}, the artifact says {ev} ({art_name}.json). "
                         "If the artifact is newer, re-measure the prose; if the prose is newer, the "
                         "artifact is stale and should be regenerated or labelled.")
    return fails, sorted(f"{a} ({k})" for a, k in used)


def render(value, like: str) -> str:
    """Format `value` the way the document writes the number it replaces.

    The two documents spell the same quantity three ways across sections — `73,374`, `73 374`, `73374` —
    and percentages carry 1 or 2 digits depending on how confident the sentence wants to look. A
    suggested replacement that changes the spelling is worse than none, because it reads like a diff in the
    prose rather than in the data.
    """
    if isinstance(value, float):
        digits = len(like.split(".")[1]) if "." in like else 2
        return f"{value:.{digits}f}"
    sep = "," if "," in like else (" " if re.search(r"\d\s\d{3}", like) else "")
    return f"{value:,}".replace(",", sep if sep else "") if sep else str(value)


def sentences_to_update(new: dict, art_name: str, docs=None) -> list[dict]:
    """Every place the documents state a quantity that `new` now measures differently.

    This is the half of a re-measurement that gets forgotten: regenerating `docs/artifacts/*.json` leaves
    the sentences in both documents quoting the old run, and the checker then correctly fails. Previewing
    first turns that into a work list — with the sentence quoted, so nobody has to grep for it. It does not
    edit the documents, and never will: a number in prose is a claim about a measurement, and the person
    making it has to read the sentence to know whether it still means what it said.
    """
    docs = {**DOCS, **(docs or {})}
    out = []
    for doc, rx, a_name, expect, what in CLAIMS:
        if a_name != art_name:
            continue
        text = docs[doc].read_text()
        for m in re.finditer(rx, text):
            try:
                want = expect(new)
            except (KeyError, TypeError) as exc:
                out.append({"doc": doc, "line": 0, "claim": what,
                            "error": f"the new report cannot answer this claim ({exc})"})
                continue
            for raw, ev in zip(m.groups(), want):
                gv = num(raw)
                if agree(gv, ev, raw):
                    continue
                out.append({"doc": doc, "line": text[:m.start()].count(chr(10)) + 1, "claim": what,
                            "sentence": " ".join(text[m.start():m.end()].split()),
                            "says": raw, "should_say": render(ev if ev is not None else "null", raw)})
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--list", action="store_true", help="print what is coupled to what and exit")
    ap.add_argument("--artifacts", type=Path, default=ART)
    ap.add_argument("--preview", type=Path, action="append", default=[],
                    help="a regenerated report to preview against the documents: lists the sentences that "
                         "would have to change, without changing them. Repeatable. The artifact it "
                         "replaces is named by the file's own stem.")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()
    if args.list:
        print(f"{len(CLAIMS)} doc claims coupled to {ART.relative_to(REPO)}/*.json, plus the invariant "
              f"sets {[n for n, _, _ in INVIARIANTS]}:")
        for doc, rx, art_name, _e, what in CLAIMS:
            print(f"  {doc:6} {art_name:26} {what}\n{'':10}{rx}")
        return 0
    if args.preview:
        return preview(args.preview, art_dir=args.artifacts)

    fails, exemptions = check(art_dir=args.artifacts, verbose=args.verbose)
    if fails:
        print(f"{len(fails)} disagreement(s) between the documents and the artifacts:")
        for f in fails:
            print(f"  - {f}")
        return 1
    files = sorted(p.name for p in args.artifacts.glob("*.json"))
    print(f"ok: {len(CLAIMS)} documented claims agree with the artifacts, and {len(files)} report(s) "
          f"are internally consistent ({', '.join(files)})")
    for e in exemptions:
        print(f"  exemption in force: {e}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
