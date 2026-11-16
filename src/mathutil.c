#include "mathutil.h"

#include <float.h>
#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "game.h"

#define SMB1_SIN_TABLE 0x80184920
#define SMB1_ATAN_TABLE 0x801A4960
#define SMB2_SIN_TABLE 0x8011BF60
#define SMB2_ATAN_TABLE 0x8013BFA0

#define NAN_BITS 0x7FFF0000u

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
    if (exponent == 0 && mantissa == 0) return copysign(INFINITY, x);
    if (exponent == (0x7FFll << 52)) {
        if (mantissa != 0) return x + x;
        return bits < 0 ? NAN : 0.0;
    }
    if (bits < 0) return NAN;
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

static float game_nan(void)
{
    uint32_t bits = NAN_BITS;
    float f;
    memcpy(&f, &bits, sizeof f);
    return f;
}

const char *mathutil_load(Iso *iso, MathUtil *m)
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

float mu_sin(const MathUtil *m, int16_t angle)
{
    uint16_t a = (uint16_t)angle;
    int index = a & 0x3FFF;
    if (a & 0x4000) index = 0x4000 - index;
    float result = m->sin[index];
    return (a & 0x8000) ? -result : result;
}

void mu_sin_cos(const MathUtil *m, int16_t angle, float *sin_out, float *cos_out)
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

int16_t mu_atan2(const MathUtil *m, double y_in, double x_in)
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

float mu_sqrt(const MathUtil *m, double n)
{
    float x = (float)n;
    if (isnan(x)) return game_nan();
    if (isinf(x)) return x > 0.0f ? INFINITY : 0.0f;
    if (!(x > 0.0f) || fpclassify(x) == FP_SUBNORMAL) return 0.0f;
    return fmuls_round_once(approx_rsqrt(m->game, x), x);
}

float mu_rsqrt(const MathUtil *m, double n)
{
    float x = (float)n;
    if (isnan(x)) return game_nan();
    if (isinf(x)) return x > 0.0f ? 0.0f : INFINITY;
    if (!(x > 0.0f) || fpclassify(x) == FP_SUBNORMAL) return INFINITY;
    return (float)approx_rsqrt(m->game, x);
}

Vec vec_cross(Vec a, Vec b)
{
    Vec r = {fnmsubs(a.z, b.y, a.y * b.z), fnmsubs(a.x, b.z, a.z * b.x), fnmsubs(a.y, b.x, a.x * b.y)};
    return r;
}

float vec_len(const MathUtil *mu, Vec v)
{
    return mu_sqrt(mu, vec_sq_len(v));
}

float vec_normalize_len(const MathUtil *mu, Vec *v)
{
    float sq = vec_sq_len(*v);
    if (!(sq > 0.0f)) {
        v->x = v->y = v->z = 0.0f;
        return 0.0f;
    }
    double r = approx_rsqrt(mu->game, sq);
    v->x = fmuls_double(v->x, r);
    v->y = fmuls_double(v->y, r);
    v->z = fmuls_double(v->z, r);
    return fmuls_round_once(r, sq);
}

void vec_set_len(const MathUtil *mu, Vec *v, float len)
{
    float sq = vec_sq_len(*v);
    if (!(sq > 0.0f)) {
        v->x = v->y = v->z = 0.0f;
        return;
    }
    float scale = fmuls_round_once(approx_rsqrt(mu->game, sq), len);
    v->x *= scale;
    v->y *= scale;
    v->z *= scale;
}

void vec_normalize_sdk(Vec *v)
{
    float sq = fmadds(v->z, v->z, v->x * v->x) + v->y * v->y;
    double estimate = frsqrte(sq);
    float square = fmuls_double(estimate, estimate);
    float half = fmuls_double(estimate, 0.5);
    float k = fnmsubs(square, sq, 3.0f) * half;
    v->x *= k;
    v->y *= k;
    v->z *= k;
}

float vec_dot_normalized(const MathUtil *mu, Vec a, Vec b)
{
    float sq_a = vec_sq_len(a);
    float sq_b = vec_sq_len(b);
    return fmuls_round_once(approx_rsqrt(mu->game, sq_a * sq_b), vec_dot(a, b));
}

Mtx mtx_identity(void)
{
    Mtx m = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
    return m;
}

Mtx mtx_from_rotate_y(const MathUtil *mu, int16_t angle)
{
    float s, c;
    mu_sin_cos(mu, angle, &s, &c);
    Mtx m = {{{c, 0, s, 0}, {0, 1, 0, 0}, {-s, 0, c, 0}}};
    return m;
}

Mtx mtx_translation(Vec p)
{
    Mtx m = mtx_identity();
    m.m[0][3] = p.x;
    m.m[1][3] = p.y;
    m.m[2][3] = p.z;
    return m;
}

void mtx_rotate_x(const MathUtil *mu, Mtx *m, int16_t angle)
{
    float s, c;
    mu_sin_cos(mu, angle, &s, &c);
    for (int i = 0; i < 3; i++) {
        float y = m->m[i][1], z = m->m[i][2];
        m->m[i][1] = y * c + z * s;
        m->m[i][2] = y * -s + z * c;
    }
}

void mtx_rotate_y(const MathUtil *mu, Mtx *m, int16_t angle)
{
    float s, c;
    mu_sin_cos(mu, angle, &s, &c);
    for (int i = 0; i < 3; i++) {
        float x = m->m[i][0], z = m->m[i][2];
        m->m[i][0] = x * c + z * -s;
        m->m[i][2] = x * s + z * c;
    }
}

void mtx_rotate_z(const MathUtil *mu, Mtx *m, int16_t angle)
{
    float s, c;
    mu_sin_cos(mu, angle, &s, &c);
    for (int i = 0; i < 3; i++) {
        float x = m->m[i][0], y = m->m[i][1];
        m->m[i][0] = x * c + y * s;
        m->m[i][1] = x * -s + y * c;
    }
}

static Vec transform(const Mtx *m, Vec v, float w)
{
    float out[3];
    for (int i = 0; i < 3; i++) {
        float xz = fmadds(m->m[i][2], v.z, m->m[i][0] * v.x);
        float yw = fmadds(m->m[i][3], w, m->m[i][1] * v.y);
        out[i] = xz + yw;
    }
    Vec r = {out[0], out[1], out[2]};
    return r;
}

void mtx_translate(Mtx *m, Vec p)
{
    Vec t = transform(m, p, 1.0f);
    m->m[0][3] = t.x;
    m->m[1][3] = t.y;
    m->m[2][3] = t.z;
}

Mtx mtx_mult(const Mtx *a, const Mtx *b)
{
    Mtx r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            float v = b->m[0][j] * a->m[i][0];
            v = fmadds(b->m[1][j], a->m[i][1], v);
            v = fmadds(b->m[2][j], a->m[i][2], v);
            if (j == 3) v = fmadds(1.0f, a->m[i][3], v);
            r.m[i][j] = v;
        }
    }
    return r;
}

Vec mtx_tf_point(const Mtx *m, Vec v)
{
    return transform(m, v, 1.0f);
}

Vec mtx_tf_vec(const Mtx *m, Vec v)
{
    return transform(m, v, 0.0f);
}

Vec mtx_rigid_inv_tf_vec(const Mtx *m, Vec v)
{
    Vec r;
    r.x = fmadds(m->m[2][0], v.z, fmadds(m->m[1][0], v.y, m->m[0][0] * v.x));
    r.y = fmadds(m->m[2][1], v.z, fmadds(m->m[1][1], v.y, m->m[0][1] * v.x));
    r.z = fmadds(m->m[2][2], v.z, fmadds(m->m[1][2], v.y, m->m[0][2] * v.x));
    return r;
}

Vec mtx_rigid_inv_tf_point(const Mtx *m, Vec v)
{
    Vec d = {v.x - m->m[0][3], v.y - m->m[1][3], v.z - m->m[2][3]};
    return mtx_rigid_inv_tf_vec(m, d);
}

void mtx_normalize_basis(const MathUtil *mu, Mtx *m)
{
    float sq[3];
    for (int c = 0; c < 3; c++)
        sq[c] = fmadds(m->m[2][c], m->m[2][c], fmadds(m->m[1][c], m->m[1][c], m->m[0][c] * m->m[0][c]));
    float scale_x = (float)approx_rsqrt(mu->game, sq[0]);
    float scale_y = (float)approx_rsqrt(mu->game, sq[1]);
    double scale_z = approx_rsqrt(mu->game, sq[2]);
    for (int r = 0; r < 3; r++) {
        m->m[r][0] *= scale_x;
        m->m[r][1] *= scale_y;
        m->m[r][2] = fmuls_double(m->m[r][2], scale_z);
    }
}

Mtx mtx_from_quat(Quat q)
{
    Mtx m;
    float xz = fmadds(q.z, q.z, q.x * q.x);
    float xy = fmadds(q.x, q.x, q.y * q.y);
    float yz = fmadds(q.y, q.y, q.z * q.z);
    m.m[1][1] = fnmsubs(xz, 2.0f, 1.0f);
    m.m[2][2] = fnmsubs(xy, 2.0f, 1.0f);
    m.m[0][0] = fnmsubs(yz, 2.0f, 1.0f);
    float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
    float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
    m.m[1][2] = fmsubs(q.y, z2, wx);
    m.m[2][1] = fmadds(q.y, z2, wx);
    m.m[2][0] = fmsubs(q.x, z2, wy);
    m.m[0][2] = fmadds(q.x, z2, wy);
    m.m[0][1] = fmsubs(q.x, y2, wz);
    m.m[1][0] = fmadds(q.x, y2, wz);
    m.m[0][3] = m.m[1][3] = m.m[2][3] = 0.0f;
    return m;
}

Quat mtx_to_quat(const MathUtil *mu, const Mtx *m)
{
    Quat q;
    float trace = m->m[0][0] + m->m[1][1] + m->m[2][2];
    if (trace > 0.0f) {
        float root = mu_sqrt(mu, trace + 1.0f);
        float scale = 0.5f / root;
        q.w = 0.5f * root;
        q.x = scale * (m->m[2][1] - m->m[1][2]);
        q.y = scale * (m->m[0][2] - m->m[2][0]);
        q.z = scale * (m->m[1][0] - m->m[0][1]);
        return q;
    }
    static const int next[3] = {1, 2, 0};
    float s[4];
    int i = 0;
    if (m->m[1][1] > m->m[0][0]) i = 1;
    if (m->m[2][2] > m->m[i][i]) i = 2;
    int j = next[i], k = next[j];
    float root = mu_sqrt(mu, m->m[i][i] - (m->m[j][j] + m->m[k][k]) + 1.0f);
    s[i] = 0.5f * root;
    if (root != 0.0f) root = 0.5f / root;
    s[3] = root * (m->m[k][j] - m->m[j][k]);
    s[j] = root * (m->m[j][i] + m->m[i][j]);
    s[k] = root * (m->m[k][i] + m->m[i][k]);
    q.x = s[0];
    q.y = s[1];
    q.z = s[2];
    q.w = s[3];
    return q;
}

void mtx_to_euler_yxz(const MathUtil *mu, const Mtx *m, int16_t *rot_y, int16_t *rot_x, int16_t *rot_z)
{
    Vec forward = {0.0f, 0.0f, -1.0f}, up = {0.0f, 1.0f, 0.0f};
    forward = mtx_tf_vec(m, forward);
    up = mtx_tf_vec(m, up);
    *rot_x = mu_atan2(mu, forward.y, mu_sqrt(mu, sum_sq2(forward.x, forward.z)));
    *rot_y = wrap_s16(mu_atan2(mu, forward.x, forward.z) - 0x8000);
    Mtx r = mtx_from_rotate_y(mu, *rot_y);
    mtx_rotate_x(mu, &r, *rot_x);
    up = mtx_rigid_inv_tf_vec(&r, up);
    *rot_z = wrap_s16(-mu_atan2(mu, up.x, up.y));
}

Quat quat_from_axis_angle(const MathUtil *mu, Vec axis, int16_t angle)
{
    Quat q = {0.0f, 0.0f, 0.0f, 1.0f};
    int16_t half = (int16_t)(angle >> 1);
    float sq = vec_sq_len(axis);
    if (sq < FLT_EPSILON) return q;
    float k = mu_rsqrt(mu, sq) * mu_sin(mu, half);
    q.x = axis.x * k;
    q.y = axis.y * k;
    q.z = axis.z * k;
    q.w = mu_sin(mu, wrap_s16(half + 0x4000));
    return q;
}

void quat_normalize(const MathUtil *mu, Quat *q)
{
    float sq = q->x * q->x + q->y * q->y + q->z * q->z + q->w * q->w;
    float inv = sq > 0.0f ? mu_rsqrt(mu, sq) : 1.0f;
    q->x *= inv;
    q->y *= inv;
    q->z *= inv;
    q->w *= inv;
}

Quat quat_from_dirs(const MathUtil *mu, Vec start, Vec end)
{
    Quat q = {0.0f, 0.0f, 0.0f, 1.0f};
    float d = start.x * end.x + start.y * end.y + start.z * end.z;
    if (d > 0.99998998642f) return q;
    float x, y, z;
    if (d < -0.99998998642f) {
        x = 0.0f;
        y = start.x;
        z = -start.y;
        if ((double)mu_sqrt(mu, y * y + z * z) < 0.000001) {
            x = -start.z;
            y = 0.0f;
            z = start.x;
        }
        float k = mu_rsqrt(mu, x * x + y * y + z * z);
        q.x = x * k;
        q.y = y * k;
        q.z = z * k;
        q.w = 0.0f;
        return q;
    }
    x = start.y * end.z - start.z * end.y;
    y = start.z * end.x - start.x * end.z;
    z = start.x * end.y - start.y * end.x;
    float k = mu_rsqrt(mu, x * x + y * y + z * z);
    x *= k;
    y *= k;
    z *= k;
    k = mu_sqrt(mu, 0.5f * (1.0f - d));
    q.x = x * k;
    q.y = y * k;
    q.z = z * k;
    q.w = mu_sqrt(mu, 0.5f * (1.0f + d));
    return q;
}
