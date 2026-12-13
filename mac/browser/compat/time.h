/* compat/time.h (SPDX-License-Identifier: GPL-2.0-only): the SDK's time.h (clock) and the calendar NetSurf uses
   (cookies, the cache, HTTP dates): the date comes from the Mac's clock (engine/plat_a68.c) */
#ifndef COMPAT_TIME_H
#define COMPAT_TIME_H
#include_next <time.h>
#include <sys/types.h>
struct tm {
	int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst;
	long tm_gmtoff;
	const char *tm_zone;
};
struct timespec {
	time_t tv_sec;
	long tv_nsec;
};
time_t time(time_t *t);
struct tm *gmtime(const time_t *t);
struct tm *gmtime_r(const time_t *t, struct tm *out);
struct tm *localtime(const time_t *t);
struct tm *localtime_r(const time_t *t, struct tm *out);
time_t mktime(struct tm *tm);
time_t timegm(struct tm *tm);
size_t strftime(char *s, size_t max, const char *fmt, const struct tm *tm);
double difftime(time_t a, time_t b);
char *asctime(const struct tm *tm);
char *ctime(const time_t *t);
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
typedef int clockid_t;
int clock_gettime(clockid_t id, struct timespec *ts);
#endif
