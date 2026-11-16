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

static Mtx ape_spin(Sim *sim)
{
    int game = sim->game;
    Ball *b = &sim->ball;
    const Ape *a = &sim->ape;
    b->ape_spin.w /= 0.65f;
    b->ape_spin.x *= 0.65f;
    b->ape_spin.y *= 0.65f;
    b->ape_spin.z *= 0.65f;
    quat_normalize(game, &b->ape_spin);
    Mtx spin = mtx_from_quat(b->ape_spin);
    Mtx body = mtx_from_quat(a->orientation);
    mtx_normalize_basis(game, &body);
    body = mtx_mult(&spin, &body);
    mtx_normalize_basis(game, &body);
    if (!(b->flags & BALL_FLAG_5)) {
        float speed = vec_len(game, b->vel), offset = vec_len(game, b->contact_offset);
        if (speed > 0.032407406717538834f) {
            if (offset * 100.0f < b->contact_offset_len) b->flags |= BALL_FLAG_5;
            else if (offset * 3.0f < b->contact_offset_len && speed * 1.5f < b->speed) b->flags |= BALL_FLAG_5;
        }
    }
    if (!(a->flags & (1u << 17)) &&
        (game == GAME_SMB2 ? (double)b->ape_spin.w < 0.9941 : b->ape_spin.w < 0.9941f)) return body;
    Vec up = {0.0f, 1.0f, 0.0f};
    Vec body_up = mtx_rigid_inv_tf_vec(&body, up);
    float tilt = 1.0f - vec_dot_normalized(game, body_up, up);
    Quat q;
    if (!(a->flags & (1u << 17)) && tilt > 0.01f) {
        Vec axis = tilt > 1.999f ? (Vec){1.0f, 0.0f, 0.0f} : vec_cross(up, body_up);
        q = quat_from_axis_angle(game, axis, 0x38E);
    } else {
        q = quat_from_dirs(game, up, body_up);
    }
    quat_normalize(game, &q);
    Mtx r = mtx_from_quat(q);
    mtx_normalize_basis(game, &r);
    return mtx_mult(&body, &r);
}

static void ape_turn(Sim *sim, Mtx *m)
{
    int game = sim->game;
    const Ball *b = &sim->ball;
    Vec v = {b->vel.x, 0.0f, b->vel.z};
    if (vec_len(game, v) < 0.00027777777f) return;
    vec_normalize_len(game, &v);
    v = mtx_rigid_inv_tf_vec(m, v);
    Vec forward = game == GAME_SMB2 ? (Vec){0.0f, 0.0f, -1.0f} : (Vec){-1.0f, 0.0f, 0.0f};
    float facing = game == GAME_SMB2 ? v.z : v.x;
    Quat q;
    if (facing > -0.992f) {
        Vec axis = 1.0f - facing > 9.9999999392252903e-09f ? vec_cross(forward, v) : (Vec){0.0f, 1.0f, 0.0f};
        q = quat_from_axis_angle(game, axis, 0x2D8);
    } else {
        q = quat_from_dirs(game, forward, v);
    }
    Mtx r = mtx_from_quat(q);
    mtx_normalize_basis(game, &r);
    *m = mtx_mult(m, &r);
}

static void ape_upright_fall(Sim *sim, Mtx *m)
{
    int game = sim->game;
    Vec up = {0.0f, 1.0f, 0.0f};
    Vec forward = game == GAME_SMB2 ? (Vec){0.0f, 0.0f, -1.0f} : (Vec){-1.0f, 0.0f, 0.0f};
    Vec s = mtx_tf_vec(m, forward);
    Quat q;
    if (s.y < 0.99f) q = quat_from_axis_angle(game, vec_cross(s, up), 0x38E);
    else q = quat_from_dirs(game, s, up);
    Mtx r = mtx_from_quat(q);
    mtx_normalize_basis(game, &r);
    *m = mtx_mult(&r, m);
}

static void ape_check_edge(Sim *sim, const Mtx *m, int ground, Vec below)
{
    static const Vec feet[4] = {{0.3f, 0.0f, 0.0f}, {-0.25f, 0.0f, 0.0f}, {0.1f, 0.0f, -0.2f}, {0.1f, 0.0f, 0.2f}};
    Ball *b = &sim->ball;
    Vec side = mtx_tf_vec(m, (Vec){1.0f, 0.0f, 0.0f});
    Mtx t = mtx_translation(b->pos);
    mtx_rotate_y(&t, wrap_s16(-mu_atan2(side.z, side.x) - 0x8000));
    b->flags &= ~BALL_FLAG_EDGE;
    for (int i = 0; i < 4; i++) {
        Vec hit;
        int found = raycast_stage_down(sim, mtx_tf_point(&t, feet[i]), &hit, 0);
        if (!found || (ground && (double)hit.y < (double)below.y - 1.0)) {
            b->flags |= BALL_FLAG_EDGE;
            break;
        }
    }
}

void ape_init(Sim *sim, int16_t start_yaw)
{
    Mtx m = mtx_identity();
    mtx_rotate_y(&m, sim->game == GAME_SMB2 ? start_yaw : wrap_s16(start_yaw - 0x4000));
    sim->ape = (Ape){0};
    sim->ape.orientation = mtx_to_quat(sim->game, &m);
    sim->ape.animation = APE_ANIM_START;
}

void ape_step(Sim *sim)
{
    int game = sim->game;
    Ball *b = &sim->ball;
    Ape *a = &sim->ape;
    a->flags &= ~0x13u;
    Vec below;
    int ground = game == GAME_SMB1 ? raycast_stage_down(sim, b->pos, &below, 0) : 0;
    if (game == GAME_SMB2) ape_animate(sim);
    else if (!ground && b->vel.y < -0.16203702986240387f) a->flags |= 2;
    else if (vec_len(game, b->contact_offset) < 0.00027777777f) a->flags |= 1;
    int turn = (b->flags & BALL_FLAG_GOAL) || !(a->flags & 3);
    Mtx m = ape_spin(sim);
    if (turn) {
        ape_turn(sim, &m);
    } else {
        m = mtx_from_quat(a->orientation);
        mtx_normalize_basis(game, &m);
        if (a->flags & 2) ape_upright_fall(sim, &m);
    }
    if (game == GAME_SMB1) ape_check_edge(sim, &m, ground, below);
    a->orientation = mtx_to_quat(game, &m);
}

void ball_update_facing(Sim *sim)
{
    int game = sim->game;
    Ball *b = &sim->ball;
    Mtx m = mtx_from_quat(sim->ape.orientation);
    Vec axis = game == GAME_SMB2 ? (Vec){0.0f, 0.0f, -1.0f} : (Vec){-1.0f, 0.0f, 0.0f};
    Vec forward = mtx_tf_vec(&m, axis);
    int facing = mu_atan2(forward.x, forward.z) - 0x8000;
    int moving = mu_atan2(b->vel.x, b->vel.z) - 0x8000;
    float speed = mu_sqrt(game, sum_sq2(b->vel.x, b->vel.z));
    float k;
    if ((double)speed < 0.23148148148148145) k = 0.0f;
    else if ((double)speed < 0.37037037037037035) k = (float)(((double)speed - 0.23148148148148145) / 0.1388888888888889);
    else k = 1.0f;
    float yaw = (float)facing + (float)wrap_s16(moving - facing) * k;
    b->facing_yaw = wrap_s16(fctiw(yaw, ROUND_TOWARD_ZERO));
}
