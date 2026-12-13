/* dual_arm_host.c - the ARM half of a mkdual.py build run under qemu-aarch64_be for dual_test.sh (MPL-2.0).
 *   dual_arm_host SHARED REQUESTS REPLIES
 * SHARED is the file the 68k test maps as the Mac's RAM at 0x20000000; requests come as 8 words (selector,
 * count, six arguments), replies go back as 8 (status, result high, result low, the ask's five arguments). An ask
 * (a68_ask) replies a68nAsks (1) with the code as the low result and waits for a request with selector 0xFFFFFFFF,
 * whose first argument is the answer, as the kernel's Resume. A __builtin_trap() in the image (a68d_ptr's refusal)
 * is turned into a68nErrFault (-6), as the kernel does. No libc: raw syscalls. */
#include <stdint.h>
#include <stdarg.h>
#include "a68arm.h"

#define MAC_BASE 0x20000000u
#define MAC_SIZE (16u << 20)

static long sys(long n, long a, long b, long c, long d, long e, long f)
{
	register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
	register long x3 __asm__("x3") = d, x4 __asm__("x4") = e, x5 __asm__("x5") = f;
	__asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory");
	return x0;
}
#define S_OPENAT 56
#define S_READ 63
#define S_WRITE 64
#define S_EXIT 93
#define S_MMAP 222

static uint8_t *mac;
static void *trap_buf[5];

void a68d_test_trap(void)
{
	__builtin_longjmp(trap_buf, 1);
}

static void put(const char *s)
{
	long n = 0;
	while (s[n]) n++;
	sys(S_WRITE, 2, (long)s, n, 0, 0, 0);
}

static void hex(uint32_t v)
{
	char b[9];
	int i;
	for (i = 7; i >= 0; i--, v >>= 4)
		b[i] = "0123456789abcdef"[v & 15];
	b[8] = 0;
	put(b);
}

/* env->log: %s %x %u (as hex) and the rest of the text */
static void t_log(const char *fmt, ...)
{
	va_list ap;
	char c[2] = { 0, 0 };
	va_start(ap, fmt);
	put("[arm] ");
	for (; *fmt; fmt++) {
		if (*fmt != '%') { c[0] = *fmt; put(c); continue; }
		fmt++;
		if (*fmt == 's') put(va_arg(ap, const char *));
		else if (*fmt == 'x' || *fmt == 'u') hex(va_arg(ap, uint32_t));
	}
	va_end(ap);
}
static uint64_t t_micros(void) { return 0; }
static void *t_mac_ptr(uint32_t addr, uint32_t len)
{
	if (addr < MAC_BASE || addr - MAC_BASE > MAC_SIZE || len > MAC_SIZE - (addr - MAC_BASE))
		return 0;
	return mac + (addr - MAC_BASE);
}
static long rq = -1, rp = -1;
static int readall(long fd, void *p, long n);

static uint32_t t_ask(uint32_t c, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
	uint32_t r[8] = { 1, 0, c, a0, a1, a2, a3, a4 }, q[8];
	sys(S_WRITE, rp, (long)r, sizeof r, 0, 0, 0);
	if (!readall(rq, q, sizeof q) || q[0] != 0xffffffffu) {
		put("dual_arm_host: no answer to an ask\n");
		sys(S_EXIT, 1, 0, 0, 0, 0, 0);
	}
	return q[2];
}

static const A68Env env = { 2, MAC_SIZE, t_log, t_micros, t_mac_ptr, t_ask };

uint64_t a68_main(const A68Env *env, uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3,
                  uint32_t a4, uint32_t a5);

static int readall(long fd, void *p, long n)
{
	long got = 0, r;
	while (got < n) {
		r = sys(S_READ, fd, (long)p + got, n - got, 0, 0, 0);
		if (r <= 0) return 0;
		got += r;
	}
	return 1;
}

static __attribute__((noinline)) uint64_t call(uint32_t *q, int32_t *st)
{
	if (__builtin_setjmp(trap_buf)) {
		*st = -6;
		return 0;
	}
	*st = 0;
	return a68_main(&env, q[0], q[2], q[3], q[4], q[5], q[6], q[7]);
}

static int hmain(char **argv)
{
	long fd = sys(S_OPENAT, -100, (long)argv[1], 2, 0, 0, 0);
	uint32_t q[8], r[8] = { 0 };
	if (fd < 0) { put("dual_arm_host: no shared file\n"); return 1; }
	/* as on Aurora68, the Mac's memory at the Mac's own addresses: MAP_SHARED | MAP_FIXED at MAC_BASE */
	mac = (uint8_t *)sys(S_MMAP, MAC_BASE, MAC_SIZE, 3, 1 | 0x10, fd, 0);
	if (mac != (uint8_t *)(uintptr_t)MAC_BASE) { put("dual_arm_host: mmap failed\n"); return 1; }
	rq = sys(S_OPENAT, -100, (long)argv[2], 0, 0, 0, 0);
	rp = sys(S_OPENAT, -100, (long)argv[3], 1, 0, 0, 0);
	if (rq < 0 || rp < 0) { put("dual_arm_host: no pipes\n"); return 1; }
	while (readall(rq, q, sizeof q)) {
		int32_t st;
		uint64_t res = call(q, &st);
		r[0] = (uint32_t)st; r[1] = (uint32_t)(res >> 32); r[2] = (uint32_t)res;
		sys(S_WRITE, rp, (long)r, sizeof r, 0, 0, 0);
	}
	return 0;
}

__attribute__((used)) static void cstart(long *sp)
{
	sys(S_EXIT, hmain((char **)(sp + 1)), 0, 0, 0, 0, 0);
}
__asm__(".globl _start\n_start:\n\tmov x0, sp\n\tbl cstart\n");
