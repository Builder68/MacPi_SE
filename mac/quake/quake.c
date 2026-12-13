/* mac/quake/quake.c - "Aurora68 Quake": id Software's Quake (WinQuake, its software renderer) run by the Pi's ARM
 * core through Aurora68's native calls, in a window of the Mac's colour screen (mac/quake/README.md).
 * GPL-2.0-or-later, as Quake. Built with the C kit in mac/c.
 *
 * The ARM image (arm/, made from engine/ by the Makefile) is carried inside the program. Each pass of the event
 * loop runs one Quake frame on the ARM core; the 68k waits meanwhile, answers Quake's file asks from the id1
 * folder next to the program, and copies the picture, already turned into the screen's depth by the ARM code,
 * into the window. The window can be resized and zoomed: Quake then draws at the new size (View > Double Pixels
 * draws at half the size, two screen pixels a Quake pixel). Keys are read from the key map, so every key Quake
 * knows works, held or not; while Quake is playing (not in its menu, console or a demo) the pointer is hidden and
 * mouse moves turn and look. Hold Command to get the pointer back for the menus; Command-Q quits.
 * Sound: Quake mixes on the ARM into a ring in Mac RAM (qmac.h, struct qsound) and the Sound Manager plays it from a
 * double buffer (SndPlayDoubleBuffer), 16-bit stereo where the Sound Manager has 16-bit support (Aurora68 Sound) and
 * 8-bit mono otherwise, at 22,050 Hz. The double buffer is refilled at interrupt time, which on Aurora68 is only
 * between frames (nothing on the Mac runs while the ARM code does), so Quake mixes 0.1 s ahead.
 * Needs the "Aurora68 Native" extension and a kernel with native calls, a screen of 256 colours or more (the HDMI
 * card; thousands or millions are fastest) and Quake's data: the id1 folder (pak0.pak, pak1.pak for the full game).
 */
#include "toolbox.h"
#include "screens.h"
#include "../../sdk/native/a68native.h"
#include "qmac.h"
#include "quake_armc.h"         /* quake_armc[]: the image, from mkblob.py --c */

#define M_APPLE  128
#define M_FILE   129
#define M_VIEW   130
#define V_DOUBLE 1
#define V_PAUSE  2
#define V_SOUND  3
#define OUT_MAX  (1280L * 1024)     /* the window's largest picture, in pixels */
#define fsRdPerm   1
#define fsRdWrPerm 3

typedef struct {
	void *baseAddr; short rowBytes; Rect bounds; short pmVersion, packType; long packSize, hRes, vRes;
	short pixelType, pixelSize, cmpCount, cmpSize; long planeBytes; void *pmTable; long pmReserved;
} PixMap;
_Static_assert(sizeof(PixMap) == 50 && __builtin_offsetof(PixMap, pmTable) == 42, "PixMap layout");

short mac_PBRead(ParamBlock *pb), mac_PBGetEOF(ParamBlock *pb);

static unsigned char pbuf[256];
static void *win, *m_apple, *m_view;
static struct qbox *box;
static struct qinit *qi;
static struct qframe *qf;
static unsigned char *outbuf;
static char **gdev, **ctab;
static A68NHandle arm;
static short qw = 320, qh = 200, scale = 1, depth;
static short running, quit, paused, front = 1, captured, drawn_once, zoomed;
static Rect unzoomed;
static unsigned char prevkeys[16], prevbutton;
static unsigned char taps[16];          /* key-down events: a key pressed and let go between two frames */
static short ntaps;
static char status[300];
static unsigned long frames, fps_ticks, fps_frames;

/* ---- sound: the Sound Manager plays what Quake mixed (qmac.h, struct qsound) ---- */

#define SND_RING  16384             /* the ring, frames: 0.74 s at 22,050 Hz */
#define SND_CHUNK 512               /* a half of the double buffer, frames: 23 ms */
#define SND_RATE  0x56220000UL      /* 22,050 Hz as Fixed */
#define dbBufferReady 1

typedef struct {
	long numFrames, flags, userInfo[2];
	unsigned char data[SND_CHUNK * 4];
} SndDB;
typedef struct {
	short numChannels, sampleSize, compressionID, packetSize;
	unsigned long sampleRate;
	SndDB *buffer[2];
	void *doubleBack;
} SndDBHeader;
_Static_assert(sizeof(SndDBHeader) == 24 && __builtin_offsetof(SndDB, data) == 16, "Sound Manager layouts");

static struct qsound *qs;           /* in Mac RAM; the ring follows it */
static void *chan;                  /* the sound channel, or 0: no sound */
static SndDBHeader dbh;
static volatile short snd_muted;
static short snd_ok;                /* playing */

static long gestalt(unsigned long sel, long *resp)
{
	long err, r;
	__asm__ volatile("move.l %2,%%d0\n\t.short 0xA1AD\n\tmove.l %%a0,%1\n\tmove.l %%d0,%0"
	                 : "=g"(err), "=g"(r) : "g"(sel) : "d0", "d1", "d2", "a0", "a1", "memory");
	*resp = r;
	return (short)err;                  /* an OSErr: the low word */
}

/* the double-back procedure, at interrupt time: what Quake has mixed, up to a buffer, then silence. Never past
   what Quake mixed, so with Quake paused or in the background the Mac plays silence and Quake's clock waits too. */
__attribute__((used)) void snd_fill(SndDB *db)
{
	unsigned long bpf = qs->chans * qs->bits / 8, n, pos, first;
	unsigned char *ring = (unsigned char *)(qs + 1), quiet = qs->bits == 8 ? 0x80 : 0;
	long avail = (long)(qs->mixed - qs->played);
	if (avail < 0 || avail > (long)qs->frames) {    /* Quake started its count again: follow it */
		qs->played = qs->mixed;
		avail = 0;
	}
	n = avail < SND_CHUNK ? (unsigned long)avail : SND_CHUNK;
	pos = qs->played & (qs->frames - 1);
	first = qs->frames - pos < n ? qs->frames - pos : n;
	if (snd_muted) {
		memset(db->data, quiet, n * bpf);
	} else {
		memcpy(db->data, ring + pos * bpf, first * bpf);
		memcpy(db->data + first * bpf, ring, (n - first) * bpf);
	}
	memset(db->data + n * bpf, quiet, (SND_CHUNK - n) * bpf);
	qs->played += n;
	db->numFrames = SND_CHUNK;
	db->flags |= dbBufferReady;
}

/* the Sound Manager calls it the Pascal way, (chan, buffer), and it pops its arguments; C globals need no A5 */
void snd_back(void);
__asm__(".text\n\t.globl snd_back\nsnd_back:\n"
        "\tmove.l 4(%sp),-(%sp)\n\tjsr snd_fill\n\taddq.l #4,%sp\n"
        "\tmove.l (%sp)+,%a0\n\taddq.l #8,%sp\n\tjmp (%a0)\n");

/* a channel playing the ring, before Quake starts (its S_Init sees the ring, the callback plays silence until Quake
   mixes): 16-bit stereo where the Sound Manager says it has 16-bit support, else (or if that is refused) 8-bit mono */
static short snd_err;               /* the Sound Manager's last refusal */

static short snd_try(short sixteen)
{
	short i;
	qs->bits = sixteen ? 16 : 8;
	qs->chans = sixteen ? 2 : 1;
	qs->played = qs->mixed = 0;
	chan = 0;
	if ((snd_err = SndNewChannel(&chan, 5 /* sampledSynth */, sixteen ? 0xC0 /* initStereo */ : 0x80 /* initMono */, 0))) {
		chan = 0;
		return 0;
	}
	dbh.numChannels = (short)qs->chans;
	dbh.sampleSize = (short)qs->bits;
	dbh.compressionID = 0;
	dbh.packetSize = 0;
	dbh.sampleRate = SND_RATE;
	dbh.doubleBack = (void *)snd_back;
	for (i = 0; i < 2; i++) {
		dbh.buffer[i]->flags = 0;
		snd_fill(dbh.buffer[i]);
	}
	if ((snd_err = SndPlayDoubleBuffer(chan, &dbh)) == 0)
		return 1;
	SndDisposeChannel(chan, 1);
	chan = 0;
	return 0;
}

static void snd_open(void)
{
	long resp;
	short st = gestalt(TYPE('s', 'n', 'd', ' '), &resp) == 0 && (resp & (1L << 10));    /* SndPlayDoubleBuffer */
	if (!st)
		return;
	qs = mac_newptr(sizeof(struct qsound) + SND_RING * 4L);
	dbh.buffer[0] = mac_newptr(sizeof(SndDB));
	dbh.buffer[1] = mac_newptr(sizeof(SndDB));
	if (!qs || !dbh.buffer[0] || !dbh.buffer[1])
		return;
	memset(qs, 0, sizeof *qs);
	qs->rate = 22050;
	qs->frames = SND_RING;
	qs->ring = (unsigned long)(qs + 1);
	if (((resp & (1L << 12)) && snd_try(1)) || snd_try(0)) {
		snd_ok = 1;
		qi->sound = (unsigned long)qs;
	}
}

static void snd_close(void)
{
	if (chan)
		SndDisposeChannel(chan, 1);
	chan = 0;
	snd_ok = 0;
}

static void set_rect(Rect *r, short l, short t, short rt, short b)
{
	r->left = l; r->top = t; r->right = rt; r->bottom = b;
}

static void put(char **p, const char *s)
{
	while (*s)
		*(*p)++ = *s++;
}

static void num(char **p, unsigned long v)
{
	char t[12];
	short n = 0;
	do t[n++] = (char)('0' + v % 10); while (v /= 10);
	while (n) *(*p)++ = t[--n];
}

/* ---- the file asks: Quake's paths are partial paths from the program's folder ---- */

#define NREF 16
static short refs[NREF];

static unsigned long serve(unsigned long code, const unsigned long *a)
{
	ParamBlock pb;
	short i;
	unsigned char name[256];
	memset(&pb, 0, sizeof pb);
	switch (code) {
	case QA_OPEN:
		for (i = 1; i < NREF && refs[i]; i++)
			;
		if (i >= NREF)
			return 0xFFFFFFFFUL;
		box->path[255] = 0;
		pb.ioNamePtr = pstr(name, box->path);
		if (a[0] != QO_READ) {
			if (mac_PBCreate(&pb) == 0) {                /* a new file: a text file (config.cfg, saved games) */
				memset(&pb, 0, sizeof pb);
				pb.ioNamePtr = name;
				if (mac_PBGetFInfo(&pb) == 0) {
					pb.u.f.fdType = TYPE('T', 'E', 'X', 'T');
					pb.u.f.fdCreator = TYPE('t', 't', 'x', 't');
					pb.ioNamePtr = name;
					mac_PBSetFInfo(&pb);
				}
			}
			memset(&pb, 0, sizeof pb);
			pb.ioNamePtr = name;
		}
		pb.ioPermssn = a[0] == QO_READ ? fsRdPerm : fsRdWrPerm;
		if (mac_PBOpen(&pb))
			return 0xFFFFFFFFUL;
		refs[i] = pb.ioRefNum;
		if (a[0] == QO_WRITE) {
			pb.u.io.ioMisc = 0;
			mac_PBSetEOF(&pb);
		}
		box->value = mac_PBGetEOF(&pb) == 0 ? (unsigned long)pb.u.io.ioMisc : 0;
		return (unsigned long)i;
	case QA_READ:
	case QA_WRITE:
		if (a[0] >= NREF || !refs[a[0]] || a[2] > QBOX_DATA)
			return 0xFFFFFFFFUL;
		pb.ioRefNum = refs[a[0]];
		pb.u.io.ioBuffer = box->data;
		pb.u.io.ioReqCount = (long)a[2];
		pb.u.io.ioPosMode = fsFromStart;
		pb.u.io.ioPosOffset = (long)a[1];
		if (code == QA_READ)
			mac_PBRead(&pb);                           /* eofErr: the bytes up to the end */
		else
			mac_PBWrite(&pb);
		return (unsigned long)pb.u.io.ioActCount;
	case QA_CLOSE:
		if (a[0] < NREF && refs[a[0]]) {
			pb.ioRefNum = refs[a[0]];
			mac_PBClose(&pb);
			refs[a[0]] = 0;
			memset(&pb, 0, sizeof pb);
			mac_PBFlushVol(&pb);
		}
		return 0;
	case QA_MKDIR:
		return 0;                                       /* the folders must be there already */
	}
	return 0xFFFFFFFFUL;
}

/* one selector of the image, answering its asks until it is done; the image's own answer in *res */
static short run(unsigned long sel, void *arg, unsigned long *res)
{
	A68NBlock b;
	unsigned long args[1];
	short st;
	args[0] = (unsigned long)arg;
	st = A68NativeStart(&b, arm, sel, args, 1);
	while (st == a68nAsks)
		st = A68NativeResume(&b, serve(b.resultLo, b.arg));
	*res = b.resultLo;
	return st;
}

/* ---- the screen and the picture ---- */

static short gd_depth(char **g)
{
	char **pmh = *(char ***)(*g + 22);
	return pmh && *pmh ? *(short *)(*pmh + 32) : 0;
}

/* the screen to play on: the deepest (16 or 32 bits first, then 8), the largest of those */
static char **find_screen(void)
{
	char **g, **best = 0;
	long most = 0;
	short bd = 0;
	if (!scr_has_cqd())
		return 0;
	for (g = *(char ***)0x8A8; g && *g; g = *(char ***)(*g + 30)) {
		Rect *r = (Rect *)(*g + 34);
		long area = (long)(r->right - r->left) * (r->bottom - r->top);
		short d = gd_depth(g);
		if (!(*(unsigned short *)(*g + 20) & 0x8000) || d < 8)
			continue;
		if (d > 8) d = 16;
		if (d > bd || (d == bd && area > most)) { bd = d; most = area; best = g; }
	}
	return best;
}

static char **new_handle(long size)
{
	char **h;
	__asm__ volatile("move.l %1,%%d0\n\t.short 0xA122\n\tmove.l %%a0,%0"
	                 : "=g"(h) : "g"(size) : "d0", "d1", "d2", "a0", "a1", "memory");
	return h;
}

/* Quake's 256 colours as a colour table, for an 8-bit screen; a new seed each time so CopyBits maps them again */
static void set_ctab(const unsigned char *pal)
{
	unsigned short *c;
	short k;
	if (!ctab && !(ctab = new_handle(8 + 8 * 256)))
		return;
	*(long *)*ctab = GetCTSeed();
	c = (unsigned short *)(*ctab + 4);
	c[0] = 0;
	c[1] = 255;
	for (k = 0, c += 2; k < 256; k++, c += 4) {
		c[0] = (unsigned short)k;
		c[1] = (unsigned short)(pal[k * 3] * 257);
		c[2] = (unsigned short)(pal[k * 3 + 1] * 257);
		c[3] = (unsigned short)(pal[k * 3 + 2] * 257);
	}
}

static void blit(void)
{
	PixMap pm;
	Rect r;
	short w = (short)(qw * scale), h = (short)(qh * scale);
	memset(&pm, 0, sizeof pm);
	pm.baseAddr = outbuf;
	pm.rowBytes = (short)((w * (depth / 8)) | 0x8000);
	set_rect(&pm.bounds, 0, 0, w, h);
	pm.hRes = pm.vRes = 0x480000L;
	pm.pixelSize = depth;
	if (depth == 8) {
		pm.cmpCount = 1;
		pm.cmpSize = 8;
	} else {
		pm.pixelType = 16;          /* RGBDirect */
		pm.cmpCount = 3;
		pm.cmpSize = depth == 32 ? 8 : 5;
	}
	pm.pmTable = ctab;
	r = pm.bounds;
	SetPort(win);
	CopyBits(&pm, (char *)win + 2, &r, &r, 0, 0);
}

static void draw_text(void)
{
	Rect pr = *PORT_RECT(win);
	SetPort(win);
	EraseRect(&pr);
	TextFont(0);
	TextSize(12);
	MoveTo(12, 24);
	DrawString(pstr(pbuf, "Aurora68 Quake"));
	TextFont(1);
	MoveTo(12, 46);
	DrawString(pstr(pbuf, status));
}

/* the window's picture is w x h: Quake draws at w / scale x h / scale, the width a multiple of 8 */
static void fit(short w, short h)
{
	short maxw = (short)(QMAX_W * scale), maxh = (short)(QMAX_H * scale);
	if (w > maxw) w = maxw;
	if (h > maxh) h = maxh;
	qw = (short)((w / scale) & ~7);
	qh = (short)(h / scale);
	if (qw < 320) qw = 320;
	if (qh < 200) qh = 200;
	while ((long)qw * scale * qh * scale > OUT_MAX)
		qh -= 8;
	SizeWindow(win, (short)(qw * scale), (short)(qh * scale), 1);
}

static void title(void)
{
	char t[100], *p = t;
	put(&p, "Aurora68 Quake (ARM)  ");
	num(&p, (unsigned long)qw); put(&p, " x "); num(&p, (unsigned long)qh);
	if (scale == 2) put(&p, " (double)");
	if (running && fps_ticks) {
		unsigned long dt = LM_TICKS - fps_ticks;
		if (dt) { put(&p, ", "); num(&p, fps_frames * 60 / dt); put(&p, " fps"); }
	}
	if (paused) put(&p, ", paused");
	*p = 0;
	SetWTitle(win, pstr(pbuf, t));
}

static void open_window(void)
{
	int is_main = gdev == *(char ***)0x8A4;
	Rect room = scr_room((Rect *)(*gdev + 34), is_main), b;
	short w = 640, h;
	/* 640 x 400 if it fits, else as wide as the screen allows at Quake's 16:10, at least 320 x 200 */
	if (w > room.right - room.left - 16) w = (short)((room.right - room.left - 16) & ~7);
	if (w < 320) w = 320;
	h = (short)(w * 5 / 8);
	if (h > room.bottom - room.top - 40) h = (short)(room.bottom - room.top - 40);
	if (h < 200) h = 200;
	set_rect(&b, room.left + 8, room.top + 8, room.left + 8 + w, room.top + 8 + h);
	win = NewCWindow(0, &b, pstr(pbuf, "Aurora68 Quake"), 1, zoomDocProc, (void *)-1, 1, 0);
	SetPort(win);
	fit(w, h);
}

/* ---- the mouse: while Quake plays, the pointer is hidden and put back in the middle of the window each frame ---- */

#define LM_MTEMP     (*(volatile Point *)0x828)
#define LM_RAWMOUSE  (*(volatile Point *)0x82C)
#define LM_MOUSE     (*(volatile Point *)0x830)
#define LM_CRSRNEW   (*(volatile unsigned char *)0x8CE)
#define LM_CRSRCOUPLE (*(volatile unsigned char *)0x8CF)

static Point centre(void)
{
	Point c;
	Rect pr = *PORT_RECT(win);
	SetPort(win);
	c.h = (short)((pr.left + pr.right) / 2);
	c.v = (short)((pr.top + pr.bottom) / 2);
	LocalToGlobal(&c);
	return c;
}

static void recentre(Point c)
{
	LM_MTEMP = c;
	LM_RAWMOUSE = c;
	LM_CRSRNEW = LM_CRSRCOUPLE;
}

static void capture(short on)
{
	if (on == captured)
		return;
	captured = on;
	if (on) {
		HideCursor();
		recentre(centre());
	} else {
		ShowCursor();
	}
}

static short key_held(short k)
{
	return (LM_KEYMAP[k >> 3] >> (k & 7)) & 1;
}

/* ---- one frame ---- */

static void frame(void)
{
	unsigned long res;
	short st, k, cmd = key_held(0x37);
	unsigned char b;
	qf->nkeys = 0;
	qf->mx = qf->my = 0;
	if (front && FrontWindow() == win) {
		/* a key-down event for a key the key map was never seen to hold: a tap too quick for it */
		for (k = 0; k < ntaps && qf->nkeys < 58; k++) {
			short c = taps[k];
			if (!((prevkeys[c >> 3] >> (c & 7)) & 1) && !key_held(c)) {
				qf->keys[qf->nkeys++] = (unsigned short)(c | QK_DOWN);
				qf->keys[qf->nkeys++] = (unsigned short)c;
			}
		}
		ntaps = 0;
		for (k = 0; k < 128 && qf->nkeys < 60; k++) {
			short now = key_held(k), was = (prevkeys[k >> 3] >> (k & 7)) & 1;
			if (now == was || (now && cmd))
				continue;
			qf->keys[qf->nkeys++] = (unsigned short)(k | (now ? QK_DOWN : 0));
			prevkeys[k >> 3] = (unsigned char)(prevkeys[k >> 3] ^ (1 << (k & 7)));
		}
		if (captured) {
			Point m = LM_MOUSE, c = centre();
			qf->mx = m.h - c.h;
			qf->my = m.v - c.v;
			recentre(c);
			b = (unsigned char)(Button() ? 1 : 0);
			if (b != prevbutton) {
				qf->keys[qf->nkeys++] = (unsigned short)(QK_MOUSE | (b ? QK_DOWN : 0));
				prevbutton = b;
			}
		}
	} else {
		for (k = 0; k < 128; k++)                       /* let go of everything held */
			if ((prevkeys[k >> 3] >> (k & 7)) & 1)
				qf->keys[qf->nkeys < 60 ? qf->nkeys++ : 59] = (unsigned short)k;
		memset(prevkeys, 0, sizeof prevkeys);
	}
	if (gd_depth(gdev) != depth) {                      /* the screen's depth was changed (Monitors) */
		depth = gd_depth(gdev);
		if (depth != 8 && depth != 16 && depth != 32) {
			char *p = status;
			running = 0;
			capture(0);
			put(&p, "The screen needs 256 colours or more; Quake has stopped.");
			*p = 0;
			draw_text();
			return;
		}
	}
	qf->width = (unsigned long)qw;
	qf->height = (unsigned long)qh;
	qf->out = (unsigned long)outbuf;
	qf->outrow = (unsigned long)(qw * scale * (depth / 8));
	qf->depth = (unsigned long)depth;
	qf->scale = (unsigned long)scale;
	st = run(QS_FRAME, qf, &res);
	if (st != a68nOK || res != QR_OK) {
		char *p = status;
		running = 0;
		capture(0);
		if (st == a68nOK && res == QR_QUIT) {
			quit = 1;
			return;
		}
		if (st != a68nOK) {
			put(&p, "The ARM call ended with status -");
			num(&p, (unsigned long)-st);
			put(&p, " (the Pi's log says more).");
		} else {
			put(&p, "Quake stopped: ");
			qf->msg[200] = 0;
			put(&p, qf->msg);
		}
		*p = 0;
		draw_text();
		return;
	}
	if (qf->flags & QF_PALETTE)
		set_ctab(qf->pal);
	if (qf->flags & QF_DRAWN) {
		blit();
		drawn_once = 1;
		frames++;
		fps_frames++;
	}
	capture((qf->flags & QF_MOUSE) && front && FrontWindow() == win && !cmd);
	if (LM_TICKS - fps_ticks >= 120) {
		title();
		fps_ticks = LM_TICKS;
		fps_frames = 0;
	}
}

/* ---- starting ---- */

static short start(void)
{
	char *p = status;
	unsigned long res, hunk;
	static const long hunks[] = { 24L << 20, 16L << 20, 12L << 20, 8L << 20 };
	short i, st;
	ParamBlock pb;
	unsigned char *mem = 0;

	if (!A68NativeAvailable()) {
		put(&p, "Quake runs on the Pi's ARM core: it needs the Aurora68 Native extension and a kernel with native calls.");
		*p = 0;
		return 0;
	}
	memset(&pb, 0, sizeof pb);
	pb.ioNamePtr = pstr(pbuf, ":id1:pak0.pak");
	if (mac_PBGetFInfo(&pb)) {
		put(&p, "Put Quake's id1 folder (with pak0.pak) in the same folder as Aurora68 Quake.");
		*p = 0;
		return 0;
	}
	box = mac_newptr(sizeof(struct qbox));
	qi = mac_newptr(sizeof(struct qinit) + sizeof(struct qframe));
	outbuf = mac_newptr(OUT_MAX * 4);
	if (box && qi && outbuf)
		for (i = 0; i < 4 && !mem; i++) {
			hunk = (unsigned long)hunks[i];
			mem = mac_newptr((long)(QVID_BYTES + hunk));
		}
	if (!mem) {
		put(&p, "Not enough memory: give Aurora68 Quake more in the Finder's Get Info window (40 MB is good).");
		*p = 0;
		return 0;
	}
	qf = (struct qframe *)(qi + 1);
	st = A68NativeLoad(quake_armc, sizeof quake_armc, &arm);
	if (st != a68nOK) {
		put(&p, "The ARM image did not load: status -");
		num(&p, (unsigned long)-st);
		*p = 0;
		return 0;
	}
	qi->version = QMAC_VERSION;
	qi->box = (unsigned long)box;
	qi->mem = (unsigned long)mem;
	qi->memsize = QVID_BYTES + hunk;
	qi->args[0] = 0;
	qi->sound = 0;
	snd_open();
	st = run(QS_INIT, qi, &res);
	if (st != a68nOK || res != QR_OK) {
		if (st != a68nOK) {
			put(&p, "The ARM call ended with status -");
			num(&p, (unsigned long)-st);
		} else {
			put(&p, "Quake stopped: ");
			qi->msg[200] = 0;
			put(&p, qi->msg);
		}
		*p = 0;
		snd_close();
		return 0;
	}
	return 1;
}

static void do_menu(long mr)
{
	short menu = (short)(mr >> 16), item = (short)mr;
	if (menu == M_APPLE && item > 2) {
		unsigned char name[64];
		GetItem(m_apple, item, name);
		OpenDeskAcc(name);
	} else if (menu == M_FILE && item == 1) {
		quit = 1;
	} else if (menu == M_VIEW && item == V_DOUBLE) {
		Rect pr = *PORT_RECT(win);
		scale = (short)(3 - scale);
		CheckItem(m_view, V_DOUBLE, scale == 2);
		fit((short)(pr.right - pr.left), (short)(pr.bottom - pr.top));
		title();
	} else if (menu == M_VIEW && item == V_SOUND) {
		snd_muted = (short)!snd_muted;
		CheckItem(m_view, V_SOUND, !snd_muted);
	} else if (menu == M_VIEW && item == V_PAUSE) {
		paused = (short)!paused;
		CheckItem(m_view, V_PAUSE, paused);
		capture(0);
		title();
	}
	HiliteMenu(0);
}

static void zoom(void)
{
	Rect pr = *PORT_RECT(win), g;
	SetPort(win);
	g = pr;
	LocalToGlobal((Point *)&g.top);
	LocalToGlobal((Point *)&g.bottom);
	if (!zoomed) {
		int is_main;
		Rect sc = scr_of(&g, &is_main), room = scr_room(&sc, is_main);
		unzoomed = g;
		MoveWindow(win, (short)(room.left + 4), (short)(room.top + 4 + 18), 0);
		fit((short)(room.right - room.left - 8), (short)(room.bottom - room.top - 8 - 18));
	} else {
		MoveWindow(win, unzoomed.left, unzoomed.top, 0);
		fit((short)(unzoomed.right - unzoomed.left), (short)(unzoomed.bottom - unzoomed.top));
	}
	zoomed = (short)!zoomed;
	title();
}

int main(void)
{
	unsigned char t[2] = { 1, 0x14 };
	void *m;
	EventRecord ev;

	m_apple = NewMenu(M_APPLE, t);
	AppendMenu(m_apple, pstr(pbuf, "(Aurora68 Quake;(-"));
	AddResMenu(m_apple, TYPE('D', 'R', 'V', 'R'));
	InsertMenu(m_apple, 0);
	m = NewMenu(M_FILE, pstr(pbuf, "File"));
	AppendMenu(m, pstr(pbuf, "Quit/Q"));
	InsertMenu(m, 0);
	m_view = NewMenu(M_VIEW, pstr(pbuf, "View"));
	AppendMenu(m_view, pstr(pbuf, "Double Pixels/D;Pause/P;Sound"));
	InsertMenu(m_view, 0);
	DrawMenuBar();

	gdev = find_screen();
	if (!gdev) {
		/* no colour screen: say so in a window on the main screen */
		Rect b, sc[SCR_MAX];
		char *p = status;
		scr_list(sc);                        /* on the main screen, which may be the SE's 512 x 342 */
		set_rect(&b, sc[0].left + 10, sc[0].top + scr_mbar() + SCR_TITLE + 10, sc[0].right - 10,
		         sc[0].top + scr_mbar() + SCR_TITLE + 100);
		win = NewWindow(0, &b, pstr(pbuf, "Aurora68 Quake"), 1, documentProc, (void *)-1, 1, 0);
		put(&p, "Quake needs a screen of 256 colours or more: the HDMI screen, in thousands or millions of colours.");
		*p = 0;
	} else {
		depth = gd_depth(gdev);
		open_window();
		{
			char *p = status;
			put(&p, "Starting Quake on the ARM core...");
			*p = 0;
		}
		draw_text();
		running = start();
		if (!running)
			draw_text();
		else
			title();
		CheckItem(m_view, V_SOUND, snd_ok);
		if (!snd_ok)
			DisableItem(m_view, V_SOUND);
	}

	while (!quit) {
		short busy = running && front && !paused;
		if (WaitNextEvent(everyEvent, &ev, busy ? 0 : 10, 0)) {
			switch (ev.what) {
			case mouseDown: {
				void *w = 0;
				short part = FindWindow(pt_long(ev.where), &w);
				if (part == inMenuBar) do_menu(MenuSelect(pt_long(ev.where)));
				else if (part == inSysWindow) SystemClick(&ev, w);
				else if (part == inDrag) DragWindow(w, pt_long(ev.where), RGN_BBOX(LM_GRAYRGN));
				else if (part == inGoAway && w == win) { if (TrackGoAway(w, pt_long(ev.where))) quit = 1; }
				else if (part == inGrow && w == win && gdev) {
					Rect lim;
					long r;
					set_rect(&lim, (short)(320 * scale), (short)(200 * scale), (short)(QMAX_W * scale), (short)(QMAX_H * scale));
					r = GrowWindow(win, pt_long(ev.where), &lim);
					if (r) { fit((short)r, (short)(r >> 16)); zoomed = 0; title(); }
				} else if ((part == inZoomIn || part == inZoomOut) && w == win && gdev) {
					if (TrackBox(win, pt_long(ev.where), part)) zoom();
				} else if (part == inContent && w == win && FrontWindow() != win) {
					SelectWindow(win);
				}
				break;
			}
			case keyDown:
			case autoKey:
				if (ev.modifiers & cmdKey) do_menu(MenuKey((char)(ev.message & charCodeMask)));
				else if (ev.what == keyDown && ntaps < (short)sizeof taps) taps[ntaps++] = (unsigned char)((ev.message >> 8) & 0x7F);
				break;
			case updateEvt:
				if ((void *)ev.message == win) {
					SetPort(win);
					BeginUpdate(win);
					if (running && drawn_once) blit(); else draw_text();
					EndUpdate(win);
				}
				break;
			case osEvt:
				if (((unsigned long)ev.message >> 24) == suspendResumeMessage) {
					front = (short)(ev.message & resumeFlag);
					if (!front) capture(0);
				}
				break;
			case diskEvt:
				disk_event(&ev);
				break;
			}
		}
		if (busy && !quit)
			frame();
	}
	capture(0);
	if (running) {                                      /* Quake saves its settings (config.cfg) as it closes */
		unsigned long res;
		qf->nkeys = 1;
		qf->keys[0] = QK_QUIT;
		run(QS_FRAME, qf, &res);
	}
	snd_close();                                        /* before the program goes: the callback is in it */
	if (arm)
		A68NativeFree(arm);
	return 0;
}
