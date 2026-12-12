#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Card P's CPLD against BBU.v, a cycle-exact re-implementation of the SE's gate array (tb/tb_card_bbu.v). BBU.v
# is not in this repository: BBU=/path/to/BBU.v names it, and without it this script says so and exits 0.
# Runs the C8M lag and Pi clock corners, the reference 68000 that calibrates the checkers, then three broken
# copies of the design the testbench must catch. Needs Icarus Verilog (IVERILOG, VVP as in run_tests.sh).
set -e
cd "$(dirname "$0")"
IVERILOG=${IVERILOG:-iverilog}
VVP=${VVP:-vvp}
BBU=${BBU:-../../../reference/BBU.v}
if [ ! -f "$BBU" ]; then echo "BBU.v not found (BBU=$BBU): skipped"; exit 0; fi
OUT=${TMPDIR:-/tmp}/aurora68_bbu_tb.$$
status=0
run() {   # $1 label, $2 iverilog -P options, $3 design file
    "$IVERILOG" -g2005 $2 -o "$OUT.vvp" "$BBU" "$3" tb/tb_card_bbu.v
    "$VVP" -n "$OUT.vvp" > "$OUT.log"
    if grep -q '^PASS$' "$OUT.log"; then r=pass; else r=FAIL; status=1; fi
    printf '%-58s %s  %s\n' "$1" "$r" "$(grep -E '^[0-9]+ checks' "$OUT.log")"
    grep -E '^  (/AS fell|hold|read data)' "$OUT.log" | sed 's/^/    /'
}
T="-Ptb_bbu.TCO=5.0"
run "card, C8M 10 ns late, 200 MHz"                    "$T -Ptb_bbu.LAG=10.0" aurora68_pds.v
run "card, C8M 30 ns late, 200 MHz"                    "$T -Ptb_bbu.LAG=30.0" aurora68_pds.v
run "card, C8M 10 ns late, 100 MHz"                    "$T -Ptb_bbu.LAG=10.0 -Ptb_bbu.PI_HALF=5.0" aurora68_pds.v
run "card, C8M 30 ns late, 100 MHz, C8M_STAGES=2"      "$T -Ptb_bbu.LAG=30.0 -Ptb_bbu.PI_HALF=5.0 -Ptb_bbu.C8M_STAGES=2" aurora68_pds.v
run "reference 68000, /AS 30 ns after C8M"             "-Ptb_bbu.MASTER=1" aurora68_pds.v
run "reference 68000, /AS 60 ns after C8M (its limit)" "-Ptb_bbu.MASTER=1 -Ptb_bbu.REF_TAS=60.0" aurora68_pds.v
mutant() {
    python3 - "$1" "$2" "$OUT.mut.v" <<'PY'
import sys
s = open('aurora68_pds.v').read()
a, b = sys.argv[1], sys.argv[2]
assert a in s, 'mutation anchor not found'
open(sys.argv[3], 'w').write(s.replace(a, b, 1))
PY
    "$IVERILOG" -g2005 $T -o "$OUT.mut.vvp" "$BBU" "$OUT.mut.v" tb/tb_card_bbu.v
    if "$VVP" -n "$OUT.mut.vvp" | grep -q '^PASS$'; then echo "MUTANT NOT CAUGHT: $3"; status=1; else echo "mutant caught: $3"; fi
}
mutant "      S_S6: begin
        if (c8m_falling) begin" "      S_S6: begin
        if (1) begin" "read latch closed at once after /DTACK (the classic early sample)"
mutant "      S_S1: begin
        if (c8m_rising) begin" "      S_S1: begin
        if (c8m_falling) begin" "/AS asserted on a falling edge (S3)"
mutant "        if (txn_delay[2]) begin           // writes (transparent while its strobe is high) can then never reach
          PI_TXN_IN_PROGRESS <= 1'b0;     // the bus of the cycle that is ending (tb/tb_card_bbu.v, fast Pi)
          d_wr_oe <= 1'b0;
          a_oe <= 1'b0;
        end" "        if (txn_delay[1]) PI_TXN_IN_PROGRESS <= 1'b0;
        if (c8m_rising) begin d_wr_oe <= 1'b0; a_oe <= 1'b0; end" "address and data driven to S0's end, past the Pi's next latch write (before 12 December 2026)"
rm -f "$OUT.vvp" "$OUT.log" "$OUT.mut.v" "$OUT.mut.vvp"
exit $status
