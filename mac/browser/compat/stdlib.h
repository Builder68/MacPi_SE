/* compat/stdlib.h (SPDX-License-Identifier: GPL-2.0-only): the SDK's and what NetSurf adds */
#ifndef COMPAT_STDLIB_H
#define COMPAT_STDLIB_H
#include_next <stdlib.h>
long long strtoll(const char *s, char **end, int base);
unsigned long long strtoull(const char *s, char **end, int base);
long long atoll(const char *s);
long long llabs(long long v);
char *getenv(const char *name);
char *realpath(const char *path, char *resolved);
int mkstemp(char *tmpl);
#endif
