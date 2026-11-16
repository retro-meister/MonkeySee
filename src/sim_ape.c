#include "sim.h"

enum { ROLL_GROUND, ROLL_FALLING, ROLL_HIGH, ROLL_EDGE_FRONT, ROLL_EDGE_BACK, ROLL_EDGE_LEFT, ROLL_EDGE_RIGHT };

static void advance_motion(Sim *sim)
{
    Ape *a = &sim->ape;
    if ((a->blend_length <= a->blend_count || a->force_motion) &&
        (a->requested_motion != a->current_motion || a->requested_variant != a->current_variant)) {
        a->current_motion = a->requested_motion;
        a->current_variant = a->requested_variant;
        a->force_motion = 0;
        a->blend_length = sim->motion.blend_frames[a->current_motion][a->current_variant];
        a->blend_count = 0;
        a->motion_frame = -1;
    }
    a->motion_frame++;
    if (a->blend_length <= a->blend_count) a->blend_count = a->blend_length = 0;
    else a->blend_count++;
}

static int speed_variant(const Sim *sim, int motion, int hi, int lo)
{
    const Ball *b = &sim->ball;
    float speed = mu_sqrt(sim->game, b->vel.z * b->vel.z + b->vel.y * b->vel.y + b->vel.x * b->vel.x);
    double scaled = (double)(speed * 216.0f);
    while (lo < hi && scaled <= (double)sim->motion.speed_thresholds[motion][hi]) hi--;
    return hi;
}

static int rolling_kind(Sim *sim)
{
    static const Vec feet[4] = {{0.0f, 0.0f, -0.3f}, {0.0f, 0.0f, 0.25f},
                              {-0.2f, 0.0f, -0.1f}, {0.2f, 0.0f, -0.1f}};
    const Ball *b = &sim->ball;
    Ape *a = &sim->ape;
    Vec hit;
    if (!raycast_stage_down(sim, b->pos, &hit, NULL)) {
        if (b->vel.y < -0.16203703f) {
            a->flags |= 2;
            return ROLL_FALLING;
        }
    } else {
        a->ground_y = hit.y;
        if (hit.y < b->pos.y - 10.0f) return ROLL_HIGH;
    }
    Mtx m = mtx_translation(b->pos);
    mtx_rotate_y(&m, b->facing_yaw);
    for (int i = 0; i < 4; i++) {
        if (!raycast_stage_down(sim, mtx_tf_point(&m, feet[i]), &hit, NULL) || hit.y < a->ground_y - 1.0f)
            return ROLL_EDGE_FRONT + i;
    }
    return ROLL_GROUND;
}

void ape_animate(Sim *sim)
{
    Ape *a = &sim->ape;
    const Ball *b = &sim->ball;
    int blend_done = a->blend_length <= a->blend_count;
    float offset = vec_len(sim->game, b->contact_offset);
    switch (a->animation) {
    case APE_ANIM_START:
        if (a->step == 0 && blend_done) {
            a->requested_motion = a->requested_variant = 0;
            a->step = 1;
        }
        if (b->frames >= sim->motion.clip_frames[0] - 2) {
            a->animation = APE_ANIM_IDLE;
            a->step = 0;
        }
        advance_motion(sim);
        return;
    case APE_ANIM_LANDING:
        if (a->step == 0 && blend_done) a->step = 1;
        if (a->current_motion == 3 && a->motion_frame + 1 >= sim->motion.clip_frames[1 + a->landing] - 2) {
            a->animation = APE_ANIM_ROLLING;
            a->step = 0;
        }
        advance_motion(sim);
        return;
    case APE_ANIM_IDLE:
        a->flags |= 1;
        if (a->step == 0 && blend_done) {
            a->requested_motion = 1;
            a->requested_variant = 0;
            a->step = 1;
        }
        if (offset > 0.00037037037f) {
            a->animation = APE_ANIM_ROLLING;
            a->step = -1;
        }
        break;
    case APE_ANIM_ROLLING: {
        if (a->step <= 0) {
            if (a->step < 0) a->force_motion = 1;
            a->step = 1;
        }
        switch (rolling_kind(sim)) {
        case ROLL_GROUND:
            a->requested_motion = 2;
            a->requested_variant = speed_variant(sim, 2, 11, 0);
            if (offset < 0.00027777778f && b->contact_offset_len < 0.00027777778f) {
                a->animation = APE_ANIM_IDLE;
                a->step = 0;
            }
            break;
        case ROLL_FALLING: a->requested_motion = 5; a->requested_variant = 0; break;
        case ROLL_HIGH: a->requested_motion = 9; a->requested_variant = 0; break;
        case ROLL_EDGE_FRONT: a->requested_motion = 4; a->requested_variant = speed_variant(sim, 4, 2, 0); break;
        case ROLL_EDGE_BACK: a->requested_motion = 4; a->requested_variant = speed_variant(sim, 4, 5, 3); break;
        case ROLL_EDGE_LEFT: a->requested_motion = 4; a->requested_variant = speed_variant(sim, 4, 11, 9); break;
        case ROLL_EDGE_RIGHT: a->requested_motion = 4; a->requested_variant = speed_variant(sim, 4, 8, 6); break;
        }
        break;
    }
    }
    if (b->hardest_speed < -0.099f) {
        a->animation = APE_ANIM_LANDING;
        a->step = 0;
        a->landing = (double)b->hardest_speed >= -0.143 ? 0 : (double)b->hardest_speed >= -0.187 ? 1 : 2;
        a->requested_motion = 3;
        a->requested_variant = a->landing;
    }
    advance_motion(sim);
}
