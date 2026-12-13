/* a68arm.h - the ARM side of a native call from the Mac on Aurora68 (sdk/native/README.md). MPL-2.0.
 *
 * An image has one entry point, a68_main, which the kernel calls on the Pi's core 0 while the 68k waits:
 *
 *     #include "a68arm.h"
 *     A68_MAIN(env, sel, a)
 *     {
 *         switch (sel) {
 *         case 1: {
 *             uint8_t *pixels = a68_mac(env, a[0], a[1] * a[2]);   // a Mac pointer and how many bytes
 *             if (!pixels) return A68_BAD_ADDRESS;
 *             ...
 *             return 0;
 *         }
 *         }
 *         return A68_BAD_SELECTOR;
 *     }
 *
 * Compile for big-endian AArch64 (the Pi runs big-endian, as the 68k: Mac data needs no byte swapping) and pack
 * the result with mkblob.py; the README has the commands. The code runs unprivileged (EL0) in a space of its own:
 * its image, a 256 KiB stack, and the Mac's RAM (a68_mac). A bad pointer, an undefined or privileged instruction
 * or running off the stack ends the call with a68nErrFault on the Mac and a line in the Pi's log; a call longer
 * than mac.native.limit (2 s) ends with a68nErrTimeout. Neither harms the Pi or the Mac. No libc: a68arm_rt.c has memcpy, memset,
 * memmove and memcmp; floating point (double, float) and NEON work; long double does not (no library).
 * Sizes differ from the Mac's: Mac "long" is uint32_t here, Mac "int" is 16 or 32 bits depending on the Mac
 * compiler. Use the stdint types in anything both sides read.
 */
#ifndef A68ARM_H
#define A68ARM_H
#include <stdint.h>
#include <stddef.h>

#if !defined(__AARCH64EB__)
#error "a68arm.h: compile with -mbig-endian (aarch64 big-endian), see sdk/native/README.md"
#endif

/* what the kernel gives the image (psmac_native.h, struct a68n_env); grows at the end only */
typedef struct A68Env {
    uint32_t version;                                   /* 2: ask */
    uint32_t mac_ram;                                   /* bytes of the Mac's RAM */
    void     (*log)(const char *fmt, ...);              /* a line to the Pi's log; printf's %d %u %x %s %p %c (64 a call) */
    uint64_t (*micros)(void);                           /* microseconds since the Pi started */
    void    *(*mac_ptr)(uint32_t addr, uint32_t len);   /* see a68_mac */
    uint32_t (*ask)(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4);   /* see a68_ask */
} A68Env;

/* Stop here and ask the Mac (version 2 on, A68NativeStart/Resume in a68native.h): the call answers a68nAsks with
   code and a0-a4, the Mac does what is asked and resumes the call, and this returns its answer, with every register
   and the stack as they were. The time limit applies to each part on its own. 0xFFFFFFFF: not now (another call
   already waits for an answer, or the kernel is older). What the codes mean is the program's own affair. */
static inline uint32_t a68_ask(const A68Env *env, uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                               uint32_t a4)
{
    if (env->version < 2)
        return 0xffffffffu;
    return env->ask(code, a0, a1, a2, a3, a4);
}

/* the Mac's address addr as a pointer the ARM code can use, if all len bytes are the Mac's RAM in one piece
   (a Ptr from NewPtr, a locked Handle's block, a pixel buffer); NULL if not. 24-bit addresses are fine. */
static inline void *a68_mac(const A68Env *env, uint32_t addr, uint32_t len)
{
    return env->mac_ptr(addr, len);
}

/* results the examples use; the Mac sees whatever 64 bits a68_main returns */
#define A68_BAD_SELECTOR  ((uint64_t)(int64_t)-1000)
#define A68_BAD_ADDRESS   ((uint64_t)(int64_t)-1001)

/* the entry point: env, the selector, and the six arguments as an array a[0..5] */
#define A68_MAIN(env, sel, a)                                                                                   \
    static uint64_t a68_body(const A68Env *env, uint32_t sel, const uint32_t *a);                               \
    uint64_t a68_main(const A68Env *env, uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,      \
                      uint32_t a4, uint32_t a5) __attribute__((section(".text.a68_main")));                     \
    uint64_t a68_main(const A68Env *env, uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,      \
                      uint32_t a4, uint32_t a5)                                                                 \
    {                                                                                                           \
        uint32_t args[6] = { a0, a1, a2, a3, a4, a5 };                                                          \
        return a68_body(env, sel, args);                                                                        \
    }                                                                                                           \
    static uint64_t a68_body(const A68Env *env, uint32_t sel, const uint32_t *a)

void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);

#endif
