/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/test/m68krun.c - the engine's 68k build (build/m68k/engine68k.o) run under qemu-m68k as the Mac program
 * runs it: nsb_engine_68k() with an A68Env whose asks are answered at once. The steps are host/hostmain.c's (compiled
 * with nsb_main renamed to the engine's 68k entry, below), the network plat_host.c's Linux sockets.
 *
 *     qemu-m68k m68krun fonts.bin WIDTH HEIGHT [DEPTH] step...       (test/m68krun.sh builds and runs it)
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <signal.h>
#include <string.h>
#include <sys/time.h>
#include <ucontext.h>
#include "a68arm.h"
#include "a68ask.h"
#include "nsb.h"
#include "plat_host.h"

uint64_t nsb_engine_68k(const A68Env *env, uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2);
uint32_t nsb_ask(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4);
void *nsb_mac(nsb_addr a, uint32_t len);
struct A68AskBox *nsb_box(void);
uint64_t nsb_micros(void);

static unsigned long given;

static void env_log(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	fputs("68k: ", stderr);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
	va_end(ap);
}

/* the test's own buffers are registered at 0x10000000 and up (plat_host.c); the engine's memory is the process's */
static void *mac_ptr(uint32_t a, uint32_t len)
{
	void *p = nsb_mac(a, len);
	return p ? p : (void *)(uintptr_t)a;
}

static uint32_t ask(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
	switch (code) {
	case A68ASK_BOX:
		nsb_box()->size = A68BOX_DATA;
		return (uint32_t)(uintptr_t)nsb_box();
	case A68ASK_MEMORY: {
		void *p = calloc(1, a0);
		if (!p) return A68ASK_FAIL;
		given += a0;
		return (uint32_t)(uintptr_t)p;
	}
	case A68ASK_OPEN:
		return A68ASK_FAIL;
	}
	return nsb_ask(code, a0, a1, a2, a3, a4);
}

static const A68Env env = { 2, 0, env_log, nsb_micros, mac_ptr, ask };

/* NSB_SAMPLE=SECONDS: every so many seconds print where the program is (pc, and the stack's words, to give to
 * m68k-linux-gnu-addr2line -e build/m68k/m68krun), for finding a loop that never ends */
static void sample(int sig, siginfo_t *si, void *uc)
{
	const greg_t *g = ((ucontext_t *)uc)->uc_mcontext.gregs;
	const uint32_t *sp = (const uint32_t *)g[R_SP];
	fprintf(stderr, "sample: pc %08x stack", (unsigned)g[R_PC]);
	for (int i = 0; i < 48; i++)
		fprintf(stderr, " %08x", sp[i]);
	fprintf(stderr, "\n");
}

uint64_t m68k_main(uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2)
{
	static int sampling;
	if (!sampling && getenv("NSB_SAMPLE")) {
		struct sigaction sa;
		struct itimerval it = { { 0, 0 }, { 0, 0 } };
		memset(&sa, 0, sizeof sa);
		sa.sa_sigaction = sample;
		sa.sa_flags = SA_SIGINFO | SA_RESTART;
		sigaction(SIGALRM, &sa, 0);
		it.it_interval.tv_sec = it.it_value.tv_sec = atoi(getenv("NSB_SAMPLE"));
		setitimer(ITIMER_REAL, &it, 0);
		sampling = 1;
	}
	uint64_t r = nsb_engine_68k(&env, sel, a0, a1, a2);
	if (sel == NSB_QUIT)
		fprintf(stderr, "memory from the Mac: %lu KB\n", given >> 10);
	return r;
}
