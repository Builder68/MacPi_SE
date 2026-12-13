/* a68arm_rt.c - the few library routines GCC calls by itself, for ARM images (sdk/native/README.md). MPL-2.0.
 * Compiled with -fno-builtin -fno-tree-loop-distribute-patterns, or GCC would turn these loops back into calls
 * to themselves. */
#include "a68arm.h"

void *memcpy(void *d, const void *s, size_t n)
{
    uint8_t *dp = d;
    const uint8_t *sp = s;
    while (n >= 8 && !(((uintptr_t)dp | (uintptr_t)sp) & 7)) {
        *(uint64_t *)dp = *(const uint64_t *)sp;
        dp += 8; sp += 8; n -= 8;
    }
    while (n--) *dp++ = *sp++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    uint8_t *dp = d;
    const uint8_t *sp = s;
    if (dp <= sp || dp >= sp + n) return memcpy(d, s, n);
    dp += n; sp += n;
    while (n--) *--dp = *--sp;
    return d;
}

void *memset(void *d, int c, size_t n)
{
    uint8_t *dp = d;
    while (n--) *dp++ = (uint8_t)c;
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const uint8_t *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}
