/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/plat_a68.c - the engine on the Mac: the entry point and what nsbeng.h asks of a platform,
 * over the Aurora68 Native SDK (sdk/native). The same file serves both builds:
 *
 *   ARM:  the image's a68_main (A68_MAIN), called by the kernel on the Pi's core 0 while the 68k waits. Asks
 *         (the network, the SDK library's files and memory) stop the call; the Mac answers and resumes it.
 *   68k:  nsb_engine_68k(), called by the app itself with an A68Env of its own whose ask() answers at once.
 *
 * Either way the engine sees the same calls: the C library is the SDK's (sdk/native/libc) with compat/ and
 * libc_extra.c on top.
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "a68libc.h"
#include "a68ask.h"
#include "nsbeng.h"

static const A68Env *E;
static struct A68AskBox *box;
static uint32_t clock_unix;         /* the Mac's clock at clock_micros */
static uint64_t clock_micros;

uint64_t nsb_micros(void)
{
	return E->micros();
}

uint32_t nsb_ask(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4)
{
	return a68_ask(E, code, a0, a1, a2, a3, a4);
}

/* the box the SDK's library already has: the Mac makes one per program and gives its address to anyone asking */
struct A68AskBox *nsb_box(void)
{
	if (!box) {
		uint32_t a = a68_ask(E, A68ASK_BOX, 0, 0, 0, 0, 0);
		if (a && a != A68ASK_FAIL)
			box = a68_mac(E, a, sizeof *box);
	}
	return box;
}

void *nsb_mac(nsb_addr addr, uint32_t len)
{
	return a68_mac(E, addr, len);
}

void nsb_log(const char *fmt, ...)
{
	char line[200];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	E->log("%s", line);
}

void nsb_set_clock(uint32_t unix_now)
{
	clock_unix = unix_now;
	clock_micros = E->micros();
}

uint32_t nsb_unix_time(void)
{
	if (!clock_unix)
		return 0;
	return clock_unix + (uint32_t)((E->micros() - clock_micros) / 1000000u);
}

#if defined(__AARCH64EB__)
A68_MAIN(env, sel, a)
{
	a68libc_enter(env);
	E = env;
	return nsb_main(sel, a[0], a[1], a[2]);
}
#else
/* the 68k build: the app calls this as the kernel would call a68_main */
uint64_t nsb_engine_68k(const A68Env *env, uint32_t sel, uint32_t a0, uint32_t a1, uint32_t a2)
{
	a68libc_enter(env);
	E = env;
	return nsb_main(sel, a0, a1, a2);
}
#endif
