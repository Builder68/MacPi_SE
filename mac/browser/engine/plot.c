/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/plot.c - NetSurf's plotters for Aurora68 Browser: rectangles, lines, polygons, paths, images
 * and text drawn into the canvas, 0x00RRGGBB pixels (the Mac's 32-bit pixel), within the clip.
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "nsbeng.h"
#include "netsurf/plotters.h"
#include "netsurf/plot_style.h"

struct nsb_canvas nsb_cv;

static inline uint32_t rgb_of(colour c)
{
	/* NetSurf's colour is 0xBBGGRR */
	return (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
}

static nserror p_clip(const struct redraw_context *ctx, const struct rect *r)
{
	struct nsb_canvas *c = &nsb_cv;
	(void)ctx;
	c->cx0 = r->x0 < 0 ? 0 : r->x0;
	c->cy0 = r->y0 < 0 ? 0 : r->y0;
	c->cx1 = r->x1 > c->w ? c->w : r->x1;
	c->cy1 = r->y1 > c->h ? c->h : r->y1;
	if (c->cx1 < c->cx0) c->cx1 = c->cx0;
	if (c->cy1 < c->cy0) c->cy1 = c->cy0;
	return NSERROR_OK;
}

static void fill(int x0, int y0, int x1, int y1, uint32_t rgb)
{
	struct nsb_canvas *c = &nsb_cv;
	int y;
	if (x0 < c->cx0) x0 = c->cx0;
	if (y0 < c->cy0) y0 = c->cy0;
	if (x1 > c->cx1) x1 = c->cx1;
	if (y1 > c->cy1) y1 = c->cy1;
	if (x0 >= x1 || y0 >= y1)
		return;
	for (y = y0; y < y1; y++) {
		uint32_t *p = c->px + (size_t)y * (size_t)c->stride + x0;
		int n = x1 - x0;
		while (n--)
			*p++ = rgb;
	}
}

static inline void dot(int x, int y, uint32_t rgb)
{
	struct nsb_canvas *c = &nsb_cv;
	if (x >= c->cx0 && x < c->cx1 && y >= c->cy0 && y < c->cy1)
		c->px[(size_t)y * (size_t)c->stride + x] = rgb;
}

/* a line w pixels wide; dashes: 0 solid, 1 dotted, 2 dashed */
static void line(int x0, int y0, int x1, int y1, int w, uint32_t rgb, int dash)
{
	int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy, n = 0;
	int h0 = (w - 1) / 2, h1 = w / 2;
	if (w < 1)
		w = 1, h0 = 0, h1 = 0;
	if (y0 == y1 && !dash) {               /* the common cases: borders */
		fill(x0 < x1 ? x0 : x1, y0 - h0, (x0 < x1 ? x1 : x0) + 1, y0 + h1 + 1, rgb);
		return;
	}
	if (x0 == x1 && !dash) {
		fill(x0 - h0, y0 < y1 ? y0 : y1, x0 + h1 + 1, (y0 < y1 ? y1 : y0) + 1, rgb);
		return;
	}
	for (;;) {
		int on = !dash || (dash == 1 ? (n / w) % 2 == 0 : (n / (3 * w)) % 2 == 0);
		if (on) {
			if (w == 1)
				dot(x0, y0, rgb);
			else
				fill(x0 - h0, y0 - h0, x0 + h1 + 1, y0 + h1 + 1, rgb);
		}
		n++;
		if (x0 == x1 && y0 == y1)
			break;
		int e2 = 2 * err;
		if (e2 >= dy) { err += dy; x0 += sx; }
		if (e2 <= dx) { err += dx; y0 += sy; }
	}
}

static int width_of(const plot_style_t *st)
{
	int w = plot_style_fixed_to_int(st->stroke_width);
	return w < 1 ? 1 : w;
}

static int dash_of(const plot_style_t *st)
{
	return st->stroke_type == PLOT_OP_TYPE_DOT ? 1 : st->stroke_type == PLOT_OP_TYPE_DASH ? 2 : 0;
}

static nserror p_rectangle(const struct redraw_context *ctx, const plot_style_t *st, const struct rect *r)
{
	(void)ctx;
	if (st->fill_type != PLOT_OP_TYPE_NONE)
		fill(r->x0, r->y0, r->x1, r->y1, rgb_of(st->fill_colour));
	if (st->stroke_type != PLOT_OP_TYPE_NONE) {
		uint32_t c = rgb_of(st->stroke_colour);
		int w = width_of(st), d = dash_of(st);
		line(r->x0, r->y0, r->x1, r->y0, w, c, d);
		line(r->x1, r->y0, r->x1, r->y1, w, c, d);
		line(r->x0, r->y1, r->x1, r->y1, w, c, d);
		line(r->x0, r->y0, r->x0, r->y1, w, c, d);
	}
	return NSERROR_OK;
}

static nserror p_line(const struct redraw_context *ctx, const plot_style_t *st, const struct rect *l)
{
	(void)ctx;
	if (st->stroke_type != PLOT_OP_TYPE_NONE)
		line(l->x0, l->y0, l->x1, l->y1, width_of(st), rgb_of(st->stroke_colour), dash_of(st));
	return NSERROR_OK;
}

/* a polygon filled by scan lines, even-odd; points as doubles so paths keep their curves' precision */
static void fill_poly(const double *pts, int n, uint32_t rgb)
{
	struct nsb_canvas *c = &nsb_cv;
	double ymin = 1e30, ymax = -1e30;
	double xs[64];
	int i, y, y0, y1;
	if (n < 3)
		return;
	for (i = 0; i < n; i++) {
		if (pts[2 * i + 1] < ymin) ymin = pts[2 * i + 1];
		if (pts[2 * i + 1] > ymax) ymax = pts[2 * i + 1];
	}
	y0 = (int)floor(ymin);
	y1 = (int)ceil(ymax);
	if (y0 < c->cy0) y0 = c->cy0;
	if (y1 > c->cy1) y1 = c->cy1;
	for (y = y0; y < y1; y++) {
		double sy = y + 0.5;
		int nx = 0, a, b;
		for (i = 0; i < n && nx < 64; i++) {
			double ax = pts[2 * i], ay = pts[2 * i + 1];
			double bx = pts[2 * ((i + 1) % n)], by = pts[2 * ((i + 1) % n) + 1];
			if ((ay <= sy && by > sy) || (by <= sy && ay > sy))
				xs[nx++] = ax + (sy - ay) * (bx - ax) / (by - ay);
		}
		for (a = 1; a < nx; a++)            /* a few crossings: insertion sort */
			for (b = a; b > 0 && xs[b - 1] > xs[b]; b--) {
				double t = xs[b]; xs[b] = xs[b - 1]; xs[b - 1] = t;
			}
		for (a = 0; a + 1 < nx; a += 2)
			fill((int)floor(xs[a] + 0.5), y, (int)floor(xs[a + 1] + 0.5), y + 1, rgb);
	}
}

static nserror p_polygon(const struct redraw_context *ctx, const plot_style_t *st, const int *p, unsigned int n)
{
	double *d;
	unsigned i;
	(void)ctx;
	if (n < 2)
		return NSERROR_OK;
	d = malloc(sizeof(double) * 2 * n);
	if (!d)
		return NSERROR_NOMEM;
	for (i = 0; i < 2 * n; i++)
		d[i] = p[i];
	if (st->fill_type != PLOT_OP_TYPE_NONE)
		fill_poly(d, (int)n, rgb_of(st->fill_colour));
	if (st->stroke_type != PLOT_OP_TYPE_NONE)
		for (i = 0; i < n; i++)
			line(p[2 * i], p[2 * i + 1], p[2 * ((i + 1) % n)], p[2 * ((i + 1) % n) + 1], width_of(st),
			     rgb_of(st->stroke_colour), dash_of(st));
	free(d);
	return NSERROR_OK;
}

static nserror p_disc(const struct redraw_context *ctx, const plot_style_t *st, int x, int y, int r)
{
	double pts[2 * 48];
	int i;
	(void)ctx;
	for (i = 0; i < 48; i++) {
		pts[2 * i] = x + r * cos(i * 2 * M_PI / 48);
		pts[2 * i + 1] = y + r * sin(i * 2 * M_PI / 48);
	}
	if (st->fill_type != PLOT_OP_TYPE_NONE)
		fill_poly(pts, 48, rgb_of(st->fill_colour));
	if (st->stroke_type != PLOT_OP_TYPE_NONE)
		for (i = 0; i < 48; i++)
			line((int)pts[2 * i], (int)pts[2 * i + 1], (int)pts[2 * ((i + 1) % 48)],
			     (int)pts[2 * ((i + 1) % 48) + 1], width_of(st), rgb_of(st->stroke_colour), 0);
	return NSERROR_OK;
}

static nserror p_arc(const struct redraw_context *ctx, const plot_style_t *st, int x, int y, int r, int a1, int a2)
{
	int a, px, py, qx, qy;
	(void)ctx;
	if (a2 < a1)
		a2 += 360;
	px = x + (int)(r * cos(a1 * M_PI / 180));
	py = y - (int)(r * sin(a1 * M_PI / 180));
	for (a = a1 + 5; a <= a2 + 4; a += 5) {
		int aa = a > a2 ? a2 : a;
		qx = x + (int)(r * cos(aa * M_PI / 180));
		qy = y - (int)(r * sin(aa * M_PI / 180));
		line(px, py, qx, qy, width_of(st), rgb_of(st->fill_colour), 0);
		px = qx;
		py = qy;
	}
	return NSERROR_OK;
}

/* paths: flattened (Béziers in 8 steps), each closed part filled, then stroked */
static nserror p_path(const struct redraw_context *ctx, const plot_style_t *st, const float *p, unsigned int n,
		      const float tr[6])
{
	double *pts;
	int np = 0, cap = 256, start = 0;
	unsigned i = 0;
	double cx = 0, cy = 0;
	(void)ctx;
	pts = malloc(sizeof(double) * 2 * (size_t)cap);
	if (!pts)
		return NSERROR_NOMEM;
#define TX(x, y) (tr[0] * (x) + tr[2] * (y) + tr[4])
#define TY(x, y) (tr[1] * (x) + tr[3] * (y) + tr[5])
#define ADD(x, y) do { if (np >= cap) { double *q = realloc(pts, sizeof(double) * 4 * (size_t)cap); if (!q) goto done; pts = q; cap *= 2; } \
		pts[2 * np] = TX(x, y); pts[2 * np + 1] = TY(x, y); np++; } while (0)
	while (i < n) {
		int cmd = (int)p[i];
		if (cmd == PLOTTER_PATH_MOVE) {
			if (np - start >= 3 && st->fill_type != PLOT_OP_TYPE_NONE)
				fill_poly(pts + 2 * start, np - start, rgb_of(st->fill_colour));
			start = np;
			cx = p[i + 1]; cy = p[i + 2];
			ADD(cx, cy);
			i += 3;
		} else if (cmd == PLOTTER_PATH_LINE) {
			cx = p[i + 1]; cy = p[i + 2];
			ADD(cx, cy);
			i += 3;
		} else if (cmd == PLOTTER_PATH_BEZIER) {
			double x1 = p[i + 1], y1 = p[i + 2], x2 = p[i + 3], y2 = p[i + 4], x3 = p[i + 5], y3 = p[i + 6];
			for (int k = 1; k <= 8; k++) {
				double t = k / 8.0, u = 1 - t;
				ADD(u * u * u * cx + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x3,
				    u * u * u * cy + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y3);
			}
			cx = x3; cy = y3;
			i += 7;
		} else {
			i++;                        /* PLOTTER_PATH_CLOSE */
		}
	}
	if (np - start >= 3 && st->fill_type != PLOT_OP_TYPE_NONE)
		fill_poly(pts + 2 * start, np - start, rgb_of(st->fill_colour));
	if (st->stroke_type != PLOT_OP_TYPE_NONE)
		for (int k = 0; k + 1 < np; k++)
			line((int)pts[2 * k], (int)pts[2 * k + 1], (int)pts[2 * k + 2], (int)pts[2 * k + 3], width_of(st),
			     rgb_of(st->stroke_colour), 0);
done:
	free(pts);
	return NSERROR_OK;
#undef ADD
#undef TX
#undef TY
}

/* an image scaled (nearest pixel) to width x height at x, y; tiled when asked */
static void blit(const uint32_t *src, int sw, int sh, bool opaque, int x, int y, int w, int h)
{
	struct nsb_canvas *c = &nsb_cv;
	int x0 = x < c->cx0 ? c->cx0 : x, y0 = y < c->cy0 ? c->cy0 : y;
	int x1 = x + w > c->cx1 ? c->cx1 : x + w, y1 = y + h > c->cy1 ? c->cy1 : y + h;
	int dy, dx;
	if (x0 >= x1 || y0 >= y1 || w <= 0 || h <= 0)
		return;
	for (dy = y0; dy < y1; dy++) {
		const uint32_t *srow = src + (size_t)(((int64_t)(dy - y) * sh) / h) * (size_t)sw;
		uint32_t *d = c->px + (size_t)dy * (size_t)c->stride;
		if (opaque && w == sw) {
			for (dx = x0; dx < x1; dx++)
				d[dx] = srow[dx - x] & 0xFFFFFF;
			continue;
		}
		for (dx = x0; dx < x1; dx++) {
			uint32_t s = srow[((int64_t)(dx - x) * sw) / w];
			unsigned a = s >> 24;
			if (a == 255 || opaque) {
				d[dx] = s & 0xFFFFFF;
			} else if (a) {
				/* premultiplied: out = src + dst * (255 - a) / 255 */
				uint32_t t = d[dx], ia = 255 - a;
				uint32_t rb = ((t & 0xFF00FF) * ia >> 8) & 0xFF00FF, g = ((t & 0x00FF00) * ia >> 8) & 0x00FF00;
				d[dx] = (s & 0xFFFFFF) + rb + g;
			}
		}
	}
}

static nserror p_bitmap(const struct redraw_context *ctx, struct bitmap *b, int x, int y, int w, int h, colour bg,
			bitmap_flags_t flags)
{
	struct nsb_canvas *c = &nsb_cv;
	int sw, sh, tx, ty;
	bool opaque;
	uint32_t *src = nsb_bitmap_pixels(b, &sw, &sh, &opaque);
	(void)ctx; (void)bg;
	if (!src || w <= 0 || h <= 0 || sw <= 0 || sh <= 0)
		return NSERROR_OK;
	if (!(flags & (BITMAPF_REPEAT_X | BITMAPF_REPEAT_Y))) {
		blit(src, sw, sh, opaque, x, y, w, h);
		return NSERROR_OK;
	}
	/* tiles from the first one at or before the clip */
	if (flags & BITMAPF_REPEAT_X)
		while (x > c->cx0) x -= w;
	if (flags & BITMAPF_REPEAT_Y)
		while (y > c->cy0) y -= h;
	if (flags & BITMAPF_REPEAT_X)
		while (x + w <= c->cx0) x += w;
	if (flags & BITMAPF_REPEAT_Y)
		while (y + h <= c->cy0) y += h;
	for (ty = y; ty < c->cy1; ty += h) {
		for (tx = x; tx < c->cx1; tx += w) {
			blit(src, sw, sh, opaque, tx, ty, w, h);
			if (!(flags & BITMAPF_REPEAT_X))
				break;
		}
		if (!(flags & BITMAPF_REPEAT_Y))
			break;
	}
	return NSERROR_OK;
}

static nserror p_text(const struct redraw_context *ctx, const plot_font_style_t *fs, int x, int y, const char *t,
		      size_t len)
{
	(void)ctx;
	nsb_font_text(fs, x, y, t, len, rgb_of(fs->foreground));
	return NSERROR_OK;
}

const struct plotter_table nsb_plotters = {
	.clip = p_clip,
	.arc = p_arc,
	.disc = p_disc,
	.line = p_line,
	.rectangle = p_rectangle,
	.polygon = p_polygon,
	.path = p_path,
	.bitmap = p_bitmap,
	.text = p_text,
	.option_knockout = true,
};
