/* qarm.h - inside Quake's ARM image: the kernel's env, the mailbox, asks (quake_arm.c). GPL-2.0-or-later. */
#ifndef QARM_H
#define QARM_H
#include "../../../sdk/native/a68arm.h"
#include "../qmac.h"

extern const A68Env *q_env;
extern struct qbox *q_box;

/* ask the Mac (qmac.h's QA_*), three arguments */
static inline unsigned q_ask(unsigned code, unsigned a0, unsigned a1, unsigned a2)
{
	return a68_ask(q_env, code, a0, a1, a2, 0, 0);
}
/* end this call with QR_ERROR or QR_QUIT and a reason (Sys_Error, Sys_Quit) */
void q_stop(int how, const char *msg) __attribute__((noreturn));
/* text to the Pi's log, a line at a time */
void q_log_text(const char *s);
#endif
