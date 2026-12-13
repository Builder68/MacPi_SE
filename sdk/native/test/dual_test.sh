#!/bin/sh
# dual_test.sh - mkdual.py end to end on Linux (MPL-2.0): examples/dual/filters.c built by mkdual.py, its Mac half
# compiled for the 68k and run under qemu-m68k, its ARM half under qemu-aarch64_be, the two sharing a file as the
# Mac's RAM. Needs m68k-linux-gnu-gcc (with its libc), aarch64-linux-gnu-gcc, qemu-m68k, qemu-aarch64_be.
#   sdk/native/test/dual_test.sh [BUILD_DIR]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
SDK=$(dirname "$HERE")
B=${1:-$SDK/build/dual-test}
mkdir -p "$B"
B=$(cd "$B" && pwd)
python3 "$SDK/mkdual.py" "$SDK/examples/dual/filters.c" -o "$B" >/dev/null
ARMF="-mbig-endian -march=armv8-a -O2 -std=gnu99 -ffreestanding -fno-pic -fno-pie -mno-outline-atomics -fno-stack-protector -fno-asynchronous-unwind-tables -fno-math-errno -Wall -Wno-unused-parameter -Wno-unused-function"
# the ARM half again, with its trap turned into a jump back to the host (the kernel would end the call)
aarch64-linux-gnu-gcc $ARMF -I"$SDK" -I"$SDK/examples/dual" -D'__builtin_trap()=a68d_test_trap()' \
    -include "$HERE/dual_trap.h" -c -o "$B/filters_arm_host.o" "$B/filters_arm.c"
aarch64-linux-gnu-gcc $ARMF -I"$SDK" -c -o "$B/dual_arm_host.o" "$HERE/dual_arm_host.c"
aarch64-linux-gnu-ld -EB -static -o "$B/dual_arm_host" "$B/dual_arm_host.o" "$B/filters_arm_host.o" "$B/a68arm_rt.o"
m68k-linux-gnu-gcc -m68020 -O2 -std=gnu99 -static -Wall -Wno-unused-function -I"$SDK" -I"$B" -I"$SDK/examples/dual" \
    -o "$B/dual_mac_test" "$HERE/dual_mac_test.c"
rm -f "$B/shared" "$B/req" "$B/rep"
dd if=/dev/zero of="$B/shared" bs=1M count=16 2>/dev/null
mkfifo "$B/req" "$B/rep"
qemu-aarch64_be "$B/dual_arm_host" "$B/shared" "$B/req" "$B/rep" &
ARM=$!
st=0
qemu-m68k "$B/dual_mac_test" "$B/shared" "$B/req" "$B/rep" || st=1
wait $ARM || st=1
qemu-m68k "$B/dual_mac_test" "$B/shared" "$B/req" "$B/rep" none || st=1
# the same source with --arm-only: no 68k copy, the ARM core or nothing (the ARM half is the same)
python3 "$SDK/mkdual.py" "$SDK/examples/dual/filters.c" -o "$B/arm-only" --arm-only --no-build >/dev/null
cp "$B/filters_armc.h" "$B/arm-only/"
m68k-linux-gnu-gcc -m68020 -O2 -std=gnu99 -static -Wall -Wno-unused-function -DA68_TEST_ARM_ONLY -I"$SDK" \
    -I"$B/arm-only" -I"$SDK/examples/dual" -o "$B/dual_armonly_test" "$HERE/dual_mac_test.c"
qemu-aarch64_be "$B/dual_arm_host" "$B/shared" "$B/req" "$B/rep" &
ARM=$!
qemu-m68k "$B/dual_armonly_test" "$B/shared" "$B/req" "$B/rep" || st=1
wait $ARM || st=1
qemu-m68k "$B/dual_armonly_test" "$B/shared" "$B/req" "$B/rep" none || st=1
# the C library (--libc): files, memory and maths through the Mac's asks, served by a68serve.h on Linux files
python3 "$SDK/mkdual.py" "$HERE/libtest.c" -o "$B/libc" --arm-only --libc >/dev/null
aarch64-linux-gnu-gcc $ARMF -I"$SDK" -I"$SDK/libc/include" -I"$HERE" -D'__builtin_trap()=a68d_test_trap()' \
    -include "$HERE/dual_trap.h" -c -o "$B/libc/libtest_arm_host.o" "$B/libc/libtest_arm.c"
aarch64-linux-gnu-ld -EB -static -o "$B/libc_arm_host" "$B/dual_arm_host.o" "$B/libc/libtest_arm_host.o" \
    "$B/libc/a68libc.o" "$B/libc/a68math.o" "$B/libc/a68setjmp.o" "$B/libc/a68arm_rt.o"
m68k-linux-gnu-gcc -m68020 -O2 -std=gnu99 -static -Wall -Wno-unused-function -Wno-unused-variable -DA68_TEST_LIBC \
    -I"$SDK" -I"$B/libc" -I"$HERE" -o "$B/libc_mac_test" "$HERE/dual_mac_test.c" -lm
qemu-aarch64_be "$B/libc_arm_host" "$B/shared" "$B/req" "$B/rep" &
ARM=$!
(cd "$B" && qemu-m68k "$B/libc_mac_test" "$B/shared" "$B/req" "$B/rep") || st=1
wait $ARM || st=1
rm -f "$B/shared" "$B/req" "$B/rep"
exit $st
