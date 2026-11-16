#include "gamemath.h"

#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "game.h"
#include "gekko.h"

#define SMB1_SIN_TABLE 0x80184920
#define SMB1_ATAN_TABLE 0x801A4960
#define SMB2_SIN_TABLE 0x8011BF60
#define SMB2_ATAN_TABLE 0x8013BFA0

#define NAN_BITS 0x7FFF0000u

static float game_nan(void)
{
    uint32_t bits = NAN_BITS;
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

const char *game_math_load(Iso *iso, GameMath *m)
{
    m->game = iso_game(iso);
    if (!m->game) return "disc is not Super Monkey Ball 1 or 2";
    uint8_t *dol;
    size_t size;
    const char *err = iso_read_dol(iso, &dol, &size);
    if (err) return err;
    uint32_t sin_at = m->game == GAME_SMB2 ? SMB2_SIN_TABLE : SMB1_SIN_TABLE;
    uint32_t atan_at = m->game == GAME_SMB2 ? SMB2_ATAN_TABLE : SMB1_ATAN_TABLE;
    const uint8_t *sin_table = dol_address(dol, size, sin_at, SIN_TABLE_SIZE * 4);
    const uint8_t *atan_table = dol_address(dol, size, atan_at, ATAN_TABLE_SIZE * 4);
    if (!sin_table || !atan_table) {
        free(dol);
        return "trig tables not found in main.dol";
    }
    for (int i = 0; i < SIN_TABLE_SIZE; i++) m->sin[i] = bef32(sin_table + 4 * i);
    for (int i = 0; i < ATAN_TABLE_SIZE; i++) m->atan[i] = bef32(atan_table + 4 * i);
    free(dol);
    if (m->sin[0] != 0.0f || m->sin[SIN_TABLE_SIZE - 1] != 1.0f || m->atan[1] != 0.0f)
        return "trig tables in main.dol look wrong";
    return NULL;
}

float gm_sin(const GameMath *m, int16_t angle)
{
    uint16_t a = (uint16_t)angle;
    int index = a & 0x3FFF;
    if (a & 0x4000) index = 0x4000 - index;
    float result = m->sin[index];
    return (a & 0x8000) ? -result : result;
}

void gm_sin_cos(const GameMath *m, int16_t angle, float *sin_out, float *cos_out)
{
    uint16_t a = (uint16_t)angle;
    int second_quarter = (a >> 14) & 1;
    int second_half = (a >> 15) & 1;
    int index = a & 0x3FFF;
    if (second_quarter) index = 0x4000 - index;
    float s = m->sin[index];
    float c = m->sin[0x4000 - index];
    if (second_half) s = -fabsf(s);
    if (second_half ^ second_quarter) c = -fabsf(c);
    *sin_out = s;
    *cos_out = c;
}

int16_t gm_atan2(const GameMath *m, double y_in, double x_in)
{
    float y = (float)y_in;
    float x = (float)x_in;
    int y_negative = y < 0.0f;
    int x_negative = x < 0.0f;
    int signs_differ = y_negative ^ x_negative;
    int x_special = isnan(x) || isinf(x);
    int y_special = isnan(y) || isinf(y);

    if (x_special || y_special) {
        if (isnan(x) || isnan(y)) return 0;
        if (!x_special) return wrap_s16(0x4000 | (signs_differ ? 0x8000 : 0));
        if (!y_special) return wrap_s16(signs_differ ? 0x8000 : 0);
        return wrap_s16(0x2000 | (y_negative ? 0x8000 : 0) | (signs_differ ? 0x4000 : 0));
    }
    if (x == 0.0f && y == 0.0f) return 0;

    float ax = fabsf(x), ay = fabsf(y);
    if (ax == ay) return wrap_s16(0x2000 | (y_negative ? 0x8000 : 0) | (signs_differ ? 0x4000 : 0));
    int swapped = ax < ay;
    float q = swapped ? ax / ay : ay / ax;

    uint32_t bits;
    memcpy(&bits, &q, sizeof bits);
    uint32_t mantissa = (bits & 0x7FFFFF) | 0x800000;
    uint32_t shift = 0x87 - ((bits >> 23) & 0xFF);
    uint32_t entry = (shift & ~31u) ? 0 : ((mantissa >> shift) & 0x7FF8) >> 3;
    int32_t r = fctiw(fmadds(q, m->atan[entry * 2], m->atan[entry * 2 + 1]), ROUND_NEAREST);

    if (swapped) r = 0x4000 - r;
    if (signs_differ) r = 0x8000 - r;
    if (y_negative) r -= 0x8000;
    return wrap_s16(r);
}

static double approx_rsqrt(int game, float x)
{
    double estimate = frsqrte(x);
    if (game == GAME_SMB1) {
        double half = 0.5 * (double)x;
        for (int i = 0; i < 3; i++) estimate *= fnmsub(estimate * estimate, half, 1.5);
        return estimate;
    }
    float half = 0.5f * x;
    for (int i = 0; i < 2; i++) estimate = fmuls_double(estimate, fnmsubs(fmuls_double(estimate, estimate), half, 1.5f));
    return estimate;
}

float gm_sqrt(const GameMath *m, double n)
{
    float x = (float)n;
    if (isnan(x)) return game_nan();
    if (isinf(x)) return x > 0.0f ? INFINITY : 0.0f;
    if (!(x > 0.0f) || fpclassify(x) == FP_SUBNORMAL) return 0.0f;
    return fmuls_round_once(approx_rsqrt(m->game, x), x);
}

float gm_rsqrt(const GameMath *m, double n)
{
    float x = (float)n;
    if (isnan(x)) return game_nan();
    if (isinf(x)) return x > 0.0f ? 0.0f : INFINITY;
    if (!(x > 0.0f) || fpclassify(x) == FP_SUBNORMAL) return INFINITY;
    return (float)approx_rsqrt(m->game, x);
}
