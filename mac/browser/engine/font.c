/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/font.c - text for Aurora68 Browser: smoothed bitmap fonts from the program's font pack
 * (tools/mkfonts.py: Liberation Sans, Serif and Mono at twelve sizes from 9 to 32 pixels), measured for NetSurf's
 * layout and drawn into the canvas. The pack stays in the Mac's memory (the program's 'NSBF' resource); the
 * engine only reads it.
 */
#include <string.h>
#include "nsbeng.h"
#include "netsurf/plot_style.h"
#include "netsurf/layout.h"
#include "content/handlers/css/utils.h"

struct face {
	const uint8_t *data;
	int family, style, size;
	int ascent, descent, n;
	const uint8_t *cps;         /* n x u16 */
	const uint8_t *glyphs;      /* n x 12 bytes */
};
#define MAX_FACES 128
static struct face faces[MAX_FACES];
static int nfaces;

static unsigned rd16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

bool nsb_font_init(const uint8_t *pack, uint32_t len)
{
	uint32_t i, n;
	if (!pack || len < 8 || memcmp(pack, "NSBF", 4))
		return false;
	n = rd32(pack + 4);
	if (n > MAX_FACES || 8 + 8 * n > len)
		return false;
	for (i = 0; i < n; i++) {
		const uint8_t *e = pack + 8 + 8 * i;
		uint32_t off = rd32(e + 4);
		struct face *f = &faces[nfaces];
		if (off + 8 > len)
			continue;
		f->data = pack + off;
		f->family = e[0];
		f->style = e[1];
		f->size = (int)rd16(e + 2);
		f->ascent = (int)rd16(f->data);
		f->descent = (int)rd16(f->data + 2);
		f->n = (int)rd16(f->data + 4);
		f->cps = f->data + 8;
		f->glyphs = f->data + ((8 + 2 * f->n + 3) & ~3);
		nfaces++;
	}
	return nfaces > 0;
}

static int font_px(const plot_font_style_t *fs)
{
	/* points (fixed point, 10 bits) to pixels at the screen's resolution */
	int dpi = FIXTOINT(nscss_screen_dpi);
	int px = (int)(((int64_t)fs->size * dpi / 72 + PLOT_STYLE_SCALE / 2) / PLOT_STYLE_SCALE);
	return px < 4 ? 4 : px;
}

static struct face *pick(const plot_font_style_t *fs)
{
	static const plot_font_style_t *last_fs;
	static plot_font_style_t last;
	static struct face *last_face;
	int fam, style, px, i, best = -1, bestd = 1 << 30;
	if (last_face && last_fs == fs && !memcmp(&last, fs, sizeof last))
		return last_face;
	switch (fs->family) {
	case PLOT_FONT_FAMILY_SERIF: fam = 1; break;
	case PLOT_FONT_FAMILY_MONOSPACE: fam = 2; break;
	default: fam = 0; break;
	}
	style = (fs->weight >= 600 ? 1 : 0) | (fs->flags & (FONTF_ITALIC | FONTF_OBLIQUE) ? 2 : 0);
	px = font_px(fs);
	for (i = 0; i < nfaces; i++) {
		struct face *f = &faces[i];
		int d;
		if (f->family != fam)
			continue;
		/* the style first (a wrong size is better than a wrong style), then the size */
		d = (f->style == style ? 0 : (f->style & style) == f->style ? 1000 : 4000) + (f->size - px) * (f->size - px);
		if (f->size > px)
			d += 2;                 /* smaller rather than larger when between two */
		if (d < bestd) {
			bestd = d;
			best = i;
		}
	}
	if (best < 0)
		best = 0;
	last_fs = fs;
	last = *fs;
	last_face = nfaces ? &faces[best] : NULL;
	return last_face;
}

static const uint8_t *glyph(const struct face *f, uint32_t cp)
{
	int lo = 0, hi = f->n;
	if (cp == 0xA0)
		cp = ' ';
	while (lo < hi) {
		int mid = (lo + hi) / 2;
		uint32_t c = rd16(f->cps + 2 * mid);
		if (c == cp)
			return f->glyphs + 12 * mid;
		if (c < cp) lo = mid + 1; else hi = mid;
	}
	return NULL;
}

static const uint8_t *glyph_or_mark(const struct face *f, uint32_t cp)
{
	const uint8_t *g;
	if (cp < 0x20)
		cp = ' ';
	g = glyph(f, cp);
	if (!g) {
		/* the near Latin letters for accented ones beyond the pack would be nicer; the replacement mark says it */
		if (cp == 0x2019 || cp == 0x2018) cp = '\'';
		else if (cp == 0x201C || cp == 0x201D) cp = '"';
		else cp = 0xFFFD;
		g = glyph(f, cp);
		if (!g)
			g = glyph(f, '?');
	}
	return g;
}

static uint32_t utf8_next(const char *s, size_t len, size_t *i)
{
	const uint8_t *p = (const uint8_t *)s + *i;
	size_t left = len - *i;
	uint32_t c = p[0];
	int n = 0;
	if (c < 0x80) { *i += 1; return c; }
	if ((c & 0xE0) == 0xC0) { n = 1; c &= 0x1F; }
	else if ((c & 0xF0) == 0xE0) { n = 2; c &= 0x0F; }
	else if ((c & 0xF8) == 0xF0) { n = 3; c &= 0x07; }
	else { *i += 1; return 0xFFFD; }
	if ((size_t)n >= left) { *i = len; return 0xFFFD; }
	for (int k = 1; k <= n; k++) {
		if ((p[k] & 0xC0) != 0x80) { *i += (size_t)k; return 0xFFFD; }
		c = c << 6 | (p[k] & 0x3F);
	}
	*i += (size_t)n + 1;
	return c;
}

static nserror nsfont_width(const plot_font_style_t *fs, const char *s, size_t len, int *width)
{
	struct face *f = pick(fs);
	size_t i = 0;
	int w = 0;
	if (!f) { *width = (int)len * 6; return NSERROR_OK; }
	while (i < len) {
		const uint8_t *g = glyph_or_mark(f, utf8_next(s, len, &i));
		if (g) w += g[4];
	}
	*width = w;
	return NSERROR_OK;
}

static nserror nsfont_position(const plot_font_style_t *fs, const char *s, size_t len, int x, size_t *off, int *actual)
{
	struct face *f = pick(fs);
	size_t i = 0, prev;
	int pen = 0;
	while (i < len) {
		const uint8_t *g;
		int adv;
		prev = i;
		g = f ? glyph_or_mark(f, utf8_next(s, len, &i)) : (i++, NULL);
		adv = g ? g[4] : 6;
		if (pen + adv / 2 > x) {
			*off = prev;
			*actual = pen;
			return NSERROR_OK;
		}
		pen += adv;
	}
	*off = len;
	*actual = pen;
	return NSERROR_OK;
}

static nserror nsfont_split(const plot_font_style_t *fs, const char *s, size_t len, int x, size_t *off, int *actual)
{
	struct face *f = pick(fs);
	size_t i = 0, space_i = 0;
	int pen = 0, space_x = 0;
	while (i < len) {
		size_t here = i;
		uint32_t cp = utf8_next(s, len, &i);
		const uint8_t *g = f ? glyph_or_mark(f, cp) : NULL;
		if (cp == ' ') {
			space_x = pen;
			space_i = here;
		}
		pen += g ? g[4] : 6;
		if (pen > x && space_i != 0) {
			*actual = space_x;
			*off = space_i;
			return NSERROR_OK;
		}
	}
	*off = len;
	*actual = pen;
	return NSERROR_OK;
}

static struct gui_layout_table layout = {
	.width = nsfont_width,
	.position = nsfont_position,
	.split = nsfont_split,
};
struct gui_layout_table *nsb_layout_table = &layout;

static inline uint32_t blend(uint32_t d, uint32_t s, unsigned a)
{
	uint32_t rb, g;
	if (a >= 255) return s;
	rb = ((s & 0xFF00FF) * a + (d & 0xFF00FF) * (255 - a)) >> 8;
	g = ((s & 0x00FF00) * a + (d & 0x00FF00) * (255 - a)) >> 8;
	return (rb & 0xFF00FF) | (g & 0x00FF00);
}

int nsb_font_text(const plot_font_style_t *fs, int x, int y, const char *s, size_t len, uint32_t rgb)
{
	struct face *f = pick(fs);
	struct nsb_canvas *c = &nsb_cv;
	size_t i = 0;
	int pen = x;
	if (!f)
		return 0;
	/* a 1-bit Mac: no grey edges for the dither to break up; the text pure black or white (whichever its
	   colour is nearer) and each pixel on or off at half coverage, as the Mac's own bitmap fonts are */
	if (nsb_mono)
		rgb = (((rgb >> 16 & 255) * 77 + (rgb >> 8 & 255) * 151 + (rgb & 255) * 28) >> 8) >= 128 ? 0xFFFFFF : 0;
	while (i < len) {
		const uint8_t *g = glyph_or_mark(f, utf8_next(s, len, &i));
		int left, top, w, h, gx, gy, rowb, xx, yy;
		const uint8_t *pic;
		if (!g)
			continue;
		left = (int8_t)g[0];
		top = (int8_t)g[1];
		w = g[2];
		h = g[3];
		pic = f->data + rd32(g + 8);
		gx = pen + left;
		gy = y - top;
		rowb = (w + 1) / 2;
		pen += g[4];
		if (gx >= c->cx1 || gy >= c->cy1 || gx + w <= c->cx0 || gy + h <= c->cy0)
			continue;
		for (yy = 0; yy < h; yy++) {
			int py = gy + yy;
			uint32_t *row;
			if (py < c->cy0 || py >= c->cy1)
				continue;
			row = c->px + (size_t)py * (size_t)c->stride;
			for (xx = 0; xx < w; xx++) {
				int px_ = gx + xx;
				unsigned v = pic[yy * rowb + xx / 2];
				v = (xx & 1) ? (v & 15) : (v >> 4);
				if (!v || px_ < c->cx0 || px_ >= c->cx1)
					continue;
				if (nsb_mono) {
					if (v >= 7)
						row[px_] = rgb;
					continue;
				}
				row[px_] = blend(row[px_], rgb, v * 17);
			}
		}
	}
	return pen - x;
}
