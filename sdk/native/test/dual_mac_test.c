/* dual_mac_test.c - the Mac half of examples/dual/filters.c (mkdual.py's filters_dual.c) under qemu-m68k, talking
 * to the ARM half (dual_arm_host.c under qemu-aarch64_be) through a68native.h's test transport (MPL-2.0).
 *   dual_mac_test SHARED REQUESTS REPLIES [none]
 * Every routine runs on the ARM, then with filters_dual_use(a68Dual68k) on the 68k, and the answers must agree;
 * a buffer outside the shared "Mac RAM" must make the ARM half refuse and the 68k do that call; with "none" there
 * is no Aurora68 Native and everything runs on the 68k. */
#define A68N_TEST_TRANSPORT 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#ifdef A68_TEST_LIBC
#include "libtest_dual.c"
#else
#include "filters_dual.c"
#endif

#define MAC_BASE 0x20000000UL
#define MAC_SIZE (16UL << 20)

static int rq = -1, rp = -1, present = 1, calls_arm, resumes;
static unsigned char *mac, *mac_next;
static int fails;

unsigned long a68n_test_page(void)
{
	return present ? 0x50F05000UL : 0;
}

short a68n_test_do(A68NBlock *b)
{
	unsigned long q[8], r[8];
	short i;
	switch (b->op) {
	case a68nOpResume:
		q[0] = 0xFFFFFFFFUL; q[1] = 1; q[2] = b->arg[0];
		for (i = 3; i < 8; i++) q[i] = 0;
		goto send;
	case a68nOpInfo: b->arg[0] = 3; b->resultLo = 1; return b->status = a68nOK;
	case a68nOpLoad: b->handle = 7; return b->status = a68nOK;
	case a68nOpFree: return b->status = b->handle == 7 ? a68nOK : a68nErrHandle;
	case a68nOpCall:
		if (b->handle != 7)
			return b->status = a68nErrHandle;
		q[0] = b->sel; q[1] = 6;
		for (i = 0; i < 6; i++) q[2 + i] = b->arg[i];
	send:
		if (write(rq, q, sizeof q) != sizeof q || read(rp, r, sizeof r) != sizeof r) {
			fprintf(stderr, "dual_mac_test: the ARM half is gone\n");
			exit(2);
		}
		if (b->op == a68nOpCall)
			calls_arm++;
		else
			resumes++;
		b->resultHi = r[1]; b->resultLo = r[2];
		for (i = 0; i < 5; i++) b->arg[i] = r[3 + i];
		return b->status = (short)(long)r[0];
	}
	return b->status = a68nErrOp;
}

static void *mac_alloc(unsigned long n)
{
	unsigned char *p = mac_next;
	mac_next += (n + 15) & ~15UL;
	return p;
}

static void check(const char *what, int ok)
{
	printf("%-58s %s\n", what, ok ? "ok" : "FAILED");
	if (!ok) fails++;
}

#define W 301
#define H 211
#define RB 304
#define NS 5000
static unsigned char outside[4096];        /* in the 68k program's own data: not the shared Mac RAM */

#if defined(A68_TEST_LIBC)
#include <math.h>
/* mkdual.py --libc --arm-only on test/libtest.c: the C library's asks answered by a68serve.h (its POSIX side) */
static int newptrs;

void *a68s_test_newptr(unsigned long size)
{
	newptrs++;
	return mac_alloc(size);
}

static double mathref(int which, double x)
{
	switch (which) {
	case 0: return sin(x);
	case 1: return cos(x);
	case 2: return exp(x);
	case 3: return log(x);
	case 4: return pow(x, 1.7);
	case 5: return atan2(x, 0.3);
	case 6: return x - 0.7 * (double)(long)(x / 0.7);
	case 7: return asin(x / 4);
	case 8: return tanh(x);
	case 9: return log10(x);
	case 10: return 0;
	case 11: { char b[40]; snprintf(b, sizeof b, "%.6g", x); return strtod(b, NULL); }
	}
	return 0;
}

static void run(const char *how)
{
	char *note = mac_alloc(100), line[120];
	unsigned char raw[64];
	static const double xs[] = { 0.3, 1.7, 2.9, 7.25, -0.8, 123.456 };
	uint32_t r;
	size_t k;
	int w, i, worst = -1;
	double err = 0;
	FILE *f;
	(void)how;
	check("libc: the routines run on the ARM", libtest_dual_mode() == a68DualArm);
	r = lt_files(note, 100);
	snprintf(line, sizeof line, "libc: files through the asks (failed step: %u)", (unsigned)r);
	check(line, r == 0);
	check("libc: snprintf and strerror on the ARM", !strcmp(note, "files ok, 49 bytes, no such file"));
	f = fopen("lt_out.txt", "rb");
	k = f ? fread(raw, 1, sizeof raw, f) : 0;
	if (f) fclose(f);
	check("libc: the text file on the Mac's side has CR line ends", k == 49 && raw[12] == '\r' && !memchr(raw, '\n', k));
	r = lt_memory(300, 7);
	snprintf(line, sizeof line, "libc: malloc, realloc, qsort, strings (failed step: %u)", (unsigned)r);
	check(line, r == 0);
	check("libc: memory came from the Mac (box + blocks)", newptrs >= 3);
	for (w = 0; w < 12; w++)
		for (i = 0; i < 6; i++) {
			double x = xs[i], a, b, e;
			if ((w == 3 || w == 4 || w == 9) && x <= 0)
				continue;
			a = lt_math((uint32_t)w, x);
			b = mathref(w, x);
			e = fabs(a - b) / (fabs(b) > 1 ? fabs(b) : 1);
			if (e > err) err = e, worst = w;
		}
	snprintf(line, sizeof line, "libc: maths agrees with the 68k's (worst %.1e, function %d)", err, worst);
	check(line, err < 1e-12);
	check("libc: globals last between calls", lt_calls() == 1 && lt_calls() == 2);
	check("libc: the asks were answered with Resume", resumes > 10);
	libtest_dual_stop();
	remove("lt_out.txt");
}
#elif defined(A68_TEST_ARM_ONLY)
/* mkdual.py --arm-only: the ARM core or nothing */
static void run(const char *how)
{
	unsigned char *inv = mac_alloc(1000);
	int16_t *snd = mac_alloc(8);
	uint32_t i, before = calls_arm;
	int arm = present;
	char line[120];

	for (i = 0; i < 1000; i++) inv[i] = (unsigned char)i;
	snd[0] = 5; snd[1] = -7; snd[2] = 3; snd[3] = -2;
	check(arm ? "arm-only: mode ARM with Aurora68 Native" : "arm-only: mode None without Aurora68 Native",
	      filters_dual_mode() == (arm ? a68DualArm : a68DualNone));
	invert(inv, 1000);
	snprintf(line, sizeof line, "arm-only %s: invert %s", how, arm ? "done on the ARM" : "not done");
	check(line, arm ? inv[0] == 0xff && inv[999] == (unsigned char)~(999 & 0xff) : inv[0] == 0 && inv[999] == (999 & 0xff));
	check(arm ? "arm-only: lowest gives -7" : "arm-only: lowest gives 0", lowest(snd, 4) == (arm ? -7 : 0));
	check(arm ? "arm-only: scale gives -3.375" : "arm-only: scale gives 0", scale(-1.5f, 2.25f) == (arm ? -3.375f : 0.0f));
	check("arm-only: the error says why", filters_dual_error() == (arm ? 0 : a68nErrNone));
	if (arm) {
		memset(outside, 0x0f, sizeof outside);
		invert(outside, sizeof outside);
		check("arm-only: a buffer outside the Mac's RAM is left alone", outside[0] == 0x0f && filters_dual_error() == a68nErrFault);
		check("arm-only: the next call goes to the ARM", lowest(snd, 4) == -7 && filters_dual_mode() == a68DualArm);
		check("arm-only: 6 calls on the ARM", calls_arm - before == 6);
	} else {
		check("arm-only: no ARM calls", calls_arm == before);
	}
	filters_dual_stop();
}
#else
static void run(const char *how)
{
	unsigned char *pic = mac_alloc(RB * H), *b1 = mac_alloc(RB * H), *b2 = mac_alloc(RB * H);
	unsigned char *inv = mac_alloc(70001), *inv2 = mac_alloc(70001);
	int16_t *snd = mac_alloc(NS * 2);
	uint32_t c1, c2, i, before;
	uint64_t e1, e2;
	int16_t l1, l2;
	double d1, d2;
	float f1, f2;
	char line[120];
	int arm = present;

	for (i = 0; i < RB * H; i++) pic[i] = (unsigned char)(i * 2654435761UL >> 13);
	for (i = 0; i < 70001; i++) inv[i] = inv2[i] = (unsigned char)(i * 7 + 3);
	for (i = 0; i < NS; i++) snd[i] = (int16_t)((long)(i * 40503UL % 65536) - 32768);
	memset(b1, 0, RB * H);
	memset(b2, 0, RB * H);

	filters_dual_use(a68DualAuto);
	check(arm ? "mode: ARM when Aurora68 Native is there" : "mode: 68k when there is no Aurora68 Native",
	      filters_dual_mode() == (arm ? a68DualArm : a68Dual68k));
	before = calls_arm;
	invert(inv, 70001);
	blur(pic, b1, W, H, RB);
	c1 = crc32(pic, RB * H, 0);
	e1 = energy(snd, NS);
	l1 = lowest(snd, NS);
	d1 = integrate(0.0, 1.0, 100000);
	f1 = scale(-1.5f, 2.25f);
	snprintf(line, sizeof line, "%s: 7 calls, %u of them on the ARM", how, (unsigned)(calls_arm - before));
	check(line, calls_arm - before == (arm ? 7u : 0u) && filters_dual_error() == (arm ? 0 : a68nErrNone));

	filters_dual_use(a68Dual68k);
	before = calls_arm;
	invert(inv2, 70001);
	blur(pic, b2, W, H, RB);
	c2 = crc32(pic, RB * H, 0);
	e2 = energy(snd, NS);
	l2 = lowest(snd, NS);
	d2 = integrate(0.0, 1.0, 100000);
	f2 = scale(-1.5f, 2.25f);
	check("68k on request: no ARM calls", calls_arm == before && filters_dual_mode() == a68Dual68k);

	check("invert: same bytes", !memcmp(inv, inv2, 70001) && inv[0] == (unsigned char)~3);
	check("blur: same picture", !memcmp(b1, b2, RB * H));
	snprintf(line, sizeof line, "crc32: %08lx and %08lx", (unsigned long)c1, (unsigned long)c2);
	check(line, c1 == c2);
	snprintf(line, sizeof line, "energy (64-bit): %llu", (unsigned long long)e1);
	check(line, e1 == e2 && e1 > 0xffffffffULL);
	snprintf(line, sizeof line, "lowest (signed 16-bit): %d and %d", l1, l2);
	check(line, l1 == l2 && l1 < 0);
	snprintf(line, sizeof line, "integrate (doubles, 68881 extended inside): %.15f, %.15f", d1, d2);
	check(line, d1 > 3.14159265 && d1 < 3.14159266 && (d1 - d2 < 1e-12 && d2 - d1 < 1e-12));
	snprintf(line, sizeof line, "scale (floats): %g and %g", (double)f1, (double)f2);
	check(line, f1 == f2 && f1 == -3.375f);

	{
		/* a linked list in the Mac's RAM, links as a68_addr */
		struct node *nodes = mac_alloc(sizeof(struct node) * 100);
		int32_t s1, s2, k;
		for (k = 0; k < 100; k++) {
			nodes[k].value = k * k - 2000;
			nodes[k].next = k < 99 ? A68_ADDR(&nodes[k + 1]) : 0;
		}
		filters_dual_use(arm ? a68DualAuto : a68Dual68k);
		filters_dual_mode();
		before = calls_arm;
		s1 = sum_list(nodes, 1000);
		filters_dual_use(a68Dual68k);
		s2 = sum_list(nodes, 1000);
		snprintf(line, sizeof line, "sum_list (links as a68_addr): %ld and %ld", (long)s1, (long)s2);
		check(line, s1 == s2 && s1 == 128350 && calls_arm - before == (arm ? 1u : 0u));
	}

	if (arm) {
		/* a buffer the ARM cannot reach: refused there, done by the 68k, the ARM kept for the next call */
		filters_dual_use(a68DualAuto);
		filters_dual_mode();
		memset(outside, 0x0f, sizeof outside);
		before = calls_arm;
		invert(outside, sizeof outside);
		check("a buffer outside the Mac's RAM: the 68k did it",
		      outside[0] == 0xf0 && outside[4095] == 0xf0 && calls_arm - before == 1);
		check("... the error says why (a68nErrFault)", filters_dual_error() == a68nErrFault);
		check("... and the next call goes to the ARM again", crc32(pic, 100, 0) == crc32_68k(pic, 100, 0)
		      && calls_arm - before == 2 && filters_dual_mode() == a68DualArm);
		/* a null pointer stays null (n = 0: nothing touched) */
		check("a null pointer with no length", crc32(0, 0, 0) == 0 && calls_arm - before == 3);
		/* a routine that keeps faulting stays on the 68k after 8 in a row; the others go on on the ARM */
		for (i = 0; i < 10; i++)
			invert(outside, sizeof outside);
		before = calls_arm;
		invert(outside, sizeof outside);
		check("8 faults in a row: that routine stays on the 68k", calls_arm == before && outside[0] == 0x0f);   /* 12 inversions */
		check("... the other routines still go to the ARM", crc32(pic, 100, 0) == crc32_68k(pic, 100, 0)
		      && calls_arm == before + 1);
	}
	filters_dual_stop();
}
#endif

int main(int argc, char **argv)
{
	int fd;
	if (argc < 4) {
		fprintf(stderr, "dual_mac_test SHARED REQUESTS REPLIES [none]\n");
		return 2;
	}
	present = !(argc > 4 && !strcmp(argv[4], "none"));
	fd = open(argv[1], O_RDWR);
	mac = mmap((void *)MAC_BASE, MAC_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);
	if (fd < 0 || mac != (void *)MAC_BASE) {
		fprintf(stderr, "dual_mac_test: cannot map the shared file at %08lx\n", MAC_BASE);
		return 2;
	}
	mac_next = mac;
	if (present) {
		rq = open(argv[2], O_WRONLY);
		rp = open(argv[3], O_RDONLY);
	}
	run(present ? "with Aurora68 Native" : "without Aurora68 Native");
	printf(fails ? "dual: %d FAILED\n" : "dual: ALL OK\n", fails);
	return fails != 0;
}
