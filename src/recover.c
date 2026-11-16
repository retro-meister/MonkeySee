#include <stdlib.h>
#include <string.h>

#include "recover.h"

int recover_sticks(int game, int16_t camera_yaw, Tilt previous, Tilt recorded,
                   StickInput *candidates, int capacity)
{
    int count = 0;
    for (int x = -60; x <= 60; x++)
        for (int y = -60; y <= 60; y++) {
            StickInput stick = {(int8_t)x, (int8_t)y};
            Tilt tilt = stick_tilt(game, camera_yaw, previous, stick);
            if (tilt.x != recorded.x || tilt.z != recorded.z) continue;
            if (candidates && count < capacity) candidates[count] = stick;
            count++;
        }
    return count;
}

int recover_sticks_smb2(int game, int16_t camera_yaw, Vec up, Tilt recorded, uint16_t tilt_z_mask,
                        StickInput *candidates, int capacity)
{
    int count = 0;
    for (int x = -60; x <= 60; x++)
        for (int y = -60; y <= 60; y++) {
            StickInput stick = {(int8_t)x, (int8_t)y};
            Vec next_up = up;
            Tilt tilt = stick_tilt_smb2(game, camera_yaw, &next_up, stick);
            if (tilt.x != recorded.x || ((uint16_t)tilt.z & tilt_z_mask) != ((uint16_t)recorded.z & tilt_z_mask))
                continue;
            if (candidates && count < capacity) candidates[count] = stick;
            count++;
        }
    return count;
}

static const char *recover_smb1(Sim *sim, const Replay *r, RecoveredFrame *frames, int *recovered, Mismatch *mismatch)
{
    *mismatch = (Mismatch){0};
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
            out->candidates = recover_sticks(sim->game, out->camera_yaw, world.tilt, recorded, &out->stick, 1);
            if (!out->candidates) { mismatch->kind = MISMATCH_TILT; break; }
            world_step(sim->game, &world, out->camera_yaw, out->stick, 1);
            out->tilt = world.tilt;
        } else {
            if (reset) world_reset(&world);
            else world_step(sim->game, &world, out->camera_yaw, (StickInput){0, 0}, 0);
            out->tilt = world.tilt;
            if (out->tilt.x != recorded.x || out->tilt.z != recorded.z) { mismatch->kind = MISMATCH_TILT; break; }
            out->candidates = 121 * 121;
        }
        sim_step(sim, out->tilt.x, out->tilt.z);
        if (!verify_frame(sim->game, &sim->recorded, f, recon, mismatch)) break;
        *recovered = i + 1;
    }
    return NULL;
}

static int same_tilt(Tilt tilt, const ReplayFrame *frame)
{
    return tilt.x == frame->tilt_x &&
           (((uint16_t)tilt.z ^ (uint16_t)frame->tilt_z) & frame->tilt_z_mask) == 0;
}

static const char *recover_smb2(Sim *sim, const Replay *r, RecoveredFrame *frames, int ready_frames,
                               int *recovered, Mismatch *mismatch)
{
    *recovered = 0;
    *mismatch = (Mismatch){0};
    const char *err = sim_ready_duration(sim, r->stage_timer - r->frame_count, ready_frames);
    if (err) return err;
    size_t group_bytes = (sim->stage->group_count ? (size_t)sim->stage->group_count : 1) * sizeof *sim->groups;
    GroupState *trial_groups = malloc(2 * group_bytes);
    if (!trial_groups) return "out of memory";
    GroupState *selected_groups = (GroupState *)((unsigned char *)trial_groups + group_bytes);
    StickInput candidates[121 * 121];
    World world;
    world_reset(&world);
    float recon[3] = {r->start[0], r->start[1], r->start[2]};
    for (int i = 0; i < r->frame_count; i++) {
        mismatch->frame = i;
        const ReplayFrame *f = &r->frames[i];
        RecoveredFrame local = {0};
        RecoveredFrame *out = frames ? &frames[i] : &local;
        *out = (RecoveredFrame){0};
        out->camera_yaw = sim->camera.yaw;
        out->input_applied = i != 0 && !(sim->ball.flags & BALL_FLAG_GOAL);
        if (!out->input_applied) {
            if (i == 0) world_reset(&world);
            else world_step(sim->game, &world, sim->camera.yaw, (StickInput){0, 0}, 0);
            out->tilt = world.tilt;
            out->candidates = 121 * 121;
            if (!same_tilt(world.tilt, f)) { mismatch->kind = MISMATCH_TILT; break; }
            sim_step_world(sim, &world);
            if (!verify_frame(sim->game, &sim->recorded, f, recon, mismatch)) break;
        } else {
            int count = recover_sticks_smb2(sim->game, sim->camera.yaw, world.up,
                                            (Tilt){f->tilt_x, f->tilt_z}, f->tilt_z_mask,
                                            candidates, 121 * 121);
            out->candidates = count;
            if (!count) { mismatch->kind = MISMATCH_TILT; break; }
            if (count == 1) {
                out->stick = candidates[0];
                world_step(sim->game, &world, sim->camera.yaw, out->stick, 1);
                out->tilt = world.tilt;
                sim_step_world(sim, &world);
                if (!verify_frame(sim->game, &sim->recorded, f, recon, mismatch)) break;
            } else {
                Sim selected;
                World selected_world;
                float selected_recon[3];
                int matches = 0;
                for (int c = 0; c < count; c++) {
                    Sim trial = *sim;
                    trial.groups = trial_groups;
                    memcpy(trial.groups, sim->groups, group_bytes);
                    World next = world;
                    world_step(sim->game, &next, sim->camera.yaw, candidates[c], 1);
                    sim_step_world(&trial, &next);
                    float next_recon[3];
                    memcpy(next_recon, recon, sizeof next_recon);
                    if (!verify_frame(sim->game, &trial.recorded, f, next_recon, mismatch)) continue;
                    matches++;
                    if (matches == 1) {
                        selected = trial;
                        selected_world = next;
                        memcpy(selected_groups, trial.groups, group_bytes);
                        memcpy(selected_recon, next_recon, sizeof selected_recon);
                        out->stick = candidates[c];
                    }
                }
                if (!matches) break;
                out->candidates = matches;
                if (matches > 1) {
                    mismatch->kind = MISMATCH_AMBIGUOUS;
                    mismatch->candidates = matches;
                    break;
                }
                GroupState *groups = sim->groups;
                *sim = selected;
                sim->groups = groups;
                memcpy(sim->groups, selected_groups, group_bytes);
                memcpy(recon, selected_recon, sizeof recon);
                world = selected_world;
                out->tilt = world.tilt;
            }
        }
        *recovered = i + 1;
    }
    free(trial_groups);
    return NULL;
}

const char *recover_replay(Sim *sim, const Replay *r, RecoveredFrame *frames, int *recovered, Mismatch *mismatch)
{
    if (sim->game == GAME_SMB1) return recover_smb1(sim, r, frames, recovered, mismatch);
    int stage_timer = r->stage_timer - r->frame_count;
    int ready_frames = stage_timer < 120 ? stage_timer : 120;
    const char *err = recover_smb2(sim, r, frames, ready_frames, recovered, mismatch);
    if (err || *recovered == r->frame_count || stage_timer < 360) return err;
    int best_count = *recovered;
    Mismatch best_mismatch = *mismatch;
    Sim best = *sim;
    size_t group_bytes = (sim->stage->group_count ? (size_t)sim->stage->group_count : 1) * sizeof *sim->groups;
    GroupState *best_groups = malloc(group_bytes);
    RecoveredFrame *best_frames = frames && best_count ? malloc((size_t)best_count * sizeof *frames) : NULL;
    if (!best_groups || (frames && best_count && !best_frames)) {
        free(best_groups);
        free(best_frames);
        return "out of memory";
    }
    memcpy(best_groups, sim->groups, group_bytes);
    if (best_frames) memcpy(best_frames, frames, (size_t)best_count * sizeof *frames);
    err = recover_smb2(sim, r, frames, 360, recovered, mismatch);
    if (err || *recovered <= best_count) {
        GroupState *groups = sim->groups;
        *sim = best;
        sim->groups = groups;
        memcpy(sim->groups, best_groups, group_bytes);
        if (best_frames) memcpy(frames, best_frames, (size_t)best_count * sizeof *frames);
        *recovered = best_count;
        *mismatch = best_mismatch;
        err = NULL;
    }
    free(best_groups);
    free(best_frames);
    return err;
}
