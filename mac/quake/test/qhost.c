/* qhost.c - Quake's ARM image without a Mac: the kernel's env and the Mac's answers to the asks, over Linux system
 * calls, for qemu-aarch64_be (mac/quake/test/run.sh). GPL-2.0-or-later.
 *
 *   qhost DATADIR FRAMES WIDTH HEIGHT SCALE DEPTH OUT.ppm [ARGS...]
 *
 * Runs QS_INIT, then FRAMES frames (each after 1/60 s of the clock), and writes the last picture drawn as a PPM.
 * WIDTH x HEIGHT may change at frame FRAMES/2 when RESIZE=WxH is in ARGS (the window being resized). */
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "../arm/qarm.h"

uint64_t a68_main(const A68Env *env, uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4,
                  uint32_t a5);

static long sys6(long n, long a, long b, long c, long d, long e, long f)
{
	register long x8 __asm__("x8") = n;
	register long x0 __asm__("x0") = a;
	register long x1 __asm__("x1") = b;
	register long x2 __asm__("x2") = c;
	register long x3 __asm__("x3") = d;
	register long x4 __asm__("x4") = e;
	register long x5 __asm__("x5") = f;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory");
	return x0;
}
#define AT_FDCWD (-100)
static long h_open(const char *p, int fl) { return sys6(56, AT_FDCWD, (long)p, fl, 0644, 0, 0); }
static long h_close(int fd) { return sys6(57, fd, 0, 0, 0, 0, 0); }
static long h_lseek(int fd, long o, int w) { return sys6(62, fd, o, w, 0, 0, 0); }
static long h_read(int fd, void *p, long n) { return sys6(63, fd, (long)p, n, 0, 0, 0); }
static long h_write(int fd, const void *p, long n) { return sys6(64, fd, (long)p, n, 0, 0, 0); }
static void h_exit(int c) { sys6(93, c, 0, 0, 0, 0, 0); for (;;) ; }

static uint64_t fake_us;        /* the clock: moved by the harness, 1/60 s a frame */
static uint64_t h_micros(void) { return fake_us; }

static void h_puts(const char *s) { h_write(1, s, (long)strlen(s)); }

static void h_log(const char *fmt, ...)
{
	char b[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof b - 1, fmt, ap);
	va_end(ap);
	strcat(b, "\n");
	h_puts(b);
}

/* the Mac's RAM: 64 MB at 0x10000000, so a Mac address is the pointer itself */
#define MAC_BASE 0x10000000UL
#define MAC_SIZE (64UL << 20)
static void *h_mac_ptr(uint32_t addr, uint32_t len)
{
	if (addr < MAC_BASE || (uint64_t)addr + len > MAC_BASE + MAC_SIZE)
		return NULL;
	return (void *)(uintptr_t)addr;
}

static const char *datadir;
static struct qbox *box;
static int fds[64];
static long asks;

static uint32_t h_ask(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
	char path[600];
	int i, fd;
	asks++;
	switch (code) {
	case QA_OPEN: case QA_MKDIR: {
		const char *s = box->path;
		snprintf(path, sizeof path, "%s/", datadir);
		if (*s == ':') s++;
		for (i = (int)strlen(path); *s && i < (int)sizeof path - 1; s++)
			path[i++] = *s == ':' ? '/' : *s;
		path[i] = 0;
		if (code == QA_MKDIR) {
			sys6(34, AT_FDCWD, (long)path, 0755, 0, 0, 0);
			return 0;
		}
		fd = (int)h_open(path, a0 == QO_READ ? 0 : a0 == QO_WRITE ? 01 | 0100 | 01000 : 01 | 0100);
		if (fd < 0)
			return 0xffffffffu;
		for (i = 1; i < 64 && fds[i]; i++)
			;
		fds[i] = fd + 1;
		box->value = (uint32_t)h_lseek(fd, 0, 2);
		h_log("[mac] open %s (%u): ref %d, %u bytes", box->path, a0, i, box->value);
		return (uint32_t)i;
	}
	case QA_READ:
		if (a0 >= 64 || !fds[a0] || a2 > QBOX_DATA) return 0xffffffffu;
		h_lseek(fds[a0] - 1, a1, 0);
		return (uint32_t)h_read(fds[a0] - 1, box->data, a2);
	case QA_WRITE:
		if (a0 >= 64 || !fds[a0] || a2 > QBOX_DATA) return 0xffffffffu;
		h_lseek(fds[a0] - 1, a1, 0);
		return (uint32_t)h_write(fds[a0] - 1, box->data, a2);
	case QA_CLOSE:
		if (a0 < 64 && fds[a0]) { h_close(fds[a0] - 1); fds[a0] = 0; }
		return 0;
	}
	h_log("[mac] unknown ask %x", code);
	return 0xffffffffu;
}

static const A68Env env = { 2, MAC_SIZE, h_log, h_micros, h_mac_ptr, h_ask };

static void write_ppm(const char *name, const uint8_t *p, unsigned w, unsigned h, unsigned row, unsigned depth,
                      const uint8_t *pal)
{
	static uint8_t line[3 * 2560];
	char hd[64];
	unsigned x, y;
	int fd = (int)h_open(name, 01 | 0100 | 01000);
	int n = snprintf(hd, sizeof hd, "P6\n%u %u\n255\n", w, h);
	h_write(fd, hd, n);
	for (y = 0; y < h; y++) {
		const uint8_t *s = p + (size_t)y * row;
		for (x = 0; x < w; x++) {
			uint8_t *d = line + 3 * x;
			if (depth == 32) { d[0] = s[4 * x + 1]; d[1] = s[4 * x + 2]; d[2] = s[4 * x + 3]; }
			else if (depth == 16) {
				unsigned v = (unsigned)s[2 * x] << 8 | s[2 * x + 1];
				d[0] = (uint8_t)((v >> 10 & 31) << 3); d[1] = (uint8_t)((v >> 5 & 31) << 3); d[2] = (uint8_t)((v & 31) << 3);
			} else { d[0] = pal[3 * s[x]]; d[1] = pal[3 * s[x] + 1]; d[2] = pal[3 * s[x] + 2]; }
		}
		h_write(fd, line, 3 * w);
	}
	h_close(fd);
}

static int num(const char *s) { return atoi(s); }

static int hmain(int argc, char **argv)
{
	uint8_t *mac;
	struct qinit *in;
	struct qframe *f;
	uint8_t *out;
	uint8_t pal[768];
	int frames, w, h, scale, depth, i, drawn = 0, rw = 0, rh = 0;
	uint64_t r;
	if (argc < 8) {
		h_puts("qhost DATADIR FRAMES WIDTH HEIGHT SCALE DEPTH OUT.ppm [ARGS...]\n");
		return 2;
	}
	datadir = argv[1];
	frames = num(argv[2]); w = num(argv[3]); h = num(argv[4]); scale = num(argv[5]); depth = num(argv[6]);
	mac = (uint8_t *)sys6(222, MAC_BASE, MAC_SIZE, 3, 0x22 | 0x10, -1, 0);   /* mmap fixed, anonymous */
	if ((uintptr_t)mac != MAC_BASE) { h_puts("mmap failed\n"); return 1; }
	box = (struct qbox *)mac;
	in = (struct qinit *)(mac + sizeof(struct qbox));
	f = (struct qframe *)((uint8_t *)in + sizeof *in);
	out = (uint8_t *)f + sizeof *f + 64;
	in->version = QMAC_VERSION;
	in->box = (uint32_t)(uintptr_t)box;
	in->mem = (uint32_t)(uintptr_t)(out + QMAX_W * 2 * QMAX_H * 2 * 4);
	in->memsize = (uint32_t)(MAC_BASE + MAC_SIZE - in->mem);
	in->args[0] = 0;
	for (i = 8; i < argc; i++) {
		if (!strncmp(argv[i], "RESIZE=", 7)) {
			char *x;
			rw = (int)strtol(argv[i] + 7, &x, 10);
			rh = atoi(x + 1);
			continue;
		}
		strcat(in->args, argv[i]);
		strcat(in->args, " ");
	}
	fake_us = 1000000;
	r = a68_main(&env, QS_INIT, in->box + sizeof *box, 0, 0, 0, 0, 0);
	h_log("[mac] init: %u %s (%ld asks)", (unsigned)r, in->msg, asks);
	if (r)
		return 1;
	for (i = 0; i < frames; i++) {
		if (rw && i == frames / 2) { w = rw; h = rh; h_log("[mac] window now %dx%d", w, h); }
		fake_us += 16667;
		memset(f, 0, sizeof *f);
		f->width = (uint32_t)w; f->height = (uint32_t)h;
		f->out = (uint32_t)(uintptr_t)out;
		f->outrow = (uint32_t)(w * scale * depth / 8);
		f->depth = (uint32_t)depth; f->scale = (uint32_t)scale;
		r = a68_main(&env, QS_FRAME, (uint32_t)(uintptr_t)f, 0, 0, 0, 0, 0);
		if (f->flags & QF_PALETTE) memcpy(pal, f->pal, 768);
		if (f->flags & QF_DRAWN) drawn++;
		if (r) { h_log("[mac] frame %d: %u %s", i, (unsigned)r, f->msg); break; }
	}
	h_log("[mac] %d frames, %d drawn, %ld asks", i, drawn, asks);
	write_ppm(argv[7], out, (unsigned)(w * scale), (unsigned)(h * scale), (unsigned)(w * scale * depth / 8),
	          (unsigned)depth, pal);
	return 0;
}

/* Quake runs on a stack of its own, painted first, so that the deepest use can be told: the kernel's native
   calls have 256 KiB (psmac_native.c) */
#define STACK_BYTES (1L << 20)
#define KERNEL_STACK (256L << 10)
static uint64_t qstack[STACK_BYTES / 8] __attribute__((aligned(16)));
static int sargc;
static char **sargv;

__attribute__((used)) static long on_stack(void)
{
	return hmain(sargc, sargv);
}

__attribute__((used)) static void cstart(long *sp)
{
	long i, r, used;
	sargc = (int)sp[0];
	sargv = (char **)(sp + 1);
	for (i = 0; i < STACK_BYTES / 8; i++)
		qstack[i] = 0x5153544b5153544bUL;
	__asm__ volatile("mov x19, sp\n\tmov sp, %1\n\tbl on_stack\n\tmov sp, x19\n\tmov %0, x0"
	                 : "=r"(r) : "r"(qstack + STACK_BYTES / 8) : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x8",
	                   "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "x18", "x19", "x30", "memory");
	for (i = 0; i < STACK_BYTES / 8 && qstack[i] == 0x5153544b5153544bUL; i++)
		;
	used = STACK_BYTES - i * 8;
	h_log("[mac] deepest stack: %ld KiB of the kernel's %ld", used >> 10, KERNEL_STACK >> 10);
	if (used > KERNEL_STACK - (16L << 10)) {
		h_log("[mac] STACK TOO DEEP for a native call");
		r = r ? r : 3;
	}
	h_exit((int)r);
}
__asm__(".global _start\n_start:\n\tmov x0, sp\n\tbl cstart\n");
