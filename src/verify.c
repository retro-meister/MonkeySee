#include "verify.h"

#define VERIFY_FLAGS                                                                                         \
    (BALL_FLAG_COLLIDED | BALL_FLAG_EDGE | BALL_FLAG_HARD_HIT | BALL_FLAG_5 | BALL_FLAG_6 | BALL_FLAG_NO_GRAVITY |      \
     BALL_FLAG_REVERSE_GRAVITY | BALL_FLAG_GOAL_SLOWDOWN | BALL_FLAG_FALLOUT | BALL_FLAG_GOAL | BALL_FLAG_HIT_EARLY |    \
     BALL_FLAG_HIT_HARDEST | BALL_FLAG_HIT_HARD | BALL_FLAG_HIT_MEDIUM | BALL_FLAG_HIT_SOFT)

#define POSITION_SCALE 16383.5f
#define POSITION_STEP 0.00006103702f

static int16_t encode_delta(float pos, float recon)
{
    int32_t d = fctiw(POSITION_SCALE * (pos - recon), ROUND_TOWARD_ZERO);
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

int verify_frame(const Ball *b, const ReplayFrame *f, float recon[3], Mismatch *mismatch)
{
    float pos[3] = {b->pos.x, b->pos.y, b->pos.z};
    float normal[3] = {b->contact_normal.x, b->contact_normal.y, b->contact_normal.z};
    int16_t delta[3], rot[3] = {b->rot_x, b->rot_y, b->rot_z};
    int8_t contact[3], hardest = encode_hardest_speed(b->hardest_speed);
    int same = (b->flags & VERIFY_FLAGS) == (f->ball_flags & VERIFY_FLAGS) && hardest == f->hardest_speed;
    for (int k = 0; k < 3; k++) {
        delta[k] = encode_delta(pos[k], recon[k]);
        contact[k] = encode_normal(normal[k]);
        same &= delta[k] == f->dpos[k] && rot[k] == f->rot[k] && contact[k] == f->contact_normal[k];
    }
    if (!same) {
        for (int k = 0; k < 3; k++) {
            mismatch->sim_delta[k] = delta[k];
            mismatch->sim_rot[k] = rot[k];
            mismatch->sim_contact_normal[k] = contact[k];
        }
        mismatch->sim_hardest_speed = hardest;
        mismatch->sim_flags = b->flags;
        return 0;
    }
    for (int k = 0; k < 3; k++) recon[k] = recon[k] + POSITION_STEP * (float)f->dpos[k];
    return 1;
}

const char *verify_replay(Sim *sim, const Replay *r, int *verified, Mismatch *mismatch)
{
    *verified = 0;
    float recon[3] = {r->start[0], r->start[1], r->start[2]};
    const char *err = sim_ready(sim, r->stage_timer - r->frame_count);
    if (err) return err;
    for (int i = 0; i < r->frame_count; i++) {
        const ReplayFrame *f = &r->frames[i];
        sim_step(sim, f->tilt_x, f->tilt_z);
        mismatch->frame = i;
        if (!verify_frame(&sim->recorded, f, recon, mismatch)) break;
        *verified = i + 1;
    }
    return NULL;
}
