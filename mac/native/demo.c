/* mac/native/demo.c - "Aurora68 Native Demo": the same Mandelbrot code run by the 68k and by the Pi's ARM core
 * (sdk/native/README.md, docs/08 items 192-193). MPL-2.0. Built with the C kit in mac/c.
 *
 * The ARM half (demo_arm.c) is carried inside the program as an image made by sdk/native/mkblob.py. Each view is
 * drawn by the 68k (timed with Microseconds, or ticks before System 7) and by the ARM code into a second bitmap
 * (timed by the kernel in microseconds); the two are compared bit for bit and the ARM picture is shown with both
 * times. Click to zoom in two times at a point, Option-click to zoom out; the View menu turns the 68k's run off
 * (deep zooms take it seconds), goes back to the whole set, runs a tour of six places, and runs a call that
 * faults on purpose to show that the Mac goes on. Named with "Tour" in it (a copy called "Aurora68 Native Tour"
 * in Startup Items), it starts the tour by itself. Each view's times also go to the Pi's log ([NATIVE] demo:).
 * View > Crash Tests (or "Crash" in the name) runs seventeen ways an ARM program can misbehave (demo_arm.c), one call each, shows how
 * each ended, and draws the set again to show that the image and the Mac are still fine.
 * Without the "Aurora68 Native" extension (or on a kernel without native calls, or in Classic Mode) it says so
 * and draws with the 68k alone.
 */
#include "toolbox.h"
#include "screens.h"
#include "../../sdk/native/a68native.h"
#include "mandel.h"
#include "demo_armc.h"          /* demo_armc[]: the image, from mkblob.py --c */

#define M_APPLE  128
#define M_FILE   129
#define M_VIEW   130
#define V_68K    1
#define V_WHOLE  2
#define V_TOUR   3
#define V_FAULT  5
#define V_CRASH  6
#define ZMAX     14             /* zoom 2^14 = 16,384: about where 24 fraction bits run out */
#define TEXT_H   92             /* the lines under the picture */

typedef struct { void *baseAddr; short rowBytes; Rect bounds; } BitMap;

/* the tour: centre (fixed point, made by the compiler) and zoom (a power of two) */
/* the crash tests (demo_arm.c's selectors 4-19): what each does, and what the kernel must answer */
#define X_OK      0
#define X_FAULT   a68nErrFault
#define X_TIME    a68nErrTimeout
static const struct { short sel, expect; const char *name; } tests[] = {
	{ 2,  X_FAULT, "read where nothing is mapped" },
	{ 4,  X_TIME,  "an endless loop" },
	{ 5,  X_TIME,  "an endless loop of kernel calls" },
	{ 6,  X_FAULT, "run off the stack (deep recursion)" },
	{ 7,  X_FAULT, "write to the kernel's memory" },
	{ 8,  X_FAULT, "write to the Mac's ROM" },
	{ 9,  X_FAULT, "a privileged instruction" },
	{ 10, X_FAULT, "an undefined instruction" },
	{ 11, X_FAULT, "unmask the interrupts" },
	{ 12, X_FAULT, "WFI: sleep until an interrupt" },
	{ 13, X_FAULT, "run the Mac's RAM as ARM code" },
	{ 14, X_FAULT, "run the kernel's code" },
	{ 15, X_FAULT, "return to a bad address" },
	{ 16, X_OK,    "bad pointers given to env->log" },
	{ 17, X_OK,    "scramble the kernel's registers" },
	{ 18, X_FAULT, "BRK (__builtin_trap)" },
	{ 19, X_FAULT, "read the Mac's VIA (emulated I/O)" },
};
#define NTESTS (short)(sizeof tests / sizeof tests[0])
static short test_st[NTESTS], tests_shown, tests_good;
static unsigned long test_us[NTESTS];

static const struct { long x, y; short z; const char *name; } tour[] = {
	{ MANDEL_FIX(-0.75),      MANDEL_FIX(0.0),       0, "the whole set" },
	{ MANDEL_FIX(-0.745),     MANDEL_FIX(0.11),      6, "Seahorse Valley" },
	{ MANDEL_FIX(0.3245),     MANDEL_FIX(0.04855),   7, "Elephant Valley" },
	{ MANDEL_FIX(-1.7549),    MANDEL_FIX(0.0),       6, "a small copy on the needle" },
	{ MANDEL_FIX(-0.1011),    MANDEL_FIX(0.9563),    6, "branches" },
	{ MANDEL_FIX(-0.16),      MANDEL_FIX(1.0405),    7, "a small copy in the branches" },
	{ MANDEL_FIX(-1.25066),   MANDEL_FIX(0.02012),   9, "deep, between two bulbs" },
};
#define NTOUR (short)(sizeof tour / sizeof tour[0])

static void *win, *m_apple, *m_view;
static unsigned char pbuf[256];
static uint8_t *pic68, *picarm;
static short pw, ph, rowb;
static A68NHandle arm;
static short have_arm, quit, run68 = 1, has_us, touring = -1, view = -1;
static long cx, cy;             /* the centre, fixed point */
static short zoom;              /* log2 of the zoom */
static unsigned long us68, usarm, hello, tour_next;
static short same, st_load, st_call, st_fault = 1, shown68;

static void num(char **p, unsigned long v)
{
	char t[12];
	int n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *(*p)++ = t[--n];
}

static void put(char **p, const char *s)
{
	while (*s) *(*p)++ = *s++;
}

/* a time: microseconds below 10 ms, milliseconds below 10 s, else seconds with a tenth */
static void put_time(char **p, unsigned long us)
{
	if (us < 10000) { num(p, us); put(p, " \xB5s"); }
	else if (us < 10000000) { num(p, (us + 500) / 1000); put(p, " ms"); }
	else { num(p, us / 1000000); *(*p)++ = '.'; num(p, us / 100000 % 10); put(p, " s"); }
}

static void set_rect(Rect *r, short l, short t, short rt, short b)
{
	r->left = l; r->top = t; r->right = rt; r->bottom = b;
}

static void line(short y, const char *text)
{
	MoveTo(8, y);
	DrawString(pstr(pbuf, text));
}

/* Microseconds (_Microseconds, $A193: System 7's Time Manager) or ticks before it */
static unsigned long now_us(void)
{
	unsigned long hi, lo;
	if (!has_us)
		return LM_TICKS * 16667UL;
	__asm__ volatile(".short 0xA193\n\tmove.l %%a0,%0\n\tmove.l %%d0,%1"
	                 : "=g"(hi), "=g"(lo) : : "d0", "d1", "d2", "a0", "a1", "memory");
	(void)hi;
	return lo;
}

static short iters_for(short z)
{
	return (short)(64 + 40 * z);
}

static void job_for(struct mandel_job *j, uint8_t *bits)
{
	long step = (long)(MANDEL_FIX(3.0) / pw) >> zoom;
	if (step < 1)
		step = 1;
	j->step = step;
	j->x0 = cx - step * (pw / 2);
	j->y0 = cy + step * (ph / 2);
	j->iters = iters_for(zoom);
	j->w = pw;
	j->h = ph;
	j->rowbytes = rowb;
	j->bits = (uint32_t)(unsigned long)bits;
}

static void run(void)
{
	struct mandel_job j68, jarm;
	unsigned long r;

	job_for(&j68, pic68);
	shown68 = run68 || !have_arm;
	if (shown68) {
		unsigned long t0 = now_us();
		mandel_job_run(&j68, pic68);
		us68 = now_us() - t0;
	}
	if (have_arm) {
		unsigned long args[6], hi;
		job_for(&jarm, picarm);
		args[0] = (unsigned long)&jarm;
		st_call = A68NativeCallv(arm, 1, args, 1, &hi, &r, &usarm);
		same = shown68 && st_call == a68nOK && memcmp(pic68, picarm, (unsigned long)rowb * ph) == 0;
		args[0] = (unsigned long)(view < 0 ? 99 : view);
		args[1] = 1UL << zoom;
		args[2] = shown68 && run68 ? us68 : 0;
		args[3] = usarm;
		args[4] = same;
		args[5] = (unsigned long)iters_for(zoom);
		if (st_call == a68nOK)
			A68NativeCallv(arm, 3, args, 6, 0, &r, 0);
	}
}

static void draw(void)
{
	char t[160], *p;
	Rect pr = *PORT_RECT(win), dst;
	short y = (short)(ph + 26);
	BitMap bm;
	bm.baseAddr = have_arm && st_call == a68nOK ? picarm : pic68;
	bm.rowBytes = rowb;
	set_rect(&bm.bounds, 0, 0, pw, ph);
	set_rect(&dst, 8, 8, 8 + pw, 8 + ph);
	EraseRect(&pr);
	if (tests_shown) {
		short i, ty = 8 + 11;
		FrameRect(&dst);
		TextFont(3);
		TextSize(9);
		for (i = 0; i < NTESTS && ty < 8 + ph; i++, ty += 11) {
			short ok = test_st[i] == tests[i].expect;
			MoveTo(14, ty);
			p = t;
			put(&p, ok ? "ok      " : "WRONG  ");
			put(&p, tests[i].name); put(&p, ": ");
			if (test_st[i] == X_OK) put(&p, "finished");
			else if (test_st[i] == X_FAULT) put(&p, "stopped (fault)");
			else if (test_st[i] == X_TIME) { put(&p, "stopped after "); put_time(&p, test_us[i]); }
			else { put(&p, "status -"); num(&p, (unsigned long)-test_st[i]); }
			*p = 0;
			DrawString(pstr(pbuf, t));
		}
		TextFont(0);
		TextSize(12);
		p = t; num(&p, (unsigned long)tests_good); put(&p, " of "); num(&p, (unsigned long)NTESTS);
		put(&p, " crash tests ended as they should."); *p = 0;
		line(y, t);
		line(y + 16, "The Mac went on after every one of them.");
		line(y + 32, st_call == a68nOK && same ? "Then the set again: the two pictures are identical."
		                                       : "Then the set again: the ARM call or the picture failed!");
		line(y + 48, "Click in the window to see the picture.");
		return;
	}
	CopyBits(&bm, (char *)win + 2, &bm.bounds, &dst, 0, 0);
	TextFont(0);
	TextSize(12);

	p = t;
	if (view >= 0) { put(&p, tour[view].name); put(&p, ", "); }
	put(&p, "zoom "); num(&p, 1UL << zoom); put(&p, ", "); num(&p, (unsigned long)iters_for(zoom)); put(&p, " steps");
	*p = 0;
	line(y, t);
	y += 16;

	p = t;
	put(&p, "68k: ");
	if (shown68 && (run68 || !have_arm)) put_time(&p, us68);
	else put(&p, "not run (View menu)");
	*p = 0;
	line(y, t);
	y += 16;

	if (!have_arm) {
		line(y, st_load == a68nErrNone ? "ARM: no Aurora68 Native here" : "ARM: the image did not load");
		return;
	}
	p = t;
	if (st_call == a68nOK) {
		put(&p, "ARM: "); put_time(&p, usarm);
		if (shown68 && usarm) {
			unsigned long x10 = us68 / (usarm / 10 ? usarm / 10 : 1);
			if (usarm < 10) x10 = us68 * 10 / usarm;
			put(&p, ", "); num(&p, x10 / 10); *p++ = '.'; num(&p, x10 % 10); put(&p, " times as fast");
		}
	} else {
		put(&p, "ARM call failed: -"); num(&p, (unsigned long)-st_call);
	}
	*p = 0;
	line(y, t);
	y += 16;
	if (shown68)
		line(y, same ? "The two pictures are identical." : "The two pictures differ!");
	y += 16;
	if (st_fault <= 0) {
		p = t; put(&p, "The faulting call came back with -"); num(&p, (unsigned long)-st_fault);
		put(&p, "; the Mac went on."); *p = 0;
		line(y, t);
	} else {
		line(y, touring >= 0 ? "Touring... (click to stop)" : "Click: zoom in at a point. Option-click: zoom out.");
	}
}

static void run_tests(void)
{
	short i;
	unsigned long args[6] = { 0 }, hi, r;
	args[0] = *(volatile unsigned long *)0x2AE;         /* ROMBase */
	args[1] = (unsigned long)pic68;                     /* a block of the Mac's RAM */
	tests_good = 0;
	for (i = 0; i < NTESTS; i++) {
		test_us[i] = 0;
		test_st[i] = A68NativeCallv(arm, (unsigned long)tests[i].sel, args, 2, &hi, &r, &test_us[i]);
		if (test_st[i] == tests[i].expect)
			tests_good++;
	}
	run68 = 1;
	CheckItem(m_view, V_68K, 1);
	run();                                              /* the set again: the image still works */
	tests_shown = 1;
	draw();
}

static void go(short v)
{
	view = v;
	cx = tour[v].x;
	cy = tour[v].y;
	zoom = tour[v].z;
	run();
	draw();
}

static void start_tour(void)
{
	touring = 0;
	go(0);
	tour_next = LM_TICKS + 120;
}

static void do_menu(long mr)
{
	short id = (short)(mr >> 16), item = (short)(mr & 0xFFFF);
	if (id == M_APPLE) {
		if (item > 2) { GetItem(m_apple, item, pbuf); OpenDeskAcc(pbuf); }
	} else if (id == M_FILE && item == 1) {
		quit = 1;
	} else if (id == M_VIEW) {
		SetPort(win);
		st_fault = 1;
		if (item != V_CRASH) tests_shown = 0;
		if (item == V_68K) {
			run68 = !run68;
			CheckItem(m_view, V_68K, run68);
		} else if (item == V_WHOLE) {
			touring = -1;
			go(0);
		} else if (item == V_TOUR) {
			start_tour();
		} else if (item == V_CRASH && have_arm) {
			touring = -1;
			run_tests();
		} else if (item == V_FAULT && have_arm) {
			unsigned long r;
			st_fault = A68NativeCall(arm, 2, 0, 0, 0, 0, &r);
			draw();
		}
	}
	HiliteMenu(0);
}

static void click(Point where)
{
	long step = (long)(MANDEL_FIX(3.0) / pw) >> zoom;
	short h, v;
	SetPort(win);
	GlobalToLocal(&where);
	h = (short)(where.h - 8);
	v = (short)(where.v - 8);
	st_fault = 1;
	if (touring >= 0) { touring = -1; draw(); return; }
	if (tests_shown) { tests_shown = 0; draw(); return; }
	if (h < 0 || v < 0 || h >= pw || v >= ph)
		return;
	cx += step * (h - pw / 2);
	cy -= step * (v - ph / 2);
	view = -1;
	if (LM_KEYMAP[7] & 0x04) {          /* Option (key code $3A) */
		if (zoom > 0) zoom--;
	} else if (zoom < ZMAX) {
		zoom++;
	}
	run();
	draw();
}

/* is this word in the program's name (CurApName, $910)? */
static short named(const char *w)
{
	const unsigned char *n = (const unsigned char *)0x910;
	short i, k, len = (short)strlen(w);
	for (i = 1; i + len - 1 <= n[0]; i++) {
		for (k = 0; k < len && n[i + k] == (unsigned char)w[k]; k++)
			;
		if (k == len)
			return 1;
	}
	return 0;
}

int main(void)
{
	unsigned char t[2] = { 1, 0x14 };
	void *m;
	EventRecord ev;
	Rect scr[SCR_MAX], room, b;
	short maxh, maxw;

	m_apple = NewMenu(M_APPLE, t);
	AppendMenu(m_apple, pstr(pbuf, "(Aurora68 Native Demo;(-"));
	AddResMenu(m_apple, TYPE('D', 'R', 'V', 'R'));
	InsertMenu(m_apple, 0);
	m = NewMenu(M_FILE, pstr(pbuf, "File"));
	AppendMenu(m, pstr(pbuf, "Quit/Q"));
	InsertMenu(m, 0);
	m_view = NewMenu(M_VIEW, pstr(pbuf, "View"));
	AppendMenu(m_view, pstr(pbuf, "Run on the 68k too/K;The Whole Set/W;Tour/T;(-;A Call That Faults/F;Crash Tests/X"));
	CheckItem(m_view, V_68K, 1);
	InsertMenu(m_view, 0);
	DrawMenuBar();

	/* the picture: 3:2, as big as the main screen allows up to 384 x 256, a multiple of 32 wide */
	scr_list(scr);
	room = scr_room(&scr[0], 1);
	maxh = (short)(room.bottom - room.top - TEXT_H - 16);
	maxw = (short)(room.right - room.left - 16);
	pw = 384;
	if (pw > maxw) pw = maxw;
	if (pw > maxh * 3 / 2) pw = (short)(maxh * 3 / 2);
	pw &= ~31;
	if (pw < 128) pw = 128;
	ph = (short)(pw * 2 / 3);
	rowb = (short)(pw / 8);
	set_rect(&b, room.left + 8, room.top + 8, room.left + 8 + pw + 16, room.top + 8 + ph + TEXT_H + 8);

	has_us = LM_SYSVERSION >= 0x700;
	pic68 = mac_newptr((long)rowb * ph);
	picarm = mac_newptr((long)rowb * ph);
	if (!pic68 || !picarm)
		return 0;
	win = NewWindow(0, &b, pstr(pbuf, "Aurora68 Native Demo"), 1, documentProc, (void *)-1, 1, 0);
	SetPort(win);

	st_load = a68nErrNone;
	if (A68NativeAvailable()) {
		st_load = A68NativeLoad(demo_armc, sizeof demo_armc, &arm);
		if (st_load == a68nOK && A68NativeCall(arm, 0, 0, 0, 0, 0, &hello) == a68nOK && hello == 0x41524D21UL)
			have_arm = 1;
	}
	if (!have_arm) {
		DisableItem(m_view, V_FAULT);
		DisableItem(m_view, V_CRASH);
	}
	if (named("Tour"))
		start_tour();
	else
		go(0);
	if (have_arm && named("Crash"))
		run_tests();

	while (!quit) {
		if (touring >= 0 && (long)(LM_TICKS - tour_next) >= 0) {
			SetPort(win);
			if (++touring >= NTOUR) {
				touring = -1;
				draw();
			} else {
				go(touring);
				tour_next = LM_TICKS + 180;
			}
		}
		if (!WaitNextEvent(everyEvent, &ev, touring >= 0 ? 10 : 30, 0))
			continue;
		switch (ev.what) {
		case mouseDown: {
			void *w = 0;
			short part = FindWindow(pt_long(ev.where), &w);
			if (part == inMenuBar) do_menu(MenuSelect(pt_long(ev.where)));
			else if (part == inSysWindow) SystemClick(&ev, w);
			else if (part == inDrag) DragWindow(w, pt_long(ev.where), RGN_BBOX(LM_GRAYRGN));
			else if (part == inGoAway && w == win) { if (TrackGoAway(w, pt_long(ev.where))) quit = 1; }
			else if (part == inContent && w == win) {
				if (FrontWindow() != win) SelectWindow(win);
				else click(ev.where);
			}
			break;
		}
		case keyDown:
			if (ev.modifiers & cmdKey) do_menu(MenuKey((char)(ev.message & charCodeMask)));
			break;
		case updateEvt:
			if ((void *)ev.message == win) { SetPort(win); BeginUpdate(win); draw(); EndUpdate(win); }
			break;
		case diskEvt:
			disk_event(&ev);
			break;
		}
	}
	if (st_load == a68nOK)
		A68NativeFree(arm);
	return 0;
}
