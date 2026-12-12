#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# scc_clock_test.sh [BUILD_DIR] - the SE's SCC clock (emu68/src/psmac/psmac_scc_clock.h, docs/08 item 189) on the
# host: the Serial Driver's rates at 3.672 MHz and the character times the solo board paces its SCC by.
# Run by `make -C mac check`.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
B=${1:-$ROOT/mac/build}
mkdir -p "$B"
S=$ROOT/emu68/src/psmac
cc -std=c99 -O1 -Wall -Wextra -Werror -I "$S" -o "$B/scc_clock_test" "$ROOT/tools/scc_clock_test.c"
"$B/scc_clock_test"
