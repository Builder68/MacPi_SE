/* SPDX-License-Identifier: GPL-2.0-only
 *
 * mac/browser/engine/libc_extra.c - the C library calls NetSurf and its libraries use that the Aurora68 Native
 * SDK's library (sdk/native/libc) does not have; their headers are in compat/. The Mac builds only (ARM and
 * 68k): the host test uses the host's C library.
 *
 *   time: the calendar from the Mac's clock (nsb_unix_time), in UTC; the Mac has no time zone NetSurf needs
 *   numbers: strtoll, strtoull; strings: strnlen, strsep, strtok_r; printf to new memory: vasprintf
 *   iconv: UTF-8, US-ASCII, ISO-8859-1 and Windows-1252, the conversions NetSurf asks for (form submission in a
 *          page's encoding, error pages); anything else is refused, as a missing iconv module would be
 *   files and directories: refused (the file: fetcher is not built; nothing else looks at the Mac's disk)
 */
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <dirent.h>
#include <locale.h>
#include <iconv.h>
#include "nsbeng.h"

/* ---- time ------------------------------------------------------------------------------------------------ */

time_t time(time_t *t)
{
	time_t now = (time_t)nsb_unix_time();
	if (t)
		*t = now;
	return now;
}

int gettimeofday(struct timeval *tv, void *tz)
{
	(void)tz;
	if (tv) {
		tv->tv_sec = (time_t)nsb_unix_time();
		tv->tv_usec = (suseconds_t)(nsb_micros() % 1000000u);
	}
	return 0;
}

int clock_gettime(clockid_t id, struct timespec *ts)
{
	if (id == CLOCK_MONOTONIC) {
		uint64_t us = nsb_micros();
		ts->tv_sec = (time_t)(us / 1000000u);
		ts->tv_nsec = (long)(us % 1000000u) * 1000;
	} else {
		ts->tv_sec = (time_t)nsb_unix_time();
		ts->tv_nsec = 0;
	}
	return 0;
}

double difftime(time_t a, time_t b)
{
	return (double)a - (double)b;
}

/* days since 1970-01-01 from a civil date, and back (H. Hinnant's algorithms) */
static long days_from_civil(long y, unsigned m, unsigned d)
{
	long era;
	unsigned yoe, doy, doe;
	y -= m <= 2;
	era = (y >= 0 ? y : y - 399) / 400;
	yoe = (unsigned)(y - era * 400);
	doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + (long)doe - 719468;
}

struct tm *gmtime_r(const time_t *t, struct tm *out)
{
	long z = (long)(*t / 86400), secs = (long)(*t % 86400), era, y;
	unsigned doe, yoe, doy, mp, d, m;
	if (secs < 0) {
		secs += 86400;
		z--;
	}
	out->tm_wday = (int)((z % 7 + 11) % 7);        /* 1970-01-01 was a Thursday */
	z += 719468;
	era = (z >= 0 ? z : z - 146096) / 146097;
	doe = (unsigned)(z - era * 146097);
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = (long)yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d = doy - (153 * mp + 2) / 5 + 1;
	m = mp < 10 ? mp + 3 : mp - 9;
	y += m <= 2;
	out->tm_year = (int)(y - 1900);
	out->tm_mon = (int)m - 1;
	out->tm_mday = (int)d;
	out->tm_hour = (int)(secs / 3600);
	out->tm_min = (int)(secs / 60 % 60);
	out->tm_sec = (int)(secs % 60);
	out->tm_yday = (int)(days_from_civil(y, m, d) - days_from_civil(y, 1, 1));
	out->tm_isdst = 0;
	out->tm_gmtoff = 0;
	out->tm_zone = "GMT";
	return out;
}

struct tm *gmtime(const time_t *t)
{
	static struct tm tm;
	return gmtime_r(t, &tm);
}

struct tm *localtime_r(const time_t *t, struct tm *out)
{
	return gmtime_r(t, out);
}

struct tm *localtime(const time_t *t)
{
	return gmtime(t);
}

time_t timegm(struct tm *tm)
{
	long y = tm->tm_year + 1900L, mon = tm->tm_mon;
	time_t t;
	y += mon / 12;
	mon %= 12;
	if (mon < 0) {
		mon += 12;
		y--;
	}
	t = (time_t)days_from_civil(y, (unsigned)mon + 1, 1) + tm->tm_mday - 1;
	t = t * 86400 + tm->tm_hour * 3600L + tm->tm_min * 60L + tm->tm_sec;
	gmtime_r(&t, tm);
	return t;
}

time_t mktime(struct tm *tm)
{
	return timegm(tm);
}

static const char *const wday_name[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const mon_name[12] = { "January", "February", "March", "April", "May", "June", "July", "August",
					  "September", "October", "November", "December" };

size_t strftime(char *s, size_t max, const char *fmt, const struct tm *tm)
{
	size_t n = 0;
	char tmp[64];
	if (!max)
		return 0;
	for (; *fmt; fmt++) {
		const char *add = tmp;
		tmp[0] = 0;
		if (*fmt != '%') {
			tmp[0] = *fmt;
			tmp[1] = 0;
		} else {
			switch (*++fmt) {
			case 'a': snprintf(tmp, sizeof tmp, "%.3s", wday_name[tm->tm_wday % 7]); break;
			case 'A': add = wday_name[tm->tm_wday % 7]; break;
			case 'b': case 'h': snprintf(tmp, sizeof tmp, "%.3s", mon_name[tm->tm_mon % 12]); break;
			case 'B': add = mon_name[tm->tm_mon % 12]; break;
			case 'd': snprintf(tmp, sizeof tmp, "%02d", tm->tm_mday); break;
			case 'e': snprintf(tmp, sizeof tmp, "%2d", tm->tm_mday); break;
			case 'H': snprintf(tmp, sizeof tmp, "%02d", tm->tm_hour); break;
			case 'I': snprintf(tmp, sizeof tmp, "%02d", tm->tm_hour % 12 ? tm->tm_hour % 12 : 12); break;
			case 'j': snprintf(tmp, sizeof tmp, "%03d", tm->tm_yday + 1); break;
			case 'm': snprintf(tmp, sizeof tmp, "%02d", tm->tm_mon + 1); break;
			case 'M': snprintf(tmp, sizeof tmp, "%02d", tm->tm_min); break;
			case 'p': add = tm->tm_hour < 12 ? "AM" : "PM"; break;
			case 'S': snprintf(tmp, sizeof tmp, "%02d", tm->tm_sec); break;
			case 'y': snprintf(tmp, sizeof tmp, "%02d", (tm->tm_year + 1900) % 100); break;
			case 'Y': snprintf(tmp, sizeof tmp, "%d", tm->tm_year + 1900); break;
			case 'Z': add = "GMT"; break;
			case 'z': add = "+0000"; break;
			case 'T': snprintf(tmp, sizeof tmp, "%02d:%02d:%02d", tm->tm_hour, tm->tm_min, tm->tm_sec); break;
			case 'R': snprintf(tmp, sizeof tmp, "%02d:%02d", tm->tm_hour, tm->tm_min); break;
			case 'D': snprintf(tmp, sizeof tmp, "%02d/%02d/%02d", tm->tm_mon + 1, tm->tm_mday,
					   (tm->tm_year + 1900) % 100); break;
			case 'F': snprintf(tmp, sizeof tmp, "%d-%02d-%02d", tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday); break;
			case 'c': snprintf(tmp, sizeof tmp, "%.3s %.3s %2d %02d:%02d:%02d %d", wday_name[tm->tm_wday % 7],
					   mon_name[tm->tm_mon % 12], tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec,
					   tm->tm_year + 1900); break;
			case 'x': snprintf(tmp, sizeof tmp, "%02d/%02d/%02d", tm->tm_mon + 1, tm->tm_mday,
					   (tm->tm_year + 1900) % 100); break;
			case 'X': snprintf(tmp, sizeof tmp, "%02d:%02d:%02d", tm->tm_hour, tm->tm_min, tm->tm_sec); break;
			case 'n': add = "\n"; break;
			case 't': add = "\t"; break;
			case '%': add = "%"; break;
			case 0: fmt--; break;
			default: break;
			}
		}
		for (; *add; add++) {
			if (n + 1 >= max)
				return 0;
			s[n++] = *add;
		}
	}
	s[n] = 0;
	return n;
}

/* ---- numbers and strings ------------------------------------------------------------------------------------- */

unsigned long long strtoull(const char *s, char **end, int base)
{
	const char *p = s;
	unsigned long long v = 0;
	int neg = 0, any = 0;
	while (isspace((unsigned char)*p))
		p++;
	if (*p == '+' || *p == '-')
		neg = *p++ == '-';
	if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && isxdigit((unsigned char)p[2])) {
		p += 2;
		base = 16;
	} else if (base == 0) {
		base = *p == '0' ? 8 : 10;
	}
	for (;; p++) {
		int d;
		if (*p >= '0' && *p <= '9') d = *p - '0';
		else if (*p >= 'a' && *p <= 'z') d = *p - 'a' + 10;
		else if (*p >= 'A' && *p <= 'Z') d = *p - 'A' + 10;
		else break;
		if (d >= base)
			break;
		if (v > (ULLONG_MAX - (unsigned)d) / (unsigned)base) {
			v = ULLONG_MAX;
			errno = ERANGE;
		} else {
			v = v * (unsigned)base + (unsigned)d;
		}
		any = 1;
	}
	if (end)
		*end = (char *)(any ? p : s);
	return neg ? (unsigned long long)(-(long long)v) : v;
}

long long strtoll(const char *s, char **end, int base)
{
	const char *p = s;
	unsigned long long v;
	int neg;
	while (isspace((unsigned char)*p))
		p++;
	neg = *p == '-';
	v = strtoull(s, end, base);
	if (neg) {
		v = (unsigned long long)(-(long long)v);
		if (v > (unsigned long long)LLONG_MAX + 1) {
			errno = ERANGE;
			return LLONG_MIN;
		}
		return -(long long)v;
	}
	if (v > (unsigned long long)LLONG_MAX) {
		errno = ERANGE;
		return LLONG_MAX;
	}
	return (long long)v;
}

long long atoll(const char *s)
{
	return strtoll(s, NULL, 10);
}

long long llabs(long long v)
{
	return v < 0 ? -v : v;
}

size_t strnlen(const char *s, size_t n)
{
	size_t i = 0;
	while (i < n && s[i])
		i++;
	return i;
}

char *strsep(char **sp, const char *delim)
{
	char *s = *sp, *e;
	if (!s)
		return NULL;
	e = s + strcspn(s, delim);
	if (*e) {
		*e = 0;
		*sp = e + 1;
	} else {
		*sp = NULL;
	}
	return s;
}

char *strtok_r(char *s, const char *delim, char **save)
{
	char *e;
	if (!s)
		s = *save;
	if (!s)
		return NULL;
	s += strspn(s, delim);
	if (!*s) {
		*save = NULL;
		return NULL;
	}
	e = s + strcspn(s, delim);
	if (*e) {
		*e = 0;
		*save = e + 1;
	} else {
		*save = NULL;
	}
	return s;
}

int strcoll(const char *a, const char *b)
{
	return strcmp(a, b);
}

int vasprintf(char **out, const char *fmt, va_list ap)
{
	va_list ap2;
	int n;
	char small[256];
	va_copy(ap2, ap);
	n = vsnprintf(small, sizeof small, fmt, ap);
	if (n < 0) {
		va_end(ap2);
		return -1;
	}
	*out = malloc((size_t)n + 1);
	if (!*out) {
		va_end(ap2);
		return -1;
	}
	if ((size_t)n < sizeof small)
		memcpy(*out, small, (size_t)n + 1);
	else
		vsnprintf(*out, (size_t)n + 1, fmt, ap2);
	va_end(ap2);
	return n;
}

int asprintf(char **out, const char *fmt, ...)
{
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = vasprintf(out, fmt, ap);
	va_end(ap);
	return n;
}

char *getenv(const char *name)
{
	(void)name;
	return NULL;
}

char *setlocale(int category, const char *locale)
{
	static char c[] = "C";
	(void)category;
	(void)locale;
	return c;
}

/* ---- files and directories: none of these are used for pages; they fail as on a missing file ----------------- */

char *realpath(const char *path, char *resolved)
{
	size_t n = strlen(path);
	if (!resolved) {
		resolved = malloc(n + 1);
		if (!resolved)
			return NULL;
	} else if (n >= PATH_MAX) {
		errno = ENAMETOOLONG;
		return NULL;
	}
	memcpy(resolved, path, n + 1);
	return resolved;
}

int stat(const char *path, struct stat *st)
{
	(void)path;
	(void)st;
	errno = ENOENT;
	return -1;
}

int fstat(int fd, struct stat *st)
{
	(void)fd;
	(void)st;
	errno = EBADF;
	return -1;
}

int access(const char *path, int mode)
{
	(void)path;
	(void)mode;
	errno = ENOENT;
	return -1;
}

int mkdir(const char *path, mode_t mode)
{
	(void)path;
	(void)mode;
	errno = EACCES;
	return -1;
}

int rmdir(const char *path)
{
	(void)path;
	errno = ENOENT;
	return -1;
}

int rename(const char *from, const char *to)
{
	(void)from;
	(void)to;
	errno = ENOENT;
	return -1;
}

char *getcwd(char *buf, size_t size)
{
	if (!buf || size < 2) {
		errno = ERANGE;
		return NULL;
	}
	buf[0] = ':';
	buf[1] = 0;
	return buf;
}

DIR *opendir(const char *path)
{
	(void)path;
	errno = ENOENT;
	return NULL;
}

struct dirent *readdir(DIR *d)
{
	(void)d;
	return NULL;
}

int closedir(DIR *d)
{
	(void)d;
	return 0;
}

int mkstemp(char *tmpl)
{
	(void)tmpl;
	errno = EACCES;
	return -1;
}

/* ---- iconv ----------------------------------------------------------------------------------------------- */

enum { ENC_UTF8 = 1, ENC_ASCII, ENC_LATIN1, ENC_CP1252 };

struct conv {
	int from, to;
};

static const uint16_t cp1252_80[32] = {
	0x20AC, 0, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0, 0x017D, 0,
	0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0, 0x017E, 0x0178
};

static int enc_of(const char *name)
{
	char n[32];
	size_t i, j = 0;
	for (i = 0; name[i] && name[i] != '/' && j < sizeof n - 1; i++)
		if (name[i] != '-' && name[i] != '_')
			n[j++] = (char)toupper((unsigned char)name[i]);
	n[j] = 0;
	if (!strcmp(n, "UTF8"))
		return ENC_UTF8;
	if (!strcmp(n, "ASCII") || !strcmp(n, "USASCII") || !strcmp(n, "ANSIX3.41968"))
		return ENC_ASCII;
	if (!strcmp(n, "ISO88591") || !strcmp(n, "LATIN1") || !strcmp(n, "L1") || !strcmp(n, "ISOLATIN1"))
		return ENC_LATIN1;
	if (!strcmp(n, "WINDOWS1252") || !strcmp(n, "CP1252"))
		return ENC_CP1252;
	return 0;
}

iconv_t iconv_open(const char *to, const char *from)
{
	struct conv *c;
	int t = enc_of(to), f = enc_of(from);
	if (!t || !f) {
		errno = EINVAL;
		return (iconv_t)-1;
	}
	c = malloc(sizeof *c);
	if (!c) {
		errno = ENOMEM;
		return (iconv_t)-1;
	}
	c->from = f;
	c->to = t;
	return c;
}

int iconv_close(iconv_t cd)
{
	free(cd);
	return 0;
}

/* one character from *in: its code point and length; -1 if incomplete, -2 if invalid */
static long decode(int enc, const unsigned char *p, size_t n, size_t *len)
{
	if (enc != ENC_UTF8) {
		*len = 1;
		if (enc == ENC_ASCII && p[0] >= 0x80)
			return -2;
		if (enc == ENC_CP1252 && p[0] >= 0x80 && p[0] < 0xA0)
			return cp1252_80[p[0] - 0x80] ? cp1252_80[p[0] - 0x80] : -2;
		return p[0];
	}
	if (p[0] < 0x80) {
		*len = 1;
		return p[0];
	}
	{
		size_t need = p[0] >= 0xF0 ? 4 : p[0] >= 0xE0 ? 3 : p[0] >= 0xC0 ? 2 : 0;
		long v;
		if (!need || p[0] >= 0xF8)
			return -2;
		if (n < need)
			return -1;
		v = p[0] & (0x3F >> (need - 1));
		for (size_t i = 1; i < need; i++) {
			if ((p[i] & 0xC0) != 0x80)
				return -2;
			v = v << 6 | (p[i] & 0x3F);
		}
		*len = need;
		return v;
	}
}

/* a code point in enc into out: bytes written, 0 if it cannot be written there, -1 if no room */
static int encode(int enc, long v, unsigned char *out, size_t room)
{
	if (enc == ENC_UTF8) {
		int n = v < 0x80 ? 1 : v < 0x800 ? 2 : v < 0x10000 ? 3 : 4;
		if ((size_t)n > room)
			return -1;
		if (n == 1) {
			out[0] = (unsigned char)v;
		} else {
			for (int i = n - 1; i > 0; i--) {
				out[i] = (unsigned char)(0x80 | (v & 0x3F));
				v >>= 6;
			}
			out[0] = (unsigned char)((0xF00 >> n) | v);
		}
		return n;
	}
	if (!room)
		return -1;
	if (v < 0x80 || (enc == ENC_LATIN1 && v < 0x100) || (enc == ENC_CP1252 && v >= 0xA0 && v < 0x100)) {
		out[0] = (unsigned char)v;
		return 1;
	}
	if (enc == ENC_CP1252)
		for (int i = 0; i < 32; i++)
			if (cp1252_80[i] == v) {
				out[0] = (unsigned char)(0x80 + i);
				return 1;
			}
	return 0;
}

size_t iconv(iconv_t cd, char **in, size_t *inleft, char **out, size_t *outleft)
{
	struct conv *c = cd;
	size_t done = 0;
	if (!in || !*in)
		return 0;                       /* reset the state: there is none */
	while (*inleft) {
		size_t len;
		long v = decode(c->from, (const unsigned char *)*in, *inleft, &len);
		int w;
		if (v == -1) {
			errno = EINVAL;
			return (size_t)-1;
		}
		if (v == -2) {
			errno = EILSEQ;
			return (size_t)-1;
		}
		w = encode(c->to, v, (unsigned char *)*out, *outleft);
		if (w < 0) {
			errno = E2BIG;
			return (size_t)-1;
		}
		if (w == 0) {
			errno = EILSEQ;
			return (size_t)-1;
		}
		*in += len;
		*inleft -= len;
		*out += w;
		*outleft -= (size_t)w;
		done++;
	}
	(void)done;
	return 0;
}

/* asctime/ctime: "Sun Sep 16 01:03:52 1973\n" (the history and cookie windows NetSurf has are not used here) */
char *asctime(const struct tm *tm)
{
	static char buf[32];
	strftime(buf, sizeof buf, "%a %b %e %H:%M:%S %Y\n", tm);
	return buf;
}

char *ctime(const time_t *t)
{
	return asctime(localtime(t));
}

/* what libnsutils and talloc name but the browser never needs: no files, nothing to run at exit */
ssize_t pread(int fd, void *buf, size_t n, off_t at)
{
	errno = ENOSYS;
	return -1;
}

ssize_t pwrite(int fd, const void *buf, size_t n, off_t at)
{
	errno = ENOSYS;
	return -1;
}

int atexit(void (*fn)(void))
{
	return 0;
}

/* the 68k has no ceil instruction: GCC's built-in becomes a call (the ARM's is FRINTP) */
#undef ceilf
float ceilf(float x)
{
	float t = (float)(long)x;
	return t < x ? t + 1.0f : t;
}
