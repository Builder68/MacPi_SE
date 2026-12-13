/* mac/native/demo_arm.c - the ARM half of Aurora68 Native Demo (demo.c, sdk/native/README.md). MPL-2.0.
 * Built for big-endian AArch64 and packed by sdk/native/mkblob.py into the image demo.c carries. Selectors:
 *   0  hello: a line in the Pi's log, returns 'ARM!'
 *   1  mandel(bits, rowbytes, w, h, iters): the picture into the Mac's buffer
 *   2  fault: reads an address nothing maps, to show that the call ends with a68nErrFault and the Mac goes on
 *   3  report(ticks68k, microsArm, same): the demo's result, a line in the Pi's log (for the testbed)
 */
#include "a68arm.h"
#include "mandel.h"

static uint32_t calls;          /* in the BSS: zeroed at load, kept between calls */
static const char *const verdict[] = { "DIFFERENT", "identical" };   /* pointers in data: moved by the kernel */

A68_MAIN(env, sel, a)
{
    calls++;
    switch (sel) {
    case 0:
        env->log("[NATIVE] demo: hello from ARM, interface %u, %u MB of Mac RAM\n", env->version, env->mac_ram >> 20);
        return 0x41524D21u;     /* 'ARM!' */
    case 1: {
        uint32_t rowbytes = a[1], w = a[2], h = a[3];
        uint8_t *bits = a68_mac(env, a[0], rowbytes * h);
        if (!bits || w > rowbytes * 8)
            return A68_BAD_ADDRESS;
        mandel_bits(bits, (int32_t)rowbytes, (int32_t)w, (int32_t)h, (int32_t)a[4]);
        return calls;
    }
    case 2:
        return *(volatile uint64_t *)(uintptr_t)0x00ff000000000000ull;
    case 3:
        env->log("[NATIVE] demo: 68k %u ms, ARM %u us, pictures %s, %u calls\n", a[0] * 1000u / 60u, a[1],
                 verdict[a[2] != 0], calls);
        return 0;
    }
    return A68_BAD_SELECTOR;
}
