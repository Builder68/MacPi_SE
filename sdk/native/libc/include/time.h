#ifndef _TIME_H
#define _TIME_H
#include "a68libc.h"
/* clock(): microseconds since the Pi started (there is no date) */
typedef long clock_t;
#define CLOCKS_PER_SEC 1000000L
clock_t clock(void);
#endif
