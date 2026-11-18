#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "recover.h"

#define VERIFY_FLAGS                                                                                         \
    (BALL_FLAG_COLLIDED | BALL_FLAG_EDGE | BALL_FLAG_HARD_HIT | BALL_FLAG_5 | BALL_FLAG_6 | BALL_FLAG_NO_GRAVITY |      \
     BALL_FLAG_REVERSE_GRAVITY | BALL_FLAG_GOAL_SLOWDOWN | BALL_FLAG_FALLOUT | BALL_FLAG_GOAL | BALL_FLAG_HIT_EARLY |    \
     BALL_FLAG_HIT_HARDEST | BALL_FLAG_HIT_HARD | BALL_FLAG_HIT_MEDIUM | BALL_FLAG_HIT_SOFT)

#define POSITION_SCALE 16383.5f
#define POSITION_STEP 0.00006103702f
#define TELEPORT_HELD_FRAMES 4
#define TELEPORT_MIN_JUMP 20
#define JITTER_HELD_FRAMES 3
#define JITTER_MIN_JUMP 8
#define JITTER_FULL_JUMP 30
#define JITTER_RIM 54
#define JITTER_CENTRE 2
#define JITTER_MIN_FRAMES 300

static int16_t encode_delta(float pos, float recon, float scale)
{
    int32_t d = fctiw(scale * (pos - recon), ROUND_TOWARD_ZERO);
    if (d < -32767) d = -32767;
    if (d > 32767) d = 32767;
    return (int16_t)d;
}

static int8_t encode_normal(float n)
{
    int32_t v = fctiw(127.0f * n, ROUND_TOWARD_ZERO) & 0xFF;
    return (int8_t)(v > 127 ? v - 256 : v);
}

static int8_t encode_hardest_speed(float speed)
{
    int32_t v = fctiw(speed * 127.0f, ROUND_TOWARD_ZERO);
    if (v < -127) v = -127;
    if (v > 127) v = 127;
    return (int8_t)v;
}

int verify_frame(int game, int damaged_save, const Ball *b, const ReplayFrame *f, float recon[3], Mismatch *mismatch)
{
    float scale = POSITION_SCALE, step = POSITION_STEP;
    if (game == GAME_SMB2) {
        scale = f->ball_flags & BALL_FLAG_16 ? 127.99609375f : 10922.3330078125f;
        step = f->ball_flags & BALL_FLAG_16 ? 0.007812738418579102f : 9.155552834272385e-05f;
    }
    float pos[3] = {b->pos.x, b->pos.y, b->pos.z};
    float normal[3] = {b->contact_normal.x, b->contact_normal.y, b->contact_normal.z};
    int16_t delta[3], rot[3] = {b->rot_x, b->rot_y, b->rot_z};
    int8_t contact[3], hardest = encode_hardest_speed(b->hardest_speed);
    int same = (b->flags & VERIFY_FLAGS) == (f->ball_flags & VERIFY_FLAGS) && hardest == f->hardest_speed;
    int same_rot = 1, cleared_rot = 1;
    for (int k = 0; k < 3; k++) {
        delta[k] = encode_delta(pos[k], recon[k], scale);
        contact[k] = encode_normal(normal[k]);
        same &= delta[k] == f->dpos[k] && contact[k] == f->contact_normal[k];
        same_rot &= rot[k] == f->rot[k];
        cleared_rot &= ((uint16_t)rot[k] & (uint16_t)f->rot[k]) == (uint16_t)f->rot[k];
    }
    if (same && !same_rot && damaged_save && cleared_rot) mismatch->damaged_rotations++;
    else same &= same_rot;
    if (!same) {
        mismatch->kind = MISMATCH_PHYSICS;
        for (int k = 0; k < 3; k++) {
            mismatch->sim_delta[k] = delta[k];
            mismatch->sim_rot[k] = rot[k];
            mismatch->sim_contact_normal[k] = contact[k];
        }
        mismatch->sim_hardest_speed = hardest;
        mismatch->sim_flags = b->flags;
        return 0;
    }
    for (int k = 0; k < 3; k++) recon[k] = recon[k] + step * (float)f->dpos[k];
    return 1;
}

const char *verify_replay(Sim *sim, const Replay *r, int *verified, Mismatch *mismatch)
{
    if (sim->game == GAME_SMB2) return recover_replay(sim, r, NULL, verified, mismatch);
    *mismatch = (Mismatch){0};
    *verified = 0;
    float recon[3] = {r->start[0], r->start[1], r->start[2]};
    const char *err = sim_ready(sim, r->stage_timer - r->frame_count);
    if (err) return err;
    for (int i = 0; i < r->frame_count; i++) {
        const ReplayFrame *f = &r->frames[i];
        sim_step(sim, f->tilt_x, f->tilt_z);
        mismatch->frame = i;
        if (!verify_frame(sim->game, !r->crc_ok, &sim->recorded, f, recon, mismatch)) break;
        *verified = i + 1;
    }
    return NULL;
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
    }
    sim_free(&best);
    free(best_frames);
    return err;
}

int input_teleport(const RecoveredFrame *inputs, int count, int frame, int axis)
{
    if (axis < 0 || axis > 1 || frame < TELEPORT_HELD_FRAMES || frame > count - TELEPORT_HELD_FRAMES) return 0;
    StickInput a = inputs[frame - 1].stick, b = inputs[frame].stick;
    int before = axis ? a.y : a.x, after = axis ? b.y : b.x;
    if (!before || !after || abs(after - before) < TELEPORT_MIN_JUMP) return 0;
    for (int i = frame - TELEPORT_HELD_FRAMES; i < frame + TELEPORT_HELD_FRAMES; i++) {
        const RecoveredFrame *input = &inputs[i];
        if (!input->input_applied || input->candidates != 1) return 0;
        int value = axis ? input->stick.y : input->stick.x;
        if (value != (i < frame ? before : after)) return 0;
    }
    return 1;
}

static int jitter_input(const RecoveredFrame *input)
{
    return input->input_applied && input->candidates == 1;
}

static int jitter_axis(const RecoveredFrame *input, int axis)
{
    return axis ? input->stick.y : input->stick.x;
}

static int jitter_zone(int value)
{
    value = abs(value);
    return value >= JITTER_RIM ? 2 : value <= JITTER_CENTRE ? 0 : 1;
}

static int jitter_held(const RecoveredFrame *inputs, int count, int frame, int axis, int step)
{
    int value = jitter_axis(&inputs[frame], axis), held = 0;
    for (int i = frame; i >= 0 && i < count && jitter_input(&inputs[i]) && jitter_axis(&inputs[i], axis) == value; i += step)
        held++;
    return held;
}

float input_jitter(const RecoveredFrame *inputs, int count)
{
    static const float weight[3][3] = {{0, 0.6f, 0.05f}, {0.6f, 1, 0.8f}, {0.05f, 0.8f, 0.8f}};
    int frames = 0;
    float total = 0;
    for (int i = 0; i < count; i++) frames += jitter_input(&inputs[i]);
    for (int i = 1; i < count; i++) {
        for (int axis = 0; axis < 2; axis++) {
            int before = jitter_axis(&inputs[i - 1], axis), after = jitter_axis(&inputs[i], axis);
            int jump = abs(after - before);
            if (jump < JITTER_MIN_JUMP) continue;
            if (jitter_held(inputs, count, i - 1, axis, -1) < JITTER_HELD_FRAMES) continue;
            if (jitter_held(inputs, count, i, axis, 1) < JITTER_HELD_FRAMES) continue;
            total += weight[jitter_zone(before)][jitter_zone(after)] * fminf((float)jump / JITTER_FULL_JUMP, 1);
        }
    }
    float rate = total * 60 / (float)(frames > JITTER_MIN_FRAMES ? frames : JITTER_MIN_FRAMES);
    return 1 - expf(-2 * rate);
}
