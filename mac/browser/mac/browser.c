/* SPDX-License-Identifier: MPL-2.0
 *
 * mac/browser/mac/browser.c - Aurora68 Browser: the Mac program around the engine (NetSurf, mac/browser/engine).
 *
 * The engine is one entry point (engine/nsb.h): NSB_INIT, then NSB_FRAME again and again with the view's size,
 * the clicks and keys since the last frame and a command from the menus or the toolbar; it answers with the parts
 * of the picture that changed, the page's size and title, its address and the status line. Between those the
 * engine asks the program for memory and the network (net.c).
 *
 * Two engines, one program (the Aurora68 Native SDK's dual build): when Aurora68 Native is there (Gestalt 'a68n'),
 * the ARM image ('A68I' 128, build/arm/engine.bin) is loaded and every call runs on the Pi's ARM core while the
 * 68k waits, the asks answered between A68NativeStart and A68NativeResume. Otherwise, or if the ARM call fails, the
 * same engine compiled for the 68k (build/m68k/engine68k.o, linked in) runs in the program itself, its asks
 * answered at once. The fonts ('NSBF' 128) stay in the program's memory either way.
 *
 * The window: a toolbar (Back, Forward, Reload or Stop, Home, the address), the page with scroll bars, the status
 * line at the bottom left. Colour screens of 256 colours or more get the engine's 32-bit picture through CopyBits;
 * black-and-white Macs (and screens of 16 colours or fewer) get the engine's own dithered 1-bit picture.
 */
#include <stdint.h>
#include "toolbox.h"
#include "screens.h"
#include "../../../sdk/native/a68native.h"
#include "a68ask.h"
#include "a68arm.h"
#include "nsb.h"
#include "net.h"
#include "macroman.h"

void *mac_NewPtr(long size), *mac_NewHandle(long size);
void mac_DisposPtr(void *p), mac_DisposHandle(void *h), mac_HLock(void *h), mac_SetHandleSize(void *h, long size);
long mac_FreeMem(void), mac_GetHandleSize(void *h), mac_Gestalt(long sel, long *resp);
void *mac_TempNewHandle(long size);
uint64_t nsb_engine_68k(const A68Env *env, uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2);

#define M_APPLE 128
#define M_FILE  129
#define M_EDIT  130
#define M_VIEW  131
#define M_GO    132
#define TB      30                  /* the toolbar's height */
#define SB      15                  /* a scroll bar's width, less its overlapping line */
#define STATUS_W 190                /* the status line, left of the horizontal scroll bar */
#define RESERVE (640L * 1024)       /* heap the Toolbox keeps when the engine asks for memory */

enum { MODE_NONE, MODE_ARM, MODE_68K };

typedef struct {
	void *baseAddr; short rowBytes; Rect bounds; short pmVersion, packType; long packSize, hRes, vRes;
	short pixelType, pixelSize, cmpCount, cmpSize; long planeBytes; void *pmTable; long pmReserved;
} PixMap;
typedef struct { void *baseAddr; short rowBytes; Rect bounds; } BitMap;
typedef struct { short data[16], mask[16]; Point hot; } Cursor;

static unsigned char pbuf[256];
static void *win, *m_apple, *m_file, *m_edit, *m_view, *m_go;
static void *b_back, *b_fwd, *b_reload, *b_home, *vbar, *hbar;
static TEHandle te;
static Rect url_box, view_r;
static struct nsb_frame *F;
static struct A68AskBox *box;
static unsigned char *pix;
static void *pix_temp;              /* the picture's handle when it is in temporary memory */
static long pix_cap;
static short depth;                 /* 32 or 1: the picture's */
static short mode, quit, front = 1, focus_url, url_edited, busy, failed;
static A68NHandle arm;
static const unsigned char *fonts;
static long fonts_len;
static unsigned long next_tick, mem_given;
static short vscale = 1, hscale = 1;
static long ext_w, ext_h, cur_sx, cur_sy;
static unsigned long last_click, last_ptr_tick;
static Point last_click_pt, last_mouse;
static short clicks, tracking, cur_pointer = -1;
static char title[260], status[260], find_text[256], last_url[1024];
static uint32_t state;

static void set_rect(Rect *r, short l, short t, short rt, short b) { r->left = l; r->top = t; r->right = rt; r->bottom = b; }
static long view_w(void) { return view_r.right - view_r.left; }
static long view_h(void) { return view_r.bottom - view_r.top; }
static void cpy(char *d, const char *s, int n) { while (--n > 0 && *s) *d++ = *s++; *d = 0; }
static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *num(char *p, unsigned long v)
{
	char t[12];
	short n = 0;
	do t[n++] = (char)('0' + v % 10); while (v /= 10);
	while (n) *p++ = t[--n];
	*p = 0;
	return p;
}

/* ---- Mac Roman and UTF-8 ---------------------------------------------------------------------------------- */

static int utf8_put(char *o, unsigned c)
{
	if (c < 0x80) { o[0] = (char)c; return 1; }
	if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
	o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | ((c >> 6) & 63)); o[2] = (char)(0x80 | (c & 63));
	return 3;
}

static unsigned mac_to_uni(unsigned char c) { return c < 0x80 ? c : macroman_hi[c - 0x80]; }

static void mac_to_utf8(const unsigned char *s, long n, char *out, long max)
{
	long i, o = 0;
	for (i = 0; i < n && o < max - 4; i++)
		o += utf8_put(out + o, mac_to_uni(s[i]));
	out[o] = 0;
}

static unsigned char uni_to_mac(unsigned c)
{
	short k;
	if (c < 0x80) return (unsigned char)c;
	for (k = 0; k < 128; k++)
		if (macroman_hi[k] == c) return (unsigned char)(0x80 + k);
	if (c == 0x2028 || c == 0x2029) return ' ';
	return '?';
}

/* UTF-8 to Mac Roman; returns the length */
static long utf8_to_mac(const char *s, unsigned char *out, long max)
{
	const unsigned char *p = (const unsigned char *)s;
	long o = 0;
	while (*p && o < max - 1) {
		unsigned c = *p++;
		if (c >= 0xF0) { c = '?'; while ((*p & 0xC0) == 0x80) p++; }
		else if (c >= 0xE0) { c = (c & 15) << 12; if (*p) c |= (*p++ & 63) << 6; if (*p) c |= *p++ & 63; }
		else if (c >= 0xC0) { c = (c & 31) << 6; if (*p) c |= *p++ & 63; }
		else if (c >= 0x80) c = '?';
		if (c == '\n') c = '\r';
		out[o++] = uni_to_mac(c);
	}
	out[o] = 0;
	return o;
}

/* ---- memory: the partition first for the engine, System 7's temporary memory when it is full ---------------- */

/* temporary memory: outside the partition, from what the Mac has free (Process Manager, System 7) */
static short temp_ok(void)
{
	static short known, ok;
	long resp;
	if (!known) {
		known = 1;
		ok = mac_Gestalt(0x6F732020L /* 'os  ' */, &resp) == 0 && (resp & (1L << 5) /* real temporary memory */);
	}
	return ok;
}

/* a locked block of temporary memory, or 0; *h its handle */
static void *temp_block(long size, void **h)
{
	*h = temp_ok() ? mac_TempNewHandle(size) : 0;
	if (!*h) return 0;
	mac_HLock(*h);
	return *(void **)*h;
}

/* ---- the asks ------------------------------------------------------------------------------------------ */

static uint32_t serve(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
	uint32_t r;
	switch (code) {
	case A68ASK_BOX:
		return (uint32_t)box;
	case A68ASK_MEMORY: {
		void *p = 0, *h;
		if ((long)a0 <= 0)
			return A68ASK_FAIL;
		if (mac_FreeMem() - (long)a0 >= RESERVE)
			p = mac_NewPtr((long)a0);
		if (!p)
			p = temp_block((long)a0, &h);           /* kept until the program quits */
		if (!p) return A68ASK_FAIL;
		mem_given += a0;
		return (uint32_t)p;
	}
	}
	r = net_ask(code, a0, a1);
	return r;
}

/* the 68k engine's env: what the kernel gives the ARM image, here in the program */
static void env_log(const char *fmt, ...) { }
static uint64_t env_micros(void) { return (uint64_t)LM_TICKS * 16667u; }
static void *env_mac_ptr(uint32_t a, uint32_t len) { return (void *)a; }
static const A68Env env68 = { 2, 0, env_log, env_micros, env_mac_ptr, serve };

static void status_set(const char *s) { cpy(status, s, sizeof status); }
static void draw_status(void);
static short engine_start(void);

/* one call of the engine, on the ARM or the 68k; the ARM failing hands the work to the 68k engine */
static uint64_t engine(uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2)
{
	if (mode == MODE_ARM) {
		A68NBlock b;
		unsigned long args[3];
		short st;
		args[0] = a0; args[1] = a1; args[2] = a2;
		st = A68NativeStart(&b, arm, sel, args, 3);
		while (st == a68nAsks)
			st = A68NativeResume(&b, serve(b.resultLo, b.arg[0], b.arg[1], b.arg[2], b.arg[3], b.arg[4]));
		if (st == a68nOK)
			return (uint64_t)b.resultHi << 32 | b.resultLo;
		{
			char t[200], *p = put(t, "The ARM engine stopped (status -");
			p = num(p, (unsigned long)-st);
			put(p, "): Aurora68 Browser goes on with its 68k engine.");
			status_set(t);
		}
		A68NativeFree(arm);
		arm = 0;
		mode = MODE_68K;
		if (sel == NSB_QUIT || !engine_start())
			return 1;
		if (last_url[0] && sel == NSB_FRAME) {          /* the page again, on the 68k */
			cpy(F->url, last_url, sizeof F->url);
			F->cmd = NSB_CMD_GO;
		}
		if (sel == NSB_INIT)
			return 0;
	}
	if (mode == MODE_68K)
		return nsb_engine_68k(&env68, sel, a0, a1, a2);
	return 1;
}

/* ---- the picture -------------------------------------------------------------------------------------- */

static short screen_depth(void)
{
	Rect g = *PORT_RECT(win);
	char **gd;
	if (!scr_has_cqd()) return 1;
	SetPort(win);
	LocalToGlobal((Point *)&g.top);
	LocalToGlobal((Point *)&g.bottom);
	gd = (char **)GetMaxDevice(&g);
	if (gd && *gd) {
		char **pmh = *(char ***)(*gd + 22);
		if (pmh && *pmh) return *(short *)(*pmh + 32);
	}
	return 8;
}

static long rowbytes(void) { return depth == 32 ? view_w() * 4 : (view_w() + 15) / 16 * 2; }

static void pixels_free(void)
{
	if (pix_temp) mac_DisposHandle(pix_temp);
	else if (pix) mac_DisposPtr(pix);
	pix = 0;
	pix_temp = 0;
	pix_cap = 0;
}

/* The picture: a 32-bit one is 4 bytes a pixel, 14 MB for a window filling a 2560 x 1440 screen, more than the
   partition has beside the engine's heap. So it goes into System 7's temporary memory (outside the partition,
   from what the Finder has free) when there is some, else into the partition. */
static short pixels_fit(void)
{
	long need = rowbytes() * view_h();
	if (need <= pix_cap && pix) return 1;
	pixels_free();
	pix = temp_block(need, &pix_temp);
	if (!pix) {
		if (mac_FreeMem() - need < RESERVE) return 0;
		pix = mac_NewPtr(need);
		if (!pix) return 0;
	}
	pix_cap = need;
	memset(pix, 0xFF, (unsigned long)need);
	return 1;
}

static void blit(Rect *r)
{
	Rect d = *r;
	SetPort(win);
	d.top += view_r.top; d.bottom += view_r.top;
	d.left += view_r.left; d.right += view_r.left;
	if (depth == 32) {
		PixMap pm;
		memset(&pm, 0, sizeof pm);
		pm.baseAddr = pix;
		pm.rowBytes = (short)(rowbytes() | 0x8000);
		set_rect(&pm.bounds, 0, 0, (short)view_w(), (short)view_h());
		pm.hRes = pm.vRes = 0x480000L;
		pm.pixelType = 16;
		pm.pixelSize = 32;
		pm.cmpCount = 3;
		pm.cmpSize = 8;
		CopyBits(&pm, (char *)win + 2, r, &d, 0, 0);
	} else {
		BitMap bm;
		bm.baseAddr = pix;
		bm.rowBytes = (short)rowbytes();
		set_rect(&bm.bounds, 0, 0, (short)view_w(), (short)view_h());
		CopyBits(&bm, (char *)win + 2, r, &d, 0, 0);
	}
}

/* ---- the window's parts ---------------------------------------------------------------------------- */

static void layout(void)
{
	Rect pr = *PORT_RECT(win), r;
	short x = 6, w;
	static const char *names[4] = { "Back", "Forward", "Reload", "Home" };
	void **b[4];
	short i;
	b[0] = &b_back; b[1] = &b_fwd; b[2] = &b_reload; b[3] = &b_home;
	SetPort(win);
	TextFont(0);
	TextSize(12);
	for (i = 0; i < 4; i++) {
		w = (short)(StringWidth(pstr(pbuf, i == 2 ? "Reload" : names[i])) + 16);
		if (i == 2 && StringWidth(pstr(pbuf, "Stop")) + 16 > w) w = (short)(StringWidth(pbuf) + 16);
		set_rect(&r, x, 5, (short)(x + w), 25);
		if (!*b[i])
			*b[i] = (void *)NewControl(win, &r, pstr(pbuf, names[i]), 1, 0, 0, 1, pushButProc, 0);
		else {
			MoveControl(*b[i], r.left, r.top);
			SizeControl(*b[i], (short)(r.right - r.left), (short)(r.bottom - r.top));
		}
		x = (short)(r.right + 6);
	}
	set_rect(&url_box, (short)(x + 14), 6, (short)(pr.right - 8), 24);
	if (url_box.right < url_box.left + 60) url_box.right = (short)(url_box.left + 60);
	set_rect(&view_r, 0, TB + 1, (short)(pr.right - SB), (short)(pr.bottom - SB));
	set_rect(&r, (short)(pr.right - SB), TB, (short)(pr.right + 1), (short)(pr.bottom - SB + 1));
	if (!vbar) vbar = (void *)NewControl(win, &r, pstr(pbuf, ""), 1, 0, 0, 0, scrollBarProc, 0);
	else { MoveControl(vbar, r.left, r.top); SizeControl(vbar, (short)(r.right - r.left), (short)(r.bottom - r.top)); }
	set_rect(&r, STATUS_W, (short)(pr.bottom - SB), (short)(pr.right - SB + 1), (short)(pr.bottom + 1));
	if (!hbar) hbar = (void *)NewControl(win, &r, pstr(pbuf, ""), 1, 0, 0, 0, scrollBarProc, 0);
	else { MoveControl(hbar, r.left, r.top); SizeControl(hbar, (short)(r.right - r.left), (short)(r.bottom - r.top)); }
	r = url_box;
	InsetRect(&r, 3, 2);
	TextFont(3);
	TextSize(10);
	if (!te) {
		te = (TEHandle)TENew(&r, &r);
	} else {
		(*te)->destRect = r;
		(*te)->viewRect = r;
		TECalText(te);
	}
	TextFont(0);
	TextSize(12);
}

static void draw_lock(void)
{
	Rect r;
	set_rect(&r, (short)(url_box.left - 13), 10, (short)(url_box.left - 4), 22);
	SetPort(win);
	EraseRect(&r);
	if (!(state & (NSB_ST_SECURE | NSB_ST_INSECURE)))
		return;
	set_rect(&r, (short)(url_box.left - 12), 15, (short)(url_box.left - 4), 22);
	if (state & NSB_ST_SECURE) PaintRect(&r); else FrameRect(&r);
	set_rect(&r, (short)(url_box.left - 11), 10, (short)(url_box.left - 5), 18);
	FrameRoundRect(&r, 6, 6);
}

static void draw_status(void)
{
	Rect pr = *PORT_RECT(win), r;
	unsigned char t[256];
	long n;
	SetPort(win);
	set_rect(&r, 0, (short)(pr.bottom - SB + 1), STATUS_W, pr.bottom);
	EraseRect(&r);
	MoveTo(0, (short)(pr.bottom - SB));
	LineTo(STATUS_W, (short)(pr.bottom - SB));
	ClipRect(&r);
	TextFont(3);
	TextSize(9);
	n = utf8_to_mac(status, t, sizeof t);
	MoveTo(4, (short)(pr.bottom - 4));
	DrawText(t, 0, (short)n);
	TextFont(0);
	TextSize(12);
	ClipRect(&pr);
}

static void draw_chrome(void)
{
	Rect pr = *PORT_RECT(win), r;
	SetPort(win);
	set_rect(&r, 0, 0, pr.right, TB);
	MoveTo(0, TB);
	LineTo(pr.right, TB);
	FrameRect(&url_box);
	TEUpdate(&url_box, te);
	DrawControls(win);
	draw_lock();
	draw_status();
	DrawGrowIcon(win);
}

static void set_title(void)
{
	char t[300], *p = t;
	unsigned char m[300];
	long n;
	p = put(p, title[0] ? title : "Aurora68 Browser");
	put(p, mode == MODE_ARM ? " (ARM)" : mode == MODE_68K ? " (68k)" : "");
	n = utf8_to_mac(t, m + 1, 254);
	m[0] = (unsigned char)n;
	SetWTitle(win, m);
}

static void set_url_field(const char *u)
{
	unsigned char m[1024];
	long n = utf8_to_mac(u, m, sizeof m);
	TESetText(m, n, te);
	TESetSelect(0, 0, te);
	SetPort(win);
	EraseRect(&(*te)->viewRect);
	TEUpdate(&(*te)->viewRect, te);
	url_edited = 0;
}

static void bars(void)
{
	long vmax = ext_h - view_h(), hmax = ext_w - view_w();
	if (vmax < 0) vmax = 0;
	if (hmax < 0) hmax = 0;
	vscale = (short)(vmax > 32000 ? vmax / 32000 + 1 : 1);
	hscale = (short)(hmax > 32000 ? hmax / 32000 + 1 : 1);
	SetCtlMax(vbar, (short)(vmax / vscale));
	SetCtlValue(vbar, (short)(cur_sy / vscale));
	SetCtlMax(hbar, (short)(hmax / hscale));
	SetCtlValue(hbar, (short)(cur_sx / hscale));
}

static void buttons(void)
{
	HiliteControl(b_back, (state & NSB_ST_BACK) ? 0 : 255);
	HiliteControl(b_fwd, (state & NSB_ST_FORWARD) ? 0 : 255);
	if (((state & NSB_ST_BUSY) != 0) != busy) {
		busy = (short)((state & NSB_ST_BUSY) != 0);
		SetCTitle(b_reload, pstr(pbuf, busy ? "Stop" : "Reload"));
	}
	if (state & NSB_ST_BACK) EnableItem(m_go, 1); else DisableItem(m_go, 1);
	if (state & NSB_ST_FORWARD) EnableItem(m_go, 2); else DisableItem(m_go, 2);
}

/* ---- pointers ---------------------------------------------------------------------------------------- */

static const Cursor hand = {
	{ 0x0300, 0x0480, 0x0480, 0x0480, 0x04E0, 0x049C, 0x0492, 0x3492,
	  0x4C02, 0x4402, 0x2002, 0x1002, 0x0804, 0x0404, 0x0208, 0x03F8 },
	{ 0x0300, 0x0780, 0x0780, 0x0780, 0x07E0, 0x07FC, 0x07FE, 0x3FFE,
	  0x7FFE, 0x7FFE, 0x3FFE, 0x1FFE, 0x0FFC, 0x07FC, 0x03F8, 0x03F8 },
	{ 0, 6 }
};

static void pointer(short p)
{
	void **c;
	if (p == cur_pointer) return;
	cur_pointer = p;
	switch (p) {
	case NSB_PTR_HAND: SetCursor(&hand); return;
	case NSB_PTR_IBEAM: c = (void **)GetCursor(1); break;
	case NSB_PTR_CROSS: c = (void **)GetCursor(2); break;
	case NSB_PTR_WAIT: c = (void **)GetCursor(4); break;
	default: InitCursor(); return;
	}
	if (c && *c) SetCursor(*c); else InitCursor();
}

/* ---- frames ------------------------------------------------------------------------------------------ */

static void add_event(uint32_t type, short x, short y, uint32_t key, uint32_t mods)
{
	struct nsb_event *e;
	if (F->nevents >= NSB_MAX_EVENTS) return;
	e = &F->ev[F->nevents++];
	e->type = type; e->x = x; e->y = y; e->key = key; e->mods = mods;
}

static void frame(void)
{
	unsigned long now = LM_TICKS;
	short d = screen_depth() >= 8 ? 32 : 1;
	if (failed) return;
	if (d != depth) {
		depth = d;
		pixels_free();
	}
	if (!pixels_fit()) {
		status_set("Not enough memory for the page's picture: make the window smaller or quit another program.");
		draw_status();
		next_tick = now + 60;
		return;
	}
	F->pixels = (nsb_addr)pix;
	F->rowbytes = (nsb_u32)rowbytes();
	F->width = view_w();
	F->height = view_h();
	F->depth = (nsb_u32)depth;
	F->now_ms = now * 50 / 3;
	F->time_unix = LM_TIME > 2082844800UL ? LM_TIME - 2082844800UL : 0;
	F->budget_ms = mode == MODE_ARM ? 150 : 80;
	if (F->cmd == NSB_CMD_GO)
		cpy(last_url, F->url, sizeof last_url);
	engine(NSB_FRAME, (uint32_t)F, 0, 0);
	F->nevents = 0;
	F->cmd = 0;
	state = F->state;
	if (state & NSB_ST_QUIT) {
		status_set("The engine stopped: it may be out of memory. Quit and give Aurora68 Browser more memory.");
		failed = 1;
		draw_status();
		return;
	}
	if (F->dirty_l < F->dirty_r && F->dirty_t < F->dirty_b) {
		Rect r;
		set_rect(&r, (short)F->dirty_l, (short)F->dirty_t, (short)F->dirty_r, (short)F->dirty_b);
		blit(&r);
	}
	if (state & NSB_ST_TITLE) { cpy(title, F->title, sizeof title); set_title(); }
	if (state & NSB_ST_URL) {
		last_mouse.h = -32768;                          /* a new page: the pointer's shape from where it is now */
		cpy(last_url, F->url_out, sizeof last_url);
		if (!(focus_url && url_edited)) set_url_field(F->url_out);
	}
	if (state & NSB_ST_STATUS) { cpy(status, F->status, sizeof status); draw_status(); }
	if (state & NSB_ST_TEXT) {                          /* Copy: the selection's text onto the clipboard */
		static unsigned char t[4096];
		long n = utf8_to_mac(F->text, t, sizeof t);
		ZeroScrap();
		PutScrap(n, TYPE('T', 'E', 'X', 'T'), t);
	}
	if (F->extent_w != ext_w || F->extent_h != ext_h || F->sx != cur_sx || F->sy != cur_sy) {
		ext_w = F->extent_w; ext_h = F->extent_h; cur_sx = F->sx; cur_sy = F->sy;
		bars();
	}
	buttons();
	draw_lock();
	if (state & NSB_ST_SELECTION) EnableItem(m_edit, 4); else if (!focus_url) DisableItem(m_edit, 4);
	next_tick = now + (F->next_ms ? (F->next_ms * 3 + 49) / 50 : 0);
	if (state & NSB_ST_BUSY && next_tick > now + 2) next_tick = now + 2;
}

static void command(uint32_t cmd)
{
	F->cmd = cmd;
	frame();
}

static void scroll_to(long x, long y)
{
	F->scroll_x = x;
	F->scroll_y = y;
	command(NSB_CMD_SCROLL);
}

/* a scroll bar's arrows and grey parts, held: the page moves while the button is down */
void c_ctl_action(void *ctl, int part)
{
	long step, page;
	int v = ctl == vbar;
	page = (v ? view_h() : view_w()) - 32;
	step = 32;
	if (page < step) page = step;
	switch (part) {
	case inUpButton: step = -step; break;
	case inDownButton: break;
	case inPageUp: step = -page; break;
	case inPageDown: step = page; break;
	default: return;
	}
	if (v) scroll_to(cur_sx, cur_sy + step);
	else scroll_to(cur_sx + step, cur_sy);
}

/* ---- dialogs (Find, About): item lists built in memory -------------------------------------------- */

static void *items;
static long items_len;

static void item(short type, short l, short t, short r, short b, const char *text)
{
	long n = (long)strlen(text), at = items_len, k;
	char *p;
	mac_SetHandleSize(items, items_len + 14 + n + 1);
	p = *(char **)items;
	memset(p + at, 0, 4);
	*(short *)(p + at + 4) = t; *(short *)(p + at + 6) = l;
	*(short *)(p + at + 8) = b; *(short *)(p + at + 10) = r;
	p[at + 12] = (char)type;
	p[at + 13] = (char)n;
	for (k = 0; k < n; k++) p[at + 14 + k] = text[k];
	items_len = at + 14 + n + (n & 1);
	*(short *)p += 1;
}

static void items_new(void)
{
	items = mac_NewHandle(2);
	**(short **)items = -1;
	items_len = 2;
}

static void *dialog_open(short w, short h)
{
	Rect sc[SCR_MAX], b;
	short l, t;
	void *d;
	scr_list(sc);
	l = (short)(sc[0].left + (sc[0].right - sc[0].left - w) / 2);
	t = (short)(sc[0].top + scr_mbar() + (sc[0].bottom - sc[0].top - scr_mbar() - h) / 3);
	set_rect(&b, l, t, (short)(l + w), (short)(t + h));
	d = NewDialog(0, &b, pstr(pbuf, ""), 1, 1 /* dBoxProc */, (void *)-1, 0, 0, items);
	return d;
}

static void default_ring(void *d, short n)
{
	short type;
	void *h;
	Rect r;
	GetDItem(d, n, &type, &h, &r);
	SetPort(d);
	PenSize(3, 3);
	InsetRect(&r, -4, -4);
	FrameRoundRect(&r, 16, 16);
	PenNormal();
}

static void about(void)
{
	void *d;
	short hit = 0;
	char t[400], *p = t;
	p = put(p, "Aurora68 Browser 1.0\rNetSurf 3.11 for the classic Mac OS, with BearSSL for secure pages.\r\r");
	p = put(p, mode == MODE_ARM ? "The engine runs on the Pi's ARM core (Aurora68 Native)." :
	                              "The engine runs on the 68k.");
	p = put(p, "\rMemory for pages: ");
	p = num(p, mem_given >> 10);
	put(p, " KB.");
	items_new();
	item(4, 290, 164, 360, 184, "OK");
	item(8 + 128, 16, 12, 370, 112, t);
	/* the IJG's licence asks for this sentence with the program */
	item(8 + 128, 16, 116, 370, 156, "Pictures: libpng, zlib, and code based in part on the work of the "
	     "Independent JPEG Group.");
	d = dialog_open(380, 196);
	default_ring(d, 1);
	while (hit != 1)
		ModalDialog(0, &hit);
	DisposDialog(d);
}

static short ask_find(void)
{
	void *d, *h;
	short hit = 0, type;
	Rect r;
	unsigned char s[256];
	items_new();
	item(4, 230, 70, 300, 90, "Find");
	item(4, 146, 70, 216, 90, "Cancel");
	item(8 + 128, 14, 14, 60, 30, "Find:");
	item(16, 62, 14, 296, 30, "");
	d = dialog_open(312, 102);
	GetDItem(d, 4, &type, &h, &r);
	s[0] = (unsigned char)utf8_to_mac(find_text, s + 1, 255);
	SetIText(h, s);
	SelIText(d, 4, 0, 32767);
	default_ring(d, 1);
	while (hit != 1 && hit != 2)
		ModalDialog(0, &hit);
	if (hit == 1) {
		GetIText(h, s);
		mac_to_utf8(s + 1, s[0], find_text, sizeof find_text);
	}
	DisposDialog(d);
	return hit == 1 && find_text[0];
}

/* ---- menus ------------------------------------------------------------------------------------------- */

static void focus(short url)
{
	if (url == focus_url) return;
	focus_url = url;
	if (url) { TEActivate(te); EnableItem(m_edit, 3); EnableItem(m_edit, 5); EnableItem(m_edit, 6); }
	else { TEDeactivate(te); DisableItem(m_edit, 3); DisableItem(m_edit, 6); }
}

static void go_typed(void)
{
	long n = (*te)->teLength;
	char u[1024];
	if (n <= 0) return;
	mac_to_utf8((const unsigned char *)*(*te)->hText, n, u, sizeof u);
	cpy(F->url, u, sizeof F->url);
	url_edited = 0;
	focus(0);
	command(NSB_CMD_GO);
}

static void paste_into_page(void)
{
	void *h = mac_NewHandle(0);
	long off, n;
	if (!h) return;
	n = GetScrap(h, TYPE('T', 'E', 'X', 'T'), &off);
	if (n > 0) {
		mac_to_utf8(*(unsigned char **)h, n > 300 ? 300 : n, F->url, sizeof F->url);
		command(NSB_CMD_PASTE);
	}
	mac_DisposHandle(h);
}

static void do_menu(long mr)
{
	short menu = (short)(mr >> 16), it = (short)mr;
	switch (menu) {
	case M_APPLE:
		if (it == 1) about();
		else { GetItem(m_apple, it, pbuf); OpenDeskAcc(pbuf); }
		break;
	case M_FILE:
		if (it == 1) { focus(1); TESetSelect(0, 32767, te); }
		else if (it == 3 || it == 4) quit = 1;
		break;
	case M_EDIT:
		if (SystemEdit((short)(it - 1))) break;
		if (focus_url) {
			if (it == 3) { TECut(te); url_edited = 1; }
			else if (it == 4) TECopy(te);
			else if (it == 5) { TEPaste(te); url_edited = 1; }
			else if (it == 6) { TEDelete(te); url_edited = 1; }
			else if (it == 7) TESetSelect(0, 32767, te);
			if (it == 3 || it == 4) { ZeroScrap(); /* TEToScrap is not in every ROM: put the selection there */
				{ short s = (*te)->selStart, e = (*te)->selEnd;
				  if (e > s) PutScrap(e - s, TYPE('T', 'E', 'X', 'T'), *(*te)->hText + s); } }
		} else {
			if (it == 4) command(NSB_CMD_COPY);
			else if (it == 5) paste_into_page();
			else if (it == 7) command(NSB_CMD_SELECT_ALL);
		}
		if (it == 9 && ask_find()) { cpy(F->url, find_text, sizeof F->url); F->key = 0; command(NSB_CMD_FIND); }
		if (it == 10 && find_text[0]) { cpy(F->url, find_text, sizeof F->url); F->key = 0; command(NSB_CMD_FIND); }
		break;
	case M_VIEW:
		if (it == 1) command(NSB_CMD_RELOAD);
		else if (it == 2) command(NSB_CMD_STOP);
		else if (it >= 4 && it <= 6) {
			static short pct = 100;
			pct = it == 4 ? (short)(pct + 10) : it == 5 ? (short)(pct - 10) : 100;
			if (pct < 50) pct = 50;
			if (pct > 300) pct = 300;
			F->scroll_x = pct;
			command(NSB_CMD_SCALE);
		}
		break;
	case M_GO:
		if (it == 1) command(NSB_CMD_BACK);
		else if (it == 2) command(NSB_CMD_FORWARD);
		else if (it == 3) command(NSB_CMD_HOME);
		break;
	}
	HiliteMenu(0);
}

static void menus(void)
{
	unsigned char apple[2] = { 1, 0x14 };
	m_apple = NewMenu(M_APPLE, apple);
	AppendMenu(m_apple, pstr(pbuf, "About Aurora68 Browser\xC9;(-"));
	AddResMenu(m_apple, TYPE('D', 'R', 'V', 'R'));
	InsertMenu(m_apple, 0);
	m_file = NewMenu(M_FILE, pstr(pbuf, "File"));
	AppendMenu(m_file, pstr(pbuf, "Open Location\xC9/L;(-;Close/W;Quit/Q"));
	InsertMenu(m_file, 0);
	m_edit = NewMenu(M_EDIT, pstr(pbuf, "Edit"));
	AppendMenu(m_edit, pstr(pbuf, "(Undo/Z;(-;Cut/X;Copy/C;Paste/V;Clear;Select All/A;(-;Find\xC9/F;Find Again/G"));
	InsertMenu(m_edit, 0);
	m_view = NewMenu(M_VIEW, pstr(pbuf, "View"));
	AppendMenu(m_view, pstr(pbuf, "Reload/R;Stop/.;(-;Larger Text/=;Smaller Text/-;Actual Size/0"));
	InsertMenu(m_view, 0);
	m_go = NewMenu(M_GO, pstr(pbuf, "Go"));
	AppendMenu(m_go, pstr(pbuf, "Back/[;Forward/];Home/H"));
	InsertMenu(m_go, 0);
	DrawMenuBar();
	DisableItem(m_edit, 3);
	DisableItem(m_edit, 6);
}

/* ---- events ---------------------------------------------------------------------------------------- */

static void content_click(EventRecord *ev)
{
	Point p = ev->where;
	void *ctl = 0;
	short part;
	SetPort(win);
	GlobalToLocal(&p);
	part = FindControl(pt_long(p), win, &ctl);
	if (ctl && part) {
		if (ctl == vbar || ctl == hbar) {
			if (part == inThumb) {
				TrackControl(ctl, pt_long(p), 0);
				if (ctl == vbar) scroll_to(cur_sx, (long)GetCtlValue(vbar) * vscale);
				else scroll_to((long)GetCtlValue(hbar) * hscale, cur_sy);
			} else {
				TrackControl(ctl, pt_long(p), (void *)pas_ctl_action);
			}
		} else if (TrackControl(ctl, pt_long(p), 0)) {
			if (ctl == b_back) command(NSB_CMD_BACK);
			else if (ctl == b_fwd) command(NSB_CMD_FORWARD);
			else if (ctl == b_reload) command(busy ? NSB_CMD_STOP : NSB_CMD_RELOAD);
			else if (ctl == b_home) command(NSB_CMD_HOME);
		}
		return;
	}
	if (PtInRect(pt_long(p), &url_box)) {
		focus(1);
		TEClick(pt_long(p), (ev->modifiers & shiftKey) != 0, te);
		return;
	}
	if (PtInRect(pt_long(p), &view_r)) {
		short x = (short)(p.h - view_r.left), y = (short)(p.v - view_r.top);
		focus(0);
		if (ev->when - last_click <= *(volatile unsigned long *)0x2F0 &&
		    p.h - last_click_pt.h < 4 && last_click_pt.h - p.h < 4 && p.v - last_click_pt.v < 4 && last_click_pt.v - p.v < 4)
			clicks = (short)(clicks < 3 ? clicks + 1 : 3);
		else
			clicks = 1;
		last_click = ev->when;
		last_click_pt = p;
		add_event(NSB_EV_MOVE, x, y, 0, (uint32_t)ev->modifiers);
		add_event(NSB_EV_DOWN, x, y, (uint32_t)clicks, (uint32_t)ev->modifiers);
		tracking = 1;
		last_mouse = p;
		frame();
	}
}

/* the pointer over the page: its moves (links light up, drags select) and its shape */
static void mouse_poll(void)
{
	Point p;
	if (!front || FrontWindow() != win) return;
	SetPort(win);
	GetMouse(&p);
	if (tracking) {
		short x = (short)(p.h - view_r.left), y = (short)(p.v - view_r.top);
		if (!StillDown()) {
			add_event(NSB_EV_UP, x, y, 0, 0);
			tracking = 0;
			frame();
			return;
		}
		if (p.h != last_mouse.h || p.v != last_mouse.v) {
			add_event(NSB_EV_MOVE, x, y, 0, NSB_MOD_BUTTON);
			last_mouse = p;
			frame();
		}
		return;
	}
	if (PtInRect(pt_long(p), &view_r)) {
		if ((p.h != last_mouse.h || p.v != last_mouse.v) && LM_TICKS - last_ptr_tick >= 3) {
			add_event(NSB_EV_MOVE, (short)(p.h - view_r.left), (short)(p.v - view_r.top), 0, 0);
			last_mouse = p;
			last_ptr_tick = LM_TICKS;
			next_tick = LM_TICKS;
		}
		pointer((short)F->pointer);
	} else if (PtInRect(pt_long(p), &url_box)) {
		pointer(NSB_PTR_IBEAM);
	} else {
		pointer(NSB_PTR_ARROW);
	}
}

static void key_down(EventRecord *ev)
{
	unsigned char c = (unsigned char)(ev->message & charCodeMask);
	short code = (short)((ev->message >> 8) & 0x7F);
	uint32_t k;
	if (ev->modifiers & cmdKey) {
		do_menu(MenuKey((char)c));
		return;
	}
	if (focus_url) {
		if (c == 13 || c == 3) go_typed();
		else if (c == 9) focus(0);
		else if (c == 27) { set_url_field(last_url); focus(0); }
		else { TEKey(c, te); url_edited = 1; }
		return;
	}
	switch (c) {
	case 1: k = NSB_KEY_HOME; break;
	case 4: k = NSB_KEY_END; break;
	case 11: k = NSB_KEY_PAGE_UP; break;
	case 12: k = NSB_KEY_PAGE_DOWN; break;
	case 3: k = NSB_KEY_RETURN; break;
	case 16: return;                                  /* the F keys */
	default: k = mac_to_uni(c);
	}
	if (code == 0x75) k = NSB_KEY_DELETE;
	add_event(NSB_EV_KEY, 0, 0, k, (uint32_t)ev->modifiers);
	frame();
}

static void resized(void)
{
	Rect pr;
	SetPort(win);
	pr = *PORT_RECT(win);
	ClipRect(&pr);
	EraseRect(&pr);
	InvalRect(&pr);
	layout();
	pixels_fit();
	frame();
}

static void window_open(void)
{
	Rect sc[SCR_MAX], room, b;
	short w, h;
	int n = scr_list(sc);
	(void)n;
	room = scr_room(&sc[0], 1);
	w = (short)(room.right - room.left - 12);
	h = (short)(room.bottom - room.top - 10);
	if (w > 1024) w = 1024;
	if (h > 800) h = 800;
	set_rect(&b, (short)(room.left + 6), (short)(room.top + 4), (short)(room.left + 6 + w), (short)(room.top + 4 + h));
	if (scr_has_cqd())
		win = NewCWindow(0, &b, pstr(pbuf, "Aurora68 Browser"), 1, zoomDocProc, (void *)-1, 1, 0);
	else
		win = NewWindow(0, &b, pstr(pbuf, "Aurora68 Browser"), 1, zoomDocProc, (void *)-1, 1, 0);
	SetPort(win);
	layout();
}

/* the engine, loaded and started: the ARM's when Aurora68 Native is there, else the 68k's */
static short engine_start(void)
{
	uint64_t r;
	if (!pixels_fit()) return 0;
	F->version = NSB_VERSION;
	F->pixels = (nsb_addr)pix;
	F->rowbytes = (nsb_u32)rowbytes();
	F->width = view_w();
	F->height = view_h();
	F->depth = (nsb_u32)depth;
	r = engine(NSB_INIT, (uint32_t)F, (uint32_t)fonts, (uint32_t)fonts_len);
	if (r) {
		char t[120];
		num(put(t, "The browser engine did not start (error "), (unsigned long)r);
		put(t + strlen(t), ").");
		status_set(t);
		return 0;
	}
	return 1;
}

static short start(void)
{
	void **h;
	long fpu = 0;
	box = mac_newptr(sizeof(struct A68AskBox));
	F = mac_newptr(sizeof(struct nsb_frame));
	if (!box || !F) { status_set("Not enough memory to start."); return 0; }
	box->size = A68BOX_DATA;
	h = (void **)GetResource(TYPE('N', 'S', 'B', 'F'), 128);
	if (!h || !*h) { status_set("The fonts ('NSBF' 128) are missing from the program."); return 0; }
	mac_HLock(h);
	fonts = *h;
	fonts_len = mac_GetHandleSize(h);
	depth = screen_depth() >= 8 ? 32 : 1;
	if (A68NativeAvailable()) {
		void **img = (void **)GetResource(TYPE('A', '6', '8', 'I'), 128);
		if (img && *img) {
			unsigned long v = 0;
			mac_HLock(img);
			if (A68NativeLoad(*img, mac_GetHandleSize(img), &arm) == a68nOK &&
			    A68NativeCall(arm, NSB_PING, 0, 0, 0, 0, &v) == a68nOK && v == NSB_VERSION)
				mode = MODE_ARM;
			else if (arm) { A68NativeFree(arm); arm = 0; }
			ReleaseResource(img);                         /* the kernel has its own copy */
		}
	}
	if (mode != MODE_ARM) {
		if (LM_SYSVERSION < 0x0604 || mac_Gestalt(TYPE('f', 'p', 'u', ' '), &fpu) || !fpu) {
			status_set("Aurora68 Browser needs Aurora68 Native (the Pi's ARM core) or a 68k with a maths coprocessor.");
			return 0;
		}
		mode = MODE_68K;
	}
	if (!net_init(box))
		status_set(net_why());
	return engine_start();
}

int main(void)
{
	EventRecord ev;
	menus();
	window_open();
	status_set("Starting...");
	draw_chrome();
	if (!start()) {
		failed = 1;
		draw_status();
	}
	set_title();
	while (!quit) {
		unsigned long now = LM_TICKS;
		long sleep = failed ? 30 : next_tick > now ? (long)(next_tick - now) : 0;
		if (tracking) sleep = 0;
		if (focus_url && sleep > 15) sleep = 15;
		if (WaitNextEvent(everyEvent, &ev, sleep, 0)) {
			switch (ev.what) {
			case mouseDown: {
				void *w = 0;
				short part = FindWindow(pt_long(ev.where), &w);
				if (part == inMenuBar) do_menu(MenuSelect(pt_long(ev.where)));
				else if (part == inSysWindow) SystemClick(&ev, w);
				else if (part == inDrag) DragWindow(w, pt_long(ev.where), RGN_BBOX(LM_GRAYRGN));
				else if (part == inGoAway && w == win) { if (TrackGoAway(w, pt_long(ev.where))) quit = 1; }
				else if (part == inGrow && w == win) {
					Rect lim;
					long r;
					set_rect(&lim, 360, 180, 4096, 4096);
					r = GrowWindow(win, pt_long(ev.where), &lim);
					if (r) { SizeWindow(win, (short)r, (short)(r >> 16), 1); resized(); }
				} else if ((part == inZoomIn || part == inZoomOut) && w == win) {
					if (TrackBox(win, pt_long(ev.where), part)) {
						SetPort(win);
						EraseRect(PORT_RECT(win));
						ZoomWindow(win, part, 0);
						resized();
					}
				} else if (part == inContent && w == win) {
					if (FrontWindow() != win) SelectWindow(win);
					else if (!failed) content_click(&ev);
				}
				break;
			}
			case keyDown:
			case autoKey:
				if (!failed || (ev.modifiers & cmdKey)) key_down(&ev);
				break;
			case updateEvt:
				if ((void *)ev.message == win) {
					SetPort(win);
					BeginUpdate(win);
					EraseRect(PORT_RECT(win));
					draw_chrome();
					if (pix && !failed) {
						Rect r;
						set_rect(&r, 0, 0, (short)view_w(), (short)view_h());
						blit(&r);
					}
					EndUpdate(win);
				}
				break;
			case activateEvt:
				if ((void *)ev.message == win) {
					short on = (short)(ev.modifiers & activeFlag);
					if (on && focus_url) TEActivate(te); else TEDeactivate(te);
					SetPort(win);
					DrawGrowIcon(win);
					HiliteControl(vbar, on ? 0 : 255);
					HiliteControl(hbar, on ? 0 : 255);
				}
				break;
			case osEvt:
				if (((unsigned long)ev.message >> 24) == suspendResumeMessage) {
					front = (short)(ev.message & resumeFlag);
					if (!front && tracking) tracking = 0;
				}
				break;
			case diskEvt:
				disk_event(&ev);
				break;
			}
		}
		if (failed) continue;
		if (focus_url) TEIdle(te);
		mouse_poll();
		if (F->nevents || LM_TICKS >= next_tick)
			frame();
	}
	if (mode != MODE_NONE && !failed)
		engine(NSB_QUIT, 0, 0, 0);
	net_close_all();
	if (arm)
		A68NativeFree(arm);
	return 0;
}
