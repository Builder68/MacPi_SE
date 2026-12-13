/* compat/sys/stat.h (SPDX-License-Identifier: GPL-2.0-only): no files are looked at this way on the Mac */
#ifndef COMPAT_SYS_STAT_H
#define COMPAT_SYS_STAT_H
#include <sys/types.h>
struct stat {
	mode_t st_mode;
	off_t st_size;
	time_t st_mtime;
};
#define S_IFMT 0170000
#define S_IFDIR 0040000
#define S_IFREG 0100000
#define S_IRWXU 0700
#define S_IRUSR 0400
#define S_IWUSR 0200
#define S_IXUSR 0100
#define S_IRWXG 070
#define S_IRWXO 07
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
int stat(const char *path, struct stat *st);
int mkdir(const char *path, mode_t mode);
int fstat(int fd, struct stat *st);
#endif
