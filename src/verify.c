#include "verify.h"

#define VERIFY_FLAGS (BALL_FLAG_COLLIDED | BALL_FLAG_FALLOUT)

static float encode_scale(const Replay *r, const ReplayFrame *f)
{
    if (r->game == GAME_SMB1) return 16383.5f;
    return f->ball_flags & 0x10000 ? 127.99609375f : 10922.3330078125f;
}

static float decode_step(const Replay *r, const ReplayFrame *f)
{
    if (r->game == GAME_SMB1) return 0.00006103702f;
    return f->ball_flags & 0x10000 ? 0.007812738418579102f : 9.155552834272385e-05f;
}

static int16_t encode_delta(float scale, float pos, float recon)
{
    int32_t d = fctiw(scale * (pos - recon), ROUND_TOWARD_ZERO);
    if (d < -32767) d = -32767;
    if (d > 32767) d = 32767;
    return (int16_t)d;
}

int verify_replay(Sim *sim, const Replay *r, Mismatch *mismatch)
{
    float recon[3] = {r->start[0], r->start[1], r->start[2]};
    sim_ready(sim);
    for (int i = 0; i < r->frame_count; i++) {
        const ReplayFrame *f = &r->frames[i];
        sim_step(sim, f->tilt_x, f->tilt_z);
        const Ball *b = &sim->recorded;
        float scale = encode_scale(r, f);
        float pos[3] = {b->pos.x, b->pos.y, b->pos.z};
        int16_t delta[3], rot[3] = {b->rot_x, b->rot_y, b->rot_z};
        int same = (b->flags & VERIFY_FLAGS) == (f->ball_flags & VERIFY_FLAGS);
        for (int k = 0; k < 3; k++) {
            delta[k] = encode_delta(scale, pos[k], recon[k]);
            same &= delta[k] == f->dpos[k] && rot[k] == f->rot[k];
        }
        if (!same) {
            mismatch->frame = i;
            for (int k = 0; k < 3; k++) {
                mismatch->sim_delta[k] = delta[k];
                mismatch->sim_rot[k] = rot[k];
            }
            mismatch->sim_flags = b->flags;
            return i;
        }
        float step = decode_step(r, f);
        for (int k = 0; k < 3; k++) recon[k] = recon[k] + step * (float)f->dpos[k];
    }
    return r->frame_count;
}
