#include "recover.h"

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

int recover_sticks_smb2(const MathUtil *mu, int16_t camera_yaw, Vec up, Tilt recorded, uint16_t tilt_z_mask,
                        StickInput *candidates, int capacity)
{
    int count = 0;
    for (int x = -60; x <= 60; x++)
        for (int y = -60; y <= 60; y++) {
            StickInput stick = {(int8_t)x, (int8_t)y};
            Vec next_up = up;
            Tilt tilt = stick_tilt_smb2(mu, camera_yaw, &next_up, stick);
            if (tilt.x != recorded.x || ((uint16_t)tilt.z & tilt_z_mask) != ((uint16_t)recorded.z & tilt_z_mask))
                continue;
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
    World world;
    world_reset(&world);
    for (int i = 0; i < r->frame_count; i++) {
        mismatch->frame = i;
        const ReplayFrame *f = &r->frames[i];
        RecoveredFrame *out = &frames[i];
        *out = (RecoveredFrame){0};
        out->camera_yaw = sim->camera.yaw;
        int reset = i == 0 || (sim->bonus && sim->finished && sim->bonus_clear <= 1);
        out->input_applied = !reset && !(sim->ball.flags & BALL_FLAG_GOAL);
        Tilt recorded = {f->tilt_x, f->tilt_z};
        if (out->input_applied) {
            out->candidates = recover_sticks(sim->mu, out->camera_yaw, world.tilt, recorded, &out->stick, 1);
            if (!out->candidates) break;
            world_step(sim->mu, &world, out->camera_yaw, out->stick, 1);
            out->tilt = world.tilt;
        } else {
            if (reset) world_reset(&world);
            else world_step(sim->mu, &world, out->camera_yaw, (StickInput){0, 0}, 0);
            out->tilt = world.tilt;
            if (out->tilt.x != recorded.x || out->tilt.z != recorded.z) break;
            out->candidates = 121 * 121;
        }
        sim_step(sim, out->tilt.x, out->tilt.z);
        if (!verify_frame(&sim->recorded, f, recon, mismatch)) break;
        *recovered = i + 1;
    }
    return NULL;
}
