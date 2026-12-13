/* SPDX-License-Identifier: GPL-2.0-only
 * mac/browser/compat-m68k/setjmp.h - setjmp for the 68k engine (engine/m68k_setjmp.S): the SDK's setjmp.h is the ARM's.
 * The buffer: d2-d7, a2-a6, sp, the return address (13 longs), then fp2-fp7 (6 x 12 bytes). */
#ifndef _SETJMP_H
#define _SETJMP_H
typedef unsigned long jmp_buf[13 + 18];
int setjmp(jmp_buf b) __attribute__((returns_twice));
void longjmp(jmp_buf b, int v) __attribute__((noreturn));
#endif
