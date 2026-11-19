#!/bin/sh
# Reproduce the lifted-code differential and its mutation controls, in the strongest
# configuration the rig supports today: whole-image CRC comparison, local branches, lifted
# callees, and only functions the built spine can actually dispatch.
#
#   sh tools/pc_lift_emu_controls.sh [work-dir]
#
# work-dir must already contain the rebuilt spine object, pe_loader.o, the compiled runner (from
# tools/pc_lift_testrunner.c) and the reconstructed image — the exact build recipe is in the
# header of tools/pc_lift_harness.c. Override LIFT/IMAGE/SPINE/RUNTIME/DISPATCH as needed.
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
#                 on every test it runs (0 mismatches) while comparing fewer tests (120 vs 125): the
#                 synthetic heap only has to add coverage, never change a verdict. Expected rows:
#                 clean/load_addr/store_width/reg_clobber/far_store/equiv 125 compared, the four
#                 mutants 3 mismatches each, equiv 0, unseeded 123 & 0, heap_off 120 & 0.
set -eu

WORK=${1:-/tmp/tmnt_pc/harness2}
LIFT=${LIFT:-/tmp/tmnt_pc/lifted_combined/recomp_candidates.c}
IMAGE=${IMAGE:-/tmp/tmnt_pc/TMNTGame_static_unpacked.exe}
SPINE=${SPINE:-/tmp/tmnt_pc/lift_spine_v2/tmnt_lift_spine_partial.o}
DISPATCH=${DISPATCH:-/tmp/tmnt_pc/lift_spine_v2/recomp_dispatch.c}
RUNTIME=${RUNTIME:-/tmp/pcrecomp/runtime}
DIFF_ARGS=${DIFF_ARGS:---functions 500 --vectors 3 --min-insns 1 --branches --calls --memhash --max-bytes 48}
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

run() { # label  runner-path  extra-args...
  label=$1; shift; exe=$1; shift
  # shellcheck disable=SC2086
  python3 "$TOOL" --lift "$LIFT" --image "$IMAGE" --runner "$exe" --dispatch "$DISPATCH" \
      $DIFF_ARGS --report "$OUT/$label.json" "$@" >/dev/null 2>&1 ||
    { echo "$label: differential run failed"; return 1; }
  # read the report file, not stdout: the tool prints its selection summary before the JSON
  python3 -c "import json,sys
d=json.load(open(sys.argv[1]))
print(f\"{sys.argv[2]:12s} compared={d['compared']:4d} mismatches={d['mismatches']:3d} match={d['match_rate_pct']:6.2f}%\")" "$OUT/$label.json" "$label"
}

run clean       "$WORK/runner"
run load_addr   "$OUT/r_load_addr"
run store_width "$OUT/r_store_width"
run reg_clobber "$OUT/r_reg_clobber"
run far_store   "$OUT/r_far_store"
run equiv       "$OUT/r_equiv"
run unseeded    "$OUT/r_load_addr" --no-seed
run heap_off    "$WORK/runner" --no-heap
echo "reports in $OUT"
