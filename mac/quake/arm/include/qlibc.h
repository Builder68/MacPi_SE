/* qlibc.h - the little C library under Quake's ARM image (mac/quake/arm/qlibc.c, qmath.c). GPL-2.0-or-later.
 * Only what the engine uses: strings, printf and scanf with floating point, FILE over the Mac's File Manager
 * (asks, mac/quake/README.md), a few maths functions, setjmp. Built -ffreestanding; the common string and maths
 * calls are mapped to the compiler's built-ins here so that they stay inline. */
#ifndef QLIBC_H
#define QLIBC_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#endif
