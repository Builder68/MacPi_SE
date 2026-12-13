/* mac/native/demo.c - "Aurora68 Native Demo": the same Mandelbrot code run by the 68k and by the Pi's ARM core
 * (sdk/native/README.md, docs/08 item 192). MPL-2.0. Built with the C kit in mac/c.
 *
 * The ARM half (demo_arm.c) is carried inside the program as an image made by sdk/native/mkblob.py. At the start,
 * and again on a click in the window, it draws the picture on the 68k (timed in ticks), then has the ARM code draw
 * it into a second buffer (timed by the kernel in microseconds), compares the two bit for bit, shows the ARM
 * picture with the times, and runs a call that faults on purpose to show that the Mac goes on. Without the
 * "Aurora68 Native" extension (or on a kernel without native calls, or in Classic Mode) it says so and draws the
 * 68k picture alone.
 */
#include "toolbox.h"
#include "../../sdk/native/a68native.h"
#include "mandel.h"
#include "demo_armc.h"          /* demo_armc[]: the image, from mkblob.py --c */

#define PIC_W    256
#define PIC_H    160
#define ROWB     (PIC_W / 8)
#define ITERS    64
#define M_APPLE  128
#define M_FILE   129

typedef struct { void *baseAddr; short rowBytes; Rect bounds; } BitMap;

static void *win, *m_apple;
static unsigned char pbuf[256];
static uint8_t *pic68, *picarm;
static A68NHandle arm;
static short have_arm, quit;
static unsigned long t68_ticks, tarm_us, hello;
static short same, st_load, st_call, st_fault;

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

static void line(short y, const char *text)
{
	MoveTo(8, y);
	DrawString(pstr(pbuf, text));
}

static void run(void)
{
	unsigned long t0 = LM_TICKS, r = 0;
	mandel_bits(pic68, ROWB, PIC_W, PIC_H, ITERS);
	t68_ticks = LM_TICKS - t0;
	if (have_arm) {
		unsigned long args[5] = { (unsigned long)picarm, ROWB, PIC_W, PIC_H, ITERS }, hi;
		st_call = A68NativeCallv(arm, 1, args, 5, &hi, &r, &tarm_us);
		same = st_call == a68nOK && memcmp(pic68, picarm, ROWB * PIC_H) == 0;
		st_fault = A68NativeCall(arm, 2, 0, 0, 0, 0, &r);
		A68NativeCall(arm, 3, t68_ticks, tarm_us, same, 0, &r);
	}
}

static void draw(void)
{
	char t[160], *p;
	Rect pr = *PORT_RECT(win);
	BitMap bm = { have_arm && st_call == a68nOK ? picarm : pic68, ROWB, { 0, 0, PIC_H, PIC_W } };
	Rect dst = { 8, 8, 8 + PIC_H, 8 + PIC_W };
	EraseRect(&pr);
	CopyBits(&bm, (char *)win + 2, &bm.bounds, &dst, 0, 0);
	TextFont(0);
	TextSize(12);
	p = t; put(&p, "68k: "); num(&p, t68_ticks * 1000 / 60); put(&p, " ms"); *p = 0;
	line(PIC_H + 26, t);
	if (!have_arm) {
		line(PIC_H + 42, st_load == a68nErrNone ? "ARM: no Aurora68 Native here" : "ARM: the image did not load");
		return;
	}
	p = t;
	if (st_call == a68nOK) {
		put(&p, "ARM: "); num(&p, tarm_us); put(&p, " \xB5s");
		if (tarm_us) { put(&p, ", "); num(&p, t68_ticks * 1000000 / 60 / tarm_us); put(&p, " times as fast"); }
	} else {
		put(&p, "ARM call failed: "); num(&p, (unsigned long)-st_call);
	}
	*p = 0;
	line(PIC_H + 42, t);
	line(PIC_H + 58, same ? "The two pictures are identical." : "The two pictures differ!");
	p = t; put(&p, "A faulting call came back with "); *p++ = '-'; num(&p, (unsigned long)-st_fault); put(&p, ".");
	*p = 0;
	line(PIC_H + 74, t);
	line(PIC_H + 90, "Click in the window to run it again.");
}

static void do_menu(long mr)
{
	short id = (short)(mr >> 16), item = (short)(mr & 0xFFFF);
	if (id == M_APPLE) {
		if (item > 2) { GetItem(m_apple, item, pbuf); OpenDeskAcc(pbuf); }
	} else if (id == M_FILE && item == 1) {
		quit = 1;
	}
	HiliteMenu(0);
}

int main(void)
{
	unsigned char t[2] = { 1, 0x14 };
	void *m;
	EventRecord ev;
	Rect b = { 44, 16, 44 + PIC_H + 104, 16 + PIC_W + 16 };

	m_apple = NewMenu(M_APPLE, t);
	AppendMenu(m_apple, pstr(pbuf, "(Aurora68 Native Demo;(-"));
	AddResMenu(m_apple, TYPE('D', 'R', 'V', 'R'));
	InsertMenu(m_apple, 0);
	m = NewMenu(M_FILE, pstr(pbuf, "File"));
	AppendMenu(m, pstr(pbuf, "Quit/Q"));
	InsertMenu(m, 0);
	DrawMenuBar();

	pic68 = mac_newptr(ROWB * PIC_H);
	picarm = mac_newptr(ROWB * PIC_H);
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
	run();
	draw();

	while (!quit) {
		if (!WaitNextEvent(everyEvent, &ev, 30, 0))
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
				else { SetPort(win); run(); draw(); }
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
