/* mac/native/demo_arm.c - the ARM half of Aurora68 Native Demo (demo.c, sdk/native/README.md). MPL-2.0.
 * Built for big-endian AArch64 and packed by sdk/native/mkblob.py into the image demo.c carries. Selectors:
 *   0  hello: a line in the Pi's log, returns 'ARM!'
 *   1  mandel(job): the picture the job describes (struct mandel_job in the Mac's memory) into its bitmap
 *   2  fault: reads an address nothing maps, to show that the call ends with a68nErrFault and the Mac goes on
 *   3  report(view, zoom, micros68k, microsArm, same, iters): one view's result, a line in the Pi's log
 *   20 mandel8(job addr): the same picture in colour, one byte a pixel (mandel_job_run8)
 *   21 asks(n, ms): asks the Mac n times (code 'ASK1', i), working ms milliseconds before each, and adds up the
 *      answers; floating point and the callee-saved registers must come through every ask. Returns the sum, or
 *      0xBAD0000 + what went wrong.
 *   4-19 the crash tests (View > Crash Tests): each misbehaves in one way an ARM program can; the kernel must end the
 *        call (a68nErrFault, or a68nErrTimeout for the loops) or, for 16 and 17, let it finish, and the Mac must go
 *        on. a[0] is the Mac's ROMBase, a[1] a block of the Mac's RAM.
 */
#include "a68arm.h"
#include "mandel.h"

static uint32_t calls;
static volatile uint32_t sink;          /* in the BSS: zeroed at load, kept between calls */
static const char *const verdict[] = { "DIFFERENT", "identical" };   /* pointers in data: moved by the kernel */

/* deep enough to run off the 256 KiB stack into its guard page */
static __attribute__((noinline)) uint32_t deep(uint32_t n)
{
    volatile uint8_t pad[1024];
    pad[0] = (uint8_t)n;
    if (n == 0xffffffffu)
        return 0;
    return deep(n + 1) + pad[0];
}

static uint64_t crash(const A68Env *env, uint32_t sel, const uint32_t *a)
{
    switch (sel) {
    case 4:  for (;;) __asm__ volatile("");                                     /* an endless loop */
    case 5:  for (;;) sink += (uint32_t)env->micros();                          /* an endless loop of kernel calls */
    case 6:  return deep(0);                                                    /* stack overflow */
    case 7:  *(volatile uint64_t *)(uintptr_t)0xffffff9000080000ull = 0; return 0;      /* the kernel's memory */
    case 8: {                                                                   /* the Mac's ROM: readable, not writable */
        volatile uint32_t *rom = a68_mac(env, a[0], 4);
        if (!rom) return A68_BAD_ADDRESS;
        *rom = 0;
        return 0;
    }
    case 9:  __asm__ volatile("msr sctlr_el1, xzr"); return 0;                  /* a privileged instruction */
    case 10: __asm__ volatile(".inst 0x00000000"); return 0;                    /* an undefined one (UDF) */
    case 11: __asm__ volatile("msr daifclr, #2"); return 0;                     /* unmask the interrupts */
    case 12: __asm__ volatile("wfi"); return 0;                                 /* sleep until an interrupt */
    case 13: {                                                                  /* run the Mac's RAM as ARM code */
        void (*f)(void) = (void (*)(void))a68_mac(env, a[1], 64);
        if (!f) return A68_BAD_ADDRESS;
        f();
        return 0;
    }
    case 14: ((void (*)(void))(uintptr_t)0xffffff8000080000ull)(); return 0;   /* run the kernel's code */
    case 15: __asm__ volatile("mov x30, #0x1234\n\tret"); return 0;          /* return to Mac low memory */
    case 16:                                                                    /* bad pointers to env->log */
        env->log((const char *)(uintptr_t)0xffffff9000000000ull);
        env->log("[NATIVE] demo: crash test 16, a bad string: %s; a null one: %s; numbers %d %u %x %08x\n",
                 (const char *)(uintptr_t)0xffffff8000000000ull, (const char *)0, -42, 42u, 0xbeefu, 0x1234u);
        return 0x600d;
    case 17:                                                                    /* every register the kernel keeps for */
        __asm__ volatile(                                                       /* the JIT, FPCR and TPIDR_EL0 scrambled */
            "mov x12, #0xdead\n\tmov x13, x12\n\tmov x14, x12\n\tmov x15, x12\n\tmov x16, x12\n\t"
            "mov x17, x12\n\tmov x18, x12\n\tmov x19, x12\n\tmov x20, x12\n\tmov x21, x12\n\t"
            "mov x22, x12\n\tmov x23, x12\n\tmov x24, x12\n\tmov x25, x12\n\tmov x26, x12\n\t"
            "mov x27, x12\n\tmov x28, x12\n\tmsr tpidr_el0, x12\n\tmov x12, #0x03c00000\n\tmsr fpcr, x12\n\t"
            "movi v19.16b, #0xaa\n\tmovi v20.16b, #0xaa\n\tmovi v26.16b, #0xaa"
            ::: "x12", "x13", "x14", "x15", "x16", "x17", "x18", "x19", "x20", "x21", "x22", "x23", "x24", "x25",
                "x26", "x27", "x28", "v19", "v20", "v26", "memory");
        return 0xc0de;
    case 18: __builtin_trap();                                                  /* BRK */
    case 19: return *(volatile uint8_t *)(uintptr_t)0x50f00000u;                /* the Mac's VIA: emulated I/O */
    }
    return A68_BAD_SELECTOR;
}

A68_MAIN(env, sel, a)
{
    calls++;
    switch (sel) {
    case 0:
        env->log("[NATIVE] demo: hello from ARM, interface %u, %u MB of Mac RAM\n", env->version, env->mac_ram >> 20);
        return 0x41524D21u;     /* 'ARM!' */
    case 1: {
        const struct mandel_job *j = a68_mac(env, a[0], sizeof *j);
        uint8_t *bits;
        if (!j || j->w <= 0 || j->h <= 0 || j->w > j->rowbytes * 8 || j->iters <= 0)
            return A68_BAD_ADDRESS;
        bits = a68_mac(env, j->bits, (uint32_t)(j->rowbytes * j->h));
        if (!bits)
            return A68_BAD_ADDRESS;
        mandel_job_run(j, bits);
        return calls;
    }
    case 20: {
        const struct mandel_job *j = a68_mac(env, a[0], sizeof *j);
        uint8_t *pix;
        if (!j || j->w <= 0 || j->h <= 0 || j->w > j->rowbytes || j->iters <= 0)
            return A68_BAD_ADDRESS;
        pix = a68_mac(env, j->bits, (uint32_t)(j->rowbytes * j->h));
        if (!pix)
            return A68_BAD_ADDRESS;
        mandel_job_run8(j, pix);
        return calls;
    }
    case 21: {
        uint64_t sum = 0, t;
        double f = 1.0;
        uint32_t i, n = a[0], ms = a[1];
        register uint64_t keep __asm__("x23") = 0x5a5a5a5a12345678ull;
        if (n > 1000 || ms > 1000)
            return 0xBAD0001;
        for (i = 0; i < n; i++) {
            t = env->micros();
            while (env->micros() - t < (uint64_t)ms * 1000u)
                f = f * 1.0000001 + 0.0000001;          /* work, in a floating-point register across the ask */
            __asm__ volatile("" : "+r"(keep));
            uint32_t v = a68_ask(env, 0x41534B31u, i, n, 0, 0, 0);
            __asm__ volatile("" : "+r"(keep));
            if (v == 0xffffffffu)
                return 0xBAD0002;
            sum += v;
        }
        if (keep != 0x5a5a5a5a12345678ull)
            return 0xBAD0003;
        if (!(f > 1.0))
            return 0xBAD0004;
        env->log("[NATIVE] demo: %u asks answered, sum %u\n", n, (uint32_t)sum);
        return sum;
    }
    case 2:
        return *(volatile uint64_t *)(uintptr_t)0x00ff000000000000ull;
    case 3:
        if (a[2] == 0)
            env->log("[NATIVE] demo: view %u, zoom %u, %u steps: ARM %u us (68k not run)\n", a[0], a[1], a[5], a[3]);
        else
            env->log("[NATIVE] demo: view %u, zoom %u, %u steps: 68k %u ms, ARM %u us, %u times as fast, pictures %s\n",
                     a[0], a[1], a[5], a[2] / 1000u, a[3], a[3] ? a[2] / a[3] : 0, verdict[a[4] != 0]);
        return 0;
    }
    return crash(env, sel, a);
}
