/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/shadow-a68/utils/config.h - NetSurf's utils/config.h for the Mac builds (ARM and 68k),
 * which are built against the Aurora68 Native SDK's C library: what that library and compat/ have, and what
 * NetSurf must do itself (utils/utils.c has its own strcasestr, strchrnul, inet_aton...). Same names as
 * NetSurf's own file, which the host test build uses.
 */
#ifndef NETSURF_UTILS_CONFIG_H_
#define NETSURF_UTILS_CONFIG_H_

#include <stddef.h>

#undef HAVE_STRNDUP
char *strndup(const char *s, size_t n);
#undef HAVE_STRCASESTR
char *strcasestr(const char *haystack, const char *needle);
#undef HAVE_STRPTIME
#define HAVE_STRFTIME                   /* engine/libc_extra.c, enough for NetSurf's dates */
#undef HAVE_STRCHRNUL
char *strchrnul(const char *s, int c);
#define HAVE_STRTOULL
#define HAVE_SYS_SELECT
#define HAVE_POSIX_INET_HEADERS         /* compat/: the types only */
#undef HAVE_INETATON
#undef HAVE_INETPTON
#undef HAVE_UTSNAME
#define HAVE_REALPATH                   /* engine/libc_extra.c: the path as it is */
#undef HAVE_MKDIR
#undef HAVE_SIGPIPE
#undef HAVE_STDOUT
#undef HAVE_MMAP
#undef HAVE_SCANDIR
#undef HAVE_DIRFD
#undef HAVE_UNLINKAT
#undef HAVE_FSTATAT
#undef HAVE_REGEX
#undef HAVE_EXECINFO
#define NO_IPV6

#endif
