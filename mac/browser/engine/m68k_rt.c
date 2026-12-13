/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/m68k_rt.c - the routines GCC calls by itself, for the engine's 68k build (the ARM build has the
 * SDK's a68arm_rt.c): memcpy, memmove, memset, memcmp, a long word at a time where both ends allow. Compiled with
 * -fno-builtin -fno-tree-loop-distribute-patterns, or GCC would turn the loops back into calls to themselves.
 */
#include <stddef.h>
#include <stdint.h>

void *memcpy(void *d, const void *s, size_t n)
{
	uint8_t *dp = d;
	const uint8_t *sp = s;
	if (!(((uintptr_t)dp | (uintptr_t)sp) & 1)) {
		while (n >= 16) {
			((uint32_t *)dp)[0] = ((const uint32_t *)sp)[0];
			((uint32_t *)dp)[1] = ((const uint32_t *)sp)[1];
			((uint32_t *)dp)[2] = ((const uint32_t *)sp)[2];
			((uint32_t *)dp)[3] = ((const uint32_t *)sp)[3];
			dp += 16; sp += 16; n -= 16;
		}
		while (n >= 4) {
			*(uint32_t *)dp = *(const uint32_t *)sp;
			dp += 4; sp += 4; n -= 4;
		}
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
	if (!((uintptr_t)dp & 1) && n >= 8) {
		uint32_t v = (uint8_t)c * 0x01010101u;
		while (n >= 4) {
			*(uint32_t *)dp = v;
			dp += 4; n -= 4;
		}
	}
	while (n--) *dp++ = (uint8_t)c;
	return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
	const uint8_t *x = a, *y = b;
	for (; n; n--, x++, y++)
		if (*x != *y) return *x - *y;
	return 0;
}
