/* dualdemo.c - Aurora68 Dual Example: filters.c's routines, written once, run on the Pi's ARM core when Aurora68
 * Native is there and on the 68k when it is not (sdk/native/a68dual.h, mkdual.py). MPL-2.0.
 *
 * Each routine runs twice, once as the program normally calls it (the ARM core if it can) and once with
 * filters_dual_use(a68Dual68k); the window shows both times and whether the answers agree. Run > Run Again repeats
 * it, Run > 68k Only makes every call go to the 68k. The program itself only includes filters_dual.h and calls
 * invert(), blur(), crc32()... as any C functions: mkdual.py's filters_dual.c does the rest. */
#include "toolbox.h"
#include "filters_dual.h"
#include "../../sdk/native/a68native.h"

#define M_APPLE 128
#define M_FILE  129
#define M_RUN   130
#define PW      512
#define PH      342
#define NS      20000
#define NROWS   7

static unsigned char pbuf[256];
static void *win, *m_apple, *m_run;
static short quit, only68k, has_us;
static unsigned char *pic, *out1, *out2, *buf1, *buf2;
static int16_t *snd;

struct row {
	const char *name;
	unsigned long us_auto, us_68k;
	short same;
	char detail[48];
};
static struct row rows[NROWS];
static short mode, err;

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

static void hex(char **p, unsigned long v)
{
	int i;
	for (i = 28; i >= 0; i -= 4)
		*(*p)++ = "0123456789ABCDEF"[(v >> i) & 15];
}

static void put_time(char **p, unsigned long us)
{
	if (us < 10000) { num(p, us); put(p, " \xB5s"); }
	else if (us < 10000000) { num(p, (us + 500) / 1000); put(p, " ms"); }
	else { num(p, us / 1000000); *(*p)++ = '.'; num(p, us / 100000 % 10); put(p, " s"); }
}

static void text(short x, short y, const char *s, short n)
{
	short i;
	MoveTo(x, y);
	for (i = 0; i < n && i < 255; i++)
		pbuf[i + 1] = (unsigned char)s[i];
	pbuf[0] = (unsigned char)i;
	DrawString(pbuf);
}

static void textz(short x, short y, const char *s)
{
	short n = 0;
	while (s[n]) n++;
	text(x, y, s, n);
}

static void fill(void)
{
	unsigned long i;
	for (i = 0; i < (unsigned long)PW * PH; i++)
		pic[i] = (unsigned char)(i * 2654435761UL >> 13);
	for (i = 0; i < NS; i++)
		snd[i] = (int16_t)((long)(i * 40503UL % 65536) - 32768);
	for (i = 0; i < (unsigned long)PW * PH; i++)
		buf1[i] = buf2[i] = (unsigned char)(i * 7 + 3);
}

/* one routine both ways: t1 as the program calls it, t2 on the 68k */
#define BOTH(r, call1, call2, cmp)                                       \
	do {                                                             \
		unsigned long t = now_us();                              \
		call1;                                                   \
		(r)->us_auto = now_us() - t;                             \
		filters_dual_use(a68Dual68k);                            \
		t = now_us();                                            \
		call2;                                                   \
		(r)->us_68k = now_us() - t;                              \
		filters_dual_use(only68k ? a68Dual68k : a68DualAuto);    \
		filters_dual_mode();                                     \
		(r)->same = (cmp);                                       \
	} while (0)

static void run(void)
{
	uint32_t c1 = 0, c2 = 0;
	uint64_t e1 = 0, e2 = 0;
	int16_t l1 = 0, l2 = 0;
	double d1 = 0, d2 = 0;
	float f1 = 0, f2 = 0;
	char *p;
	struct row *r = rows;

	fill();
	filters_dual_use(only68k ? a68Dual68k : a68DualAuto);
	mode = filters_dual_mode();
	err = filters_dual_error();

	r->name = "invert 175 KB";
	BOTH(r, invert(buf1, (uint32_t)PW * PH), invert(buf2, (uint32_t)PW * PH),
	     !memcmp(buf1, buf2, (unsigned long)PW * PH));
	r->detail[0] = 0;
	r++;
	r->name = "blur 512 x 342";
	BOTH(r, blur(pic, out1, PW, PH, PW), blur(pic, out2, PW, PH, PW), !memcmp(out1, out2, (unsigned long)PW * PH));
	r->detail[0] = 0;
	r++;
	r->name = "crc32 175 KB";
	BOTH(r, c1 = crc32(pic, (uint32_t)PW * PH, 0), c2 = crc32(pic, (uint32_t)PW * PH, 0), c1 == c2);
	p = r->detail; hex(&p, c1); *p = 0;
	r++;
	r->name = "energy 20,000";
	BOTH(r, e1 = energy(snd, NS), e2 = energy(snd, NS), e1 == e2);
	p = r->detail; hex(&p, (unsigned long)(e1 >> 32)); hex(&p, (unsigned long)e1); *p = 0;
	r++;
	r->name = "lowest 20,000";
	BOTH(r, l1 = lowest(snd, NS), l2 = lowest(snd, NS), l1 == l2);
	p = r->detail; if (l1 < 0) *p++ = '-'; num(&p, (unsigned long)(l1 < 0 ? -(long)l1 : l1)); *p = 0;
	r++;
	r->name = "integrate 200,000";
	BOTH(r, d1 = integrate(0.0, 1.0, 200000), d2 = integrate(0.0, 1.0, 200000),
	     d1 - d2 < 1e-12 && d2 - d1 < 1e-12);
	p = r->detail; num(&p, (unsigned long)d1); *p++ = '.'; num(&p, (unsigned long)((d1 - (long)d1) * 1e9)); *p = 0;
	r++;
	r->name = "scale";
	BOTH(r, f1 = scale(-1.5f, 2.25f), f2 = scale(-1.5f, 2.25f), f1 == f2 && f1 == -3.375f);
	p = r->detail; put(&p, f1 == -3.375f ? "-3.375" : "?"); *p = 0;
}

static void draw(void)
{
	Rect r = *PORT_RECT(win);
	char line[120], *p;
	short i, y;
	EraseRect(&r);
	TextFont(4);        /* Monaco */
	TextSize(9);
	p = line;
	put(&p, "Routines run on: ");
	if (mode == a68DualArm) put(&p, "the Pi's ARM core");
	else if (only68k) put(&p, "the 68k (Run > 68k Only)");
	else {
		put(&p, "the 68k (");
		put(&p, err == a68nErrNone ? "no Aurora68 Native extension" : err == a68nErrOff ? "native calls are off"
		                         : "the ARM half did not load");
		put(&p, ")");
	}
	text(10, 16, line, (short)(p - line));
	textz(10, 34, "routine             as called   68k only   same  result");
	for (i = 0, y = 50; i < NROWS; i++, y += 14) {
		struct row *rw = &rows[i];
		short n;
		p = line;
		put(&p, rw->name);
		while (p - line < 20) *p++ = ' ';
		n = (short)(p - line);
		put_time(&p, rw->us_auto);
		while (p - line < n + 12) *p++ = ' ';
		n = (short)(p - line);
		put_time(&p, rw->us_68k);
		while (p - line < n + 11) *p++ = ' ';
		put(&p, rw->same ? "yes   " : "NO    ");
		put(&p, rw->detail);
		text(10, y, line, (short)(p - line));
	}
	textz(10, y + 8, mode == a68DualArm ? "The program calls plain C functions; filters_dual.c sends them to the ARM."
	                                    : "The same program, the same calls: without the ARM they run on the 68k.");
}

static void do_menu(long mr)
{
	short id = (short)(mr >> 16), item = (short)(mr & 0xFFFF);
	if (id == M_APPLE) {
		if (item > 2) { GetItem(m_apple, item, pbuf); OpenDeskAcc(pbuf); }
	} else if (id == M_FILE && item == 1) {
		quit = 1;
	} else if (id == M_RUN) {
		if (item == 2) {
			only68k = !only68k;
			CheckItem(m_run, 2, only68k);
		}
		SetPort(win);
		run();
		draw();
	}
	HiliteMenu(0);
}

int main(void)
{
	unsigned char t[2] = { 1, 0x14 };
	void *m;
	EventRecord ev;
	Rect b;
	long size = (long)PW * PH;

	m_apple = NewMenu(M_APPLE, t);
	AppendMenu(m_apple, pstr(pbuf, "(Aurora68 Dual Example;(-"));
	AddResMenu(m_apple, TYPE('D', 'R', 'V', 'R'));
	InsertMenu(m_apple, 0);
	m = NewMenu(M_FILE, pstr(pbuf, "File"));
	AppendMenu(m, pstr(pbuf, "Quit/Q"));
	InsertMenu(m, 0);
	m_run = NewMenu(M_RUN, pstr(pbuf, "Run"));
	AppendMenu(m_run, pstr(pbuf, "Run Again/R;68k Only/K"));
	InsertMenu(m_run, 0);
	DrawMenuBar();
	has_us = LM_SYSVERSION >= 0x700;

	pic = mac_newptr(size);
	out1 = mac_newptr(size);
	out2 = mac_newptr(size);
	buf1 = mac_newptr(size);
	buf2 = mac_newptr(size);
	snd = mac_newptr(NS * 2L);
	if (!pic || !out1 || !out2 || !buf1 || !buf2 || !snd)
		return 0;
	b.left = 8; b.top = 48; b.right = 8 + 496; b.bottom = 48 + 170;
	win = NewWindow(0, &b, pstr(pbuf, "Aurora68 Dual Example"), 1, documentProc, (void *)-1, 1, 0);
	SetPort(win);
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
			else if (part == inContent && w == win && FrontWindow() != win) SelectWindow(win);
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
	filters_dual_stop();
	return 0;
}
