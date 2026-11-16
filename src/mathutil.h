#ifndef MONKEYSEE_MATHUTIL_H
#define MONKEYSEE_MATHUTIL_H

#include <math.h>
#include <stdint.h>

#include "game.h"
#include "vec.h"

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

float mu_sin(int16_t angle);
void mu_sin_cos(int16_t angle, float *sin_out, float *cos_out);
int16_t mu_atan2(double y, double x);
float mu_sqrt(int game, double n);
float mu_rsqrt(int game, double n);

static inline float sum_sq2(float a, float b)
{
    return fmadds(b, b, a * a);
}

static inline float vec_sq_len(Vec v)
{
    return fmadds(v.z, v.z, fmadds(v.y, v.y, v.x * v.x));
}

static inline float vec_dot(Vec a, Vec b)
{
    return fmadds(a.z, b.z, fmadds(a.y, b.y, a.x * b.x));
}

Vec vec_cross(Vec a, Vec b);
float vec_len(int game, Vec v);
void vec_set_len(int game, Vec *v, float len);
float vec_normalize_len(int game, Vec *v);
void vec_normalize_sdk(Vec *v);
float vec_dot_normalized(int game, Vec a, Vec b);

Mtx mtx_identity(void);
Mtx mtx_from_rotate_y(int16_t angle);
Mtx mtx_translation(Vec p);
void mtx_rotate_x(Mtx *m, int16_t angle);
void mtx_rotate_y(Mtx *m, int16_t angle);
void mtx_rotate_z(Mtx *m, int16_t angle);
void mtx_translate(Mtx *m, Vec p);
Mtx mtx_mult(const Mtx *a, const Mtx *b);
Vec mtx_tf_point(const Mtx *m, Vec v);
Vec mtx_tf_vec(const Mtx *m, Vec v);
Vec mtx_rigid_inv_tf_point(const Mtx *m, Vec v);
Vec mtx_rigid_inv_tf_vec(const Mtx *m, Vec v);
void mtx_normalize_basis(int game, Mtx *m);
Mtx mtx_from_quat(Quat q);
Quat mtx_to_quat(int game, const Mtx *m);
void mtx_to_euler_yxz(int game, const Mtx *m, int16_t *rot_y, int16_t *rot_x, int16_t *rot_z);

Quat quat_from_axis_angle(int game, Vec axis, int16_t angle);
Quat quat_mult(Quat a, Quat b);
void quat_normalize(int game, Quat *q);
Quat quat_from_dirs(int game, Vec start, Vec end);

#endif
