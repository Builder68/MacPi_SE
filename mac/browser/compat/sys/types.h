/* compat/sys/types.h (SPDX-License-Identifier: GPL-2.0-only) */
#ifndef COMPAT_SYS_TYPES_H
#define COMPAT_SYS_TYPES_H
#include <stddef.h>
#include <stdint.h>
typedef long ssize_t;
typedef long off_t;
typedef long time_t;
typedef long suseconds_t;
typedef unsigned int mode_t;
typedef int pid_t;
typedef unsigned int uid_t;
typedef unsigned int gid_t;
#endif
