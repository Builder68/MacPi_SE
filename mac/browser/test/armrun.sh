#!/bin/sh
# test/armrun.sh - build test/armrun (the ARM image's test loader) and run the ARM image under qemu-aarch64_be.
#   test/armrun.sh W H [DEPTH] step...      (steps as host/hostmain.c's; build the image first: make T=arm)
# SPDX-License-Identifier: GPL-2.0-only
set -e
HERE=$(cd "$(dirname "$0")/.." && pwd)
SDK=$HERE/../../sdk/native
B=$HERE/build/arm
if [ ! -x "$B/armrun" ] || [ "$HERE/test/armrun.c" -nt "$B/armrun" ]; then
	aarch64-linux-gnu-gcc -mbig-endian -march=armv8-a -O1 -ffreestanding -nostdlib -static -fno-pic -fno-pie \
		-fno-stack-protector -fno-builtin -I"$SDK" -I"$HERE/engine" -Wall -Wno-unused-parameter \
		-Wl,-EB -o "$B/armrun" "$HERE/test/armrun.c"
fi
exec qemu-aarch64_be "$B/armrun" "$B/engine${TEST:+-test}.bin" "$HERE/build/gen/fonts.bin" "$@"
