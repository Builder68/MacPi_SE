/* life.h - the frame the Aurora68 Life example's two halves share (lifedemo.c on the 68k, life.c on the ARM).
 * MPL-2.0. Fixed-size types only, and the picture's address as an a68_addr (a68dual.h). */
#ifndef LIFE_H
#define LIFE_H
#include "a68dual.h"

#define LIFE_KEYS 16
struct life_frame {
	a68_addr bits;                  /* in: the picture, 1 bit a pixel, black for a live cell */
	uint32_t rowbytes, width, height;
	uint32_t nkeys;
	uint16_t keys[LIFE_KEYS];       /* in: the characters typed since the last frame (see life.c) */
	int32_t mx, my;                 /* in: the mouse, in the picture's pixels */
	uint32_t button;                /* in: 1 while the button is held down in the picture */
	uint32_t generation, population, running;       /* out */
	char status[80];                /* out: a line for the window */
};
#endif
