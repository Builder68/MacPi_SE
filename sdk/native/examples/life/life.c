/* life.c - Aurora68 Life: Conway's Game of Life, the frame loop of an --arm-only program with the SDK's C library
 * (sdk/native/README.md "A frame loop"). MPL-2.0.
 *
 *   python3 sdk/native/mkdual.py life.c -o build/ --arm-only --libc
 *
 * The Mac half (lifedemo.c) calls life_frame() once a frame with the keys typed and the mouse; this half keeps the
 * world in its globals (they last from call to call with --arm-only), runs a generation, and draws the picture
 * into the Mac's buffer, which the Mac copies to the window. Keys: space runs or stops, n one step, r random, c
 * clear, s saves the pattern to the file "Life Pattern" next to the program, l loads it (the plain-text ".cells"
 * format: O alive, . dead, ! comments). The mouse draws cells, or clears them when it starts on a live one. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "life.h"

#define CELL 2                          /* pixels a cell */
#define PATTERN "Life Pattern"

static uint8_t *world, *next;
static int gw, gh, running = 1, painting, paint_value;
static uint32_t generation;
static char note[48];

static void randomise(void)
{
	int i;
	for (i = 0; i < gw * gh; i++)
		world[i] = (rand() & 3) == 0;
	generation = 0;
}

static void step(void)
{
	int x, y;
	uint8_t *t;
	for (y = 0; y < gh; y++) {
		const uint8_t *up = world + ((y + gh - 1) % gh) * gw, *row = world + y * gw, *dn = world + ((y + 1) % gh) * gw;
		for (x = 0; x < gw; x++) {
			int l = (x + gw - 1) % gw, r = (x + 1) % gw;
			int n = up[l] + up[x] + up[r] + row[l] + row[r] + dn[l] + dn[x] + dn[r];
			next[y * gw + x] = n == 3 || (n == 2 && row[x]);
		}
	}
	t = world;
	world = next;
	next = t;
	generation++;
}

static void save(void)
{
	FILE *f = fopen(PATTERN, "w");
	int x, y, last;
	if (!f) {
		snprintf(note, sizeof note, "could not save");
		return;
	}
	fprintf(f, "!Name: Aurora68 Life\n!%dx%d cells, generation %u\n", gw, gh, (unsigned)generation);
	for (y = 0; y < gh; y++) {
		for (last = gw - 1; last >= 0 && !world[y * gw + last]; last--)
			;
		for (x = 0; x <= last; x++)
			fputc(world[y * gw + x] ? 'O' : '.', f);
		fputc('\n', f);
	}
	if (fclose(f))
		snprintf(note, sizeof note, "could not save");
	else
		snprintf(note, sizeof note, "saved");
	printf("life: %s \"%s\" at generation %u\n", note, PATTERN, (unsigned)generation);
}

/* a .cells file, its middle on the world's middle; 0 if there is none */
static int load(void)
{
	FILE *f = fopen(PATTERN, "r");
	char line[512];
	int rows = 0, cols = 0, y = 0, x, ox, oy;
	if (!f)
		return 0;
	while (fgets(line, sizeof line, f))
		if (line[0] != '!') {
			int n = (int)strcspn(line, "\r\n");
			rows++;
			if (n > cols)
				cols = n;
		}
	rewind(f);
	memset(world, 0, (size_t)(gw * gh));
	ox = (gw - cols) / 2;
	oy = (gh - rows) / 2;
	while (fgets(line, sizeof line, f)) {
		if (line[0] == '!')
			continue;
		for (x = 0; line[x] && line[x] != '\n'; x++)
			if (line[x] == 'O' || line[x] == '*') {
				int cx = x + ox, cy = y + oy;
				if (cx >= 0 && cx < gw && cy >= 0 && cy < gh)
					world[cy * gw + cx] = 1;
			}
		y++;
	}
	fclose(f);
	generation = 0;
	snprintf(note, sizeof note, "loaded");
	printf("life: loaded \"%s\", %d x %d\n", PATTERN, cols, rows);
	return 1;
}

/* the world as 1-bit pixels: CELL x CELL squares, a pixel of gap */
static void draw(struct life_frame *f, uint8_t *bits)
{
	uint32_t y;
	memset(bits, 0, (size_t)f->rowbytes * f->height);
	for (y = 0; y < f->height && (int)(y / CELL) < gh; y++) {
		const uint8_t *row = world + (y / CELL) * gw;
		uint8_t *out = bits + (size_t)y * f->rowbytes;
		int x;
		if (y % CELL == CELL - 1)
			continue;
		for (x = 0; x < gw; x++)
			if (row[x]) {
				int px = x * CELL, k;
				for (k = 0; k < CELL - 1; k++, px++)
					out[px >> 3] |= (uint8_t)(0x80 >> (px & 7));
			}
	}
}

A68_DUAL uint32_t life_frame(struct life_frame *f A68_LEN(1))
{
	uint8_t *bits = A68_PTR(uint8_t *, f->bits);
	uint32_t i, pop = 0;
	int w = (int)(f->width / CELL), h = (int)(f->height / CELL);
	if (!bits || f->rowbytes * 8 < f->width || w < 4 || h < 4)
		return 1;
	if (w != gw || h != gh) {               /* the first frame (or a new size): a new world */
		int first = !world;
		free(world);
		free(next);
		gw = w;
		gh = h;
		world = calloc((size_t)(gw * gh), 1);
		next = malloc((size_t)(gw * gh));
		if (!world || !next) {
			snprintf(f->status, sizeof f->status, "no memory for %d x %d cells", gw, gh);
			world = NULL;
			gw = gh = 0;
			return 2;
		}
		srand((unsigned)clock());
		if (!first || !load())
			randomise();
		printf("life: %d x %d cells\n", gw, gh);
	}
	for (i = 0; i < f->nkeys && i < LIFE_KEYS; i++)
		switch (f->keys[i]) {
		case ' ': running = !running; note[0] = 0; break;
		case 'n': running = 0; step(); note[0] = 0; break;
		case 'r': randomise(); note[0] = 0; break;
		case 'c': memset(world, 0, (size_t)(gw * gh)); generation = 0; running = 0; note[0] = 0; break;
		case 's': save(); break;
		case 'l': if (!load()) snprintf(note, sizeof note, "no \"%s\" file", PATTERN); break;
		}
	if (f->button && f->mx >= 0 && f->my >= 0 && f->mx / CELL < gw && f->my / CELL < gh) {
		uint8_t *c = &world[(f->my / CELL) * gw + f->mx / CELL];
		if (!painting) {
			painting = 1;
			paint_value = !*c;
		}
		*c = (uint8_t)paint_value;
	} else if (!f->button) {
		painting = 0;
	}
	if (running && !painting)
		step();
	for (i = 0; i < (uint32_t)(gw * gh); i++)
		pop += world[i];
	draw(f, bits);
	f->generation = generation;
	f->population = pop;
	f->running = (uint32_t)running;
	snprintf(f->status, sizeof f->status, "Generation %u, %u alive%s%s%s", (unsigned)generation, (unsigned)pop,
	         running ? "" : " (stopped)", note[0] ? ": " : "", note);
	return 0;
}
