#ifndef _STDLIB_H
#define _STDLIB_H
#include "a68libc.h"
/* malloc: a 64 KB pool of the image's own, then blocks from the Mac's Memory Manager (the program's heap), freed
   with the ARM half. exit and abort end the call as a crash would. */
#define RAND_MAX 0x7fff
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
int rand(void);
void srand(unsigned s);
int atoi(const char *s);
long atol(const char *s);
double atof(const char *s);
long strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);
double strtod(const char *s, char **end);
#define strtof(s, e) ((float)strtod(s, e))
void *malloc(size_t n);
void *calloc(size_t n, size_t size);
void *realloc(void *p, size_t n);
void free(void *p);
void exit(int code) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));
int abs(int v);
long labs(long v);
#define abs(v) __builtin_abs(v)
#define labs(v) __builtin_labs(v)
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *));
void *bsearch(const void *key, const void *base, size_t n, size_t size, int (*cmp)(const void *, const void *));
#endif
