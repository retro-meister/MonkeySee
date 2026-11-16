#include "sim.h"

static float interpolate_keyframes(const KeyframeTrack *track, float time)
{
    const Keyframe *frames = track->keys;
    int count = track->count;
    if (count < 2 || time <= frames[0].time) return frames[0].value;
    if (time >= frames[count - 1].time) return frames[count - 1].value;
    const Keyframe *next = &frames[1];
    for (int i = 1; i < count - 1; i++, next++)
        if (next->time > time) break;
    const Keyframe *cur = next - 1;
    if (cur->ease == 0) return cur->value;
    if (cur->ease == 1) {
        float t = (time - cur->time) / (next->time - cur->time);
        return (float)((double)cur->value * (1.0 - (double)t) + (double)(next->value * t));
    }
    float dt = next->time - cur->time;
    float t = (time - cur->time) / dt;
    float t2 = t * t, t3 = t2 * t;
    double h00 = 1.0 + (2.0 * (double)t3 - 3.0 * (double)t2);
    double h01 = -2.0 * (double)t3 + 3.0 * (double)t2;
    double h10 = (double)t + ((double)t3 - 2.0 * (double)t2);
    float h11 = t3 - t2;
    double tangent = (double)cur->tangent_out * h10 + (double)(next->tangent_in * h11);
    float v = (float)((double)cur->value * h00 + (double)next->value * h01);
    return (float)((double)v + (double)dt * tangent);
}

static float loop_seconds(const Stage *stage, int timer)
{
    float t = (float)((double)(float)timer / 60.0);
    t = t + stage->loop_start_seconds;
    float length = stage->loop_end_seconds - stage->loop_start_seconds;
    float loops = (float)fctiw(t / length, ROUND_DOWN);
    t = t - length * loops;
    return t + stage->loop_start_seconds;
}

static int16_t degrees_to_s16(float degrees)
{
    return wrap_s16(fctiw(degrees * (65536.0f / 360.0f), ROUND_TOWARD_ZERO));
}

static Mtx group_mtx(const MathUtil *mu, const StageGroup *g, Vec pos, S16Vec rot)
{
    Mtx m = mtx_translation(pos);
    mtx_rotate_z(mu, &m, rot.z);
    mtx_rotate_y(mu, &m, rot.y);
    mtx_rotate_x(mu, &m, wrap_s16(rot.x - g->rot.x));
    mtx_rotate_y(mu, &m, wrap_s16(-g->rot.y));
    mtx_rotate_z(mu, &m, wrap_s16(-g->rot.z));
    mtx_translate(&m, (Vec){-g->origin.x, -g->origin.y, -g->origin.z});
    return m;
}

void stage_reset(Sim *sim)
{
    const Stage *stage = sim->stage;
    for (int i = 0; i < stage->group_count; i++) {
        const StageGroup *g = &stage->groups[i];
        GroupState *s = &sim->groups[i];
        s->pos = g->origin;
        s->prev_pos = (Vec){g->origin.x - g->conveyor.x, g->origin.y - g->conveyor.y, g->origin.z - g->conveyor.z};
        s->rot = g->rot;
        s->prev_rot = g->rot;
        s->transform = mtx_identity();
        s->prev_transform = mtx_identity();
        mtx_translate(&s->prev_transform, (Vec){-g->conveyor.x, -g->conveyor.y, -g->conveyor.z});
    }
}

void stage_animate(Sim *sim, int timer)
{
    const Stage *stage = sim->stage;
    float t = loop_seconds(stage, timer);
    for (int i = 0; i < stage->group_count; i++) {
        const StageGroup *g = &stage->groups[i];
        GroupState *s = &sim->groups[i];
        if (!g->has_animation) continue;
        int16_t *rot[3] = {&s->rot.x, &s->rot.y, &s->rot.z};
        int16_t *prev_rot[3] = {&s->prev_rot.x, &s->prev_rot.y, &s->prev_rot.z};
        float *pos[3] = {&s->pos.x, &s->pos.y, &s->pos.z};
        float *prev_pos[3] = {&s->prev_pos.x, &s->prev_pos.y, &s->prev_pos.z};
        const float conveyor[3] = {g->conveyor.x, g->conveyor.y, g->conveyor.z};
        for (int k = 0; k < 3; k++) {
            const KeyframeTrack *track = &g->tracks[TRACK_ROT_X + k];
            if (!track->present) continue;
            *prev_rot[k] = *rot[k];
            *rot[k] = degrees_to_s16(interpolate_keyframes(track, t));
        }
        for (int k = 0; k < 3; k++) {
            const KeyframeTrack *track = &g->tracks[TRACK_POS_X + k];
            if (!track->present) continue;
            *prev_pos[k] = *pos[k] - conveyor[k];
            *pos[k] = interpolate_keyframes(track, t);
        }
        s->transform = group_mtx(sim->mu, g, s->pos, s->rot);
        s->prev_transform = group_mtx(sim->mu, g, s->prev_pos, s->prev_rot);
    }
}
