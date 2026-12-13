#!/bin/sh
# test/m68krun.sh - build test/m68krun (the 68k engine with host/hostmain.c's steps) and run it under qemu-m68k.
#   [TEST=1] test/m68krun.sh W H [DEPTH] step...
# Build the engine first: make T=m68k (TEST=1: the image made with TEST_CA=, engine68k-test.o).
# SPDX-License-Identifier: GPL-2.0-only
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
SDK=$HERE/../../sdk/native
B=$HERE/build/m68k
S=${TEST:+-test}
NS=$HERE/deps/netsurf-all-3.11/netsurf
m68k-linux-gnu-gcc -m68020 -O1 -std=gnu99 -static -Wall -Wno-unused-parameter -I"$HERE/compat-m68k" -I"$SDK" \
	-I"$HERE/engine" -I"$NS" -I"$NS/include" -Dnsb_main=m68k_main -o "$B/m68krun$S" "$HERE/test/m68krun.c" \
	"$HERE/host/hostmain.c" "$HERE/engine/plat_host.c" "$B/engine68k$S.o" 2>&1 | grep -v "getaddrinfo\|in function" >&2 || true
exec qemu-m68k "$B/m68krun$S" "$HERE/build/gen/fonts.bin" "$@"
