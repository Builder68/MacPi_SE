#ifndef _MATH_H
#define _MATH_H
#define M_PI   3.14159265358979323846
#define M_PI_2 1.57079632679489661923
#define M_E    2.7182818284590452354
#define M_SQRT2 1.41421356237309504880
#define HUGE_VAL (__builtin_huge_val())
#define INFINITY (__builtin_inff())
#define NAN      (__builtin_nanf(""))
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf(x)
#define isfinite(x) __builtin_isfinite(x)
double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double sinh(double x);
double cosh(double x);
double tanh(double x);
double pow(double x, double y);
double exp(double x);
double log(double x);
double log10(double x);
double log2(double x);
double sqrt(double x);
double hypot(double x, double y);
double fabs(double x);
double floor(double x);
double ceil(double x);
double round(double x);
double trunc(double x);
double fmod(double x, double y);
double ldexp(double x, int e);
double frexp(double x, int *e);
double modf(double x, double *ip);
void sincos(double x, double *s, double *c);
#define sqrt(x)  __builtin_sqrt(x)
#define fabs(x)  __builtin_fabs(x)
#define floor(x) __builtin_floor(x)
#define ceil(x)  __builtin_ceil(x)
#define round(x) __builtin_round(x)
#define trunc(x) __builtin_trunc(x)
/* float versions: the double ones, rounded */
#define sqrtf(x)  __builtin_sqrtf(x)
#define fabsf(x)  __builtin_fabsf(x)
#define floorf(x) __builtin_floorf(x)
#define ceilf(x)  __builtin_ceilf(x)
#define roundf(x) __builtin_roundf(x)
#define truncf(x) __builtin_truncf(x)
#define sinf(x)     ((float)sin(x))
#define cosf(x)     ((float)cos(x))
#define tanf(x)     ((float)tan(x))
#define asinf(x)    ((float)asin(x))
#define acosf(x)    ((float)acos(x))
#define atanf(x)    ((float)atan(x))
#define atan2f(y, x) ((float)atan2(y, x))
#define powf(x, y)  ((float)pow(x, y))
#define expf(x)     ((float)exp(x))
#define logf(x)     ((float)log(x))
#define log10f(x)   ((float)log10(x))
#define fmodf(x, y) ((float)fmod(x, y))
#define hypotf(x, y) ((float)hypot(x, y))
#endif
