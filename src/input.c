#include <float.h>
#include <math.h>

#include "input.h"

#define STICK_WINDOW 3

static const int8_t response[STICK_TRAVEL_MAX + 1] = {
    0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  1,  1,  1,  1,  1,  1,  2,  2,  2,  2,  3,  3,
    3,  4,  4,  4,  5,  5,  5,  6,  6,  7,  7,  7,  8,  8,  9,  9,  10, 10, 11, 11, 12, 12, 13, 14, 14,
    15, 15, 16, 17, 17, 18, 19, 19, 20, 21, 22, 22, 23, 24, 25, 25, 26, 27, 28, 29, 29, 30, 31, 32, 33,
    34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 54, 55, 56, 57, 58, 60,
};

const int8_t stick_square_gate[8][2] = {
    {105, 0}, {105, 105}, {0, 105}, {-105, 105}, {-105, 0}, {-105, -105}, {0, -105}, {105, -105},
};

const int8_t stick_octagon_gate[8][2] = {
    {84, 0}, {59, 59}, {0, 84}, {-59, 59}, {-84, 0}, {-59, -59}, {0, -84}, {59, -59},
};

int stick_response(int travel)
{
    int n = travel < 0 ? -travel : travel;
    if (n > STICK_TRAVEL_MAX) n = STICK_TRAVEL_MAX;
    return travel < 0 ? -response[n] : response[n];
}

int stick_travel(int value)
{
    int target = value < 0 ? -value : value, n = 0;
    if (target == 0) return 0;
    while (n < STICK_TRAVEL_MAX && response[n] < target) n++;
    return value < 0 ? -n : n;
}

int stick_gate_map(const int8_t from[8][2], const int8_t to[8][2], float x, float y, float *out_x, float *out_y)
{
    for (int i = 0; i < 8; i++) {
        int j = (i + 1) % 8;
        float ax = from[i][0], ay = from[i][1];
        float bx = from[j][0], by = from[j][1];
        float det = ax * by - bx * ay;
        if (fabsf(det) < FLT_EPSILON) continue;
        det = 1.0f / det;
        float u = (by * x - bx * y) * det;
        float v = (-ay * x + ax * y) * det;
        if (u < 0.0f || v < 0.0f) continue;
        *out_x = u * to[i][0] + v * to[j][0];
        *out_y = u * to[i][1] + v * to[j][1];
        return 1;
    }
    return 0;
}

static int clamp_axis(int axis)
{
    return axis < -STICK_MAX ? -STICK_MAX : axis > STICK_MAX ? STICK_MAX : axis;
}

static int16_t smooth_tilt(int16_t previous, int16_t target)
{
    int16_t delta = wrap_s16((int)target - previous);
    return wrap_s16(fctiw((double)previous + 0.2 * (double)delta, ROUND_TOWARD_ZERO));
}

static Mtx stick_row(int16_t camera_yaw, int stick_y)
{
    float y = (float)((double)-clamp_axis(stick_y) / STICK_MAX);
    Mtx m = mtx_identity();
    mtx_rotate_y(&m, camera_yaw);
    mtx_rotate_x(&m, wrap_s16(fctiw(y * STICK_MAX_TILT, ROUND_TOWARD_ZERO)));
    return m;
}

static Vec stick_row_up(Mtx m, int stick_x)
{
    float x = (float)((double)clamp_axis(stick_x) / STICK_MAX);
    mtx_rotate_z(&m, wrap_s16(fctiw(-x * STICK_MAX_TILT, ROUND_TOWARD_ZERO)));
    return mtx_tf_vec(&m, (Vec){0.0f, 1.0f, 0.0f});
}

static Vec stick_up(int16_t camera_yaw, StickInput stick)
{
    return stick_row_up(stick_row(camera_yaw, stick.y), stick.x);
}

static Vec smooth_up(Vec up, Vec target)
{
    target.x = (float)((double)up.x + 0.2 * (double)(target.x - up.x));
    target.y = (float)((double)up.y + 0.2 * (double)(target.y - up.y));
    target.z = (float)((double)up.z + 0.2 * (double)(target.z - up.z));
    return target;
}

static int16_t up_tilt_z(int game, Vec up)
{
    return wrap_s16(-mu_atan2(up.x, mu_sqrt(game, sum_sq2(up.z, up.y))));
}

static Tilt up_tilt(int game, Vec up)
{
    return (Tilt){mu_atan2(up.z, up.y), up_tilt_z(game, up)};
}

Tilt stick_tilt(int game, int16_t camera_yaw, Tilt previous, StickInput stick)
{
    Tilt target = up_tilt(game, stick_up(camera_yaw, stick));
    return (Tilt){smooth_tilt(previous.x, target.x), smooth_tilt(previous.z, target.z)};
}

Tilt stick_tilt_smb2(int game, int16_t camera_yaw, Vec *up, StickInput stick)
{
    Vec target = smooth_up(*up, stick_up(camera_yaw, stick));
    Tilt tilt = up_tilt(game, target);
    vec_normalize_len(game, &target);
    *up = target;
    return tilt;
}

void world_reset(World *world)
{
    *world = (World){{0, 0}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
}

void world_set_tilt(World *world, Tilt tilt)
{
    world->tilt = tilt;
    Mtx m = mtx_identity();
    mtx_rotate_x(&m, tilt.x);
    mtx_rotate_z(&m, tilt.z);
    world->down = mtx_rigid_inv_tf_vec(&m, (Vec){0.0f, -1.0f, 0.0f});
}

void world_step(int game, World *world, int16_t camera_yaw, StickInput stick, int input_applied)
{
    if (input_applied && game == GAME_SMB2) {
        world->tilt = stick_tilt_smb2(game, camera_yaw, &world->up, stick);
        Quat q = quat_from_dirs(game, (Vec){0.0f, 1.0f, 0.0f}, world->up);
        Mtx m = mtx_from_quat(q);
        world->down = mtx_rigid_inv_tf_point(&m, (Vec){0.0f, -1.0f, 0.0f});
        return;
    }
    if (input_applied) world_set_tilt(world, stick_tilt(game, camera_yaw, world->tilt, stick));
    else world_set_tilt(world, (Tilt){smooth_tilt(world->tilt.x, 0), smooth_tilt(world->tilt.z, 0)});
}

static void stick_from_up(int16_t camera_yaw, const double t[3], int *stick_x, int *stick_y)
{
    double s16_to_rad = 3.14159265358979323846 / 32768.0;
    double yaw = camera_yaw * s16_to_rad;
    double vx = cos(yaw) * t[0] - sin(yaw) * t[2], vz = sin(yaw) * t[0] + cos(yaw) * t[2], vy = t[1];
    double rx = atan2(vz, vy), rz = atan2(-vx, sqrt(vy * vy + vz * vz));
    *stick_y = (int)lround(-rx / s16_to_rad * STICK_MAX / STICK_MAX_TILT);
    *stick_x = (int)lround(-rz / s16_to_rad * STICK_MAX / STICK_MAX_TILT);
}

static void tilt_direction(double tilt_x, double tilt_z, double d[3])
{
    double s16_to_rad = 3.14159265358979323846 / 32768.0;
    double a = tilt_x * s16_to_rad, b = -tilt_z * s16_to_rad;
    d[0] = sin(b);
    d[1] = cos(b) * cos(a);
    d[2] = cos(b) * sin(a);
}

static int estimate_stick_smb2(int16_t camera_yaw, Vec up, Tilt recorded, int *stick_x, int *stick_y)
{
    double d[3];
    tilt_direction(recorded.x, recorded.z, d);
    double u[3] = {up.x, up.y, up.z};
    double du = d[0] * u[0] + d[1] * u[1] + d[2] * u[2], uu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2];
    double disc = 1600.0 * du * du - 100.0 * (16.0 * uu - 1.0);
    if (disc < 0.0) return 0;
    double scale = (40.0 * du + sqrt(disc)) / 50.0;
    double t[3] = {5.0 * scale * d[0] - 4.0 * u[0], 5.0 * scale * d[1] - 4.0 * u[1], 5.0 * scale * d[2] - 4.0 * u[2]};
    stick_from_up(camera_yaw, t, stick_x, stick_y);
    return 1;
}

typedef struct {
    int game;
    int16_t camera_yaw;
    Tilt previous;
    Vec up;
    Tilt recorded;
    uint16_t tilt_z_mask;
} StickSearch;

static int search_sticks(const StickSearch *q, int x0, int x1, int y0, int y1, StickInput *candidates, int capacity,
                         int *on_edge)
{
    Mtx rows[STICK_STEPS];
    for (int y = y0; y <= y1; y++) rows[y + STICK_MAX] = stick_row(q->camera_yaw, y);
    int count = 0;
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++) {
            Vec up = stick_row_up(rows[y + STICK_MAX], x);
            if (q->game == GAME_SMB2) up = smooth_up(q->up, up);
            int16_t tilt_x = mu_atan2(up.z, up.y);
            if (q->game == GAME_SMB1) tilt_x = smooth_tilt(q->previous.x, tilt_x);
            if (tilt_x != q->recorded.x) continue;
            int16_t tilt_z = up_tilt_z(q->game, up);
            if (q->game == GAME_SMB1) tilt_z = smooth_tilt(q->previous.z, tilt_z);
            if (((uint16_t)tilt_z & q->tilt_z_mask) != ((uint16_t)q->recorded.z & q->tilt_z_mask)) continue;
            if ((x == x0 && x0 > -STICK_MAX) || (x == x1 && x1 < STICK_MAX) || (y == y0 && y0 > -STICK_MAX) ||
                (y == y1 && y1 < STICK_MAX))
                *on_edge = 1;
            if (candidates && count < capacity) candidates[count] = (StickInput){(int8_t)x, (int8_t)y};
            count++;
        }
    return count;
}

static int search_around(const StickSearch *q, int windowed, int sx, int sy, StickInput *candidates, int capacity)
{
    int on_edge = 0;
    int x0 = sx - STICK_WINDOW < -STICK_MAX ? -STICK_MAX : sx - STICK_WINDOW;
    int x1 = sx + STICK_WINDOW > STICK_MAX ? STICK_MAX : sx + STICK_WINDOW;
    int y0 = sy - STICK_WINDOW < -STICK_MAX ? -STICK_MAX : sy - STICK_WINDOW;
    int y1 = sy + STICK_WINDOW > STICK_MAX ? STICK_MAX : sy + STICK_WINDOW;
    if (windowed && x0 <= x1 && y0 <= y1) {
        int count = search_sticks(q, x0, x1, y0, y1, candidates, capacity, &on_edge);
        if (count && !on_edge) return count;
    }
    return search_sticks(q, -STICK_MAX, STICK_MAX, -STICK_MAX, STICK_MAX, candidates, capacity, &on_edge);
}

int recover_sticks(int game, int16_t camera_yaw, Tilt previous, Tilt recorded, StickInput *candidates, int capacity)
{
    StickSearch q = {game, camera_yaw, previous, {0.0f, 0.0f, 0.0f}, recorded, 0xFFFF};
    int sx, sy;
    double d[3];
    tilt_direction(previous.x + 5.0 * wrap_s16(recorded.x - previous.x), previous.z + 5.0 * wrap_s16(recorded.z - previous.z), d);
    stick_from_up(camera_yaw, d, &sx, &sy);
    return search_around(&q, 1, sx, sy, candidates, capacity);
}

int recover_sticks_smb2(int game, int16_t camera_yaw, Vec up, Tilt recorded, uint16_t tilt_z_mask,
                        StickInput *candidates, int capacity)
{
    StickSearch q = {game, camera_yaw, {0, 0}, up, recorded, tilt_z_mask};
    int sx = 0, sy = 0;
    int windowed = tilt_z_mask == 0xFFFF && estimate_stick_smb2(camera_yaw, up, recorded, &sx, &sy);
    return search_around(&q, windowed, sx, sy, candidates, capacity);
}
