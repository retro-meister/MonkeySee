#include "input.h"

static int clamp_axis(int axis)
{
    return axis < -60 ? -60 : axis > 60 ? 60 : axis;
}

static int16_t smooth_tilt(int16_t previous, int16_t target)
{
    int16_t delta = wrap_s16((int)target - previous);
    return wrap_s16(fctiw((double)previous + 0.2 * (double)delta, ROUND_TOWARD_ZERO));
}

static Mtx stick_row(int16_t camera_yaw, int stick_y)
{
    float y = (float)((double)-clamp_axis(stick_y) / 60.0);
    Mtx m = mtx_identity();
    mtx_rotate_y(&m, camera_yaw);
    mtx_rotate_x(&m, wrap_s16(fctiw(y * 4187.0f, ROUND_TOWARD_ZERO)));
    return m;
}

static Vec stick_row_up(Mtx m, int stick_x)
{
    float x = (float)((double)clamp_axis(stick_x) / 60.0);
    mtx_rotate_z(&m, wrap_s16(fctiw(-x * 4187.0f, ROUND_TOWARD_ZERO)));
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

static int search_sticks_smb2(int game, const Mtx *rows, Vec up, Tilt recorded, uint16_t tilt_z_mask, int x0, int x1,
                              int y0, int y1, StickInput *candidates, int capacity, int *on_edge)
{
    int count = 0;
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++) {
            Vec target = smooth_up(up, stick_row_up(rows[y + 60], x));
            if (mu_atan2(target.z, target.y) != recorded.x) continue;
            if (((uint16_t)up_tilt_z(game, target) & tilt_z_mask) != ((uint16_t)recorded.z & tilt_z_mask)) continue;
            if ((x == x0 && x0 > -60) || (x == x1 && x1 < 60) || (y == y0 && y0 > -60) || (y == y1 && y1 < 60)) *on_edge = 1;
            if (candidates && count < capacity) candidates[count] = (StickInput){(int8_t)x, (int8_t)y};
            count++;
        }
    return count;
}

static void stick_from_up(int16_t camera_yaw, const double t[3], int *stick_x, int *stick_y)
{
    double s16_to_rad = 3.14159265358979323846 / 32768.0;
    double yaw = camera_yaw * s16_to_rad;
    double vx = cos(yaw) * t[0] - sin(yaw) * t[2], vz = sin(yaw) * t[0] + cos(yaw) * t[2], vy = t[1];
    double rx = atan2(vz, vy), rz = atan2(-vx, sqrt(vy * vy + vz * vz));
    *stick_y = (int)lround(-rx / s16_to_rad * 60.0 / 4187.0);
    *stick_x = (int)lround(-rz / s16_to_rad * 60.0 / 4187.0);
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

static int search_sticks_smb1(int game, const Mtx *rows, Tilt previous, Tilt recorded, int x0, int x1, int y0, int y1,
                              StickInput *candidates, int capacity, int *on_edge)
{
    int count = 0;
    for (int x = x0; x <= x1; x++)
        for (int y = y0; y <= y1; y++) {
            Vec up = stick_row_up(rows[y + 60], x);
            if (smooth_tilt(previous.x, mu_atan2(up.z, up.y)) != recorded.x) continue;
            if (smooth_tilt(previous.z, up_tilt_z(game, up)) != recorded.z) continue;
            if ((x == x0 && x0 > -60) || (x == x1 && x1 < 60) || (y == y0 && y0 > -60) || (y == y1 && y1 < 60)) *on_edge = 1;
            if (candidates && count < capacity) candidates[count] = (StickInput){(int8_t)x, (int8_t)y};
            count++;
        }
    return count;
}

int recover_sticks(int game, int16_t camera_yaw, Tilt previous, Tilt recorded, StickInput *candidates, int capacity)
{
    Mtx rows[121];
    int on_edge = 0, sx, sy;
    double d[3];
    tilt_direction(previous.x + 5.0 * wrap_s16(recorded.x - previous.x), previous.z + 5.0 * wrap_s16(recorded.z - previous.z), d);
    stick_from_up(camera_yaw, d, &sx, &sy);
    int x0 = sx - 3 < -60 ? -60 : sx - 3, x1 = sx + 3 > 60 ? 60 : sx + 3;
    int y0 = sy - 3 < -60 ? -60 : sy - 3, y1 = sy + 3 > 60 ? 60 : sy + 3;
    if (x0 <= x1 && y0 <= y1) {
        for (int y = y0; y <= y1; y++) rows[y + 60] = stick_row(camera_yaw, y);
        int count = search_sticks_smb1(game, rows, previous, recorded, x0, x1, y0, y1, candidates, capacity, &on_edge);
        if (count && !on_edge) return count;
    }
    for (int y = -60; y <= 60; y++) rows[y + 60] = stick_row(camera_yaw, y);
    return search_sticks_smb1(game, rows, previous, recorded, -60, 60, -60, 60, candidates, capacity, &on_edge);
}

int recover_sticks_smb2(int game, int16_t camera_yaw, Vec up, Tilt recorded, uint16_t tilt_z_mask,
                        StickInput *candidates, int capacity)
{
    Mtx rows[121];
    int sx, sy, on_edge = 0;
    if (tilt_z_mask == 0xFFFF && estimate_stick_smb2(camera_yaw, up, recorded, &sx, &sy)) {
        int x0 = sx - 3 < -60 ? -60 : sx - 3, x1 = sx + 3 > 60 ? 60 : sx + 3;
        int y0 = sy - 3 < -60 ? -60 : sy - 3, y1 = sy + 3 > 60 ? 60 : sy + 3;
        if (x0 <= x1 && y0 <= y1) {
            for (int y = y0; y <= y1; y++) rows[y + 60] = stick_row(camera_yaw, y);
            int count = search_sticks_smb2(game, rows, up, recorded, tilt_z_mask, x0, x1, y0, y1, candidates, capacity,
                                           &on_edge);
            if (count && !on_edge) return count;
        }
    }
    for (int y = -60; y <= 60; y++) rows[y + 60] = stick_row(camera_yaw, y);
    return search_sticks_smb2(game, rows, up, recorded, tilt_z_mask, -60, 60, -60, 60, candidates, capacity, &on_edge);
}
