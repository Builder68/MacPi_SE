/* mac/native/mandel.h - the Mandelbrot set as a shaded one-bit picture, in 32-bit fixed point (MPL-2.0).
 * The same source is compiled for the 68k (demo.c) and for the Pi's ARM (demo_arm.c), so that the two pictures
 * can be compared bit for bit and the two times side by side (sdk/native/README.md). Fixed point rather than
 * doubles so that both give exactly the same answer: 8 integer bits (|z| stays below 7 until the test
 * stops it), 24 fraction bits, products in 64 bits (one MULS.L on a 68020). That is enough for zooms to about
 * 100,000 times; the demo stops at 16,384.
 *
 * Shading: a point inside the set is black; outside, the number of steps it took to escape picks a grey from a
 * 4 x 4 ordered dither, in bands that rise and fall every 32 steps, so the one-bit screens of the compact Macs
 * show the set's contours. */
#ifndef MANDEL_H
#define MANDEL_H
#include <stdint.h>

#define MANDEL_F  24
#define MANDEL_FIX(x) ((int32_t)((x) * (double)(1L << MANDEL_F)))

/* one picture's job, as the Mac hands it to the ARM code: 32 bytes, all 32-bit fields, big-endian on both sides */
struct mandel_job {
    int32_t  x0, y0;        /* the top left pixel's point, fixed point */
    int32_t  step;          /* the distance between pixels, fixed point */
    int32_t  iters;         /* steps before a point counts as inside */
    int32_t  w, h;          /* pixels */
    int32_t  rowbytes;      /* bytes a row of bits; w <= rowbytes * 8 */
    uint32_t bits;          /* the Mac's address of the bitmap */
};

static const uint8_t mandel_bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

static void mandel_job_run(const struct mandel_job *j, uint8_t *bits)
{
    const int32_t four = (int32_t)4 << MANDEL_F;
    int32_t x, y, n;

    for (y = 0; y < j->h; y++) {
        uint8_t *row = bits + y * j->rowbytes;
        int32_t ci = j->y0 - y * j->step;
        for (x = 0; x < j->rowbytes; x++)
            row[x] = 0;
        for (x = 0; x < j->w; x++) {
            int32_t cr = j->x0 + x * j->step, zr = 0, zi = 0, band;
            for (n = 0; n < j->iters; n++) {
                int32_t zr2 = (int32_t)(((int64_t)zr * zr) >> MANDEL_F);
                int32_t zi2 = (int32_t)(((int64_t)zi * zi) >> MANDEL_F);
                if (zr2 + zi2 > four)
                    break;
                zi = (int32_t)(((int64_t)zr * zi) >> (MANDEL_F - 1)) + ci;
                zr = zr2 - zi2 + cr;
            }
            band = n & 31;
            if (band > 15)
                band = 31 - band;
            if (n == j->iters || mandel_bayer[y & 3][x & 3] < band)
                row[x >> 3] |= (uint8_t)(0x80 >> (x & 7));
        }
    }
}

#endif
