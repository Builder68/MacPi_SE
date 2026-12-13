/* compat/errno.h (SPDX-License-Identifier: GPL-2.0-only): the SDK's and the few more NetSurf names */
#ifndef COMPAT_ERRNO_H
#define COMPAT_ERRNO_H
#include_next <errno.h>
#define EPERM 1
#define EINTR 4
#define E2BIG 7
#define EAGAIN 11
#define EEXIST 17
#define ENOTDIR 20
#define EISDIR 21
#define ENOSPC 28
#define EILSEQ 84
#define ENAMETOOLONG 36
#define EAFNOSUPPORT 97
#define ENOTSUP 95
#ifndef ENOSYS
#define ENOSYS 38
#endif
#endif
