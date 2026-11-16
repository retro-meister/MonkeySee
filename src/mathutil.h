#ifndef MONKEYSEE_MATHUTIL_H
#define MONKEYSEE_MATHUTIL_H

#include <math.h>
#include <stdint.h>

#include "iso.h"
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

#define SIN_TABLE_SIZE 0x4001
#define ATAN_TABLE_SIZE 0x2000

typedef struct {
    int game;
    float sin[SIN_TABLE_SIZE];
    float atan[ATAN_TABLE_SIZE];
} MathUtil;

const char *mathutil_load(Iso *iso, MathUtil *m);
float mu_sin(const MathUtil *m, int16_t angle);
void mu_sin_cos(const MathUtil *m, int16_t angle, float *sin_out, float *cos_out);
int16_t mu_atan2(const MathUtil *m, double y, double x);
float mu_sqrt(const MathUtil *m, double n);
float mu_rsqrt(const MathUtil *m, double n);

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
float vec_len(const MathUtil *mu, Vec v);
void vec_set_len(const MathUtil *mu, Vec *v, float len);
float vec_normalize_len(const MathUtil *mu, Vec *v);
void vec_normalize_sdk(Vec *v);
float vec_dot_normalized(const MathUtil *mu, Vec a, Vec b);

Mtx mtx_identity(void);
Mtx mtx_from_rotate_y(const MathUtil *mu, int16_t angle);
Mtx mtx_translation(Vec p);
void mtx_rotate_x(const MathUtil *mu, Mtx *m, int16_t angle);
void mtx_rotate_y(const MathUtil *mu, Mtx *m, int16_t angle);
void mtx_rotate_z(const MathUtil *mu, Mtx *m, int16_t angle);
void mtx_translate(Mtx *m, Vec p);
Mtx mtx_mult(const Mtx *a, const Mtx *b);
Vec mtx_tf_point(const Mtx *m, Vec v);
Vec mtx_tf_vec(const Mtx *m, Vec v);
Vec mtx_rigid_inv_tf_point(const Mtx *m, Vec v);
Vec mtx_rigid_inv_tf_vec(const Mtx *m, Vec v);
void mtx_normalize_basis(const MathUtil *mu, Mtx *m);
Mtx mtx_from_quat(Quat q);
Quat mtx_to_quat(const MathUtil *mu, const Mtx *m);
void mtx_to_euler_yxz(const MathUtil *mu, const Mtx *m, int16_t *rot_y, int16_t *rot_x, int16_t *rot_z);

Quat quat_from_axis_angle(const MathUtil *mu, Vec axis, int16_t angle);
void quat_normalize(const MathUtil *mu, Quat *q);
Quat quat_from_dirs(const MathUtil *mu, Vec start, Vec end);

#endif
