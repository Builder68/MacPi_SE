#ifndef _STDLIB_H
#define _STDLIB_H
#include "qlibc.h"
#define RAND_MAX 0x7fff
int rand(void);
void srand(unsigned s);
int atoi(const char *s);
double atof(const char *s);
long strtol(const char *s, char **end, int base);
double strtod(const char *s, char **end);
void *malloc(size_t n);
void free(void *p);
void exit(int code) __attribute__((noreturn));
int abs(int v);
#define abs(v) __builtin_abs(v)
#endif
