/* compat/unistd.h (SPDX-License-Identifier: GPL-2.0-only): the SDK's and the few more NetSurf names */
#ifndef COMPAT_UNISTD_H
#define COMPAT_UNISTD_H
#include_next <unistd.h>
#include <sys/types.h>
#include <errno.h>
#define F_OK 0
#define X_OK 1
#define W_OK 2
#define R_OK 4
int access(const char *path, int mode);
int rmdir(const char *path);
char *getcwd(char *buf, size_t size);
#endif
