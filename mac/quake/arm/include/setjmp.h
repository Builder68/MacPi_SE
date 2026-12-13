#ifndef _SETJMP_H
#define _SETJMP_H
/* x19-x30, sp, d8-d15 */
typedef unsigned long jmp_buf[22];
int setjmp(jmp_buf b) __attribute__((returns_twice));
void longjmp(jmp_buf b, int v) __attribute__((noreturn));
#endif
