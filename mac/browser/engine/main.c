/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/main.c - Aurora68 Browser's engine: NetSurf driven one frame at a time by the Mac.
 *
 * The Mac program (mac/browser/mac/browser.c) owns the window, the menus, the address field and the scroll bars.
 * Each pass of its event loop it fills in a frame record (engine/nsb.h) with the view's size, a pointer to the
 * view's pixels, the mouse and key events since the last frame and any command (Go, Back, Reload...), and calls
 * the engine's one entry point, nsb_main, with NSB_FRAME: on the Pi's ARM core when Aurora68 Native is there (the
 * same C built for big-endian AArch64), else on the 68k itself. The engine hands the events to NetSurf, runs its
 * timers (fetches, layout, image decoding) until the frame's time is up, draws what changed into the view and
 * answers with the part that changed, the page's size and position, the title, address, status and state.
 *
 * One window is shown; a page that opens another (target="_blank") replaces it in the same view, with Back.
 */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "nsbeng.h"
#include "a68ask.h"

#include "utils/nsoption.h"
#include "utils/messages.h"
#include "utils/nsurl.h"
#include "utils/log.h"
#include "netsurf/netsurf.h"
#include "netsurf/browser.h"
#include "netsurf/browser_window.h"
#include "netsurf/window.h"
#include "netsurf/misc.h"
#include "netsurf/fetch.h"
#include "netsurf/clipboard.h"
#include "netsurf/keypress.h"
#include "netsurf/mouse.h"
#include "netsurf/plotters.h"
#include "netsurf/bitmap.h"
#include "netsurf/content.h"
#include "netsurf/search.h"
#include "desktop/gui_table.h"
#include "desktop/search.h"
#include "content/fetchers/curl.h"

struct gui_window {
	struct gui_window *prev;        /* the window under this one (the one that opened it) */
	struct browser_window *bw;
	int sx, sy;
	int caret_x, caret_y, caret_h;  /* page coordinates; caret_h 0: none */
	int pointer;
	char title[256];
	char url[1024];
	char status[256];
	bool busy;
};

static struct gui_window *top;          /* the one shown */
static struct nsb_frame *F;
static int view_w, view_h, view_depth;
int nsb_mono;
static int dirty_l, dirty_t, dirty_r, dirty_b;
static uint32_t state_flags;            /* NSB_ST_ changes pending for the Mac */
static uint32_t *own_px;                /* the picture when the Mac's is 1-bit */
static size_t own_px_n;
static char *clip_text;
static size_t clip_len;
static bool started, stopped;
static int scale_pct = 100;

/* ---- the picture -------------------------------------------------------------------------------------- */

static void dirty(int l, int t, int r, int b)
{
	if (l < 0) l = 0;
	if (t < 0) t = 0;
	if (r > view_w) r = view_w;
	if (b > view_h) b = view_h;
	if (l >= r || t >= b)
		return;
	if (dirty_l >= dirty_r) {
		dirty_l = l; dirty_t = t; dirty_r = r; dirty_b = b;
		return;
	}
	if (l < dirty_l) dirty_l = l;
	if (t < dirty_t) dirty_t = t;
	if (r > dirty_r) dirty_r = r;
	if (b > dirty_b) dirty_b = b;
}

static void dirty_all(void) { dirty(0, 0, view_w, view_h); }

static void clamp_scroll(struct gui_window *g)
{
	int w = 0, h = 0;
	if (g->bw && browser_window_has_content(g->bw))
		browser_window_get_extents(g->bw, true, &w, &h);
	if (g->sx > w - view_w) g->sx = w - view_w;
	if (g->sy > h - view_h) g->sy = h - view_h;
	if (g->sx < 0) g->sx = 0;
	if (g->sy < 0) g->sy = 0;
}

/* the view moved by dx, dy: what stays is moved in the picture, what comes in is drawn */
static void scroll_to(struct gui_window *g, int x, int y)
{
	int ox = g->sx, oy = g->sy, dx, dy;
	g->sx = x;
	g->sy = y;
	clamp_scroll(g);
	dx = g->sx - ox;
	dy = g->sy - oy;
	if (!dx && !dy)
		return;
	state_flags |= NSB_ST_SCROLLED;
	if (g != top)
		return;
	if (dx || abs(dy) >= view_h || !nsb_cv.px) {
		dirty_all();
		return;
	}
	/* vertical: rows moved, the new strip drawn (the Mac copies the whole view) */
	if (dy > 0) {
		memmove(nsb_cv.px, nsb_cv.px + (size_t)dy * (size_t)nsb_cv.stride,
			(size_t)(view_h - dy) * (size_t)nsb_cv.stride * 4);
		int keep_l = dirty_l, keep_r = dirty_r, keep_t = dirty_t, keep_b = dirty_b;
		dirty_l = dirty_r = 0;
		dirty(0, view_h - dy, view_w, view_h);
		/* a part already dirty moves with the page */
		if (keep_l < keep_r)
			dirty(keep_l, keep_t - dy, keep_r, keep_b - dy);
		F->dirty_l = 0;   /* the Mac copies all of it: see frame_out */
	} else {
		memmove(nsb_cv.px + (size_t)(-dy) * (size_t)nsb_cv.stride, nsb_cv.px,
			(size_t)(view_h + dy) * (size_t)nsb_cv.stride * 4);
		int keep_l = dirty_l, keep_r = dirty_r, keep_t = dirty_t, keep_b = dirty_b;
		dirty_l = dirty_r = 0;
		dirty(0, 0, view_w, -dy);
		if (keep_l < keep_r)
			dirty(keep_l, keep_t - dy, keep_r, keep_b - dy);
	}
	state_flags |= 0x40000000u;     /* private: copy the whole view this frame */
}

static void draw_caret(struct gui_window *g)
{
	int x = g->caret_x - g->sx, y = g->caret_y - g->sy, h = g->caret_h, i;
	if (!h || x < 0 || x >= view_w)
		return;
	for (i = 0; i < h; i++) {
		int yy = y + i;
		if (yy >= dirty_t && yy < dirty_b && yy >= 0 && yy < view_h && x >= dirty_l && x < dirty_r)
			nsb_cv.px[(size_t)yy * (size_t)nsb_cv.stride + x] = 0;
	}
}

static void redraw(void)
{
	struct redraw_context ctx = { .interactive = true, .background_images = true, .plot = &nsb_plotters };
	struct rect clip;
	struct gui_window *g = top;
	if (dirty_l >= dirty_r || !nsb_cv.px)
		return;
	clip.x0 = dirty_l; clip.y0 = dirty_t; clip.x1 = dirty_r; clip.y1 = dirty_b;
	nsb_plotters.clip(&ctx, &clip);
	{
		/* white under everything: NetSurf paints the page's own background over it */
		int y;
		for (y = dirty_t; y < dirty_b; y++) {
			uint32_t *p = nsb_cv.px + (size_t)y * (size_t)nsb_cv.stride + dirty_l;
			for (int n = dirty_r - dirty_l; n; n--)
				*p++ = 0xFFFFFF;
		}
	}
	if (g && g->bw && browser_window_redraw_ready(g->bw))
		browser_window_redraw(g->bw, -g->sx, -g->sy, &clip, &ctx);
	if (g)
		draw_caret(g);
}

/* the 32-bit picture to the Mac's 1-bit one: ordered dither (Bayer 4x4) of the part that changed; the text is already
   black or white (font.c, nsb_mono) */
static void to_mono(int l, int t, int r, int b)
{
	static const uint8_t bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
	uint8_t *dst = nsb_mac(F->pixels, F->rowbytes * (uint32_t)view_h);
	int x, y;
	if (!dst)
		return;
	l &= ~7;
	for (y = t; y < b; y++) {
		const uint32_t *s = own_px + (size_t)y * (size_t)view_w;
		uint8_t *d = dst + (size_t)y * F->rowbytes;
		for (x = l; x < r; x++) {
			uint32_t p = s[x];
			unsigned lum = ((p >> 16 & 255) * 77 + (p >> 8 & 255) * 151 + (p & 255) * 28) >> 8;
			/* near-white and near-black solid: a page's pale background (#eee) as dots behind every line of
			   text is harder to read than white */
			unsigned th = lum >= 224 ? 0 : lum < 32 ? 256 : bayer[y & 3][x & 3] * 16 + 8;
			uint8_t bit = (uint8_t)(0x80 >> (x & 7));
			if (lum < th) d[x >> 3] |= bit; else d[x >> 3] &= (uint8_t)~bit;
		}
	}
}

/* ---- NetSurf's window table ----------------------------------------------------------------------------- */

static struct gui_window *gw_create(struct browser_window *bw, struct gui_window *existing, gui_window_create_flags fl)
{
	struct gui_window *g = calloc(1, sizeof *g);
	(void)existing; (void)fl;
	if (!g)
		return NULL;
	g->bw = bw;
	g->prev = top;
	top = g;
	state_flags |= NSB_ST_TITLE | NSB_ST_URL | NSB_ST_STATUS | NSB_ST_EXTENT | NSB_ST_SCROLLED;
	dirty_all();
	return g;
}

static void gw_destroy(struct gui_window *g)
{
	struct gui_window **pp;
	for (pp = &top; *pp; pp = &(*pp)->prev)
		if (*pp == g) {
			*pp = g->prev;
			break;
		}
	for (struct gui_window *o = top; o; o = o->prev)
		if (o->prev == g)
			o->prev = g->prev;
	free(g);
	state_flags |= NSB_ST_TITLE | NSB_ST_URL | NSB_ST_STATUS | NSB_ST_EXTENT | NSB_ST_SCROLLED;
	dirty_all();
}

static nserror gw_invalidate(struct gui_window *g, const struct rect *r)
{
	if (g != top)
		return NSERROR_OK;
	if (!r)
		dirty_all();
	else
		dirty(r->x0 - g->sx, r->y0 - g->sy, r->x1 - g->sx, r->y1 - g->sy);
	return NSERROR_OK;
}

static bool gw_get_scroll(struct gui_window *g, int *sx, int *sy)
{
	*sx = g->sx;
	*sy = g->sy;
	return true;
}

static nserror gw_set_scroll(struct gui_window *g, const struct rect *r)
{
	scroll_to(g, r->x0, r->y0);
	return NSERROR_OK;
}

static nserror gw_get_dimensions(struct gui_window *g, int *w, int *h)
{
	(void)g;
	*w = view_w;
	*h = view_h;
	return NSERROR_OK;
}

static nserror gw_event(struct gui_window *g, enum gui_window_event ev)
{
	switch (ev) {
	case GW_EVENT_UPDATE_EXTENT:
		state_flags |= NSB_ST_EXTENT;
		clamp_scroll(g);
		break;
	case GW_EVENT_REMOVE_CARET:
		if (g->caret_h && g == top)
			dirty(g->caret_x - g->sx, g->caret_y - g->sy, g->caret_x - g->sx + 1, g->caret_y - g->sy + g->caret_h);
		g->caret_h = 0;
		break;
	case GW_EVENT_START_THROBBER:
		g->busy = true;
		break;
	case GW_EVENT_STOP_THROBBER:
		g->busy = false;
		state_flags |= NSB_ST_EXTENT;
		break;
	case GW_EVENT_NEW_CONTENT:
		g->sx = g->sy = 0;
		state_flags |= NSB_ST_SCROLLED | NSB_ST_EXTENT;
		if (g == top)
			dirty_all();
		break;
	case GW_EVENT_PAGE_INFO_CHANGE:
		state_flags |= NSB_ST_URL;
		break;
	default:
		break;
	}
	return NSERROR_OK;
}

static void copy_str(char *d, const char *s, size_t n)
{
	size_t i = 0;
	if (s)
		for (; s[i] && i + 1 < n; i++)
			d[i] = s[i];
	d[i] = 0;
}

static void gw_set_title(struct gui_window *g, const char *t)
{
	copy_str(g->title, t, sizeof g->title);
	state_flags |= NSB_ST_TITLE;
}

static nserror gw_set_url(struct gui_window *g, struct nsurl *u)
{
	copy_str(g->url, nsurl_access(u), sizeof g->url);
	state_flags |= NSB_ST_URL;
	return NSERROR_OK;
}

static void gw_set_status(struct gui_window *g, const char *t)
{
	if (!t) t = "";
	if (strcmp(g->status, t)) {
		copy_str(g->status, t, sizeof g->status);
		state_flags |= NSB_ST_STATUS;
	}
}

static void gw_set_pointer(struct gui_window *g, enum gui_pointer_shape s)
{
	switch (s) {
	case GUI_POINTER_POINT: g->pointer = NSB_PTR_HAND; break;
	case GUI_POINTER_CARET: g->pointer = NSB_PTR_IBEAM; break;
	case GUI_POINTER_WAIT: case GUI_POINTER_PROGRESS: g->pointer = NSB_PTR_WAIT; break;
	case GUI_POINTER_CROSS: case GUI_POINTER_MOVE: g->pointer = NSB_PTR_CROSS; break;
	default: g->pointer = NSB_PTR_ARROW; break;
	}
}

static void gw_place_caret(struct gui_window *g, int x, int y, int h, const struct rect *clip)
{
	(void)clip;
	if (g->caret_h && g == top)
		dirty(g->caret_x - g->sx, g->caret_y - g->sy, g->caret_x - g->sx + 1, g->caret_y - g->sy + g->caret_h);
	g->caret_x = x;
	g->caret_y = y;
	g->caret_h = h;
	if (g == top)
		dirty(x - g->sx, y - g->sy, x - g->sx + 1, y - g->sy + h);
}

static void gw_console_log(struct gui_window *g, browser_window_console_source src, const char *msg, size_t len,
			   browser_window_console_flags flags)
{
	(void)g; (void)src; (void)msg; (void)len; (void)flags;
}

static struct gui_window_table window_table = {
	.create = gw_create,
	.destroy = gw_destroy,
	.invalidate = gw_invalidate,
	.get_scroll = gw_get_scroll,
	.set_scroll = gw_set_scroll,
	.get_dimensions = gw_get_dimensions,
	.event = gw_event,
	.set_title = gw_set_title,
	.set_url = gw_set_url,
	.set_status = gw_set_status,
	.set_pointer = gw_set_pointer,
	.place_caret = gw_place_caret,
	.console_log = gw_console_log,
};

/* ---- the other tables ------------------------------------------------------------------------------------- */

static void misc_quit(void) { }
static nserror misc_launch_url(struct nsurl *url) { (void)url; return NSERROR_NOT_IMPLEMENTED; }

static struct gui_misc_table misc_table = {
	.schedule = nsb_schedule,
	.quit = misc_quit,
	.launch_url = misc_launch_url,
};

struct nsb_res {
	const char *name;
	const uint8_t *data;
	uint32_t len;
};
extern const struct nsb_res nsb_resources[];

static const char *fetch_filetype(const char *path)
{
	const char *dot = strrchr(path, '.');
	if (!dot) return "text/plain";
	dot++;
	if (!strcasecmp(dot, "html") || !strcasecmp(dot, "htm")) return "text/html";
	if (!strcasecmp(dot, "css")) return "text/css";
	if (!strcasecmp(dot, "png")) return "image/png";
	if (!strcasecmp(dot, "gif")) return "image/gif";
	if (!strcasecmp(dot, "jpg") || !strcasecmp(dot, "jpeg")) return "image/jpeg";
	if (!strcasecmp(dot, "bmp")) return "image/bmp";
	if (!strcasecmp(dot, "ico")) return "image/x-icon";
	return "text/plain";
}

static nserror fetch_resource_data(const char *path, const uint8_t **data, size_t *len)
{
	for (const struct nsb_res *r = nsb_resources; r->name; r++)
		if (!strcmp(r->name, path)) {
			*data = r->data;
			*len = r->len;
			return NSERROR_OK;
		}
	return NSERROR_NOT_FOUND;
}

static nserror fetch_release_data(const uint8_t *data) { (void)data; return NSERROR_OK; }
static struct nsurl *fetch_resource_url(const char *path) { (void)path; return NULL; }

static struct gui_fetch_table fetch_table = {
	.filetype = fetch_filetype,
	.get_resource_url = fetch_resource_url,
	.get_resource_data = fetch_resource_data,
	.release_resource_data = fetch_release_data,
};

static void clip_get(char **buf, size_t *len)
{
	*buf = NULL;
	*len = 0;
	if (clip_text) {
		*buf = malloc(clip_len + 1);
		if (*buf) {
			memcpy(*buf, clip_text, clip_len + 1);
			*len = clip_len;
		}
	}
}

static void clip_set(const char *buf, size_t len, nsclipboard_styles styles[], int n)
{
	(void)styles; (void)n;
	free(clip_text);
	clip_text = malloc(len + 1);
	clip_len = clip_text ? len : 0;
	if (clip_text) {
		memcpy(clip_text, buf, len);
		clip_text[len] = 0;
	}
}

static struct gui_clipboard_table clipboard_table = { .get = clip_get, .set = clip_set };

/* find: the match is shown by NetSurf; nothing else to tell */
static void search_status(bool found, void *p) { (void)p; if (!found) state_flags |= NSB_ST_STATUS; }
static void search_hourglass(bool active, void *p) { (void)active; (void)p; }
static void search_add_recent(const char *s, void *p) { (void)s; (void)p; }
static void search_fwd(bool active, void *p) { (void)active; (void)p; }
static void search_back(bool active, void *p) { (void)active; (void)p; }
static struct gui_search_table search_table = {
	.status = search_status,
	.hourglass = search_hourglass,
	.add_recent = search_add_recent,
	.forward_state = search_fwd,
	.back_state = search_back,
};

static nserror set_defaults(struct nsoption_s *defaults)
{
	(void)defaults;
	nsoption_set_bool(enable_javascript, false);
	nsoption_set_int(memory_cache_size, 2 * 1024 * 1024);
	nsoption_set_int(disc_cache_size, 0);
	nsoption_set_int(max_fetchers, 8);
	nsoption_set_int(max_fetchers_per_host, 2);
	nsoption_set_int(max_cached_fetch_handles, 2);
	nsoption_set_int(font_size, 120);
	nsoption_set_int(font_min_size, 80);
	nsoption_set_bool(animate_images, true);
	nsoption_set_bool(block_advertisements, false);
	nsoption_set_charp(accept_language, strdup("en"));
	nsoption_set_charp(homepage_url, strdup("resource:welcome.html"));
	return NSERROR_OK;
}

/* ---- commands and input -------------------------------------------------------------------------------- */

static bool looks_like_address(const char *s)
{
	bool dot = false;
	if (strchr(s, ' '))
		return false;
	if (!strncmp(s, "about:", 6) || !strncmp(s, "resource:", 9) || !strncmp(s, "data:", 5) || strstr(s, "://"))
		return true;
	for (; *s; s++)
		if (*s == '.') dot = true;
	return dot;
}

static void go(const char *typed)
{
	char *buf;
	nsurl *url = NULL;
	nserror err;
	while (*typed == ' ') typed++;
	if (!*typed)
		return;
	buf = malloc(strlen(typed) * 3 + 64);
	if (!buf)
		return;
	if (looks_like_address(typed)) {
		if (strstr(typed, "://") || !strncmp(typed, "about:", 6) || !strncmp(typed, "resource:", 9) ||
		    !strncmp(typed, "data:", 5))
			strcpy(buf, typed);
		else
			sprintf(buf, "http://%s", typed);
	} else {
		/* words: DuckDuckGo's page for browsers without JavaScript */
		char *p = buf + sprintf(buf, "https://html.duckduckgo.com/html/?q=");
		for (const unsigned char *s = (const unsigned char *)typed; *s; s++) {
			if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') ||
			    *s == '-' || *s == '_' || *s == '.')
				*p++ = (char)*s;
			else if (*s == ' ')
				*p++ = '+';
			else
				p += sprintf(p, "%%%02X", *s);
		}
		*p = 0;
	}
	err = nsurl_create(buf, &url);
	free(buf);
	if (err != NSERROR_OK)
		return;
	if (top && top->bw)
		browser_window_navigate(top->bw, url, NULL, BW_NAVIGATE_HISTORY, NULL, NULL, NULL);
	else
		browser_window_create(BW_CREATE_HISTORY, url, NULL, NULL, NULL);
	nsurl_unref(url);
}

static int press_x, press_y, dragging, button_down, last_clicks;

static browser_mouse_state mods_of(uint32_t m)
{
	browser_mouse_state s = 0;
	if (m & NSB_MOD_SHIFT) s |= BROWSER_MOUSE_MOD_1;
	if (m & (NSB_MOD_CMD | NSB_MOD_CONTROL)) s |= BROWSER_MOUSE_MOD_2;
	if (m & NSB_MOD_OPTION) s |= BROWSER_MOUSE_MOD_3;
	return s;
}

static void scroll_by(int dx, int dy)
{
	if (top)
		scroll_to(top, top->sx + dx, top->sy + dy);
}

static void key(uint32_t k, uint32_t mods)
{
	struct gui_window *g = top;
	uint32_t nk = k;
	if (!g || !g->bw)
		return;
	switch (k) {
	case NSB_KEY_PAGE_UP: nk = NS_KEY_PAGE_UP; break;
	case NSB_KEY_PAGE_DOWN: nk = NS_KEY_PAGE_DOWN; break;
	case NSB_KEY_HOME: nk = NS_KEY_TEXT_START; break;
	case NSB_KEY_END: nk = NS_KEY_TEXT_END; break;
	case NSB_KEY_TAB: nk = (mods & NSB_MOD_SHIFT) ? NS_KEY_SHIFT_TAB : NS_KEY_TAB; break;
	default: break;
	}
	if (browser_window_key_press(g->bw, nk))
		return;
	/* not taken by a field: the keys that move the view */
	switch (k) {
	case NSB_KEY_UP: scroll_by(0, -32); break;
	case NSB_KEY_DOWN: scroll_by(0, 32); break;
	case NSB_KEY_LEFT: scroll_by(-32, 0); break;
	case NSB_KEY_RIGHT: scroll_by(32, 0); break;
	case NSB_KEY_PAGE_UP: scroll_by(0, -(view_h - 32)); break;
	case ' ':
		scroll_by(0, (mods & NSB_MOD_SHIFT) ? -(view_h - 32) : view_h - 32);
		break;
	case NSB_KEY_PAGE_DOWN: scroll_by(0, view_h - 32); break;
	case NSB_KEY_HOME: scroll_to(g, g->sx, 0); break;
	case NSB_KEY_END: scroll_to(g, g->sx, 1 << 28); break;
	case NSB_KEY_BACKSPACE:
		if (browser_window_back_available(g->bw))
			browser_window_history_back(g->bw, false);
		break;
	default: break;
	}
}

static void event(const struct nsb_event *e)
{
	struct gui_window *g = top;
	int x, y;
	if (!g || !g->bw)
		return;
	x = (int)e->x + g->sx;
	y = (int)e->y + g->sy;
	switch (e->type) {
	case NSB_EV_DOWN:
		press_x = x;
		press_y = y;
		dragging = 0;
		button_down = 1;
		last_clicks = (int)e->key;
		browser_window_mouse_click(g->bw, BROWSER_MOUSE_PRESS_1 | mods_of(e->mods), x, y);
		break;
	case NSB_EV_MOVE:
		if (button_down) {
			if (!dragging && (abs(x - press_x) > 4 || abs(y - press_y) > 4)) {
				dragging = 1;
				browser_window_mouse_click(g->bw, BROWSER_MOUSE_DRAG_1 | mods_of(e->mods), press_x, press_y);
			}
			if (dragging)
				browser_window_mouse_track(g->bw, BROWSER_MOUSE_DRAG_ON | BROWSER_MOUSE_HOLDING_1 |
							   mods_of(e->mods), x, y);
		} else {
			browser_window_mouse_track(g->bw, mods_of(e->mods), x, y);
		}
		break;
	case NSB_EV_UP:
		if (!button_down)
			break;
		button_down = 0;
		if (dragging) {
			browser_window_mouse_track(g->bw, mods_of(e->mods), x, y);
		} else {
			browser_mouse_state s = BROWSER_MOUSE_CLICK_1 | mods_of(e->mods);
			if (last_clicks == 2) s |= BROWSER_MOUSE_DOUBLE_CLICK;
			if (last_clicks >= 3) s |= BROWSER_MOUSE_TRIPLE_CLICK;
			browser_window_mouse_click(g->bw, s, x, y);
		}
		dragging = 0;
		break;
	case NSB_EV_KEY:
		key(e->key, e->mods);
		break;
	case NSB_EV_WHEEL:
		if (!browser_window_scroll_at_point(g->bw, (int)e->x + g->sx, (int)e->y + g->sy, (int)e->key >> 16,
						    (int16_t)(e->key & 0xFFFF)))
			scroll_by((int32_t)e->key >> 16, (int16_t)(e->key & 0xFFFF));
		break;
	case NSB_EV_LEAVE:
		browser_window_mouse_track(g->bw, BROWSER_MOUSE_LEAVE, x, y);
		break;
	}
}

static void command(void)
{
	struct gui_window *g = top;
	struct browser_window *bw = g ? g->bw : NULL;
	switch (F->cmd) {
	case NSB_CMD_GO:
		F->url[sizeof F->url - 1] = 0;
		go(F->url);
		break;
	case NSB_CMD_BACK:
		if (bw && browser_window_back_available(bw))
			browser_window_history_back(bw, false);
		else if (g && g->prev)
			browser_window_destroy(bw);         /* a window a page opened: back to its opener */
		break;
	case NSB_CMD_FORWARD:
		if (bw && browser_window_forward_available(bw))
			browser_window_history_forward(bw, false);
		break;
	case NSB_CMD_RELOAD:
		if (bw)
			browser_window_reload(bw, true);
		break;
	case NSB_CMD_STOP:
		if (bw)
			browser_window_stop(bw);
		break;
	case NSB_CMD_HOME:
		go(nsoption_charp(homepage_url));
		break;
	case NSB_CMD_SCROLL:
		if (g)
			scroll_to(g, (int)F->scroll_x, (int)F->scroll_y);
		break;
	case NSB_CMD_COPY:
		if (bw) {
			free(clip_text);
			clip_text = NULL;
			clip_len = 0;
			browser_window_key_press(bw, NS_KEY_COPY_SELECTION);
			copy_str(F->text, clip_text ? clip_text : "", sizeof F->text);
			state_flags |= NSB_ST_TEXT;
		}
		break;
	case NSB_CMD_SELECT_ALL:
		if (bw)
			browser_window_key_press(bw, NS_KEY_SELECT_ALL);
		break;
	case NSB_CMD_PASTE:
		if (bw) {
			F->url[sizeof F->url - 1] = 0;
			clip_set(F->url, strlen(F->url), NULL, 0);
			browser_window_key_press(bw, NS_KEY_PASTE);
		}
		break;
	case NSB_CMD_FIND:
		if (bw) {
			F->url[sizeof F->url - 1] = 0;
			browser_window_search(bw, NULL, F->key ? SEARCH_FLAG_BACKWARDS | SEARCH_FLAG_SHOWALL :
					      SEARCH_FLAG_FORWARDS | SEARCH_FLAG_SHOWALL, F->url);
		}
		break;
	case NSB_CMD_SCALE:
		if (bw && F->scroll_x >= 25 && F->scroll_x <= 400) {
			scale_pct = (int)F->scroll_x;
			browser_window_set_scale(bw, scale_pct / 100.0f, true);
		}
		break;
	}
	F->cmd = NSB_CMD_NONE;
}

/* ---- the frame ------------------------------------------------------------------------------------------- */

static void frame_view(void)
{
	int w = (int)F->width, h = (int)F->height, d = (int)F->depth;
	bool resized = w != view_w || h != view_h;
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	view_w = w;
	view_h = h;
	view_depth = d;
	nsb_mono = d != NSB_DEPTH_32;
	if (d == NSB_DEPTH_32) {
		nsb_cv.px = nsb_mac(F->pixels, F->rowbytes * (uint32_t)h);
		nsb_cv.stride = (int)(F->rowbytes / 4);
	} else {
		size_t need = (size_t)w * (size_t)h;
		if (need > own_px_n) {
			free(own_px);
			own_px = malloc(need * 4);
			own_px_n = own_px ? need : 0;
			resized = true;
		}
		nsb_cv.px = own_px;
		nsb_cv.stride = w;
	}
	nsb_cv.w = w;
	nsb_cv.h = h;
	if (resized) {
		dirty_all();
		for (struct gui_window *g = top; g; g = g->prev)
			if (g->bw)
				browser_window_schedule_reformat(g->bw);
	}
}

static void frame_out(void)
{
	struct gui_window *g = top;
	uint32_t st = state_flags & 0x0FFFFFFFu;
	F->state = 0;
	if (g) {
		int w = 0, h = 0;
		if (g->busy) F->state |= NSB_ST_BUSY;
		if (g->bw && browser_window_back_available(g->bw)) F->state |= NSB_ST_BACK;
		else if (g->prev) F->state |= NSB_ST_BACK;
		if (g->bw && browser_window_forward_available(g->bw)) F->state |= NSB_ST_FORWARD;
		if (g->bw && browser_window_has_content(g->bw))
			browser_window_get_extents(g->bw, true, &w, &h);
		F->extent_w = w;
		F->extent_h = h;
		F->sx = g->sx;
		F->sy = g->sy;
		F->pointer = (uint32_t)g->pointer;
		if (st & NSB_ST_TITLE) copy_str(F->title, g->title, sizeof F->title);
		if (st & NSB_ST_URL) copy_str(F->url_out, g->url, sizeof F->url_out);
		if (st & NSB_ST_STATUS) copy_str(F->status, g->status, sizeof F->status);
		if (g->bw) {
			browser_window_page_info_state pi = browser_window_get_page_info_state(g->bw);
			if (pi == PAGE_STATE_SECURE) F->state |= NSB_ST_SECURE;
			else if (pi == PAGE_STATE_SECURE_OVERRIDE || pi == PAGE_STATE_SECURE_ISSUES) F->state |= NSB_ST_INSECURE;
			if (browser_window_get_editor_flags(g->bw) & BW_EDITOR_CAN_COPY) F->state |= NSB_ST_SELECTION;
		}
	}
	F->state |= st;
	if (state_flags & 0x40000000u) {
		F->dirty_l = 0; F->dirty_t = 0; F->dirty_r = view_w; F->dirty_b = view_h;
	} else {
		F->dirty_l = dirty_l; F->dirty_t = dirty_t; F->dirty_r = dirty_r; F->dirty_b = dirty_b;
	}
	state_flags = 0;
	dirty_l = dirty_t = dirty_r = dirty_b = 0;
}

static uint64_t frame(void)
{
	uint32_t until;
	int next;
	if (stopped) {
		F->state = NSB_ST_QUIT;
		return 0;
	}
	until = nsb_ms() + (F->budget_ms ? F->budget_ms : 100);
	if (F->time_unix)
		nsb_set_clock(F->time_unix);
	frame_view();
	if (F->cmd)
		command();
	for (uint32_t i = 0; i < F->nevents && i < NSB_MAX_EVENTS; i++)
		event(&F->ev[i]);
	F->nevents = 0;
	next = nsb_schedule_run(until);
	redraw();
	if (view_depth != NSB_DEPTH_32 && dirty_l < dirty_r)
		to_mono(state_flags & 0x40000000u ? 0 : dirty_l, state_flags & 0x40000000u ? 0 : dirty_t,
			state_flags & 0x40000000u ? view_w : dirty_r, state_flags & 0x40000000u ? view_h : dirty_b);
	frame_out();
	F->next_ms = next < 0 ? 1000 : (uint32_t)next;
	return 0;
}

static uint64_t init(const uint8_t *pack, uint32_t pack_len)
{
	/* NetSurf keeps the table: it must outlive this call */
	static struct netsurf_table table = {
		.misc = &misc_table,
		.window = &window_table,
		.clipboard = &clipboard_table,
		.fetch = &fetch_table,
		.search = &search_table,
	};
	const uint8_t *msgs;
	size_t msgs_len;

	table.bitmap = nsb_bitmap_table;
	table.layout = nsb_layout_table;
	nserror err;
	nsurl *url;
	if (started)
		return 0;
	if (!nsb_font_init(pack, pack_len)) {
		nsb_log("browser: the font pack is missing or damaged");
		return 2;
	}
	err = netsurf_register(&table);
	if (err != NSERROR_OK) return 3;
	err = nsoption_init(set_defaults, &nsoptions, &nsoptions_default);
	if (err != NSERROR_OK) return 4;
	if (fetch_resource_data("Messages", &msgs, &msgs_len) == NSERROR_OK)
		messages_add_from_inline(msgs, msgs_len);
	browser_set_dpi(72);
	bitmap_set_format(&(bitmap_fmt_t) { .layout = BITMAP_LAYOUT_ARGB8888, .pma = true });
	err = netsurf_init(NULL);
	if (err != NSERROR_OK) {
		nsb_log("browser: netsurf_init failed (%d)", (int)err);
		return 5;
	}
	/* content/fetch.c registers the curl fetcher only WITH_CURL: http.c's fetcher takes its name */
	err = fetch_curl_register();
	if (err != NSERROR_OK) {
		nsb_log("browser: no http fetcher (%d)", (int)err);
		return 6;
	}
	started = true;
	frame_view();
	if (nsurl_create(nsoption_charp(homepage_url), &url) == NSERROR_OK) {
		browser_window_create(BW_CREATE_HISTORY, url, NULL, NULL, NULL);
		nsurl_unref(url);
	}
	return 0;
}

uint64_t nsb_main(uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2)
{
	switch (sel) {
	case NSB_PING:
		return NSB_VERSION;
	case NSB_INIT:
		F = nsb_mac(a0, sizeof *F);
		if (!F) return 1;
		return init(nsb_mac(a1, a2), a2);
	case NSB_FRAME:
		F = nsb_mac(a0, sizeof *F);
		if (!F || !started) return 1;
		return frame();
	case NSB_QUIT:
		if (started && !stopped) {
			stopped = true;
			while (top && top->bw)
				browser_window_destroy(top->bw);
			nsb_http_shutdown();
		}
		return 0;
	}
	return (uint64_t)-1000;
}
