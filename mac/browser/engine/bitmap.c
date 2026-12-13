/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/bitmap.c - images for Aurora68 Browser: 32-bit pixels 0xAARRGGBB (NetSurf's ARGB8888 on a
 * big-endian machine and on the host alike, premultiplied alpha), in the engine's heap (the Mac's memory).
 */
#include <stdlib.h>
#include "nsbeng.h"
#include "netsurf/bitmap.h"

struct bitmap {
	uint32_t *px;
	int w, h;
	bool opaque;
};

static void *bm_create(int w, int h, enum gui_bitmap_flags flags)
{
	struct bitmap *b;
	if (w <= 0 || h <= 0 || (int64_t)w * h > 16 * 1024 * 1024)
		return NULL;
	b = malloc(sizeof *b);
	if (!b)
		return NULL;
	b->px = (flags & BITMAP_CLEAR) ? calloc((size_t)w * (size_t)h, 4) : malloc((size_t)w * (size_t)h * 4);
	if (!b->px) {
		free(b);
		return NULL;
	}
	b->w = w;
	b->h = h;
	b->opaque = (flags & BITMAP_OPAQUE) != 0;
	return b;
}

static void bm_destroy(void *p)
{
	struct bitmap *b = p;
	if (b) {
		free(b->px);
		free(b);
	}
}

static void bm_set_opaque(void *p, bool o) { ((struct bitmap *)p)->opaque = o; }
static bool bm_get_opaque(void *p) { return ((struct bitmap *)p)->opaque; }
static unsigned char *bm_buffer(void *p) { return (unsigned char *)((struct bitmap *)p)->px; }
static size_t bm_rowstride(void *p) { return (size_t)((struct bitmap *)p)->w * 4; }
static int bm_width(void *p) { return ((struct bitmap *)p)->w; }
static int bm_height(void *p) { return ((struct bitmap *)p)->h; }
static void bm_modified(void *p) { (void)p; }
static nserror bm_render(struct bitmap *b, struct hlcache_handle *c) { (void)b; (void)c; return NSERROR_NOT_IMPLEMENTED; }

uint32_t *nsb_bitmap_pixels(struct bitmap *b, int *w, int *h, bool *opaque)
{
	if (!b)
		return NULL;
	*w = b->w;
	*h = b->h;
	*opaque = b->opaque;
	return b->px;
}

static struct gui_bitmap_table table = {
	.create = bm_create,
	.destroy = bm_destroy,
	.set_opaque = bm_set_opaque,
	.get_opaque = bm_get_opaque,
	.get_buffer = bm_buffer,
	.get_rowstride = bm_rowstride,
	.get_width = bm_width,
	.get_height = bm_height,
	.modified = bm_modified,
	.render = bm_render,
};
struct gui_bitmap_table *nsb_bitmap_table = &table;
