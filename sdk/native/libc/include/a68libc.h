/* a68libc.h - the SDK's C library for ARM code (sdk/native/README.md "The C library"). MPL-2.0.
 * The usual headers (stdio.h, stdlib.h, string.h, math.h, ctype.h, setjmp.h, time.h, unistd.h...) come from here
 * when mkdual.py is given --libc; this one has what belongs to Aurora68. Built -ffreestanding: the common string
 * and maths calls are the compiler's built-ins, so they stay inline. */
#ifndef A68LIBC_H
#define A68LIBC_H
#include <stddef.h>
#include <stdint.h>
#include <stdarg.h>
#include "a68arm.h"

/* the kernel's env during a call (a68arm.h: log, micros, mac_ptr, ask); the dispatcher sets it at each call */
void a68libc_enter(const A68Env *env);
const A68Env *a68_env(void);
#endif
