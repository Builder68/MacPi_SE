/* a68dual.h - one C source, two builds: the Pi's ARM core when Aurora68 Native is there, the 68k when it is not
 * (sdk/native/README.md, "One source for both"). MPL-2.0.
 *
 * Write the routines once, in plain C, and mark the ones the program calls:
 *
 *     #include "a68dual.h"
 *
 *     A68_DUAL void invert(uint8_t *p A68_LEN(n), uint32_t n)
 *     {
 *         uint32_t i;
 *         for (i = 0; i < n; i++)
 *             p[i] = (uint8_t)~p[i];
 *     }
 *
 * then run   python3 sdk/native/mkdual.py filters.c -o build/   which makes:
 *     build/filters_dual.c   the Mac half: compile it into the program INSTEAD of filters.c
 *     build/filters_dual.h   what the program includes: the routines, filters_dual_stop() and friends
 *     build/filters_armc.h   the ARM half, built and packed (filters_dual.c includes it)
 *
 * The program calls invert(buffer, length) as usual. The first call loads the ARM half if the "Aurora68 Native"
 * extension is there and the kernel allows native calls (not in Classic Mode); from then on every call runs on the
 * ARM core, or on the 68k when there is no ARM to use. Call filters_dual_stop() before quitting.
 * With mkdual.py --arm-only there is no 68k copy: without the ARM the routines do nothing and filters_dual_mode()
 * answers a68DualNone. Use it only for work that is no use at a 68k's speed.
 *
 * What a marked routine may have, so that both halves agree (mkdual.py checks it):
 *   - parameters and result: int8_t..int64_t, uint8_t..uint64_t, float, double, void (result only), and pointers
 *     to any of these, to void or to a struct. At most six 32-bit words of parameters (a 64-bit type or a double
 *     takes two). No int, long, short or char in a marked routine's parameters: their sizes differ between the
 *     compilers (an ARM long is 64 bits, a THINK C int 16).
 *   - every pointer says how much it points at: A68_LEN(count) in elements, or A68_BYTES(bytes), an expression of
 *     the other, non-pointer parameters. The ARM half checks that the whole range is the Mac's RAM in one piece; if
 *     it is not (a ROM table, a NuBus frame buffer), that call runs on the 68k instead. A null pointer stays null.
 *   - structs pointed at must be laid out alike on both: 68k GCC aligns 32-bit fields to 2 bytes, ARM to 4, so use
 *     only 32-bit fields, or put the 64-bit and 32-bit ones first.
 * Inside, the code is ordinary C with these limits: no Toolbox calls (the ARM cannot make them), no library but
 * memcpy, memset, memmove and memcmp (both halves have those), no int or long where the size matters, and no
 * state kept in static variables between calls (the ARM half and the 68k half each have their own copy).
 * Pointers are 32 bits on the 68k and 64 on the ARM: an index that goes below zero in unsigned arithmetic,
 * p[x - rowbytes] with x and rowbytes uint32_t, wraps round to the right byte on the 68k and points 4 GB away on
 * the ARM (the call then stops with a fault, and that call runs on the 68k). Use int32_t for such indexes, or a
 * pointer to the row (up = p - rowbytes; up[x]).
 * double: THINK C and MPW must be set to 8-byte doubles for double parameters and results.
 */
#ifndef A68DUAL_H
#define A68DUAL_H

#if defined(__GNUC__) || defined(A68_HAVE_STDINT) || (defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L)
#include <stdint.h>
#include <stddef.h>
#else
/* THINK C, MPW C, older CodeWarrior: no stdint.h (define A68_HAVE_STDINT if yours has one); no 64-bit types */
typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef long int32_t;
typedef unsigned long uint32_t;
typedef unsigned long uintptr_t;
#include <stddef.h>
#endif

/* A Mac address kept inside a struct that both halves read: pointers are 4 bytes on the 68k and 8 on the ARM, so
   such a struct holds a68_addr (32 bits), made with A68_ADDR(p) and followed with A68_PTR(type, address). The ARM
   code sees the Mac's memory at the Mac's own addresses, so both are casts and cost nothing. The address must be a
   clean 32-bit one (StripAddress it in 24-bit mode). Unlike the parameters, nothing checks it: a bad one stops the
   call with a fault, and that call runs on the 68k instead. */
typedef uint32_t a68_addr;
#define A68_ADDR(p)        ((a68_addr)(uintptr_t)(p))
#define A68_PTR(type, a)   ((type)(uintptr_t)(a))

/* marks a routine for mkdual.py; each half's copy is static to its own file */
#define A68_DUAL static
/* after a pointer parameter: how many elements, or bytes, it points at */
#define A68_LEN(count)
#define A68_BYTES(bytes)

/* the library both halves have */
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int memcmp(const void *a, const void *b, size_t n);

/* how the routines run (NAME_dual_mode, NAME_dual_use) */
enum {
    a68DualAuto = 0,    /* the ARM core when there is one, else the 68k (the default) */
    a68Dual68k  = 1,    /* the 68k: for comparing, timing, or when the ARM half misbehaves */
    a68DualArm  = 2,    /* answered by NAME_dual_mode: the routines run on the ARM core */
    a68DualNone = 3     /* answered by NAME_dual_mode in a mkdual.py --arm-only build: no ARM core, so the routines
                           do nothing and return 0 (the program should say it needs Aurora68 Native) */
};

#endif
