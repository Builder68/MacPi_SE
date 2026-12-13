/* compat/ctype.h (SPDX-License-Identifier: GPL-2.0-only): the SDK's ctype.h plus isascii (NetSurf's URLs) */
#ifndef COMPAT_CTYPE_H
#define COMPAT_CTYPE_H
#include_next <ctype.h>
#ifndef isascii
#define isascii(c) (((unsigned)(c) & ~0x7fu) == 0)
#endif
#endif
