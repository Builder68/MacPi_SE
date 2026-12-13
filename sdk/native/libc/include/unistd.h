#ifndef _UNISTD_H
#define _UNISTD_H
#include "a68libc.h"
/* file numbers over FILE (stdio.h): 0-2 stdin, stdout, stderr */
long read(int fd, void *p, size_t n);
long write(int fd, const void *p, size_t n);
long lseek(int fd, long off, int whence);
int close(int fd);
int unlink(const char *path);
#endif
