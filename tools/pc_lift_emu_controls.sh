#!/bin/sh
# Reproduce the lifted-code differential and its mutation controls, in the strongest
# configuration the rig supports today: whole-image CRC comparison, local branches, lifted
# callees, and only functions the built spine can actually dispatch.
#
#   sh tools/pc_lift_emu_controls.sh [work-dir]
#
# work-dir must already contain the rebuilt spine object, pe_loader.o, the compiled runner (from
# tools/pc_lift_testrunner.c) and the reconstructed image — the exact build recipe is in the
# header of tools/pc_lift_harness.c. Override LIFT/IMAGE/SPINE/RUNTIME/DISPATCH as needed. None of
# those inputs are in git, so a fresh sandbox starts without them: the script checks for all of them
# before row 1 (preflight) and says what is missing instead of failing inside row 3.
#
# Why controls at all: a differential test that reports 100% agreement proves nothing until you
# have watched it report less than 100% for a reason. Each control is a deliberately edited copy
# of one lifted function, linked in front of the spine with -Wl,-z,muldefs so the duplicate
# symbol resolves to the mutant.
#
#   load_addr     reads a neighbouring dword instead of the right one        -> must be caught
#   store_width   writes a dword where the guest writes a byte               -> must be caught;
#                 EAX is identical, so only the store-window comparison sees it
#   reg_clobber   zeroes ECX, which the guest never touches                  -> must be caught;
#                 again invisible in EAX
#   far_store     stores to a different global than the guest stores to       -> must be caught
#   equiv         `esp += 4` rewritten as `esp = esp + 4u`                    -> must NOT be caught
#   unseeded      load_addr with seeding disabled                            -> NOT caught, which
#                 is the evidence that pre-seeding the compared words is what gives the test signal
#   heap_off      clean spine with --no-heap                                 -> must agree with `clean`
#                 on every test it runs (0 mismatches) while comparing fewer tests: the synthetic
#                 heap only has to add coverage, never change a verdict.
#   fault_move    the faulting dereference aimed one page later                      -> must be caught,
#                 and by the fault address alone: the control that shows a compared fault is evidence,
#                 not two sides independently deciding to skip the same test
#   fault_hide    the pointer load replaced by a live heap address so the host returns
#                 normally while the guest bytes still fault                          -> must be caught
#   no_fault      clean spine with --no-fault-equiv                              -> must compare
#                 FEWER tests than `clean` (the faulting ones go back to being skips) and agree on
#                 every one it does compare; this row isolates what the fault path added
# Expected rows at the shipped configuration (11 rows, ~23 min wall clock; seed 20261115):
#   clean 147 & 0 (0 skipped) | load_addr, store_width, reg_clobber, far_store 147 & 3 each (97.96%)
#   equiv 147 & 0 | unseeded 147 & 0 | heap_off 147 & 0 | fault_move 147 & 3 | fault_hide 147 & 3
#   no_fault 131 & 0 with 16 skipped
# Check them with the comparator, which compares the WHOLE report and not a chosen subset:
#   python3 tools/pc_lift_controls_compare.py <this-out-dir> <second-out-dir>
# Every row is deterministic (the seed is fixed, no timing or path fields are recorded), so two runs
# must agree on all 30 keys -- 10 of these 11 rows have been checked that way. The eleventh, no_fault,
# was instead matched against the pre-fault-equivalence clean report and agrees on every shared key.
# Do NOT edit this script, or pc_lift_emu_diff.py, while the suite runs: /bin/sh reads the file as it
# executes, so saving it mid-run makes the shell resume at a stale byte offset and start executing the
# middle of a token (one run printed "un: not found" where `run heap_off` should have been, after a
# comment was added above it). The rows still came out right, but only because the mis-parse landed
# past everything that mattered -- do not rely on that. Re-run the suite instead.
set -eu

preflight() {
  # The analysis inputs are not in git (the game binary is user-supplied and the reconstructed image is
  # derived from it), so the most common failure of this script is not a mutant that was not caught, it
  # is a sandbox that came back with an empty /tmp. Name every missing file once, up front, instead of
  # letting 20 minutes of gcc and python tracebacks discover it.
  miss=""
  for f in "$IMAGE" "$LIFT" "$SPINE" "$DISPATCH" "$WORK/runner" "$WORK/runner.o" \
           "$WORK/pe_loader.o" "$RUNTIME/recomp32" "$RUNTIME/win32hle"; do
    [ -e "$f" ] || miss="$miss
  missing: $f"
  done
  if [ -n "$miss" ]; then
    echo "the control suite needs inputs a fresh sandbox does not have:$miss" >&2
    echo "see docs/PC_RECOMPILATION_STATUS.md, \"Analysis environment: what is in git and what is not\"" >&2
    return 1
  fi
  python3 -c "import unicorn, capstone" >/dev/null 2>&1 || {
    echo "needs the unicorn and capstone modules (ANALYSIS_PY=$ANALYSIS_PY, or set PYTHONPATH)" >&2
    return 1; }
  # the runner and the driver have to agree on the option words between them, and the usage line is the
  # cheapest place that fact is written down: a runner built from an older pc_lift_testrunner.c would
  # turn every row into protocol:tuple-length-mismatch skips, which reads like a result
  if ! "$WORK/runner" 2>&1 | grep -q faultcmp; then
    echo "$WORK/runner does not know the faultcmp option: rebuild it from tools/pc_lift_testrunner.c" >&2
    return 1
  fi
  # and both sides have to be looking at the same image before any comparison means anything
  want=$("$WORK/runner" "$IMAGE" /dev/null /dev/null hashonly 2>/dev/null | tail -1 | tr -d '[:space:]')
  case "$want" in
    "" | *[!0-9A-Fa-f]*) echo "hashonly probe on the runner + image returned no digest" >&2; return 1 ;;
  esac
  echo "preflight ok: $IMAGE maps to CRC $want"
}

# defaults, then the check: every path below can be overridden in the environment
LIFT=${LIFT:-/tmp/tmnt_pc/lifted_combined/recomp_candidates.c}
IMAGE=${IMAGE:-/tmp/tmnt_pc/TMNTGame_static_unpacked.exe}
SPINE=${SPINE:-/tmp/tmnt_pc/lift_spine_v2/tmnt_lift_spine_partial.o}
DISPATCH=${DISPATCH:-/tmp/tmnt_pc/lift_spine_v2/recomp_dispatch.c}
RUNTIME=${RUNTIME:-/tmp/pcrecomp/runtime}
ANALYSIS_PY=${ANALYSIS_PY:-/tmp/tmnt-analysis-tools}
if [ -d "$ANALYSIS_PY" ]; then
  PYTHONPATH="${PYTHONPATH:+$PYTHONPATH:}$ANALYSIS_PY"
  export PYTHONPATH
fi
WORK=${1:-/tmp/tmnt_pc/harness2}
preflight
# --max-bytes 128 --dag-jumps 5 is the measured-widest configuration that still selects only
# fully-anchored bodies (49 functions / 131 compared tests, vs 44 / 125 at --max-bytes 48); widening
# past 128 adds nothing. See docs/PC_RECOMPILATION_STATUS.md, "What the widening experiments measured".
DIFF_ARGS=${DIFF_ARGS:---functions 2000 --vectors 3 --min-insns 1 --branches --calls --memhash --max-bytes 128 --dag-jumps 5}
TOOL=${TOOL:-$(cd "$(dirname "$0")/.." && pwd)/tools/pc_lift_emu_diff.py}
OUT=${OUT:-$WORK/controls}
FLAGS="-O1 -std=gnu11 -DRECOMP_GENERATED_CODE -I$RUNTIME/recomp32 -I$RUNTIME/win32hle"
mkdir -p "$OUT"
cd "$WORK"

mutant() { # name  symbol  sed-expression
  awk -v fn="$2" '$0 ~ "^void "fn"\\(void\\) \\{"{p=1} p{print} p&&/^\}/{exit}' "$LIFT" > "$OUT/body.c"
  { printf '#include "recomp_types.h"\n#include <math.h>\n#include <string.h>\n'; cat "$OUT/body.c"; } > "$OUT/m_$1.c"
  sed -i "$3" "$OUT/m_$1.c"
  grep -q "$4" "$OUT/m_$1.c" || { echo "$1: mutation did not apply"; return 1; }
  # shellcheck disable=SC2086
  gcc $FLAGS -c "$OUT/m_$1.c" -o "$OUT/m_$1.o"
  # shellcheck disable=SC2086
  gcc $FLAGS runner.o pe_loader.o "$OUT/m_$1.o" "$SPINE" -lpthread -lm -Wl,-z,muldefs -o "$OUT/r_$1"
}

mutant load_addr   sub_00412880 's/MEM32(0x824588)/MEM32(0x82458c)/'            'MEM32(0x82458c)'
mutant store_width sub_006614D0 's/MEM8(0x1504485) = (uint8_t)(1)/MEM32(0x1504484) = 1/' 'MEM32(0x1504484)'
mutant reg_clobber sub_00412880 's/    eax = MEM32(0x824588);/    eax = MEM32(0x824588); ecx = 0;/' 'ecx = 0'
mutant far_store   sub_00432950 's/MEM32(0x141A968) = 0;/MEM32(0x141A978) = 0;/' 'MEM32(0x141A978)'
mutant equiv       sub_00412880 's/esp += 4;/esp = esp + 4u;/'                   'esp + 4u'
# The fault-equivalence controls. sub_0060A1B0 loads a pointer out of the synthetic stack and
# dereferences it, so both sides die on the same unmapped guest address; these two rows are what
# prove that comparing faults is not vacuous.
#   fault_move  the dereference aimed 0x100 later -> the ONLY differing compared field should be
#               fault_va (no register, store window or image hash can change: the body stops before
#               it writes anything, on both sides)
#   fault_hide  the pointer load replaced by a constant inside the synthetic heap window, so the
#               lifted code returns normally while the guest bytes still fault -> one-sided fault
mutant fault_move  sub_0060A1B0 's/MEM32(eax + 0x58)/MEM32(eax + 0x158)/'        'MEM32(eax + 0x158)'
mutant fault_hide  sub_0060A1B0 's/eax = MEM32(esp + 0x4);/eax = 0x05001000;/'   'eax = 0x05001000'

run() { # label  runner-path  extra-args...
  label=$1; shift; exe=$1; shift
  # shellcheck disable=SC2086
  python3 "$TOOL" --lift "$LIFT" --image "$IMAGE" --runner "$exe" --dispatch "$DISPATCH" \
      $DIFF_ARGS --report "$OUT/$label.json" "$@" >/dev/null 2>&1 ||
    { echo "$label: differential run failed"; return 1; }
  # read the report file, not stdout: the tool prints its selection summary before the JSON
  python3 -c "import json,sys
d=json.load(open(sys.argv[1]))
rate = d['match_rate_pct']
print(f\"{sys.argv[2]:12s} compared={d['compared']:4d} skipped={d['skipped']:3d} \"
      f\"mismatches={d['mismatches']:3d} match={'  n/a' if rate is None else f'{rate:6.2f}'}%\")" "$OUT/$label.json" "$label"
}

run clean       "$WORK/runner"
run load_addr   "$OUT/r_load_addr"
run store_width "$OUT/r_store_width"
run reg_clobber "$OUT/r_reg_clobber"
run far_store   "$OUT/r_far_store"
run equiv       "$OUT/r_equiv"
run unseeded    "$OUT/r_load_addr" --no-seed
run heap_off    "$WORK/runner" --no-heap
run fault_move  "$OUT/r_fault_move"
run fault_hide  "$OUT/r_fault_hide"
run no_fault    "$WORK/runner" --no-fault-equiv
echo "reports in $OUT"
