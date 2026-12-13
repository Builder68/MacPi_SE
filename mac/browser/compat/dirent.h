/* compat/dirent.h (SPDX-License-Identifier: GPL-2.0-only): no directories are read this way on the Mac */
#ifndef COMPAT_DIRENT_H
#define COMPAT_DIRENT_H
#include <sys/types.h>
struct dirent {
	char d_name[256];
};
typedef struct compat_dir DIR;
DIR *opendir(const char *path);
struct dirent *readdir(DIR *d);
int closedir(DIR *d);
#endif
