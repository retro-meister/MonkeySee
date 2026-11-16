#ifndef MONKEYSEE_GEKKO_H
#define MONKEYSEE_GEKKO_H

#include <math.h>
#include <stdint.h>

enum { ROUND_NEAREST, ROUND_TOWARD_ZERO, ROUND_UP, ROUND_DOWN };

static inline float fmadds(float a, float c, float b)
{
    return fmaf(a, c, b);
}

static inline float fmsubs(float a, float c, float b)
{
    return fmaf(a, c, -b);
}

static inline float fnmadds(float a, float c, float b)
{
    return -fmaf(a, c, b);
}

static inline float fnmsubs(float a, float c, float b)
{
    return -fmaf(a, c, -b);
}

static inline double fnmsub(double a, double c, double b)
{
    return -fma(a, c, -b);
}

double force25(double x);
float fmuls_double(double a, double c);
float fmuls_round_once(double a, float c);
double frsqrte(double x);
int32_t fctiw(double x, int rounding);
int16_t wrap_s16(int32_t value);

#endif
