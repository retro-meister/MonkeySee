#include "input.h"
#include "game.h"

static int clamp_axis(int axis)
{
    return axis < -60 ? -60 : axis > 60 ? 60 : axis;
}

static int16_t smooth_tilt(int16_t previous, int16_t target)
{
    int16_t delta = wrap_s16((int)target - previous);
    return wrap_s16(fctiw((double)previous + 0.2 * (double)delta, ROUND_TOWARD_ZERO));
}

static Vec stick_up(const MathUtil *mu, int16_t camera_yaw, StickInput stick)
{
    float x = (float)((double)clamp_axis(stick.x) / 60.0);
    float y = (float)((double)-clamp_axis(stick.y) / 60.0);
    int16_t rx = wrap_s16(fctiw(y * 4187.0f, ROUND_TOWARD_ZERO));
    int16_t rz = wrap_s16(fctiw(-x * 4187.0f, ROUND_TOWARD_ZERO));
    Mtx m = mtx_identity();
    mtx_rotate_y(mu, &m, camera_yaw);
    mtx_rotate_x(mu, &m, rx);
    mtx_rotate_z(mu, &m, rz);
    return mtx_tf_vec(&m, (Vec){0.0f, 1.0f, 0.0f});
}

static Tilt up_tilt(const MathUtil *mu, Vec up)
{
    int16_t x = mu_atan2(mu, up.z, up.y);
    int16_t z = wrap_s16(-mu_atan2(mu, up.x, mu_sqrt(mu, sum_sq2(up.z, up.y))));
    return (Tilt){x, z};
}

Tilt stick_tilt(const MathUtil *mu, int16_t camera_yaw, Tilt previous, StickInput stick)
{
    Tilt target = up_tilt(mu, stick_up(mu, camera_yaw, stick));
    return (Tilt){smooth_tilt(previous.x, target.x), smooth_tilt(previous.z, target.z)};
}

Tilt stick_tilt_smb2(const MathUtil *mu, int16_t camera_yaw, Vec *up, StickInput stick)
{
    Vec target = stick_up(mu, camera_yaw, stick);
    target.x = (float)((double)up->x + 0.2 * (double)(target.x - up->x));
    target.y = (float)((double)up->y + 0.2 * (double)(target.y - up->y));
    target.z = (float)((double)up->z + 0.2 * (double)(target.z - up->z));
    Tilt tilt = up_tilt(mu, target);
    vec_normalize_len(mu, &target);
    *up = target;
    return tilt;
}

void world_reset(World *world)
{
    *world = (World){{0, 0}, {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
}

void world_step(const MathUtil *mu, World *world, int16_t camera_yaw, StickInput stick, int input_applied)
{
    if (input_applied && mu->game == GAME_SMB2) {
        world->tilt = stick_tilt_smb2(mu, camera_yaw, &world->up, stick);
        Quat q = quat_from_dirs(mu, (Vec){0.0f, 1.0f, 0.0f}, world->up);
        Mtx m = mtx_from_quat(q);
        world->down = mtx_rigid_inv_tf_point(&m, (Vec){0.0f, -1.0f, 0.0f});
        return;
    }
    if (input_applied) world->tilt = stick_tilt(mu, camera_yaw, world->tilt, stick);
    else world->tilt = (Tilt){smooth_tilt(world->tilt.x, 0), smooth_tilt(world->tilt.z, 0)};
    Mtx m = mtx_identity();
    mtx_rotate_x(mu, &m, world->tilt.x);
    mtx_rotate_z(mu, &m, world->tilt.z);
    world->down = mtx_rigid_inv_tf_vec(&m, (Vec){0.0f, -1.0f, 0.0f});
}
