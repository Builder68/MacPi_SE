/* compat/signal.h (SPDX-License-Identifier: GPL-2.0-only): there are no signals */
#ifndef COMPAT_SIGNAL_H
#define COMPAT_SIGNAL_H
typedef void (*sighandler_t)(int);
#define SIG_DFL ((sighandler_t)0)
#define SIG_IGN ((sighandler_t)1)
#define SIGPIPE 13
#define signal(sig, h) ((void)(sig), (void)(h), SIG_DFL)
#endif
