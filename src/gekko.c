#include "gekko.h"

#include <string.h>

double force25(double x)
{
    uint64_t bits;
    memcpy(&bits, &x, sizeof bits);
    bits = (bits & 0xFFFFFFFFF8000000ull) + (bits & 0x8000000ull);
    memcpy(&x, &bits, sizeof x);
    return x;
}

float fmuls_double(double a, double c)
{
    return (float)(a * force25(c));
}

float fmuls_round_once(double a, float c)
{
    double hi = a * (double)c;
    double lo = fma(a, (double)c, -hi);
    float r = (float)hi;
    if (lo == 0.0 || (double)r == hi) return r;
    float other = nextafterf(r, hi > (double)r ? INFINITY : -INFINITY);
    if (hi != ((double)r + (double)other) * 0.5) return r;
    return (lo > 0.0) == (other > r) ? other : r;
}

double frsqrte(double x)
{
    static const int32_t base[32] = {
        0x1a7e800, 0x17cb800, 0x1552800, 0x130c000, 0x10f2000, 0x0eff000, 0x0d2e000, 0x0b7c000,
        0x09e5000, 0x0867000, 0x06ff000, 0x05ab800, 0x046a000, 0x0339800, 0x0218800, 0x0105800,
        0x3ffa000, 0x3c29000, 0x38aa000, 0x3572000, 0x3279000, 0x2fb7000, 0x2d26000, 0x2ac0000,
        0x2881000, 0x2665000, 0x2468000, 0x2287000, 0x20c1000, 0x1f12000, 0x1d79000, 0x1bf4000};
    static const int32_t slope[32] = {
        -0x568, -0x4f3, -0x48d, -0x435, -0x3e7, -0x3a2, -0x365, -0x32e,
        -0x2fc, -0x2d0, -0x2a8, -0x283, -0x261, -0x243, -0x226, -0x20b,
        -0x7a4, -0x700, -0x670, -0x5f2, -0x584, -0x524, -0x4cc, -0x47e,
        -0x43a, -0x3fa, -0x3c2, -0x38e, -0x35e, -0x332, -0x30a, -0x2e6};
    int64_t bits;
    memcpy(&bits, &x, sizeof bits);
    int64_t mantissa = bits & ((1ll << 52) - 1);
    int64_t exponent = bits & (0x7FFll << 52);
    if (exponent == 0) {
        do {
            exponent -= 1ll << 52;
            mantissa <<= 1;
        } while (!(mantissa & (1ll << 52)));
        mantissa &= (1ll << 52) - 1;
        exponent += 1ll << 52;
    }
    int64_t odd_exponent = exponent & (1ll << 52);
    exponent = ((0x3FFll << 52) - ((exponent - (0x3FEll << 52)) / 2)) & (0x7FFll << 52);
    int i = (int)((odd_exponent | mantissa) >> 37);
    bits = exponent | ((int64_t)(base[i / 2048] + slope[i / 2048] * (i % 2048)) << 26);
    memcpy(&x, &bits, sizeof x);
    return x;
}

int32_t fctiw(double x, int rounding)
{
    if (isnan(x)) return INT32_MIN;
    double r;
    if (rounding == ROUND_TOWARD_ZERO) r = trunc(x);
    else if (rounding == ROUND_UP) r = ceil(x);
    else if (rounding == ROUND_DOWN) r = floor(x);
    else r = rint(x);
    if (r >= 2147483648.0) return INT32_MAX;
    if (r < -2147483648.0) return INT32_MIN;
    return (int32_t)r;
}

int16_t wrap_s16(int32_t value)
{
    uint16_t u = (uint16_t)value;
    return (int16_t)(u >= 0x8000 ? (int32_t)u - 0x10000 : (int32_t)u);
}
