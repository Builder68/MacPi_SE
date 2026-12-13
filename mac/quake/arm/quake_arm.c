/* quake_arm.c - Quake's system, video and input layers for Aurora68's native calls, and the image's entry point
 * (mac/quake/README.md). GPL-2.0-or-later, as Quake.
 *
 * The Mac front end (mac/quake/quake.c) calls selector QS_INIT once and QS_FRAME as often as it can. Quake runs on
 * the Pi's core 0 while the 68k waits; for a file it stops and asks the Mac (qlibc.c), which answers through the
 * mailbox. Quake's memory (the picture buffers and the hunk) is a block of the Mac's RAM, so the Mac can see
 * everything Quake draws; each frame Quake's 8-bit picture is turned into the window's depth at out, which the Mac
 * copies to the window. The window can change size between frames: Quake then draws at the new size. */
#include "quakedef.h"
#include "d_local.h"
#include <setjmp.h>
#include <errno.h>
#include "qarm.h"

const A68Env *q_env;
struct qbox *q_box;

static jmp_buf q_top;           /* where q_stop goes: the selector that is running */
static char *q_msg;             /* where its reason goes (qinit.msg or qframe.msg) */
static int q_dead, q_inited;
static uint64_t t0;

qboolean isDedicated;

void q_stop(int how, const char *msg)
{
	if (q_msg) {
		strncpy(q_msg, msg, 255);
		q_msg[255] = 0;
	}
	if (how == QR_ERROR)
		q_dead = 1;
	longjmp(q_top, how);
}

/* one line at a time, in the Pi's log as "[NATIVE] quake: ..." */
static char lbuf[160];
static int llen;

void q_log_text(const char *s)
{
	for (; *s; s++) {
		char c = (char)(*s & 0x7f);
		if (c == '\n' || llen == (int)sizeof lbuf - 1) {
			lbuf[llen] = 0;
			if (llen)
				q_env->log("quake: %s\n", lbuf);
			llen = 0;
			if (c == '\n')
				continue;
		}
		if (c >= ' ')
			lbuf[llen++] = c;
	}
}

/* ---- system ---- */

#define MAX_HANDLES 10
static FILE *sys_handles[MAX_HANDLES];

static int findhandle(void)
{
	int i;
	for (i = 1; i < MAX_HANDLES; i++)
		if (!sys_handles[i])
			return i;
	Sys_Error("out of handles");
	return -1;
}

int Sys_FileOpenRead(char *path, int *hndl)
{
	int i = findhandle();
	FILE *f = fopen(path, "rb");
	long len;
	if (!f) {
		*hndl = -1;
		return -1;
	}
	sys_handles[i] = f;
	*hndl = i;
	fseek(f, 0, SEEK_END);
	len = ftell(f);
	fseek(f, 0, SEEK_SET);
	return (int)len;
}

int Sys_FileOpenWrite(char *path)
{
	int i = findhandle();
	FILE *f = fopen(path, "wb");
	if (!f)
		Sys_Error("Error opening %s: %s", path, strerror(errno));
	sys_handles[i] = f;
	return i;
}

void Sys_FileClose(int handle)
{
	fclose(sys_handles[handle]);
	sys_handles[handle] = NULL;
}

void Sys_FileSeek(int handle, int position)
{
	fseek(sys_handles[handle], position, SEEK_SET);
}

int Sys_FileRead(int handle, void *dest, int count)
{
	return (int)fread(dest, 1, (size_t)count, sys_handles[handle]);
}

int Sys_FileWrite(int handle, void *data, int count)
{
	return (int)fwrite(data, 1, (size_t)count, sys_handles[handle]);
}

int Sys_FileTime(char *path)
{
	FILE *f = fopen(path, "rb");
	if (f) {
		fclose(f);
		return 1;
	}
	return -1;
}

void Sys_mkdir(char *path)
{
	char *d = q_box->path;
	int n = 0;
	while (path[0] == '.' && path[1] == '/')
		path += 2;
	d[n++] = ':';
	for (; *path && n < 254; path++)
		d[n++] = *path == '/' ? ':' : *path;
	d[n] = 0;
	q_ask(QA_MKDIR, 0, 0, 0);
}

void Sys_MakeCodeWriteable(unsigned long startaddr, unsigned long length)
{
}

void Sys_Error(char *error, ...)
{
	va_list ap;
	char text[256];
	va_start(ap, error);
	vsnprintf(text, sizeof text, error, ap);
	va_end(ap);
	q_log_text("Sys_Error: ");
	q_log_text(text);
	q_log_text("\n");
	q_stop(QR_ERROR, text);
}

void Sys_Printf(char *fmt, ...)
{
	va_list ap;
	char text[1024];
	va_start(ap, fmt);
	vsnprintf(text, sizeof text, fmt, ap);
	va_end(ap);
	q_log_text(text);
}

void Sys_Quit(void)
{
	q_stop(QR_QUIT, "");
}

double Sys_FloatTime(void)
{
	return (double)(q_env->micros() - t0) * 1e-6;
}

char *Sys_ConsoleInput(void)
{
	return NULL;
}

void Sys_Sleep(void)
{
}

void Sys_SendKeyEvents(void)
{
}

void Sys_HighFPPrecision(void)
{
}

void Sys_LowFPPrecision(void)
{
}

/* ---- video ---- */

viddef_t vid;
unsigned short d_8to16table[256];
unsigned d_8to24table[256];

static byte *vid_buffer, *surfcache;
static short *zbuffer;
static int surfcache_size, vid_w, vid_h;
static uint32_t lut32[256];
static uint16_t lut16[256];
static struct qframe *cur;      /* the frame being run */
static int pal_changed, drawn;
static unsigned char cur_pal[768];

void VID_SetPalette(unsigned char *palette)
{
	int i;
	for (i = 0; i < 256; i++) {
		unsigned r = palette[i * 3], g = palette[i * 3 + 1], b = palette[i * 3 + 2];
		lut32[i] = r << 16 | g << 8 | b;
		lut16[i] = (uint16_t)((r >> 3) << 10 | (g >> 3) << 5 | (b >> 3));
		d_8to24table[i] = lut32[i];
	}
	memcpy(cur_pal, palette, 768);
	pal_changed = 1;
}

void VID_ShiftPalette(unsigned char *palette)
{
	VID_SetPalette(palette);
}

/* Quake draws at w x h (w a multiple of 8); the buffers were set aside for QMAX_W x QMAX_H */
static void vid_size(int w, int h)
{
	if (w < 320) w = 320;
	if (h < 200) h = 200;
	if (w > QMAX_W) w = QMAX_W;
	if (h > QMAX_H) h = QMAX_H;
	w &= ~7;
	if (w == vid_w && h == vid_h)
		return;
	if (vid_w)
		D_FlushCaches();
	vid_w = w;
	vid_h = h;
	vid.width = vid.conwidth = (unsigned)w;
	vid.height = vid.conheight = (unsigned)h;
	vid.maxwarpwidth = WARP_WIDTH;
	vid.maxwarpheight = WARP_HEIGHT;
	vid.aspect = ((float)h / (float)w) * (320.0f / 240.0f);
	vid.numpages = 1;
	vid.colormap = host_colormap;
	vid.fullbright = 256 - LittleLong(*((int *)vid.colormap + 2048));
	vid.buffer = vid.conbuffer = vid_buffer;
	vid.rowbytes = vid.conrowbytes = w;
	d_pzbuffer = zbuffer;
	D_InitCaches(surfcache, D_SurfaceCacheForRes(w, h) < surfcache_size ? D_SurfaceCacheForRes(w, h) : surfcache_size);
	vid.recalc_refdef = 1;
}

static int want_w = 320, want_h = 200;

void VID_Init(unsigned char *palette)
{
	vid_size(want_w, want_h);
	VID_SetPalette(palette);
}

void VID_Shutdown(void)
{
}

/* Quake's picture into the window's: 8 bits as they are, 16 or 32 through the palette, 1 or 2 pixels a pixel */
void VID_Update(vrect_t *rects)
{
	struct qframe *f = cur;
	unsigned scale, depth, w = (unsigned)vid_w, h = (unsigned)vid_h, x, y;
	uint8_t *out;
	(void)rects;
	if (!f)
		return;
	scale = f->scale == 2 ? 2 : 1;
	depth = f->depth;
	out = a68_mac(q_env, f->out, f->outrow * h * scale);
	if (!out || f->outrow < w * scale * (depth / 8))
		return;
	for (y = 0; y < h; y++) {
		const byte *s = vid_buffer + y * w;
		uint8_t *row = out + (size_t)y * scale * f->outrow;
		if (depth == 32) {
			uint32_t *d = (uint32_t *)row;
			if (scale == 1)
				for (x = 0; x < w; x++) d[x] = lut32[s[x]];
			else
				for (x = 0; x < w; x++) d[2 * x] = d[2 * x + 1] = lut32[s[x]];
		} else if (depth == 16) {
			uint16_t *d = (uint16_t *)row;
			if (scale == 1)
				for (x = 0; x < w; x++) d[x] = lut16[s[x]];
			else
				for (x = 0; x < w; x++) d[2 * x] = d[2 * x + 1] = lut16[s[x]];
		} else {
			if (scale == 1)
				memcpy(row, s, w);
			else
				for (x = 0; x < w; x++) row[2 * x] = row[2 * x + 1] = s[x];
		}
		if (scale == 2)
			memcpy(row + f->outrow, row, w * 2 * (depth / 8));
	}
	drawn = 1;
}

void D_BeginDirectRect(int x, int y, byte *pbitmap, int width, int height)
{
}

void D_EndDirectRect(int x, int y, int width, int height)
{
}

/* ---- input: the Mac's key codes (ADB, Inside Macintosh V-191) as Quake's keys ---- */

static const unsigned char adb_key[128] = {
	'a', 's', 'd', 'f', 'h', 'g', 'z', 'x', 'c', 'v', 0, 'b', 'q', 'w', 'e', 'r',                  /* 00 */
	'y', 't', '1', '2', '3', '4', '6', '5', '=', '9', '7', '-', '8', '0', ']', 'o',                /* 10 */
	'u', '[', 'i', 'p', K_ENTER, 'l', 'j', '\'', 'k', ';', '\\', ',', '/', 'n', 'm', '.',          /* 20 */
	K_TAB, ' ', '`', K_BACKSPACE, K_ENTER, K_ESCAPE, K_CTRL, 0, K_SHIFT, 0, K_ALT, K_LEFTARROW,      /* 30 */
	K_RIGHTARROW, K_DOWNARROW, K_UPARROW, 0,
	0, '.', 0, '*', 0, '+', 0, 0, 0, 0, 0, '/', K_ENTER, 0, '-', 0,                                /* 40 */
	0, '=', '0', '1', '2', '3', '4', '5', '6', '7', 0, '8', '9', 0, 0, 0,                          /* 50 */
	K_F5, K_F6, K_F7, K_F3, K_F8, K_F9, 0, K_F11, 0, 0, 0, 0, 0, K_F10, 0, K_F12,                   /* 60 */
	0, K_PAUSE, K_INS, K_HOME, K_PGUP, K_DEL, K_F4, K_END, K_F2, K_PGDN, K_F1, K_LEFTARROW,         /* 70 */
	K_RIGHTARROW, K_DOWNARROW, K_UPARROW, 0,
};

static int mouse_dx, mouse_dy;

void IN_Init(void)
{
}

void IN_Shutdown(void)
{
}

void IN_Commands(void)
{
}

void IN_Move(usercmd_t *cmd)
{
	float mx = mouse_dx * sensitivity.value, my = mouse_dy * sensitivity.value;
	mouse_dx = mouse_dy = 0;
	if (!mx && !my)
		return;
	if ((in_strafe.state & 1) || (lookstrafe.value && (in_mlook.state & 1)))
		cmd->sidemove += m_side.value * mx;
	else
		cl.viewangles[YAW] -= m_yaw.value * mx;
	if (in_mlook.state & 1)
		V_StopPitchDrift();
	if ((in_mlook.state & 1) && !(in_strafe.state & 1)) {
		cl.viewangles[PITCH] += m_pitch.value * my;
		if (cl.viewangles[PITCH] > 80)
			cl.viewangles[PITCH] = 80;
		if (cl.viewangles[PITCH] < -70)
			cl.viewangles[PITCH] = -70;
	} else if ((in_strafe.state & 1) && noclip_anglehack) {
		cmd->upmove -= m_forward.value * my;
	} else {
		cmd->forwardmove -= m_forward.value * my;
	}
}

/* ---- sound: Quake's mixer writes into the Mac's ring (qmac.h, struct qsound); "DMA" is what the Mac has played ---- */

static struct qsound *q_snd;

qboolean SNDDMA_Init(void)
{
	struct qsound *s = q_snd;
	byte *ring;
	if (!s || s->frames < 1024 || (s->frames & (s->frames - 1)) || !s->rate
	    || !((s->bits == 16 && s->chans == 2) || (s->bits == 8 && s->chans == 1)))
		return false;
	ring = a68_mac(q_env, s->ring, s->frames * s->chans * (s->bits / 8));
	if (!ring)
		return false;
	memset((void *)&sn, 0, sizeof sn);
	sn.channels = (int)s->chans;
	sn.samplebits = (int)s->bits;
	sn.speed = (int)s->rate;
	sn.samples = (int)(s->frames * s->chans);
	sn.submission_chunk = 1;
	sn.buffer = ring;
	sn.soundalive = sn.gamealive = true;
	shm = &sn;
	s->played = s->mixed = 0;
	return true;
}

/* where the Mac is in the ring, in mono samples (Quake counts the wraps) */
int SNDDMA_GetDMAPos(void)
{
	shm->samplepos = (int)((q_snd->played * q_snd->chans) & (q_snd->frames * q_snd->chans - 1));
	return shm->samplepos;
}

void SNDDMA_Submit(void)
{
	if (q_snd && shm)
		q_snd->mixed = (qu32)paintedtime;
}

void SNDDMA_Shutdown(void)
{
}

/* ---- the entry point ---- */

static double last;

static uint64_t q_init(struct qinit *in)
{
	static quakeparms_t parms;
	static char args[256], *argv[MAX_NUM_ARGVS];
	int argc = 0, r;
	char *p;
	byte *mem;
	uint32_t vbytes;

	q_msg = in->msg;
	q_msg[0] = 0;
	if (in->version != QMAC_VERSION)
		return QR_ERROR;
	q_box = a68_mac(q_env, in->box, sizeof(struct qbox));
	mem = a68_mac(q_env, in->mem, in->memsize);
	vbytes = QVID_BYTES;
	if (!q_box || !mem || in->memsize < vbytes + 8 * 1024 * 1024) {
		strcpy(q_msg, "not enough memory (or a bad pointer) for Quake");
		return QR_ERROR;
	}
	/* the picture buffers for the largest size, then the hunk */
	vid_buffer = mem;
	zbuffer = (short *)(mem + QMAX_W * QMAX_H);
	surfcache = mem + QMAX_W * QMAX_H * 3;
	surfcache_size = (int)(vbytes - QMAX_W * QMAX_H * 3);
	parms.membase = mem + vbytes;
	parms.memsize = (int)(in->memsize - vbytes);
	parms.basedir = ".";
	q_snd = in->sound ? a68_mac(q_env, in->sound, sizeof(struct qsound)) : NULL;

	strncpy(args, in->args, sizeof args - 1);
	argv[argc++] = "quake";
	for (p = args; *p && argc < MAX_NUM_ARGVS;) {
		while (*p == ' ') *p++ = 0;
		if (!*p) break;
		argv[argc++] = p;
		while (*p && *p != ' ') p++;
	}
	t0 = q_env->micros();
	if ((r = setjmp(q_top)) != 0)
		return (uint64_t)r;
	COM_InitArgv(argc, argv);
	parms.argc = com_argc;
	parms.argv = com_argv;
	Host_Init(&parms);
	q_inited = 1;
	last = Sys_FloatTime();
	return QR_OK;
}

static uint64_t q_frame(struct qframe *f)
{
	unsigned i;
	int r;
	double now;
	q_msg = f->msg;
	if (q_dead || !q_inited) {
		strcpy(q_msg, "Quake has stopped");
		return QR_ERROR;
	}
	cur = f;
	f->flags = 0;
	if ((r = setjmp(q_top)) != 0) {
		cur = NULL;
		return (uint64_t)r;
	}
	want_w = (int)f->width;
	want_h = (int)f->height;
	vid_size(want_w, want_h);
	for (i = 0; i < f->nkeys && i < 64; i++) {
		unsigned k = f->keys[i] & 0xff, down = (f->keys[i] & QK_DOWN) != 0;
		if (k == QK_QUIT) {
			Host_Shutdown();
			q_stop(QR_QUIT, "");
		}
		int qk = k >= QK_MOUSE && k < QK_MOUSE + 3 ? K_MOUSE1 + (int)(k - QK_MOUSE) : k < 128 ? adb_key[k] : 0;
		if (qk)
			Key_Event(qk, down);
	}
	mouse_dx += f->mx;
	mouse_dy += f->my;
	now = Sys_FloatTime();
	drawn = 0;
	Host_Frame((float)(now - last));
	last = now;
	if (pal_changed) {
		memcpy(f->pal, cur_pal, 768);
		f->flags |= QF_PALETTE;
		pal_changed = 0;
	}
	if (drawn)
		f->flags |= QF_DRAWN;
	if (key_dest == key_game && cls.state == ca_connected && !cls.demoplayback)
		f->flags |= QF_MOUSE;
	cur = NULL;
	return QR_OK;
}

A68_MAIN(env, sel, a)
{
	q_env = env;
	switch (sel) {
	case 0:
		return QMAC_VERSION;
	case QS_INIT: {
		struct qinit *in = a68_mac(env, a[0], sizeof(struct qinit));
		return in ? q_init(in) : A68_BAD_ADDRESS;
	}
	case QS_FRAME: {
		struct qframe *f = a68_mac(env, a[0], sizeof(struct qframe));
		return f ? q_frame(f) : A68_BAD_ADDRESS;
	}
	}
	return A68_BAD_SELECTOR;
}
