/* a68math.c - the SDK C library's maths, to double precision or near it: series after reducing the argument to a
 * small range (grown from Aurora68 Quake's). MPL-2.0. The float versions (sinf...) are math.h macros over these. */
#include <math.h>
#include <stdint.h>
#undef sqrt
#undef fabs
#undef floor
#undef ceil
#undef round
#undef trunc
#undef fmod
#undef sqrtf
#undef truncf
#undef floorf
#undef ceilf
#undef roundf

#define PIO2_HI 1.57079632673412561417e+00     /* pi/2 in two parts, for the reduction */
#define PIO2_LO 6.07710050650619224932e-11
#define INV_PIO2 6.36619772367581382433e-01

/* sin and cos of r, |r| <= pi/4 */
static double ksin(double r)
{
	double z = r * r;
	return r + r * z * (-1.0 / 6 + z * (1.0 / 120 + z * (-1.0 / 5040 + z * (1.0 / 362880 + z * (-1.0 / 39916800
	       + z * (1.0 / 6227020800.0 + z * (-1.0 / 1307674368000.0)))))));
}

static double kcos(double r)
{
	double z = r * r;
	return 1 + z * (-0.5 + z * (1.0 / 24 + z * (-1.0 / 720 + z * (1.0 / 40320 + z * (-1.0 / 3628800
	       + z * (1.0 / 479001600 + z * (-1.0 / 87178291200.0)))))));
}

/* x = n * pi/2 + r */
static double reduce(double x, int *n)
{
	double k = __builtin_round(x * INV_PIO2);
	*n = (int)((int64_t)k & 3);
	return (x - k * PIO2_HI) - k * PIO2_LO;
}

void sincos(double x, double *s, double *c)
{
	int n;
	double r = reduce(x, &n), a = ksin(r), b = kcos(r);
	switch (n) {
	case 0: *s = a; *c = b; break;
	case 1: *s = b; *c = -a; break;
	case 2: *s = -a; *c = -b; break;
	default: *s = -b; *c = a; break;
	}
}

double sin(double x)
{
	double s, c;
	sincos(x, &s, &c);
	return s;
}

double cos(double x)
{
	double s, c;
	sincos(x, &s, &c);
	return c;
}

double tan(double x)
{
	double s, c;
	sincos(x, &s, &c);
	return s / c;
}

/* atan: |x| > 1 by pi/2 - atan(1/x), above tan(pi/12) by pi/6 + atan((x*sqrt3 - 1)/(sqrt3 + x)), then the series */
double atan(double x)
{
	int neg = x < 0, inv = 0, six = 0;
	double z, t;
	if (x != x)
		return x;
	if (neg) x = -x;
	if (x > 1) { x = 1 / x; inv = 1; }
	if (x > 0.26794919243112270) { x = (x * 1.73205080756887729 - 1) / (1.73205080756887729 + x); six = 1; }
	z = x * x;
	t = x - x * z * (1.0 / 3 - z * (1.0 / 5 - z * (1.0 / 7 - z * (1.0 / 9 - z * (1.0 / 11 - z * (1.0 / 13
	    - z * (1.0 / 15 - z * (1.0 / 17 - z * (1.0 / 19 - z * (1.0 / 21 - z / 23))))))))));
	if (six) t += M_PI / 6;
	if (inv) t = M_PI / 2 - t;
	return neg ? -t : t;
}

double atan2(double y, double x)
{
	if (x > 0)
		return atan(y / x);
	if (x < 0)
		return y >= 0 ? atan(y / x) + M_PI : atan(y / x) - M_PI;
	if (y > 0) return M_PI / 2;
	if (y < 0) return -M_PI / 2;
	return 0;
}

#define LN2_HI 6.93147180369123816490e-01
#define LN2_LO 1.90821492927058770002e-10

double exp(double x)
{
	double k, r, s;
	union { double d; uint64_t u; } p;
	if (x != x) return x;
	if (x > 709) return 1.0 / 0.0;
	if (x < -745) return 0;
	k = __builtin_round(x / 0.69314718055994530942);
	r = (x - k * LN2_HI) - k * LN2_LO;
	s = 1 + r * (1 + r * (1.0 / 2 + r * (1.0 / 6 + r * (1.0 / 24 + r * (1.0 / 120 + r * (1.0 / 720 + r * (1.0 / 5040
	    + r * (1.0 / 40320 + r * (1.0 / 362880 + r * (1.0 / 3628800 + r * (1.0 / 39916800 + r / 479001600.0)))))))))));
	if (k < -1020) { s *= 0x1p-60; k += 60; }
	p.u = (uint64_t)((int64_t)k + 1023) << 52;
	return s * p.d;
}

double log(double x)
{
	union { double d; uint64_t u; } v;
	int e;
	double m, s, z, t;
	if (x != x || x < 0) return 0.0 / 0.0;
	if (x == 0) return -1.0 / 0.0;
	if (x > 1.7e308) return x;
	v.d = x;
	if (!(v.u >> 52)) { v.d *= 0x1p54; e = -54; } else e = 0;
	e += (int)(v.u >> 52) - 1023;
	v.u = (v.u & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL;
	m = v.d;
	if (m > 1.41421356237309505) { m /= 2; e++; }
	s = (m - 1) / (m + 1);
	z = s * s;
	t = 2 * s * (1 + z * (1.0 / 3 + z * (1.0 / 5 + z * (1.0 / 7 + z * (1.0 / 9 + z * (1.0 / 11 + z * (1.0 / 13
	    + z * (1.0 / 15 + z * (1.0 / 17 + z * (1.0 / 19 + z / 21))))))))));
	return t + e * LN2_HI + e * LN2_LO;
}

double pow(double x, double y)
{
	double r;
	if (y == 0) return 1;
	if (x == 0) return y > 0 ? 0 : 1.0 / 0.0;
	if (x > 0) return exp(y * log(x));
	if (y != floor(y)) return 0.0 / 0.0;
	r = exp(y * log(-x));
	return fabs(y) < 9e15 && ((int64_t)y & 1) ? -r : r;
}

/* sqrt, trunc, floor, ceil and round in the CPU's own instructions. Not as GCC's built-ins: where GCC has no single
 * instruction for one (floor on the 68k, sqrt at -Os on the ARM) the built-in becomes a call to the function of
 * the same name, and a function made of it calls itself for ever. */
#if defined(__aarch64__)
double sqrt(double x) { double r; __asm__("fsqrt %d0, %d1" : "=w"(r) : "w"(x)); return r; }
double trunc(double x) { double r; __asm__("frintz %d0, %d1" : "=w"(r) : "w"(x)); return r; }
double floor(double x) { double r; __asm__("frintm %d0, %d1" : "=w"(r) : "w"(x)); return r; }
double ceil(double x) { double r; __asm__("frintp %d0, %d1" : "=w"(r) : "w"(x)); return r; }
double round(double x) { double r; __asm__("frinta %d0, %d1" : "=w"(r) : "w"(x)); return r; }
#elif defined(__m68k__)
/* the 68881/68882 (and the 68040's FPU, which Emu68 also gives the 68k) */
double sqrt(double x) { double r; __asm__("fsqrt.x %1,%0" : "=f"(r) : "f"(x)); return r; }
double trunc(double x) { double r; __asm__("fintrz.x %1,%0" : "=f"(r) : "f"(x)); return r; }
double floor(double x) { double t = trunc(x); return t > x ? t - 1.0 : t; }
double ceil(double x) { double t = trunc(x); return t < x ? t + 1.0 : t; }
double round(double x)
{
	double t = trunc(x), d = x - t;
	return d >= 0.5 ? t + 1.0 : d <= -0.5 ? t - 1.0 : t;
}
#else
#error "a68math.c: sqrt, trunc, floor, ceil and round for this CPU"
#endif
double fabs(double x) { return __builtin_fabs(x); }

/* the float versions, for where math.h's built-ins become calls (the 68k) */
float sqrtf(float x) { return (float)sqrt(x); }
float truncf(float x) { return (float)trunc(x); }
float floorf(float x) { return (float)floor(x); }
float ceilf(float x) { return (float)ceil(x); }
float roundf(float x) { return (float)round(x); }

double fmod(double x, double y)
{
	double q;
	if (y == 0 || x != x || y != y) return 0.0 / 0.0;
	q = trunc(x / y);
	return x - q * y;
}

double log10(double x) { return log(x) * 0.43429448190325182765; }
double log2(double x) { return log(x) * 1.44269504088896340736; }

double asin(double x)
{
	if (x > 1 || x < -1) return 0.0 / 0.0;
	return atan2(x, __builtin_sqrt((1 - x) * (1 + x)));
}

double acos(double x)
{
	if (x > 1 || x < -1) return 0.0 / 0.0;
	return atan2(__builtin_sqrt((1 - x) * (1 + x)), x);
}

double sinh(double x) { double e = exp(x); return (e - 1 / e) / 2; }
double cosh(double x) { double e = exp(x); return (e + 1 / e) / 2; }
double tanh(double x)
{
	double e;
	if (x > 20) return 1;
	if (x < -20) return -1;
	e = exp(2 * x);
	return (e - 1) / (e + 1);
}

double hypot(double x, double y) { return __builtin_sqrt(x * x + y * y); }

double ldexp(double x, int e)
{
	while (e > 1000) { x *= 0x1p1000; e -= 1000; }
	while (e < -1000) { x *= 0x1p-1000; e += 1000; }
	{
		union { double d; uint64_t u; } p;
		p.u = (uint64_t)((int64_t)e + 1023) << 52;
		return x * p.d;
	}
}

double frexp(double x, int *e)
{
	union { double d; uint64_t u; } v;
	int k = 0;
	*e = 0;
	if (x == 0 || x != x || __builtin_isinf(x)) return x;
	v.d = x;
	if (!((v.u >> 52) & 0x7ff)) { v.d *= 0x1p54; k = -54; }
	*e = (int)((v.u >> 52) & 0x7ff) - 1022 + k;
	v.u = (v.u & 0x800fffffffffffffULL) | 0x3fe0000000000000ULL;
	return v.d;
}

double modf(double x, double *ip)
{
	*ip = __builtin_trunc(x);
	return x - *ip;
}
