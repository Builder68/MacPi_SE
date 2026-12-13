/* compat/stdio.h (SPDX-License-Identifier: GPL-2.0-only): the SDK's and what NetSurf adds */
#ifndef COMPAT_STDIO_H
#define COMPAT_STDIO_H
#include_next <stdio.h>
#include <stdarg.h>
int vasprintf(char **out, const char *fmt, va_list ap);
int asprintf(char **out, const char *fmt, ...);
int rename(const char *from, const char *to);
#endif
