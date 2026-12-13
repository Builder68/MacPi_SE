/* compat/iconv.h (SPDX-License-Identifier: GPL-2.0-only): no iconv; engine/libc_extra.c converts only between
   UTF-8 and the few encodings it knows, as NetSurf asks for them (utils/utf8.c) */
#ifndef COMPAT_ICONV_H
#define COMPAT_ICONV_H
#include <stddef.h>
typedef void *iconv_t;
iconv_t iconv_open(const char *to, const char *from);
size_t iconv(iconv_t cd, char **in, size_t *inleft, char **out, size_t *outleft);
int iconv_close(iconv_t cd);
#endif
