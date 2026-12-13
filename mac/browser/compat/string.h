/* compat/string.h (SPDX-License-Identifier: GPL-2.0-only): the SDK's and what NetSurf adds */
#ifndef COMPAT_STRING_H
#define COMPAT_STRING_H
#include_next <string.h>
size_t strnlen(const char *s, size_t n);
char *strndup(const char *s, size_t n);
char *strsep(char **sp, const char *delim);
char *strtok_r(char *s, const char *delim, char **save);
int strcoll(const char *a, const char *b);
#endif
