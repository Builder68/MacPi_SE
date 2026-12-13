/* qlibc.c - the little C library under Quake's ARM image: strings, printf and scanf, FILE over the Mac's File
 * Manager (each read or write is an ask, answered by the Mac front end through the mailbox), rand, malloc for the
 * command line. GPL-2.0-or-later, as Quake (mac/quake/README.md). */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include "qarm.h"

#undef memcpy
#undef memset
#undef memcmp
#undef strlen
#undef strcmp
#undef strcpy
#undef abs

int errno;

/* ---- strings ---- */

void *memchr(const void *s, int c, size_t n)
{
	const unsigned char *p = s;
	for (; n; n--, p++)
		if (*p == (unsigned char)c)
			return (void *)p;
	return NULL;
}

size_t strlen(const char *s)
{
	const char *p = s;
	while (*p)
		p++;
	return (size_t)(p - s);
}

char *strcpy(char *d, const char *s)
{
	char *r = d;
	while ((*d++ = *s++))
		;
	return r;
}

char *strncpy(char *d, const char *s, size_t n)
{
	char *r = d;
	for (; n && *s; n--)
		*d++ = *s++;
	for (; n; n--)
		*d++ = 0;
	return r;
}

char *strcat(char *d, const char *s)
{
	strcpy(d + strlen(d), s);
	return d;
}

char *strncat(char *d, const char *s, size_t n)
{
	char *e = d + strlen(d);
	for (; n && *s; n--)
		*e++ = *s++;
	*e = 0;
	return d;
}

int strcmp(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++) {
		if (*a != *b)
			return (unsigned char)*a - (unsigned char)*b;
		if (!*a)
			break;
	}
	return 0;
}

int strncasecmp(const char *a, const char *b, size_t n)
{
	for (; n; n--, a++, b++) {
		int x = tolower((unsigned char)*a), y = tolower((unsigned char)*b);
		if (x != y)
			return x - y;
		if (!x)
			break;
	}
	return 0;
}

int strcasecmp(const char *a, const char *b)
{
	return strncasecmp(a, b, (size_t)-1);
}

char *strchr(const char *s, int c)
{
	for (;; s++) {
		if (*s == (char)c)
			return (char *)s;
		if (!*s)
			return NULL;
	}
}

char *strrchr(const char *s, int c)
{
	const char *r = NULL;
	for (;; s++) {
		if (*s == (char)c)
			r = s;
		if (!*s)
			return (char *)r;
	}
}

char *strstr(const char *h, const char *n)
{
	size_t k = strlen(n);
	for (; *h; h++)
		if (!strncmp(h, n, k))
			return (char *)h;
	return k ? NULL : (char *)h;
}

char *strerror(int e)
{
	return e == ENOENT ? "no such file" : "input/output error";
}

/* ---- numbers ---- */

static unsigned long rseed = 1;

int rand(void)
{
	rseed = rseed * 6364136223846793005UL + 1442695040888963407UL;
	return (int)((rseed >> 33) & RAND_MAX);
}

void srand(unsigned s)
{
	rseed = s;
}

long strtol(const char *s, char **end, int base)
{
	long v = 0;
	int neg = 0, d;
	while (isspace((unsigned char)*s))
		s++;
	if (*s == '-' || *s == '+')
		neg = *s++ == '-';
	if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
		s += 2, base = 16;
	else if (base == 0)
		base = s[0] == '0' ? 8 : 10;
	for (;; s++) {
		if (isdigit((unsigned char)*s))
			d = *s - '0';
		else if ((unsigned)(tolower((unsigned char)*s) - 'a') < 26u)
			d = tolower((unsigned char)*s) - 'a' + 10;
		else
			break;
		if (d >= base)
			break;
		v = v * base + d;
	}
	if (end)
		*end = (char *)s;
	return neg ? -v : v;
}

int atoi(const char *s)
{
	return (int)strtol(s, NULL, 10);
}

double strtod(const char *s, char **end)
{
	double v = 0, scale = 1;
	int neg = 0, any = 0, e = 0, eneg = 0;
	const char *s0 = s;
	while (isspace((unsigned char)*s))
		s++;
	if (*s == '-' || *s == '+')
		neg = *s++ == '-';
	for (; isdigit((unsigned char)*s); s++, any = 1)
		v = v * 10 + (*s - '0');
	if (*s == '.')
		for (s++; isdigit((unsigned char)*s); s++, any = 1)
			v += (*s - '0') * (scale *= 0.1);
	if (any && (*s == 'e' || *s == 'E')) {
		const char *t = s + 1;
		if (*t == '-' || *t == '+')
			eneg = *t++ == '-';
		if (isdigit((unsigned char)*t)) {
			for (; isdigit((unsigned char)*t); t++)
				if (e < 400)
					e = e * 10 + (*t - '0');
			s = t;
			while (e--)
				v = eneg ? v / 10 : v * 10;
		}
	}
	if (end)
		*end = (char *)(any ? s : s0);
	return neg ? -v : v;
}

double atof(const char *s)
{
	return strtod(s, NULL);
}

int abs(int v)
{
	return v < 0 ? -v : v;
}

/* the command line's copies (host.c); never freed */
static unsigned char pool[16384] __attribute__((aligned(16)));
static size_t pool_used;

void *malloc(size_t n)
{
	void *p;
	n = (n + 15) & ~(size_t)15;
	if (n > sizeof pool - pool_used)
		return NULL;
	p = pool + pool_used;
	pool_used += n;
	return p;
}

void free(void *p)
{
	(void)p;
}

void exit(int code)
{
	q_stop(code ? QR_ERROR : QR_QUIT, "exit");
}

/* ---- printf ---- */

struct out { char *p; size_t room, n; };

static void put(struct out *o, char c)
{
	if (o->n + 1 < o->room)
		o->p[o->n] = c;
	o->n++;
}

static void puts_pad(struct out *o, const char *s, int len, int width, int left, char padc)
{
	int pad = width > len ? width - len : 0;
	if (!left && padc == '0' && (*s == '-' || *s == '+' || *s == ' ') && len) {
		put(o, *s++);
		len--;
	}
	if (!left)
		while (pad--)
			put(o, padc);
	while (len--)
		put(o, *s++);
	if (left)
		while (pad-- > 0)
			put(o, ' ');
}

static int utoa(char *b, unsigned long v, int base, int upper)
{
	char t[24];
	int n = 0, k = 0;
	const char *dig = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	do {
		t[n++] = dig[v % (unsigned)base];
		v /= (unsigned)base;
	} while (v);
	while (n)
		b[k++] = t[--n];
	return k;
}

static const double pow10tab[] = { 1, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11, 1e12, 1e13, 1e14,
	1e15, 1e16, 1e17 };

/* v >= 0 in fixed point with prec digits (prec <= 17); the integer part up to 2^64 */
static int ftoa_fixed(char *b, double v, int prec)
{
	unsigned long ip, fp;
	double f;
	int k;
	if (v >= 1.8e19) {             /* far beyond anything Quake prints */
		strcpy(b, "1e+19");
		return 5;
	}
	ip = (unsigned long)v;
	f = (v - (double)ip) * pow10tab[prec] + 0.5;
	fp = (unsigned long)f;
	if (prec && fp >= (unsigned long)pow10tab[prec])
		fp -= (unsigned long)pow10tab[prec], ip++;
	else if (!prec && v - (double)ip >= 0.5)
		ip++;
	k = utoa(b, ip, 10, 0);
	if (prec) {
		int i;
		b[k++] = '.';
		for (i = prec - 1; i >= 0; i--) {
			b[k + i] = (char)('0' + fp % 10);
			fp /= 10;
		}
		k += prec;
	}
	return k;
}

static int ftoa_exp(char *b, double v, int prec, int upper)
{
	int e = 0, k;
	if (v != 0) {
		while (v >= 10) v /= 10, e++;
		while (v < 1) v *= 10, e--;
	}
	k = ftoa_fixed(b, v, prec);
	if (b[0] == '1' && b[1] == '0') {     /* 9.99 rounded up to 10.0 */
		k = ftoa_fixed(b, v / 10, prec);
		e++;
	}
	b[k++] = upper ? 'E' : 'e';
	b[k++] = e < 0 ? '-' : '+';
	if (e < 0) e = -e;
	if (e < 10) b[k++] = '0';
	k += utoa(b + k, (unsigned long)e, 10, 0);
	return k;
}

int vsnprintf(char *s, size_t n, const char *fmt, va_list ap)
{
	struct out o = { s, n, 0 };
	char b[64];
	for (; *fmt; fmt++) {
		int left = 0, plus = 0, space = 0, alt = 0, width = 0, prec = -1, lng = 0, len;
		char padc = ' ', c;
		if (*fmt != '%') {
			put(&o, *fmt);
			continue;
		}
		for (;;) {
			c = *++fmt;
			if (c == '-') left = 1;
			else if (c == '0') padc = '0';
			else if (c == '+') plus = 1;
			else if (c == ' ') space = 1;
			else if (c == '#') alt = 1;
			else break;
		}
		if (*fmt == '*') { width = va_arg(ap, int); fmt++; if (width < 0) left = 1, width = -width; }
		else while (isdigit((unsigned char)*fmt)) width = width * 10 + (*fmt++ - '0');
		if (*fmt == '.') {
			prec = 0;
			fmt++;
			if (*fmt == '*') { prec = va_arg(ap, int); fmt++; }
			else while (isdigit((unsigned char)*fmt)) prec = prec * 10 + (*fmt++ - '0');
		}
		while (*fmt == 'l' || *fmt == 'h' || *fmt == 'z')
			lng |= *fmt++ != 'h';
		if (left)
			padc = ' ';
		switch (c = *fmt) {
		case 'd': case 'i': {
			long v = lng ? va_arg(ap, long) : va_arg(ap, int);
			len = 0;
			if (v < 0) b[len++] = '-';
			else if (plus) b[len++] = '+';
			else if (space) b[len++] = ' ';
			len += utoa(b + len, v < 0 ? -(unsigned long)v : (unsigned long)v, 10, 0);
			puts_pad(&o, b, len, width, left, padc);
			break;
		}
		case 'u': case 'x': case 'X': case 'o': {
			unsigned long v = lng ? va_arg(ap, unsigned long) : va_arg(ap, unsigned);
			len = utoa(b, v, c == 'u' ? 10 : c == 'o' ? 8 : 16, c == 'X');
			puts_pad(&o, b, len, width, left, padc);
			break;
		}
		case 'p': {
			b[0] = '0'; b[1] = 'x';
			len = 2 + utoa(b + 2, (unsigned long)va_arg(ap, void *), 16, 0);
			puts_pad(&o, b, len, width, left, ' ');
			break;
		}
		case 'c':
			b[0] = (char)va_arg(ap, int);
			puts_pad(&o, b, 1, width, left, ' ');
			break;
		case 's': {
			const char *t = va_arg(ap, const char *);
			if (!t) t = "(null)";
			len = (int)strlen(t);
			if (prec >= 0 && len > prec) len = prec;
			puts_pad(&o, t, len, width, left, ' ');
			break;
		}
		case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': {
			double v = va_arg(ap, double);
			int neg = v < 0 || (v == 0 && 1 / v < 0);
			len = 0;
			if (neg) b[len++] = '-', v = -v;
			else if (plus) b[len++] = '+';
			else if (space) b[len++] = ' ';
			if (prec < 0) prec = 6;
			if (prec > 17) prec = 17;
			if (v != v) { strcpy(b + len, "nan"); len += 3; }
			else if (__builtin_isinf(v)) { strcpy(b + len, "inf"); len += 3; }
			else if (c == 'f' || c == 'F') len += ftoa_fixed(b + len, v, prec);
			else if (c == 'e' || c == 'E') len += ftoa_exp(b + len, v, prec, c == 'E');
			else {
				/* %g: fixed when the exponent is between -5 and prec, without trailing zeros */
				int e = 0, k;
				double t = v;
				if (prec == 0) prec = 1;
				if (t != 0) {
					while (t >= 10) t /= 10, e++;
					while (t < 1) t *= 10, e--;
				}
				if (e < -4 || e >= prec) {
					k = ftoa_exp(b + len, v, prec - 1, c == 'G');
				} else {
					k = ftoa_fixed(b + len, v, prec - 1 - e);
					if (!alt && memchr(b + len, '.', (size_t)k)) {
						while (b[len + k - 1] == '0') k--;
						if (b[len + k - 1] == '.') k--;
					}
				}
				len += k;
			}
			puts_pad(&o, b, len, width, left, padc);
			break;
		}
		case '%':
			put(&o, '%');
			break;
		default:
			if (!c) fmt--;
			break;
		}
		(void)alt;
	}
	if (n)
		s[o.n < n ? o.n : n - 1] = 0;
	return (int)o.n;
}

int vsprintf(char *s, const char *fmt, va_list ap)
{
	return vsnprintf(s, (size_t)1 << 30, fmt, ap);
}

int sprintf(char *s, const char *fmt, ...)
{
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vsnprintf(s, (size_t)1 << 30, fmt, ap);
	va_end(ap);
	return r;
}

int snprintf(char *s, size_t n, const char *fmt, ...)
{
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vsnprintf(s, n, fmt, ap);
	va_end(ap);
	return r;
}

int vprintf(const char *fmt, va_list ap)
{
	char b[1024];
	int r = vsnprintf(b, sizeof b, fmt, ap);
	q_log_text(b);
	return r;
}

int printf(const char *fmt, ...)
{
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vprintf(fmt, ap);
	va_end(ap);
	return r;
}

/* ---- FILE: a buffer of the file's bytes, read and written through the Mac ---- */

#define QF_BUF  8192
#define QF_MAX  12
struct qfile {
	unsigned ref;
	int used, writing, eof, dirty;
	long pos, len;
	long bstart, blen;              /* the buffer holds the file's bytes bstart .. bstart+blen */
	unsigned char buf[QF_BUF];
};
static struct qfile files[QF_MAX];

/* a Quake path ("./id1/pak0.pak", "id1/config.cfg") as a Mac partial path (":id1:pak0.pak") into the mailbox */
static int mac_path(const char *path)
{
	char *d = q_box->path;
	int n = 0;
	while (path[0] == '.' && path[1] == '/')
		path += 2;
	d[n++] = ':';
	for (; *path && n < 254; path++) {
		if (*path == '/') {
			if (d[n - 1] != ':')
				d[n++] = ':';
		} else if (*path == ':') {
			d[n++] = '-';
		} else {
			d[n++] = *path;
		}
	}
	d[n] = 0;
	return *path ? -1 : 0;
}

static long mac_read(struct qfile *f, long pos, void *dst, long n)
{
	long done = 0;
	while (done < n) {
		long want = n - done > QBOX_DATA ? QBOX_DATA : n - done;
		unsigned got = q_ask(QA_READ, f->ref, (unsigned)(pos + done), (unsigned)want);
		if (got == 0xffffffffu || got == 0)
			break;
		if (got > (unsigned)want)
			got = (unsigned)want;
		memcpy((char *)dst + done, q_box->data, got);
		done += got;
		if ((long)got < want)
			break;
	}
	return done;
}

static long mac_write(struct qfile *f, long pos, const void *src, long n)
{
	long done = 0;
	while (done < n) {
		long want = n - done > QBOX_DATA ? QBOX_DATA : n - done;
		unsigned put;
		memcpy(q_box->data, (const char *)src + done, (size_t)want);
		put = q_ask(QA_WRITE, f->ref, (unsigned)(pos + done), (unsigned)want);
		if (put == 0xffffffffu || put == 0)
			break;
		done += put;
		if ((long)put < want)
			break;
	}
	if (pos + done > f->len)
		f->len = pos + done;
	return done;
}

static int flush_buf(struct qfile *f)
{
	int ok = 1;
	if (f->dirty && f->blen)
		ok = mac_write(f, f->bstart, f->buf, f->blen) == f->blen;
	if (f->dirty)
		f->blen = 0;
	f->dirty = 0;
	return ok ? 0 : EOF;
}

FILE *fopen(const char *path, const char *mode)
{
	struct qfile *f = NULL;
	unsigned ref, how;
	int i;
	for (i = 0; i < QF_MAX; i++)
		if (!files[i].used) {
			f = &files[i];
			break;
		}
	if (!f || mac_path(path)) {
		errno = EIO;
		return NULL;
	}
	how = mode[0] == 'w' ? QO_WRITE : mode[0] == 'a' ? QO_APPEND : QO_READ;
	ref = q_ask(QA_OPEN, how, 0, 0);
	if (ref == 0xffffffffu || ref == 0) {
		errno = ENOENT;
		return NULL;
	}
	memset(f, 0, offsetof(struct qfile, buf));
	f->used = 1;
	f->ref = ref;
	f->len = (long)q_box->value;
	f->writing = how != QO_READ;
	f->pos = how == QO_APPEND ? f->len : 0;
	return f;
}

int fclose(FILE *f)
{
	int r;
	if (!f || !f->used)
		return EOF;
	r = flush_buf(f);
	q_ask(QA_CLOSE, f->ref, 0, 0);
	f->used = 0;
	return r;
}

int fflush(FILE *f)
{
	return f ? flush_buf(f) : 0;
}

size_t fread(void *p, size_t size, size_t n, FILE *f)
{
	long want = (long)(size * n), done = 0;
	if (!size || !n)
		return 0;
	if (f->dirty)
		flush_buf(f);
	while (done < want) {
		long left = want - done;
		if (f->pos >= f->bstart && f->pos < f->bstart + f->blen) {
			long k = f->bstart + f->blen - f->pos;
			if (k > left) k = left;
			memcpy((char *)p + done, f->buf + (f->pos - f->bstart), (size_t)k);
			done += k;
			f->pos += k;
			continue;
		}
		if (f->pos >= f->len) {
			f->eof = 1;
			break;
		}
		if (left >= QF_BUF) {           /* big reads go straight through */
			long got = mac_read(f, f->pos, (char *)p + done, left);
			done += got;
			f->pos += got;
			if (got < left)
				f->eof = 1;
			break;
		}
		f->bstart = f->pos;
		f->blen = mac_read(f, f->pos, f->buf, QF_BUF);
		if (!f->blen) {
			f->eof = 1;
			break;
		}
	}
	return (size_t)done / size;
}

size_t fwrite(const void *p, size_t size, size_t n, FILE *f)
{
	long want = (long)(size * n), done = 0;
	if (!want)
		return 0;
	if (!f->dirty)
		f->blen = 0;
	while (done < want) {
		long k;
		if (!f->dirty || f->pos != f->bstart + f->blen || f->blen == QF_BUF) {
			if (flush_buf(f))
				break;
			f->bstart = f->pos;
			f->blen = 0;
			f->dirty = 1;
		}
		k = QF_BUF - f->blen;
		if (k > want - done) k = want - done;
		memcpy(f->buf + f->blen, (const char *)p + done, (size_t)k);
		f->blen += k;
		f->pos += k;
		done += k;
	}
	if (f->pos > f->len)
		f->len = f->pos;
	return (size_t)done / size;
}

int fseek(FILE *f, long off, int whence)
{
	long to = whence == SEEK_SET ? off : whence == SEEK_CUR ? f->pos + off : f->len + off;
	if (to < 0)
		return -1;
	if (f->dirty && to != f->bstart + f->blen)
		flush_buf(f);
	f->pos = to;
	f->eof = 0;
	return 0;
}

long ftell(FILE *f)
{
	return f->pos;
}

int feof(FILE *f)
{
	return f->eof;
}

int fgetc(FILE *f)
{
	unsigned char c;
	return fread(&c, 1, 1, f) == 1 ? c : EOF;
}

int fprintf(FILE *f, const char *fmt, ...)
{
	char b[2048];
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vsnprintf(b, sizeof b, fmt, ap);
	va_end(ap);
	if (r > (int)sizeof b - 1)
		r = (int)sizeof b - 1;
	return (int)fwrite(b, 1, (size_t)r, f);
}

/* ---- scanf: %d %i %u %x %f %s (with a width), %c, white space, and other characters to match ---- */

struct in { FILE *f; const char *s; };

static int in_get(struct in *i)
{
	if (i->f)
		return fgetc(i->f);
	return *i->s ? (unsigned char)*i->s++ : EOF;
}

static void in_unget(struct in *i, int c)
{
	if (c == EOF)
		return;
	if (i->f) {
		if (i->f->pos > 0) i->f->pos--;     /* the byte is still in the buffer */
		i->f->eof = 0;
	} else {
		i->s--;
	}
}

static int vscan(struct in *in, const char *fmt, va_list ap)
{
	int got = 0, c;
	for (; *fmt; fmt++) {
		int width = 0;
		char t[128];
		int n = 0;
		if (isspace((unsigned char)*fmt)) {
			while ((c = in_get(in)) != EOF && isspace(c))
				;
			in_unget(in, c);
			continue;
		}
		if (*fmt != '%') {
			c = in_get(in);
			if (c != (unsigned char)*fmt) {
				in_unget(in, c);
				break;
			}
			continue;
		}
		fmt++;
		while (isdigit((unsigned char)*fmt))
			width = width * 10 + (*fmt++ - '0');
		while (*fmt == 'l' || *fmt == 'h')
			fmt++;
		if (*fmt == 'c') {
			c = in_get(in);
			if (c == EOF) break;
			*va_arg(ap, char *) = (char)c;
			got++;
			continue;
		}
		while ((c = in_get(in)) != EOF && isspace(c))
			;
		if (c == EOF)
			return got ? got : EOF;
		if (!width || width > (int)sizeof t - 1)
			width = *fmt == 's' ? 0x7fffffff : (int)sizeof t - 1;
		if (*fmt == 's') {
			char *d = va_arg(ap, char *);
			for (; c != EOF && !isspace(c) && n < width; n++, c = in_get(in))
				*d++ = (char)c;
			*d = 0;
			in_unget(in, c);
			got++;
			continue;
		}
		for (; c != EOF && !isspace(c) && n < width; n++, c = in_get(in)) {
			if (!(isdigit(c) || c == '-' || c == '+' || c == '.' || c == 'e' || c == 'E' || c == 'x' || c == 'X'
			      || ((unsigned)(tolower(c) - 'a') < 6u && *fmt != 'f')))
				break;
			t[n] = (char)c;
		}
		in_unget(in, c);
		t[n] = 0;
		if (!n)
			break;
		switch (*fmt) {
		case 'd': *va_arg(ap, int *) = (int)strtol(t, NULL, 10); break;
		case 'i': *va_arg(ap, int *) = (int)strtol(t, NULL, 0); break;
		case 'u': *va_arg(ap, unsigned *) = (unsigned)strtol(t, NULL, 10); break;
		case 'x': *va_arg(ap, unsigned *) = (unsigned)strtol(t, NULL, 16); break;
		case 'f': case 'e': case 'g': *va_arg(ap, float *) = (float)strtod(t, NULL); break;
		default: return got;
		}
		got++;
	}
	return got;
}

int fscanf(FILE *f, const char *fmt, ...)
{
	struct in i = { f, NULL };
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vscan(&i, fmt, ap);
	va_end(ap);
	return r;
}

int sscanf(const char *s, const char *fmt, ...)
{
	struct in i = { NULL, s };
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vscan(&i, fmt, ap);
	va_end(ap);
	return r;
}

/* ---- console.c's -condebug log (open/write/close of one file) ---- */

static FILE *logf;

int open(const char *path, int flags, ...)
{
	if (logf)
		return -1;
	logf = fopen(path, flags & O_APPEND ? "a" : "w");
	return logf ? 3 : -1;
}

long write(int fd, const void *p, size_t n)
{
	return fd == 3 && logf ? (long)fwrite(p, 1, n, logf) : -1;
}

int close(int fd)
{
	if (fd != 3 || !logf)
		return -1;
	fclose(logf);
	logf = NULL;
	return 0;
}

/* console.c empties its log with unlink: opened for writing and closed */
int unlink(const char *path)
{
	FILE *f = fopen(path, "w");
	if (!f)
		return -1;
	fclose(f);
	return 0;
}
