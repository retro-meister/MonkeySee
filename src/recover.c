#include <stdlib.h>
#include <string.h>

#include "recover.h"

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
            out->candidates = STICK_PAIRS;
        }
        sim_step(sim, out->tilt.x, out->tilt.z);
        if (!verify_frame(sim->game, !r->crc_ok, &sim->recorded, f, recon, mismatch)) break;
        *recovered = i + 1;
    }
    return NULL;
}

static int same_tilt(Tilt tilt, const ReplayFrame *frame)
{
    return tilt.x == frame->tilt_x &&
           (((uint16_t)tilt.z ^ (uint16_t)frame->tilt_z) & frame->tilt_z_mask) == 0;
}

static int choose_candidate(Sim *sim, Sim *trial, Sim *selected, World *world, const ReplayFrame *f, int damaged_save,
                            const StickInput *candidates, int count, float recon[3], Mismatch *mismatch,
                            RecoveredFrame *out)
{
    World selected_world = *world;
    float selected_recon[3];
    int selected_damaged = mismatch->damaged_rotations;
    Mismatch failure = *mismatch;
    int matches = 0;
    for (int c = 0; c < count; c++) {
        sim_copy(trial, sim);
        World next = *world;
        world_step(sim->game, &next, sim->camera.yaw, candidates[c], 1);
        sim_step_world(trial, &next);
        float next_recon[3] = {recon[0], recon[1], recon[2]};
        Mismatch result = *mismatch;
        if (!verify_frame(sim->game, damaged_save, &trial->recorded, f, next_recon, &result)) {
            if (c == 0) failure = result;
            continue;
        }
        if (++matches > 1) continue;
        sim_copy(selected, trial);
        selected_world = next;
        selected_damaged = result.damaged_rotations;
        memcpy(selected_recon, next_recon, sizeof selected_recon);
        out->stick = candidates[c];
    }
    out->candidates = matches;
    if (!matches) {
        *mismatch = failure;
        return 0;
    }
    if (matches > 1) {
        mismatch->kind = MISMATCH_AMBIGUOUS;
        mismatch->candidates = matches;
        return 0;
    }
    sim_copy(sim, selected);
    mismatch->damaged_rotations = selected_damaged;
    memcpy(recon, selected_recon, sizeof selected_recon);
    *world = selected_world;
    out->tilt = world->tilt;
    return 1;
}

static const char *recover_smb2(Sim *sim, const Replay *r, RecoveredFrame *frames, int ready_frames,
                               int *recovered, Mismatch *mismatch)
{
    *recovered = 0;
    *mismatch = (Mismatch){0};
    const char *err = sim_ready_duration(sim, r->stage_timer - r->frame_count, ready_frames);
    if (err) return err;
    Sim trial = {0}, selected = {0};
    err = sim_clone(&trial, sim);
    if (!err) err = sim_clone(&selected, sim);
    if (err) {
        sim_free(&trial);
        sim_free(&selected);
        return err;
    }
    StickInput candidates[STICK_PAIRS];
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
            out->candidates = STICK_PAIRS;
            if (!same_tilt(world.tilt, f)) { mismatch->kind = MISMATCH_TILT; break; }
        } else {
            int count = recover_sticks_smb2(sim->game, sim->camera.yaw, world.up, (Tilt){f->tilt_x, f->tilt_z},
                                            f->tilt_z_mask, candidates, STICK_PAIRS);
            out->candidates = count;
            if (!count) { mismatch->kind = MISMATCH_TILT; break; }
            if (count > 1) {
                if (!choose_candidate(sim, &trial, &selected, &world, f, !r->crc_ok, candidates, count, recon, mismatch, out))
                    break;
                *recovered = i + 1;
                continue;
            }
            out->stick = candidates[0];
            world_step(sim->game, &world, sim->camera.yaw, out->stick, 1);
            out->tilt = world.tilt;
        }
        sim_step_world(sim, &world);
        if (!verify_frame(sim->game, !r->crc_ok, &sim->recorded, f, recon, mismatch)) break;
        *recovered = i + 1;
    }
    sim_free(&trial);
    sim_free(&selected);
    return NULL;
}

const char *recover_replay(Sim *sim, const Replay *r, RecoveredFrame *frames, int *recovered, Mismatch *mismatch)
{
    if (sim->game == GAME_SMB1) return recover_smb1(sim, r, frames, recovered, mismatch);
    int stage_timer = r->stage_timer - r->frame_count;
    int ready_frames = stage_timer < SIM_READY_RETRY ? stage_timer : SIM_READY_RETRY;
    const char *err = recover_smb2(sim, r, frames, ready_frames, recovered, mismatch);
    if (err || *recovered == r->frame_count || stage_timer < SIM_READY_FIRST_ENTRY) return err;
    int best_count = *recovered;
    Mismatch best_mismatch = *mismatch;
    Sim best;
    err = sim_clone(&best, sim);
    RecoveredFrame *best_frames = frames && best_count ? malloc((size_t)best_count * sizeof *frames) : NULL;
    if (!err && frames && best_count && !best_frames) err = "out of memory";
    if (err) {
        sim_free(&best);
        free(best_frames);
        return err;
    }
    if (best_frames) memcpy(best_frames, frames, (size_t)best_count * sizeof *frames);
    err = recover_smb2(sim, r, frames, SIM_READY_FIRST_ENTRY, recovered, mismatch);
    if (err || *recovered <= best_count) {
        sim_copy(sim, &best);
        if (best_frames) memcpy(frames, best_frames, (size_t)best_count * sizeof *frames);
        *recovered = best_count;
        *mismatch = best_mismatch;
        err = NULL;
    }
    sim_free(&best);
    free(best_frames);
    return err;
}
