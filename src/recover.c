#include "recover.h"

static int clamp_axis(int axis)
{
    return axis < -60 ? -60 : axis > 60 ? 60 : axis;
}

static int16_t smooth_tilt(int16_t previous, int16_t target)
{
    int16_t delta = wrap_s16((int)target - previous);
    return wrap_s16(fctiw((double)previous + 0.2 * (double)delta, ROUND_TOWARD_ZERO));
}

Tilt stick_tilt(const MathUtil *mu, int16_t camera_yaw, Tilt previous, StickInput stick)
{
    float x = (float)((double)clamp_axis(stick.x) / 60.0);
    float y = (float)((double)-clamp_axis(stick.y) / 60.0);
    int16_t rx = wrap_s16(fctiw(y * 4187.0f, ROUND_TOWARD_ZERO));
    int16_t rz = wrap_s16(fctiw(-x * 4187.0f, ROUND_TOWARD_ZERO));
    Mtx m = mtx_identity();
    mtx_rotate_y(mu, &m, camera_yaw);
    mtx_rotate_x(mu, &m, rx);
    mtx_rotate_z(mu, &m, rz);
    Vec up = mtx_tf_vec(&m, (Vec){0.0f, 1.0f, 0.0f});
    int16_t target_x = mu_atan2(mu, up.z, up.y);
    int16_t target_z = wrap_s16(-mu_atan2(mu, up.x, mu_sqrt(mu, sum_sq2(up.z, up.y))));
    return (Tilt){smooth_tilt(previous.x, target_x), smooth_tilt(previous.z, target_z)};
}

int recover_sticks(const MathUtil *mu, int16_t camera_yaw, Tilt previous, Tilt recorded,
                   StickInput *candidates, int capacity)
{
    int count = 0;
    for (int x = -60; x <= 60; x++)
        for (int y = -60; y <= 60; y++) {
            StickInput stick = {(int8_t)x, (int8_t)y};
            Tilt tilt = stick_tilt(mu, camera_yaw, previous, stick);
            if (tilt.x != recorded.x || tilt.z != recorded.z) continue;
            if (candidates && count < capacity) candidates[count] = stick;
            count++;
        }
    return count;
}

const char *recover_replay(Sim *sim, const Replay *r, RecoveredFrame *frames, int *recovered, Mismatch *mismatch)
{
    *recovered = 0;
    float recon[3] = {r->start[0], r->start[1], r->start[2]};
    const char *err = sim_ready(sim, r->stage_timer - r->frame_count);
    if (err) return err;
    Tilt previous = {0, 0};
    for (int i = 0; i < r->frame_count; i++) {
        mismatch->frame = i;
        const ReplayFrame *f = &r->frames[i];
        RecoveredFrame *out = &frames[i];
        *out = (RecoveredFrame){0};
        out->camera_yaw = sim->camera.yaw;
        int world_reset = i == 0 || (sim->bonus && sim->finished && sim->bonus_clear <= 1);
        out->input_applied = !world_reset && !(sim->ball.flags & BALL_FLAG_GOAL);
        Tilt recorded = {f->tilt_x, f->tilt_z};
        if (out->input_applied) {
            out->candidates = recover_sticks(sim->mu, out->camera_yaw, previous, recorded, &out->stick, 1);
            if (!out->candidates) break;
            out->tilt = stick_tilt(sim->mu, out->camera_yaw, previous, out->stick);
        } else {
            out->tilt = world_reset ? (Tilt){0, 0}
                                   : (Tilt){smooth_tilt(previous.x, 0), smooth_tilt(previous.z, 0)};
            if (out->tilt.x != recorded.x || out->tilt.z != recorded.z) break;
            out->candidates = 121 * 121;
        }
        sim_step(sim, out->tilt.x, out->tilt.z);
        if (!verify_frame(&sim->recorded, f, recon, mismatch)) break;
        previous = out->tilt;
        *recovered = i + 1;
    }
    return NULL;
}
