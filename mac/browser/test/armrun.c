/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/test/armrun.c - runs Aurora68 Browser's ARM image (build/arm/engine.bin) under qemu-aarch64_be as
 * the kernel would: the image loaded at a 4 KiB boundary and its 64-bit words moved, its BSS zeroed, called on a
 * stack of 256 KiB with an A68Env whose asks are answered here (the network over Linux sockets, the SDK library's
 * box and memory from a block standing in for the Mac's RAM). The steps are host/hostmain.c's.
 *
 *     qemu-aarch64_be armrun engine.bin fonts.bin WIDTH HEIGHT [DEPTH] step...
 *
 * No C library: raw system calls, so it builds with the big-endian cross compiler alone (test/armrun.sh).
 */
#include <stdint.h>
#include <stdarg.h>
#include "a68arm.h"
#include "a68ask.h"
#include "nsb.h"

/* ---- system calls ------------------------------------------------------------------------------------------- */

static long sys6(long n, long a, long b, long c, long d, long e, long f)
{
	register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
	register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
	__asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory");
	return x0;
}
#define sys3(n, a, b, c) sys6(n, (long)(a), (long)(b), (long)(c), 0, 0, 0)
enum { S_FCNTL = 25, S_OPENAT = 56, S_CLOSE = 57, S_LSEEK = 62, S_READ = 63, S_WRITE = 64, S_PPOLL = 73,
       S_EXIT = 93, S_NANOSLEEP = 101, S_CLOCK_GETTIME = 113, S_SOCKET = 198, S_CONNECT = 203, S_SENDTO = 206,
       S_RECVFROM = 207, S_GETSOCKOPT = 209, S_MMAP = 222 };

void *memcpy(void *d, const void *s, unsigned long n)
{
	char *dd = d;
	const char *ss = s;
	while (n--) *dd++ = *ss++;
	return d;
}

void *memset(void *d, int c, unsigned long n)
{
	char *dd = d;
	while (n--) *dd++ = (char)c;
	return d;
}

static unsigned long slen(const char *s) { unsigned long n = 0; while (s[n]) n++; return n; }
static int scmp(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return (unsigned char)*a - (unsigned char)*b; }
static int sncmp(const char *a, const char *b, unsigned long n) { while (n && *a && *a == *b) a++, b++, n--; return n ? (unsigned char)*a - (unsigned char)*b : 0; }
static long atoi_(const char *s) { long v = 0, neg = *s == '-'; if (neg) s++; while (*s >= '0' && *s <= '9') v = v * 10 + *s++ - '0'; return neg ? -v : v; }

/* a small printf: %s %d %u %x %lu %llu %p %c and widths are enough here and for the image's log lines */
static void vfmt(int fd, const char *f, va_list ap)
{
	char out[1024];
	unsigned long n = 0;
	for (; *f && n < sizeof out - 40; f++) {
		int l = 0, zero = 0, width = 0;
		char num[24];
		int k = 0;
		unsigned long long v;
		int neg = 0, base = 10;
		if (*f != '%') { out[n++] = *f; continue; }
		f++;
		if (*f == '0') zero = 1, f++;
		while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
		while (*f == 'l') l++, f++;
		switch (*f) {
		case 's': { const char *s = va_arg(ap, const char *); if (!s) s = "(null)";
			while (*s && n < sizeof out - 40)
				out[n++] = *s++;
			continue; }
		case 'c': out[n++] = (char)va_arg(ap, int); continue;
		case '%': out[n++] = '%'; continue;
		case 'd': { long long sv = l ? va_arg(ap, long long) : va_arg(ap, int); if (sv < 0) neg = 1, sv = -sv; v = (unsigned long long)sv; break; }
		case 'u': v = l ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned); break;
		case 'x': v = l ? va_arg(ap, unsigned long long) : va_arg(ap, unsigned); base = 16; break;
		case 'p': v = (unsigned long)va_arg(ap, void *); base = 16; out[n++] = '0'; out[n++] = 'x'; break;
		default: out[n++] = '?'; continue;
		}
		do { num[k++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
		if (neg) out[n++] = '-';
		while (k < width--) out[n++] = zero ? '0' : ' ';
		while (k) out[n++] = num[--k];
	}
	sys3(S_WRITE, fd, out, n);
}

static void say(const char *f, ...) { va_list ap; va_start(ap, f); vfmt(1, f, ap); va_end(ap); }
static void die(const char *f, ...) { va_list ap; va_start(ap, f); vfmt(2, f, ap); va_end(ap); sys3(S_EXIT, 1, 0, 0); for (;;) { } }

static void *map(unsigned long len, int exec)
{
	long p = sys6(S_MMAP, 0, (long)len, 3 | (exec ? 4 : 0), 0x22, -1, 0);   /* MAP_PRIVATE | MAP_ANONYMOUS */
	if (p < 0 && p > -4096) die("mmap %lu failed\n", len);
	return (void *)p;
}

static void *load(const char *name, unsigned long *len)
{
	long fd = sys6(S_OPENAT, -100, (long)name, 0, 0, 0, 0), n;
	unsigned char *p;
	if (fd < 0) die("cannot open %s\n", name);
	n = sys3(S_LSEEK, fd, 0, 2);
	sys3(S_LSEEK, fd, 0, 0);
	p = map((unsigned long)n + 1, 0);
	if (sys3(S_READ, fd, p, n) != n) die("cannot read %s\n", name);
	sys3(S_CLOSE, fd, 0, 0);
	*len = (unsigned long)n;
	return p;
}

static uint64_t micros(void)
{
	long ts[2];
	sys3(S_CLOCK_GETTIME, 1, ts, 0);
	return (uint64_t)ts[0] * 1000000u + (uint64_t)ts[1] / 1000u;
}

static void sleep_ms(long ms)
{
	long ts[2] = { ms / 1000, ms % 1000 * 1000000L };
	sys3(S_NANOSLEEP, ts, 0, 0);
}

/* ---- the Mac's RAM ------------------------------------------------------------------------------------------ */

#define MAC_SIZE (96u << 20)
#define MAC_FIRST 0x00010000u          /* Mac addresses start here (0 stays NULL) */
static uint8_t *mac;
static uint32_t mac_next = MAC_FIRST;
static uint32_t mac_given;             /* what A68ASK_MEMORY handed out */

static uint32_t mac_alloc(uint32_t n)
{
	uint32_t a = (mac_next + 15) & ~15u;
	if (a + n > MAC_SIZE || a + n < a) return 0;
	mac_next = a + n;
	return a;
}

static void *mac_ptr(uint32_t a, uint32_t len)
{
	if (a < MAC_FIRST || a >= MAC_SIZE || len > MAC_SIZE - a) return 0;
	return mac + a;
}

static void env_log(const char *f, ...)
{
	va_list ap;
	va_start(ap, f);
	sys3(S_WRITE, 2, "arm: ", 5);
	vfmt(2, f, ap);
	sys3(S_WRITE, 2, "\n", 1);
	va_end(ap);
}

/* ---- the asks ----------------------------------------------------------------------------------------------- */

static uint32_t a_box;
static struct A68AskBox *box;
#define NCONN 16
static long fds[NCONN + 1];
static int connecting[NCONN + 1];
static uint32_t resolved[64];
static int nres = 1, net_log;
static unsigned long asks;

static uint32_t parse_ip(const char *s)
{
	uint32_t ip = 0;
	int i;
	if (!scmp(s, "localhost")) return 0x7f000001u;
	for (i = 0; i < 4; i++) {
		long v = 0;
		if (*s < '0' || *s > '9') return 0;
		while (*s >= '0' && *s <= '9') v = v * 10 + *s++ - '0';
		if (v > 255 || (i < 3 && *s++ != '.')) return 0;
		ip = ip << 8 | (uint32_t)v;
	}
	return *s ? 0 : ip;
}

static uint32_t ask(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
	(void)a2; (void)a3; (void)a4;
	asks++;
	switch (code) {
	case A68ASK_BOX:
		return a_box;
	case A68ASK_MEMORY: {
		uint32_t a = mac_alloc(a0);
		if (!a) return A68ASK_FAIL;
		mac_given += a0;
		return a;
	}
	case A68ASK_OPEN:
		if (net_log) say("ask: open %s refused (no files here)\n", box->path);
		return A68ASK_FAIL;
	case NSB_ASK_RESOLVE: {
		uint32_t t = (uint32_t)nres;
		if (nres >= 64) nres = 1, t = 1;
		nres++;
		resolved[t] = parse_ip(box->path);    /* names other than localhost: none here (local tests only) */
		if (net_log) say("net: resolve %s -> %x\n", box->path, resolved[t]);
		return t;
	}
	case NSB_ASK_RESOLVED:
		if (a0 >= 64 || !resolved[a0]) return 2;
		box->value = resolved[a0];
		return 1;
	case NSB_ASK_OPEN: {
		unsigned char sa[16] = { 0, 2, (unsigned char)(a1 >> 8), (unsigned char)a1,
		                         (unsigned char)(a0 >> 24), (unsigned char)(a0 >> 16), (unsigned char)(a0 >> 8), (unsigned char)a0 };
		int i;
		long fd, r;
		/* sa_family is host order (big-endian here): bytes 0 2 = AF_INET */
		for (i = 1; i <= NCONN && fds[i]; i++) { }
		if (i > NCONN) return 0;
		fd = sys3(S_SOCKET, 2, 1 | 04000, 0);          /* AF_INET, SOCK_STREAM | SOCK_NONBLOCK */
		if (fd < 0) return 0;
		r = sys3(S_CONNECT, fd, sa, 16);
		if (r < 0 && r != -115) { sys3(S_CLOSE, fd, 0, 0); fd = -1; }   /* EINPROGRESS */
		fds[i] = fd;
		connecting[i] = 1;
		if (net_log) say("net: open %x:%u -> %d\n", a0, a1, i);
		return (uint32_t)i;
	}
	case NSB_ASK_STATE: {
		if (a0 < 1 || a0 > NCONN || !fds[a0] || fds[a0] < 0) return NSB_NET_CLOSED;
		if (connecting[a0]) {
			struct { int fd; short ev, rev; } p = { (int)fds[a0], 4, 0 };       /* POLLOUT */
			long ts[2] = { 0, 0 };
			int err = 0, l = 4;
			if (sys6(S_PPOLL, (long)&p, 1, (long)ts, 0, 0, 0) == 0) return NSB_NET_CONNECTING;
			sys6(S_GETSOCKOPT, fds[a0], 1, 4, (long)&err, (long)&l, 0);   /* SOL_SOCKET, SO_ERROR */
			if (err) return NSB_NET_CLOSED;
			connecting[a0] = 0;
		}
		return NSB_NET_OPEN;
	}
	case NSB_ASK_SEND: {
		long n;
		if (a0 < 1 || a0 > NCONN || fds[a0] <= 0) return NSB_NET_ERR;
		n = sys6(S_SENDTO, fds[a0], (long)box->data, a1, 0x4000, 0, 0);    /* MSG_NOSIGNAL */
		if (n < 0) return n == -11 ? 0 : NSB_NET_ERR;
		return (uint32_t)n;
	}
	case NSB_ASK_RECV: {
		long n;
		if (a0 < 1 || a0 > NCONN || fds[a0] <= 0) return NSB_NET_ERR;
		if (a1 > A68BOX_DATA) a1 = A68BOX_DATA;
		n = sys6(S_RECVFROM, fds[a0], (long)box->data, a1, 0, 0, 0);
		if (n < 0) return n == -11 ? 0 : NSB_NET_ERR;
		if (n == 0) return NSB_NET_EOF;
		return (uint32_t)n;
	}
	case NSB_ASK_CLOSE:
		if (a0 >= 1 && a0 <= NCONN && fds[a0]) {
			if (fds[a0] > 0) sys3(S_CLOSE, fds[a0], 0, 0);
			fds[a0] = 0;
		}
		return 0;
	case NSB_ASK_RANDOM:
		return (uint32_t)micros() * 2654435761u;
	case NSB_ASK_YIELD:
		return 0;
	}
	say("ask: unknown %x\n", code);
	return A68ASK_FAIL;
}

/* ---- the image ---------------------------------------------------------------------------------------------- */

typedef uint64_t (*a68_entry)(const A68Env *, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
static a68_entry entry;
static uint8_t *stack_top;
static A68Env env;
static uint64_t call_max_us;
static const char *call_max_what = "";

/* call the image on its own stack, as the kernel does (256 KiB) */
uint64_t on_stack(a68_entry fn, const A68Env *e, uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2, void *sp);
__asm__(".text\n.global on_stack\non_stack:\n"
        "  stp x29, x30, [sp, -32]!\n  mov x29, sp\n  str x19, [sp, 16]\n"
        "  mov x19, sp\n  mov sp, x6\n  mov x8, x0\n  mov x0, x1\n  mov x1, x2\n  mov x2, x3\n  mov x3, x4\n"
        "  mov x4, x5\n  mov x5, xzr\n  mov x6, xzr\n  mov x7, xzr\n  blr x8\n"
        "  mov sp, x19\n  ldr x19, [sp, 16]\n  ldp x29, x30, [sp], 32\n  ret\n");

static uint64_t call(uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2, const char *what)
{
	uint64_t t0 = micros(), r, us;
	r = on_stack(entry, &env, sel, a0, a1, a2, stack_top);
	us = micros() - t0;
	if (us > call_max_us) { call_max_us = us; call_max_what = what; }
	return r;
}

static void load_image(const char *name)
{
	unsigned long len, i;
	uint8_t *f = load(name, &len), *img;
	uint32_t magic, hdrlen, ent, size, bss, nrel;
	uint8_t *stack;
#define BE32(p) ((uint32_t)(p)[0] << 24 | (uint32_t)(p)[1] << 16 | (uint32_t)(p)[2] << 8 | (p)[3])
	magic = BE32(f);
	hdrlen = (uint32_t)f[6] << 8 | f[7];
	ent = BE32(f + 8);
	size = BE32(f + 12);
	bss = BE32(f + 16);
	nrel = BE32(f + 20);
	if (magic != 0x41363841u || 32 + size + nrel * 4 > len) die("%s: not an ARM image\n", name);
	if (size + bss > (4u << 20) - (256u << 10))
		say("warning: image %u + BSS %u is more than the arena holds with its stack\n", size, bss);
	img = map((size + bss + 4095) & ~4095ul, 1);
	memcpy(img, f + hdrlen, size);
	for (i = 0; i < nrel; i++) {
		uint32_t off = BE32(f + hdrlen + size + i * 4);
		uint64_t *w = (uint64_t *)(img + off);
		*w += (uint64_t)img;
	}
	entry = (a68_entry)(img + ent);
	stack = map(256u << 10, 0);
	stack_top = stack + (256u << 10);
	say("image: %u bytes, BSS %u, %u relocations\n", size, bss, nrel);
	__asm__ volatile("dsb sy\n isb" ::: "memory");      /* qemu needs no cache maintenance; EL0 may not IC IALLU */
}

/* ---- the steps (host/hostmain.c's) ------------------------------------------------------------------------- */

static struct nsb_frame *F;
static uint32_t a_frame, a_pixels;
static uint8_t *pixels;
static int W, H, D;
static unsigned long frames;
static uint64_t total_us;
static uint32_t now_ms0;

static void run_frame(void)
{
	uint64_t t0 = micros();
	F->now_ms = (uint32_t)(t0 / 1000) - now_ms0;
	F->time_unix = 1765584000u + F->now_ms / 1000;   /* a fixed date (2025-12-13): reproducible runs */
	F->budget_ms = 100;
	call(NSB_FRAME, a_frame, 0, 0, "frame");
	frames++;
	total_us += micros() - t0;
	F->nevents = 0;
	F->cmd = 0;
	if (F->state & NSB_ST_TITLE) say("title: %s\n", F->title);
	if (F->state & NSB_ST_URL) say("url: %s\n", F->url_out);
	if (F->state & NSB_ST_STATUS && F->status[0]) say("status: %s\n", F->status);
	if (F->state & NSB_ST_TEXT) say("text: %s\n", F->text);
	if (F->state & NSB_ST_QUIT) die("engine stopped\n");
	if (F->next_ms > 0) sleep_ms(F->next_ms > 20 ? 20 : F->next_ms);
}

static void shot(const char *name)
{
	long fd = sys6(S_OPENAT, -100, (long)name, 01 | 0100 | 01000, 0644, 0, 0);
	static uint8_t row[3 * 4096];
	char hdr[64];
	int x, y;
	unsigned long n = 0;
	if (fd < 0) die("cannot write %s\n", name);
	{   /* "P6\nW H\n255\n" */
		char tmp[16];
		int k;
		const char *p = "P6\n";
		while (*p) hdr[n++] = *p++;
		for (int v = W, i = 0; i < 2; i++, v = H) {
			k = 0;
			do tmp[k++] = (char)('0' + v % 10), v /= 10; while (v);
			while (k) hdr[n++] = tmp[--k];
			hdr[n++] = i ? '\n' : ' ';
		}
		p = "255\n";
		while (*p) hdr[n++] = *p++;
	}
	sys3(S_WRITE, fd, hdr, n);
	for (y = 0; y < H; y++) {
		for (x = 0; x < W; x++) {
			uint8_t *o = row + x * 3;
			if (D == 32) {
				uint32_t v = *(uint32_t *)(pixels + ((unsigned long)y * W + x) * 4);
				o[0] = (uint8_t)(v >> 16); o[1] = (uint8_t)(v >> 8); o[2] = (uint8_t)v;
			} else {
				int bit = pixels[(unsigned long)y * ((W + 15) / 16 * 2) + x / 8] & (0x80 >> (x & 7));
				o[0] = o[1] = o[2] = bit ? 0 : 255;
			}
		}
		sys3(S_WRITE, fd, row, (unsigned long)W * 3);
	}
	sys3(S_CLOSE, fd, 0, 0);
	say("shot: %s (extent %dx%d at %d,%d)\n", name, F->extent_w, F->extent_h, F->sx, F->sy);
}

static void wait_loaded(void)
{
	int quiet = 0, i;
	for (i = 0; i < 3000; i++) {
		run_frame();
		if (!(F->state & NSB_ST_BUSY) && F->dirty_l >= F->dirty_r) {
			if (++quiet > 20) return;
		} else {
			quiet = 0;
		}
	}
	say("wait: still loading after the time allowed\n");
}

static void add_event(uint32_t type, int x, int y, uint32_t key, uint32_t mods)
{
	struct nsb_event *e = &F->ev[F->nevents++];
	e->type = type; e->x = x; e->y = y; e->key = key; e->mods = mods;
}

static void set_url(const char *s)
{
	unsigned long n = slen(s);
	if (n > sizeof F->url - 1) n = sizeof F->url - 1;
	memcpy(F->url, s, n);
	F->url[n] = 0;
}

static int run(int argc, char **argv)
{
	unsigned long pack_len;
	uint8_t *pack;
	uint32_t a_pack;
	uint64_t r;
	int argi = 5;
	if (argc < 5) die("usage: armrun engine.bin fonts.bin W H [DEPTH] step...\n");
	mac = map(MAC_SIZE, 0);
	load_image(argv[1]);
	pack = load(argv[2], &pack_len);
	W = (int)atoi_(argv[3]);
	H = (int)atoi_(argv[4]);
	D = 32;
	if (argc > 5 && (!scmp(argv[5], "1") || !scmp(argv[5], "32"))) D = (int)atoi_(argv[5]), argi = 6;
	a_box = mac_alloc(sizeof(struct A68AskBox));
	box = mac_ptr(a_box, sizeof *box);
	box->size = A68BOX_DATA;
	a_frame = mac_alloc(sizeof *F);
	F = mac_ptr(a_frame, sizeof *F);
	a_pixels = mac_alloc((uint32_t)(W * H * 4));
	pixels = mac_ptr(a_pixels, (uint32_t)(W * H * 4));
	a_pack = mac_alloc((uint32_t)pack_len);
	memcpy(mac_ptr(a_pack, (uint32_t)pack_len), pack, pack_len);
	env.version = 2;
	env.mac_ram = 0;
	env.log = env_log;
	env.micros = micros;
	env.mac_ptr = mac_ptr;
	env.ask = ask;
	now_ms0 = (uint32_t)(micros() / 1000);
	r = call(NSB_PING, 0, 0, 0, "ping");
	say("ping: %lu\n", (unsigned long)r);
	F->version = NSB_VERSION;
	F->pixels = a_pixels;
	F->rowbytes = D == 32 ? (nsb_u32)W * 4 : (nsb_u32)((W + 15) / 16 * 2);
	F->width = W;
	F->height = H;
	F->depth = (nsb_u32)D;
	r = call(NSB_INIT, a_frame, a_pack, (uint32_t)pack_len, "init");
	say("init: %lu (%lu ms)\n", (unsigned long)r, (unsigned long)(call_max_us / 1000));
	if (r) return 1;
	for (; argi < argc; argi++) {
		char *s = argv[argi];
		if (!sncmp(s, "go:", 3)) {
			F->cmd = NSB_CMD_GO;
			set_url(s + 3);
			run_frame();
		} else if (!scmp(s, "wait")) {
			wait_loaded();
		} else if (!sncmp(s, "shot:", 5)) {
			shot(s + 5);
		} else if (!sncmp(s, "click:", 6)) {
			const char *c = s + 6;
			int x = (int)atoi_(c), y;
			while (*c && *c != ',') c++;
			y = (int)atoi_(c + 1);
			add_event(NSB_EV_MOVE, x, y, 0, 0);
			add_event(NSB_EV_DOWN, x, y, 1, 0);
			run_frame();
			add_event(NSB_EV_UP, x, y, 0, 0);
			run_frame();
		} else if (!sncmp(s, "key:", 4)) {
			const char *k;
			for (k = s + 4; *k; k++) {
				uint32_t c = (uint32_t)(unsigned char)*k;
				if (c == '|') c = NSB_KEY_RETURN;
				add_event(NSB_EV_KEY, 0, 0, c, 0);
				run_frame();
			}
		} else if (!sncmp(s, "scroll:", 7)) {
			F->cmd = NSB_CMD_SCROLL;
			F->scroll_x = 0;
			F->scroll_y = (int)atoi_(s + 7);
			run_frame();
		} else if (!scmp(s, "back")) {
			F->cmd = NSB_CMD_BACK;
			run_frame();
		} else if (!scmp(s, "reload")) {
			F->cmd = NSB_CMD_RELOAD;
			run_frame();
		} else if (!sncmp(s, "frames:", 7)) {
			long i;
			for (i = atoi_(s + 7); i > 0; i--) run_frame();
		} else if (!scmp(s, "copy")) {
			F->cmd = NSB_CMD_COPY;
			run_frame();
		} else if (!scmp(s, "selectall")) {
			F->cmd = NSB_CMD_SELECT_ALL;
			run_frame();
		} else if (!sncmp(s, "find:", 5)) {
			F->cmd = NSB_CMD_FIND;
			set_url(s + 5);
			run_frame();
		} else if (!scmp(s, "net-log")) {
			net_log = 1;
		} else {
			say("unknown step %s\n", s);
		}
	}
	say("frames: %lu, %lu ms in all; longest call %lu ms (%s); memory from the Mac %lu KB; asks %lu\n", frames,
	    (unsigned long)(total_us / 1000), (unsigned long)(call_max_us / 1000), call_max_what,
	    (unsigned long)(mac_given >> 10), asks);
	call(NSB_QUIT, 0, 0, 0, "quit");
	return 0;
}

/* the process's entry: argc and argv on the stack */
void start_c(long *sp)
{
	sys3(S_EXIT, run((int)sp[0], (char **)(sp + 1)), 0, 0);
}
__asm__(".text\n.global _start\n_start:\n  mov x0, sp\n  and sp, x0, #~15\n  bl start_c\n");
