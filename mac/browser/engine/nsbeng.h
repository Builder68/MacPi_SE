/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/nsbeng.h - the engine's own parts (main.c, plot.c, font.c, bitmap.c, schedule.c, http.c,
 * tls.c, res.c) and what each target (ARM, 68k, the host test) gives them (plat_*.c).
 */
#ifndef NSBENG_H
#define NSBENG_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "nsb.h"
#include "utils/errors.h"

/* main.c: the engine's one entry (nsb.h's selectors) */
uint64_t nsb_main(uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2);

/* the platform: plat_a68.c on the Mac (ARM and 68k), plat_host.c in the host test */
uint64_t nsb_micros(void);
uint32_t nsb_ask(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4);
struct A68AskBox *nsb_box(void);              /* the ask box: path[256], data[32768], value */
void *nsb_mac(nsb_addr addr, uint32_t len);  /* a Mac address as a pointer */
void nsb_log(const char *fmt, ...);
uint32_t nsb_unix_time(void);                 /* seconds since 1970 */
void nsb_set_clock(uint32_t unix_now);        /* the Mac's clock, as each frame gives it (0: unknown) */

static inline uint32_t nsb_ms(void) { return (uint32_t)(nsb_micros() / 1000u); }

/* the picture the engine draws into: 0x00RRGGBB, stride in pixels */
struct nsb_canvas {
	uint32_t *px;
	int stride, w, h;
	int cx0, cy0, cx1, cy1;     /* the clip (x1, y1 exclusive) */
};
extern struct nsb_canvas nsb_cv;
extern const struct plotter_table nsb_plotters;

/* fonts (font.c) */
bool nsb_font_init(const uint8_t *pack, uint32_t len);
extern struct gui_layout_table *nsb_layout_table;
struct plot_font_style;
extern int nsb_mono;                    /* the Mac's picture is 1-bit (main.c) */
int nsb_font_text(const struct plot_font_style *fs, int x, int y, const char *text, size_t len, uint32_t rgb);

/* bitmaps (bitmap.c) */
extern struct gui_bitmap_table *nsb_bitmap_table;
struct bitmap;
uint32_t *nsb_bitmap_pixels(struct bitmap *b, int *w, int *h, bool *opaque);

/* schedule.c: NetSurf's timers; run what is due, until the clock passes until_ms; answers ms to the next, -1 none */
nserror nsb_schedule(int t, void (*cb)(void *p), void *p);
int nsb_schedule_run(uint32_t until_ms);

/* http.c: the http and https fetcher over the Mac's TCP (asks), tls.c: BearSSL */
void nsb_http_shutdown(void);
#endif
