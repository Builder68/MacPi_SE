/* mathtest.c - the SDK C library's sqrt, trunc, floor, ceil and round (libc/a68math.c), on the 68k and the ARM
 * at -O2 and -Os, against the host C library's. Built by dual_test.sh: a68math.o with its names prefixed a68_.
 * They once called themselves for ever where GCC had no instruction for the built-in. MPL-2.0. */
#include <math.h>
#include <stdio.h>
#include <string.h>

double a68_sqrt(double), a68_trunc(double), a68_floor(double), a68_ceil(double), a68_round(double);
float a68_floorf(float), a68_ceilf(float), a68_roundf(float), a68_truncf(float), a68_sqrtf(float);

static int same(double a, double b)
{
	if (a != a || b != b) return a != a && b != b;
	return a == b && signbit(a) == signbit(b);
}

static const char *what;
static int bad;

static void check(const char *name, double got, double want, double x)
{
	if (!same(got, want) && !bad++)
		printf("%s: %s(%.17g) is %.17g, not %.17g\n", what, name, x, got, want);
}

/* the float results through float variables: the 68881 keeps more bits than a float until it is stored */
static void checkf(const char *name, float got, float want, double x)
{
	volatile float g = got, w = want;
	check(name, g, w, x);
}

int main(int argc, char **argv)
{
	static const double xs[] = { 0, -0.0, 0.25, 0.5, 0.75, 1, 1.5, 2.5, -0.25, -0.5, -0.75, -1, -1.5, -2.5,
		0.49999999999999994, -0.49999999999999994, 123.456, -123.456, 4503599627370495.5, 9007199254740993.0,
		-4503599627370497.0, 1e300, -1e300, 1.0 / 0.0, -1.0 / 0.0, 0.0 / 0.0 };
	int i;
	what = argc > 1 ? argv[1] : "";
	for (i = 0; i < (int)(sizeof xs / sizeof xs[0]); i++) {
		volatile double x = xs[i];
		volatile float f = (float)x;
		check("trunc", a68_trunc(x), trunc(x), x);
		check("floor", a68_floor(x), floor(x), x);
		check("ceil", a68_ceil(x), ceil(x), x);
		check("round", a68_round(x), round(x), x);
		checkf("truncf", a68_truncf(f), truncf(f), x);
		checkf("floorf", a68_floorf(f), floorf(f), x);
		checkf("ceilf", a68_ceilf(f), ceilf(f), x);
		checkf("roundf", a68_roundf(f), roundf(f), x);
		if (x >= 0 || x != x) {
			check("sqrt", a68_sqrt(x), sqrt(x), x);
			checkf("sqrtf", a68_sqrtf(f), sqrtf(f), x);
		}
	}
	if (!bad)
		printf("%s: sqrt, trunc, floor, ceil, round (and float versions) agree\n", what);
	return bad != 0;
}
