#ifndef _MATH_H
#define _MATH_H
#define M_PI 3.14159265358979323846
double sin(double x);
double cos(double x);
double tan(double x);
double atan(double x);
double atan2(double y, double x);
double pow(double x, double y);
double exp(double x);
double log(double x);
double sqrt(double x);
double fabs(double x);
double floor(double x);
double ceil(double x);
void sincos(double x, double *s, double *c);
#define sqrt(x)  __builtin_sqrt(x)
#define fabs(x)  __builtin_fabs(x)
#define floor(x) __builtin_floor(x)
#define ceil(x)  __builtin_ceil(x)
#endif
