/* lifedemo.c - Aurora68 Life, the Mac half: a window, the keys and the mouse in, the picture out, once a frame
 * (sdk/native/README.md "A frame loop"). MPL-2.0.
 *
 * life.c runs on the Pi's ARM core only (mkdual.py --arm-only --libc): each pass of the event loop hands it the
 * characters typed and the mouse, and it answers with the world drawn into a 1-bit picture, which CopyBits puts in
 * the window (on any screen, black and white or colour). Its C library's file and memory asks are answered by
 * life_dual.c, so "Life Pattern" is read and written next to this program. Without Aurora68 Native the window
 * says so. Built with the C kit in mac/c (mac/Makefile "life"); with another compiler, only the Toolbox calls
 * and the low-memory globals below change. */
#include "toolbox.h"
#include "life.h"
#include "life_dual.h"
#include "../../sdk/native/a68native.h"

#define M_APPLE 128
#define M_FILE  129
#define M_LIFE  130
#define PW      448             /* the picture: 224 x 128 cells of 2 pixels */
#define PH      256
#define ROWB    ((PW + 15) / 16 * 2)
#define STATUS  16              /* the status line under the picture */
#define LM_MBSTATE (*(volatile unsigned char *)0x172)  /* bit 7 clear while the button is down */
#define LM_MOUSE   (*(volatile Point *)0x830)          /* the mouse, global */

typedef struct { void *baseAddr; short rowBytes; Rect bounds; } BitMap;

static unsigned char pbuf[256];
static void *win, *m_apple, *m_life;
static short quit, front = 1, tracking, mode;
static struct life_frame *fr;
static BitMap bm;
static char shown[80];
static unsigned long frames, fps_ticks, fps_frames, fps;

static void set_rect(Rect *r, short l, short t, short rt, short b)
{
	r->left = l; r->top = t; r->right = rt; r->bottom = b;
}

static void textz(short x, short y, const char *s)
{
	short n = 0;
	while (s[n] && n < 255) {
		pbuf[n + 1] = (unsigned char)s[n];
		n++;
	}
	pbuf[0] = (unsigned char)n;
	MoveTo(x, y);
	DrawString(pbuf);
}

static void key(char c)
{
	if (fr->nkeys < LIFE_KEYS)
		fr->keys[fr->nkeys++] = (uint16_t)(unsigned char)c;
}

static void draw_status(void)
{
	Rect r;
	char line[100], *p = line;
	const char *s = mode == a68DualArm ? fr->status : "";
	unsigned long v = fps;
	char t[12];
	short n = 0;
	set_rect(&r, 0, PH, PW, PH + STATUS);
	EraseRect(&r);
	TextFont(4);
	TextSize(9);
	if (mode != a68DualArm) {
		textz(6, PH + 12, life_dual_error() == a68nErrNone ? "Aurora68 Life needs Aurora68 Native (the Pi's ARM core)."
		                  : life_dual_error() == a68nErrOff ? "Native ARM code is turned off (Accelerator panel)."
		                  : "The ARM half did not load; the Pi's log says why.");
		return;
	}
	while (*s) *p++ = *s++;
	s = " - ";
	while (*s) *p++ = *s++;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *p++ = t[--n];
	s = " frames/s";
	while (*s) *p++ = *s++;
	*p = 0;
	textz(6, PH + 12, line);
	p = shown;
	for (s = fr->status; (*p++ = *s++) != 0;)
		;
}

static void draw_picture(void)
{
	CopyBits(&bm, (char *)win + 2, &bm.bounds, &bm.bounds, 0, 0);
}

static void frame(void)
{
	Point m;
	unsigned long r;
	if (mode != a68DualArm)
		return;
	SetPort(win);
	m = LM_MOUSE;
	GlobalToLocal(&m);
	if (tracking && (LM_MBSTATE & 0x80))
		tracking = 0;                   /* the button is up */
	fr->mx = m.h;
	fr->my = m.v;
	fr->button = tracking && m.h >= 0 && m.v >= 0 && m.h < PW && m.v < PH;
	r = life_frame(fr);
	fr->nkeys = 0;
	mode = life_dual_mode();
	if (r != 0 || mode != a68DualArm) {
		draw_status();
		return;
	}
	draw_picture();
	frames++;
	fps_frames++;
	if (LM_TICKS - fps_ticks >= 60) {
		fps = fps_frames * 60 / (LM_TICKS - fps_ticks);
		fps_frames = 0;
		fps_ticks = LM_TICKS;
		draw_status();
	} else {
		const char *a = fr->status, *b = shown;
		while (*a && *a == *b) a++, b++;
		if (*a != *b)
			draw_status();
	}
}

static void do_menu(long mr)
{
	short id = (short)(mr >> 16), item = (short)(mr & 0xFFFF);
	static const char keys[] = " nrc";
	if (id == M_APPLE) {
		if (item > 2) { GetItem(m_apple, item, pbuf); OpenDeskAcc(pbuf); }
	} else if (id == M_FILE) {
		if (item == 1) key('l');
		else if (item == 2) key('s');
		else if (item == 4) quit = 1;
	} else if (id == M_LIFE && item >= 1 && item <= 4) {
		key(keys[item - 1]);
	}
	HiliteMenu(0);
}

int main(void)
{
	unsigned char t[2] = { 1, 0x14 };
	void *m;
	EventRecord ev;
	Rect b;

	m_apple = NewMenu(M_APPLE, t);
	AppendMenu(m_apple, pstr(pbuf, "(Aurora68 Life;(-"));
	AddResMenu(m_apple, TYPE('D', 'R', 'V', 'R'));
	InsertMenu(m_apple, 0);
	m = NewMenu(M_FILE, pstr(pbuf, "File"));
	AppendMenu(m, pstr(pbuf, "Load Pattern/L;Save Pattern/S;(-;Quit/Q"));
	InsertMenu(m, 0);
	m_life = NewMenu(M_LIFE, pstr(pbuf, "Life"));
	AppendMenu(m_life, pstr(pbuf, "Run or Stop/G;Step/N;Random/R;Clear/K"));
	InsertMenu(m_life, 0);
	DrawMenuBar();

	fr = mac_newptr(sizeof *fr);
	bm.baseAddr = mac_newptr((long)ROWB * PH);
	if (!fr || !bm.baseAddr)
		return 0;
	memset(fr, 0, sizeof *fr);
	bm.rowBytes = ROWB;
	set_rect(&bm.bounds, 0, 0, PW, PH);
	fr->bits = A68_ADDR(bm.baseAddr);
	fr->rowbytes = ROWB;
	fr->width = PW;
	fr->height = PH;
	set_rect(&b, 32, 44, 32 + PW, 44 + PH + STATUS);
	win = NewWindow(0, &b, pstr(pbuf, "Aurora68 Life"), 1, documentProc, (void *)-1, 1, 0);
	SetPort(win);
	mode = life_dual_mode();
	fps_ticks = LM_TICKS;

	while (!quit) {
		if (!WaitNextEvent(everyEvent, &ev, front && mode == a68DualArm ? 0 : 20, 0)) {
			if (front)
				frame();
			continue;
		}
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
				else tracking = 1;
			}
			break;
		}
		case keyDown:
		case autoKey: {
			char c = (char)(ev.message & charCodeMask);
			if (ev.modifiers & cmdKey) do_menu(MenuKey(c));
			else key(c >= 'A' && c <= 'Z' ? (char)(c + 32) : c);
			break;
		}
		case updateEvt:
			if ((void *)ev.message == win) {
				SetPort(win);
				BeginUpdate(win);
				if (mode == a68DualArm) draw_picture();
				draw_status();
				EndUpdate(win);
			}
			break;
		case diskEvt:
			disk_event(&ev);
			break;
		case osEvt:
			if (((unsigned long)ev.message >> 24) == suspendResumeMessage)
				front = (ev.message & resumeFlag) != 0;
			break;
		}
	}
	life_dual_stop();
	return 0;
}
