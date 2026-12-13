/* filters.c - routines written once, run on the Pi's ARM core when Aurora68 Native is there and on the 68k when
 * it is not (sdk/native/a68dual.h, mkdual.py; Aurora68 Dual Example, dualdemo.c). MPL-2.0.
 *
 *     python3 sdk/native/mkdual.py sdk/native/examples/dual/filters.c -o build/dual
 *
 * makes build/dual/filters_dual.c (compile it into the program instead of this file) and filters_dual.h. */
#include "a68dual.h"

/* each byte turned upside down: a picture's negative */
A68_DUAL void invert(uint8_t *p A68_LEN(n), uint32_t n)
{
	uint32_t i;
	for (i = 0; i < n; i++)
		p[i] = (uint8_t)~p[i];
}

/* a 3 x 3 box blur of a grey picture, one byte a pixel; the edge pixels are copied */
A68_DUAL void blur(const uint8_t *src A68_LEN(rowbytes * h), uint8_t *dst A68_LEN(rowbytes * h),
                   uint32_t w, uint32_t h, uint32_t rowbytes)
{
	uint32_t x, y;
	for (y = 0; y < h; y++) {
		const uint8_t *s = src + y * rowbytes;
		uint8_t *d = dst + y * rowbytes;
		const uint8_t *up, *down;
		if (y == 0 || y == h - 1) {
			memcpy(d, s, w);
			continue;
		}
		/* the rows above and below as pointers: s[x - rowbytes] with unsigned numbers would wrap round to the
		   right byte on the 68k but point 4 GB away on the 64-bit ARM (a68dual.h) */
		up = s - rowbytes;
		down = s + rowbytes;
		d[0] = s[0];
		for (x = 1; x + 1 < w; x++) {
			uint32_t sum = (uint32_t)up[x - 1] + up[x] + up[x + 1]
			             + s[x - 1] + s[x] + s[x + 1]
			             + down[x - 1] + down[x] + down[x + 1];
			d[x] = (uint8_t)(sum / 9);
		}
		if (w > 1)
			d[w - 1] = s[w - 1];
	}
}

/* the CRC-32 of a buffer (the one zip and PNG use), bit by bit: slow enough on a 68k to show the difference */
A68_DUAL uint32_t crc32(const void *data A68_BYTES(n), uint32_t n, uint32_t crc)
{
	const uint8_t *p = (const uint8_t *)data;
	uint32_t i;
	int32_t k;
	crc = ~crc;
	for (i = 0; i < n; i++) {
		crc ^= p[i];
		for (k = 0; k < 8; k++)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
	}
	return ~crc;
}

/* signed 16-bit samples: the sum of their squares, in 64 bits (the loudness of a sound) */
A68_DUAL uint64_t energy(const int16_t *samples A68_LEN(n), uint32_t n)
{
	uint64_t e = 0;
	uint32_t i;
	for (i = 0; i < n; i++)
		e += (uint64_t)((int32_t)samples[i] * samples[i]);
	return e;
}

/* the smallest sample, to show that negative results come back as such */
A68_DUAL int16_t lowest(const int16_t *samples A68_LEN(n), uint32_t n)
{
	int16_t m = 32767;
	uint32_t i;
	for (i = 0; i < n; i++)
		if (samples[i] < m)
			m = samples[i];
	return m;
}

/* pi from the integral of 4 / (1 + x * x) over [a, b] = [0, 1], midpoint rule: doubles in and out */
A68_DUAL double integrate(double a, double b, uint32_t steps)
{
	double h = (b - a) / steps, sum = 0;
	uint32_t i;
	for (i = 0; i < steps; i++) {
		double x = a + (i + 0.5) * h;
		sum += 4.0 / (1.0 + x * x);
	}
	return sum * h;
}

/* a float scaled: one word each way */
A68_DUAL float scale(float x, float by)
{
	return x * by;
}

/* a list built by the 68k program, walked here: the links are a68_addr (32 bits on both sides) followed with
   A68_PTR, as a Quake span or surface list would be (a68dual.h). Only the first node is a checked parameter. */
struct node {
	a68_addr next;          /* the next node's Mac address, 0 at the end */
	int32_t value;
};

A68_DUAL int32_t sum_list(const struct node *first A68_LEN(1), uint32_t max)
{
	int32_t sum = 0;
	const struct node *n = first;
	while (n && max--) {
		sum += n->value;
		n = A68_PTR(const struct node *, n->next);
	}
	return sum;
}
