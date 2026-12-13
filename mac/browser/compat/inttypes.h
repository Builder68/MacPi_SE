/* compat/inttypes.h - the printf formats NetSurf uses (SPDX-License-Identifier: GPL-2.0-only) */
#ifndef COMPAT_INTTYPES_H
#define COMPAT_INTTYPES_H
#include <stdint.h>
#if defined(__LP64__)
#define __PRI64 "l"
#define __PRIPTR "l"
#else
#define __PRI64 "ll"
#define __PRIPTR ""
#endif
#define PRId8 "d"
#define PRId16 "d"
#define PRId32 "d"
#define PRId64 __PRI64 "d"
#define PRIi32 "i"
#define PRIi64 __PRI64 "i"
#define PRIu8 "u"
#define PRIu16 "u"
#define PRIu32 "u"
#define PRIu64 __PRI64 "u"
#define PRIx8 "x"
#define PRIx16 "x"
#define PRIx32 "x"
#define PRIx64 __PRI64 "x"
#define PRIX32 "X"
#define PRIX64 __PRI64 "X"
#define PRIdPTR __PRIPTR "d"
#define PRIuPTR __PRIPTR "u"
#define PRIxPTR __PRIPTR "x"
#define SCNd32 "d"
#define SCNu32 "u"
#define SCNx32 "x"
#endif
