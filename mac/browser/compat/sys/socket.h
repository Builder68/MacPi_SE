/* compat/sys/socket.h (SPDX-License-Identifier: GPL-2.0-only): the types NetSurf's address checks use; the
   network itself is the Mac's, through asks (engine/http.c) */
#ifndef COMPAT_SYS_SOCKET_H
#define COMPAT_SYS_SOCKET_H
#include <sys/types.h>
#include <errno.h>
#define AF_UNSPEC 0
#define AF_INET 2
#define AF_INET6 10
typedef unsigned int socklen_t;
typedef unsigned short sa_family_t;
#endif
