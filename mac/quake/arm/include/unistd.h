#ifndef _UNISTD_H
#define _UNISTD_H
#include "qlibc.h"
/* console.c's -condebug log: written as qconsole.log through the FILE layer */
int open(const char *path, int flags, ...);
long write(int fd, const void *p, size_t n);
int close(int fd);
int unlink(const char *path);
#endif
