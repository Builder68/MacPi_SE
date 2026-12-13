/* mac/native/mandel.h - the Mandelbrot set as a one-bit picture, in 32-bit fixed point (MPL-2.0).
 * The same source is compiled for the 68k (demo.c) and for the Pi's ARM (demo_arm.c), so that the two pictures
 * can be compared bit for bit and the two times side by side (sdk/native/README.md). Fixed point rather than
 * doubles so that both give exactly the same answer: 8 integer bits (|z| stays below 7 until the test
 * stops it), 24 fraction bits, products in 64 bits (one MULS.L on a 68020). */
#ifndef MANDEL_H
#define MANDEL_H
#include <stdint.h>

#define MANDEL_F  24
#define MANDEL_FIX(x) ((int32_t)((x) * (double)(1L << MANDEL_F)))

/* w x h pixels into bits (rowbytes a row, the Mac's bitmap order: the leftmost pixel in a byte's top bit),
   over -2.25..0.75 by -1.25..1.25; a pixel is black when its point stays bounded for iters steps */
static void mandel_bits(uint8_t *bits, int32_t rowbytes, int32_t w, int32_t h, int32_t iters)
{
    const int32_t x0 = MANDEL_FIX(-2.25), y0 = MANDEL_FIX(-1.25);
    const int32_t dx = MANDEL_FIX(3.0) / w, dy = MANDEL_FIX(2.5) / h;
    const int32_t four = (int32_t)4 << MANDEL_F;
    int32_t x, y, n;

    for (y = 0; y < h; y++) {
        uint8_t *row = bits + y * rowbytes;
        int32_t ci = y0 + y * dy;
        for (x = 0; x < rowbytes; x++)
            row[x] = 0;
        for (x = 0; x < w; x++) {
            int32_t cr = x0 + x * dx, zr = 0, zi = 0;
            for (n = 0; n < iters; n++) {
                int32_t zr2 = (int32_t)(((int64_t)zr * zr) >> MANDEL_F);
                int32_t zi2 = (int32_t)(((int64_t)zi * zi) >> MANDEL_F);
                if (zr2 + zi2 > four)
                    break;
                zi = (int32_t)(((int64_t)zr * zi) >> (MANDEL_F - 1)) + ci;
                zr = zr2 - zi2 + cr;
            }
            if (n == iters)
                row[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
        }
    }
}

#endif
