/* a68libc.c - the SDK's C library for ARM code (sdk/native/README.md "The C library"). MPL-2.0.
 * Strings, numbers, printf and scanf with floating point, malloc, qsort, and FILE over the Mac's File Manager:
 * file reads and writes and new memory are asks (a68ask.h), answered by the Mac half (a68serve.h, which
 * mkdual.py --libc puts in). printf, stdout and stderr go to the Pi's log a line at a time. Built -ffreestanding;
 * the generated dispatcher calls a68libc_enter() at each call. Grown from Aurora68 Quake's own (mac/quake/arm). */
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <a68libc.h>
#include "a68ask.h"

#undef memcpy
#undef memset
#undef memcmp
#undef strlen
#undef strcmp
#undef strcpy
#undef abs
#undef labs
#undef getc
#undef putc
#undef putchar

int errno;

static const A68Env *env;

void a68libc_enter(const A68Env *e)
{
	env = e;
}

const A68Env *a68_env(void)
{
	return env;
}

static uint32_t ask(uint32_t code, uint32_t a0, uint32_t a1, uint32_t a2)
{
	return env ? a68_ask(env, code, a0, a1, a2, 0, 0) : 0xffffffffu;
}

clock_t clock(void)
{
	return env ? (clock_t)env->micros() : 0;
}

/* ---- the Pi's log: a line at a time, as "[NATIVE] text" ---- */

static char lbuf[160];
static int llen;

static void log_char(char c)
{
	if (c == '\n' || c == '\r' || llen == (int)sizeof lbuf - 1) {
		lbuf[llen] = 0;
		if (llen && env)
			env->log("%s\n", lbuf);
		llen = 0;
		if (c == '\n' || c == '\r')
			return;
	}
	if ((unsigned char)c >= ' ' || c == '\t')
		lbuf[llen++] = c;
}

static void log_text(const char *s, size_t n)
{
	while (n--)
		log_char(*s++);
}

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
	switch (e) {
	case 0: return "no error";
	case ENOENT: return "no such file";
	case EBADF: return "bad file";
	case ENOMEM: return "out of memory";
	case EACCES: return "not allowed";
	case EINVAL: return "invalid argument";
	case EMFILE: return "too many open files";
	case EDOM: return "argument out of range";
	case ERANGE: return "result out of range";
	}
	return "input/output error";
}

size_t strspn(const char *s, const char *set)
{
	size_t n = 0;
	while (s[n] && strchr(set, s[n]))
		n++;
	return n;
}

size_t strcspn(const char *s, const char *set)
{
	size_t n = 0;
	while (s[n] && !strchr(set, s[n]))
		n++;
	return n;
}

char *strpbrk(const char *s, const char *set)
{
	s += strcspn(s, set);
	return *s ? (char *)s : NULL;
}

char *strtok(char *s, const char *sep)
{
	static char *next;
	char *t;
	if (!s)
		s = next;
	if (!s)
		return NULL;
	s += strspn(s, sep);
	if (!*s) {
		next = NULL;
		return NULL;
	}
	t = s + strcspn(s, sep);
	if (*t)
		*t++ = 0;
	else
		t = NULL;
	next = t;
	return s;
}

char *strdup(const char *s)
{
	size_t n = strlen(s) + 1;
	char *d = malloc(n);
	if (d)
		memcpy(d, s, n);
	return d;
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
unsigned long strtoul(const char *s, char **end, int base)
{
	return (unsigned long)strtol(s, end, base);
}

long atol(const char *s)
{
	return strtol(s, NULL, 10);
}

int abs(int v)
{
	return v < 0 ? -v : v;
}

long labs(long v)
{
	return v < 0 ? -v : v;
}

/* ---- sorting ---- */

static void swap_bytes(char *a, char *b, size_t n)
{
	while (n--) {
		char t = *a;
		*a++ = *b;
		*b++ = t;
	}
}

/* a shell sort: no recursion, no extra memory, fine up to tens of thousands of elements */
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *))
{
	char *b = base;
	size_t gap, i, j;
	for (gap = n / 2; gap; gap = gap == 2 ? 1 : gap * 5 / 11)
		for (i = gap; i < n; i++)
			for (j = i; j >= gap && cmp(b + (j - gap) * size, b + j * size) > 0; j -= gap)
				swap_bytes(b + (j - gap) * size, b + j * size, size);
}

void *bsearch(const void *key, const void *base, size_t n, size_t size, int (*cmp)(const void *, const void *))
{
	const char *b = base;
	while (n) {
		const char *m = b + (n / 2) * size;
		int c = cmp(key, m);
		if (!c)
			return (void *)m;
		if (c > 0) {
			b = m + size;
			n -= n / 2 + 1;
		} else {
			n /= 2;
		}
	}
	return NULL;
}

/* ---- memory: blocks asked of the Mac's Memory Manager (freed with the ARM half), carved up here; a 64 KB pool
   of the image's own first, and the only memory when the Mac cannot be asked ---- */

struct hblk {
	size_t size;                    /* with this header */
	struct hblk *next;              /* the next free block, by address */
};
#define HDR sizeof(struct hblk)
#define CHUNK (256u * 1024)
static unsigned char pool[65536] __attribute__((aligned(16)));
static int pool_given;
static struct hblk *freel;

static void add_free(struct hblk *b)
{
	struct hblk **pp = &freel, *prev = NULL;
	while (*pp && *pp < b) {
		prev = *pp;
		pp = &(*pp)->next;
	}
	b->next = *pp;
	*pp = b;
	if (b->next && (char *)b + b->size == (char *)b->next) {
		b->size += b->next->size;
		b->next = b->next->next;
	}
	if (prev && (char *)prev + prev->size == (char *)b) {
		prev->size += b->size;
		prev->next = b->next;
	}
}

static int grow(size_t need)
{
	size_t want = need + 16 > CHUNK ? need + 16 : CHUNK;
	uint32_t a;
	uintptr_t p;
	if (!pool_given) {
		pool_given = 1;
		((struct hblk *)pool)->size = sizeof pool;
		add_free((struct hblk *)pool);
		if (need <= sizeof pool)
			return 1;
	}
	if (want > 0xfffffff0u)
		return 0;
	a = ask(A68ASK_MEMORY, (uint32_t)want, 0, 0);
	if ((a == 0xffffffffu || !a) && want > need + 16) {
		want = need + 16;
		a = ask(A68ASK_MEMORY, (uint32_t)want, 0, 0);
	}
	if (a == 0xffffffffu || !a || !(p = (uintptr_t)a68_mac(env, a, (uint32_t)want)))
		return 0;
	want -= (16 - (p & 15)) & 15;
	p = (p + 15) & ~(uintptr_t)15;
	((struct hblk *)p)->size = want & ~(size_t)15;
	add_free((struct hblk *)p);
	return 1;
}

void *malloc(size_t n)
{
	struct hblk **pp, *b;
	int tries;
	if (n > 0x7ffffff0u)
		goto none;
	n = ((n + 15) & ~(size_t)15) + HDR;
	for (tries = 0; tries < 2; tries++) {
		for (pp = &freel; (b = *pp); pp = &b->next) {
			if (b->size < n)
				continue;
			if (b->size - n >= HDR + 16) {
				struct hblk *rest = (struct hblk *)((char *)b + n);
				rest->size = b->size - n;
				rest->next = b->next;
				*pp = rest;
				b->size = n;
			} else {
				*pp = b->next;
			}
			return b + 1;
		}
		if (!grow(n))
			break;
	}
none:
	errno = ENOMEM;
	return NULL;
}

void free(void *p)
{
	if (p)
		add_free((struct hblk *)p - 1);
}

void *calloc(size_t n, size_t size)
{
	void *p;
	if (size && n > (size_t)0x7ffffff0u / size) {
		errno = ENOMEM;
		return NULL;
	}
	p = malloc(n * size);
	if (p)
		memset(p, 0, n * size);
	return p;
}

void *realloc(void *p, size_t n)
{
	struct hblk *b;
	void *q;
	if (!p)
		return malloc(n);
	if (!n) {
		free(p);
		return NULL;
	}
	b = (struct hblk *)p - 1;
	if (b->size - HDR >= n)
		return p;
	q = malloc(n);
	if (q) {
		memcpy(q, p, b->size - HDR);
		free(p);
	}
	return q;
}

/* exit and abort end the call as a crash would (a68nErrFault on the Mac), with a line in the Pi's log */
void exit(int code)
{
	if (llen)
		log_char('\n');
	if (env)
		env->log("[NATIVE] exit(%d): the call ends here\n", code);
	__builtin_trap();
}

void abort(void)
{
	if (env)
		env->log("[NATIVE] abort(): the call ends here\n");
	__builtin_trap();
}

void a68_assert_failed(const char *what, const char *file, int line)
{
	if (env)
		env->log("[NATIVE] %s:%d: assert(%s) failed\n", file, line, what);
	__builtin_trap();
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
	return vfprintf(stdout, fmt, ap);
}

int printf(const char *fmt, ...)
{
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vfprintf(stdout, fmt, ap);
	va_end(ap);
	return r;
}

/* ---- FILE: a buffer of the file's bytes, read and written through the Mac ---- */

#define FBUF  4096
#define FMAX  16
struct a68file {
	uint32_t ref;
	int used, console, reading, writing, text, eof, err, dirty;
	long pos, len;
	long bstart, blen;              /* the buffer holds the file's bytes bstart .. bstart+blen */
	int back;                       /* ungetc's byte, or EOF */
	unsigned char *buf;
};
static struct a68file files[FMAX];
static struct a68file con[3] = {
	{ .used = 1, .console = 2, .reading = 1, .back = EOF },        /* stdin: always at its end */
	{ .used = 1, .console = 1, .writing = 1, .back = EOF },        /* stdout and stderr: the Pi's log */
	{ .used = 1, .console = 1, .writing = 1, .back = EOF },
};
FILE *const stdin = &con[0], *const stdout = &con[1], *const stderr = &con[2];
static struct A68AskBox *box;
static uint32_t box_data;

static struct A68AskBox *get_box(void)
{
	uint32_t a;
	if (box)
		return box;
	a = ask(A68ASK_BOX, 0, 0, 0);
	if (a && a != 0xffffffffu && (box = a68_mac(env, a, 264)) != NULL) {
		box_data = box->size < A68BOX_DATA ? box->size : (uint32_t)A68BOX_DATA;
		if (!box_data || !a68_mac(env, a, 264 + box_data))
			box = NULL;
	}
	return box;
}

/* a path as the Mac's: "data/x.txt", "./x" and "../x" from the program's folder; a Mac path ("Disk:x", ":x") as it is */
static int mac_path(const char *path)
{
	char *d;
	int n = 0;
	if (!get_box())
		return -1;
	d = box->path;
	if (!strchr(path, '/') && (strchr(path, ':') || !*path)) {
		if (strlen(path) > 254)
			return -1;
		strcpy(d, path);
		return 0;
	}
	if (*path == '/') {             /* "/Disk/Folder/x": a full path */
		path++;
	} else {
		d[n++] = ':';
	}
	while (*path && n < 254) {
		const char *e = strchr(path, '/');
		size_t k = e ? (size_t)(e - path) : strlen(path);
		if (k == 0 || (k == 1 && path[0] == '.')) {
			/* "", ".": nothing */
		} else if (k == 2 && path[0] == '.' && path[1] == '.') {
			d[n++] = ':';           /* "::" is the parent */
		} else {
			if (n && d[n - 1] != ':')
				d[n++] = ':';
			for (; k && n < 254; k--, path++)
				d[n++] = *path == ':' ? '-' : *path;
			k = 0;
		}
		path += k;
		if (*path == '/')
			path++;
	}
	d[n] = 0;
	return *path ? -1 : 0;
}

/* text files: the Mac ends lines with CR, C with LF; one for the other, as Mac compilers do */
static void swap_eol(unsigned char *p, long n)
{
	for (; n > 0; n--, p++)
		if (*p == '\r') *p = '\n';
		else if (*p == '\n') *p = '\r';
}

static long mac_read(struct a68file *f, long pos, void *dst, long n)
{
	long done = 0;
	while (done < n) {
		long want = n - done > (long)box_data ? (long)box_data : n - done;
		uint32_t got = ask(A68ASK_READ, f->ref, (uint32_t)(pos + done), (uint32_t)want);
		if (got == 0xffffffffu || got == 0)
			break;
		if (got > (uint32_t)want)
			got = (uint32_t)want;
		memcpy((char *)dst + done, box->data, got);
		if (f->text)
			swap_eol((unsigned char *)dst + done, got);
		done += got;
		if ((long)got < want)
			break;
	}
	return done;
}

static long mac_write(struct a68file *f, long pos, const void *src, long n)
{
	long done = 0;
	while (done < n) {
		long want = n - done > (long)box_data ? (long)box_data : n - done;
		uint32_t put;
		memcpy(box->data, (const char *)src + done, (size_t)want);
		if (f->text)
			swap_eol(box->data, want);
		put = ask(A68ASK_WRITE, f->ref, (uint32_t)(pos + done), (uint32_t)want);
		if (put == 0xffffffffu || put == 0)
			break;
		done += put;
		if ((long)put < want)
			break;
	}
	if (pos + done > f->len)
		f->len = pos + done;
	if (done < n)
		f->err = 1;
	return done;
}

static int flush_buf(struct a68file *f)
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
	struct a68file *f = NULL;
	uint32_t ref, how;
	int i, plus = strchr(mode, '+') != NULL;
	for (i = 0; i < FMAX; i++)
		if (!files[i].used) {
			f = &files[i];
			break;
		}
	if (!f) {
		errno = EMFILE;
		return NULL;
	}
	if (mac_path(path)) {
		errno = box ? EINVAL : EIO;
		return NULL;
	}
	how = mode[0] == 'w' ? A68O_WRITE : mode[0] == 'a' ? A68O_APPEND : plus ? A68O_UPDATE : A68O_READ;
	if (!strchr(mode, 'b'))
		how |= A68O_TEXT;
	memset(f, 0, sizeof *f);
	f->buf = malloc(FBUF);
	if (!f->buf) {
		errno = ENOMEM;
		return NULL;
	}
	ref = ask(A68ASK_OPEN, how, 0, 0);
	if (ref == 0xffffffffu || ref == 0) {
		free(f->buf);
		f->buf = NULL;
		errno = ENOENT;
		return NULL;
	}
	f->used = 1;
	f->ref = ref;
	f->len = (long)box->value;
	f->reading = mode[0] == 'r' || plus;
	f->writing = mode[0] != 'r' || plus;
	f->text = (how & A68O_TEXT) != 0;
	f->pos = (how & 0xff) == A68O_APPEND ? f->len : 0;
	f->back = EOF;
	return f;
}

int fclose(FILE *f)
{
	int r;
	if (!f || !f->used || f->console)
		return EOF;
	r = flush_buf(f);
	ask(A68ASK_CLOSE, f->ref, 0, 0);
	free(f->buf);
	f->buf = NULL;
	f->used = 0;
	return r;
}

int fflush(FILE *f)
{
	int i, r = 0;
	if (!f) {
		for (i = 0; i < FMAX; i++)
			if (files[i].used && flush_buf(&files[i]))
				r = EOF;
		return r;
	}
	return f->console ? 0 : flush_buf(f);
}

size_t fread(void *p, size_t size, size_t n, FILE *f)
{
	long want = (long)(size * n), done = 0;
	if (!size || !n)
		return 0;
	if (!f->reading) {
		f->err = 1;
		return 0;
	}
	if (f->back != EOF) {
		*(unsigned char *)p = (unsigned char)f->back;
		f->back = EOF;
		f->pos++;
		done = 1;
	}
	if (f->console) {               /* stdin: nothing to read */
		f->eof = 1;
		return (size_t)done / size;
	}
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
		if (left >= FBUF) {             /* big reads go straight through */
			long got = mac_read(f, f->pos, (char *)p + done, left);
			done += got;
			f->pos += got;
			if (got < left)
				f->eof = 1;
			break;
		}
		f->bstart = f->pos;
		f->blen = mac_read(f, f->pos, f->buf, FBUF);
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
	if (f->console == 1) {
		log_text(p, (size_t)want);
		return n;
	}
	if (!f->writing) {
		f->err = 1;
		return 0;
	}
	f->back = EOF;
	if (!f->dirty)
		f->blen = 0;
	while (done < want) {
		long k;
		if (!f->dirty || f->pos != f->bstart + f->blen || f->blen == FBUF) {
			if (flush_buf(f))
				break;
			f->bstart = f->pos;
			f->blen = 0;
			f->dirty = 1;
		}
		k = FBUF - f->blen;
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
	long to;
	if (f->console)
		return -1;
	if (f->back != EOF) {
		f->back = EOF;
		f->pos++;
	}
	to = whence == SEEK_SET ? off : whence == SEEK_CUR ? f->pos + off : f->len + off;
	if (to < 0) {
		errno = EINVAL;
		return -1;
	}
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

void rewind(FILE *f)
{
	fseek(f, 0, SEEK_SET);
	f->err = 0;
}

int feof(FILE *f)
{
	return f->eof;
}

int ferror(FILE *f)
{
	return f->err;
}

void clearerr(FILE *f)
{
	f->eof = f->err = 0;
}

int fgetc(FILE *f)
{
	unsigned char c;
	return fread(&c, 1, 1, f) == 1 ? c : EOF;
}

int ungetc(int c, FILE *f)
{
	if (c == EOF || f->back != EOF || f->pos <= 0)
		return EOF;
	f->back = (unsigned char)c;
	f->pos--;
	f->eof = 0;
	return c;
}

char *fgets(char *s, int n, FILE *f)
{
	int i = 0, c = 0;
	if (n <= 0)
		return NULL;
	while (i < n - 1 && (c = fgetc(f)) != EOF) {
		s[i++] = (char)c;
		if (c == '\n')
			break;
	}
	s[i] = 0;
	return i ? s : NULL;
}

int fputc(int c, FILE *f)
{
	unsigned char b = (unsigned char)c;
	return fwrite(&b, 1, 1, f) == 1 ? b : EOF;
}

int fputs(const char *s, FILE *f)
{
	size_t n = strlen(s);
	return fwrite(s, 1, n, f) == n ? 0 : EOF;
}

int puts(const char *s)
{
	return fputs(s, stdout) == EOF || fputc('\n', stdout) == EOF ? EOF : 0;
}

int putchar(int c)
{
	return fputc(c, stdout);
}

int getchar(void)
{
	return EOF;
}

int vfprintf(FILE *f, const char *fmt, va_list ap)
{
	char b[1024], *p = b;
	va_list aq;
	int r;
	va_copy(aq, ap);
	r = vsnprintf(b, sizeof b, fmt, ap);
	if (r >= (int)sizeof b && (p = malloc((size_t)r + 1)) != NULL)
		vsnprintf(p, (size_t)r + 1, fmt, aq);
	va_end(aq);
	if (!p) {
		p = b;
		r = (int)sizeof b - 1;
	}
	if (r > 0 && fwrite(p, 1, (size_t)r, f) != (size_t)r)
		r = -1;
	if (p != b)
		free(p);
	return r;
}

int fprintf(FILE *f, const char *fmt, ...)
{
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vfprintf(f, fmt, ap);
	va_end(ap);
	return r;
}

int remove(const char *path)
{
	if (mac_path(path)) {
		errno = EINVAL;
		return -1;
	}
	if (ask(A68ASK_DELETE, 0, 0, 0)) {
		errno = ENOENT;
		return -1;
	}
	return 0;
}

int unlink(const char *path)
{
	return remove(path);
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
	if (i->f)
		ungetc(c, i->f);
	else
		i->s--;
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


/* ---- file numbers over FILE, for code written for POSIX (0-2: stdin, stdout, stderr) ---- */

static FILE *fds[FMAX + 3];

int open(const char *path, int flags, ...)
{
	const char *mode;
	int fd;
	FILE *f;
	if ((flags & 3) == O_RDONLY)
		mode = "rb";
	else if (flags & O_APPEND)
		mode = (flags & 3) == O_RDWR ? "a+b" : "ab";
	else if (flags & O_TRUNC)
		mode = (flags & 3) == O_RDWR ? "w+b" : "wb";
	else
		mode = "r+b";
	for (fd = 3; fd < FMAX + 3 && fds[fd]; fd++)
		;
	if (fd == FMAX + 3) {
		errno = EMFILE;
		return -1;
	}
	f = fopen(path, mode);
	if (!f && (flags & O_CREAT) && mode[0] == 'r')
		f = fopen(path, "w+b");
	if (!f)
		return -1;
	fds[fd] = f;
	return fd;
}

static FILE *fd_file(int fd)
{
	FILE *f = fd == 0 ? stdin : fd == 1 ? stdout : fd == 2 ? stderr : fd > 2 && fd < FMAX + 3 ? fds[fd] : NULL;
	if (!f)
		errno = EBADF;
	return f;
}

long read(int fd, void *p, size_t n)
{
	FILE *f = fd_file(fd);
	return f ? (long)fread(p, 1, n, f) : -1;
}

long write(int fd, const void *p, size_t n)
{
	FILE *f = fd_file(fd);
	return f ? (long)fwrite(p, 1, n, f) : -1;
}

long lseek(int fd, long off, int whence)
{
	FILE *f = fd_file(fd);
	if (!f || fseek(f, off, whence))
		return -1;
	return ftell(f);
}

int close(int fd)
{
	FILE *f = fd_file(fd);
	if (!f || fd < 3)
		return -1;
	fds[fd] = NULL;
	return fclose(f);
}
