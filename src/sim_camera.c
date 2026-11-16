#include <float.h>

#include "sim.h"

#define SMB2_STAGE_LABYRINTH 346

static int pitch_base(const Sim *sim)
{
    return sim->stage->stage_id == SMB2_STAGE_LABYRINTH ? 0 : 0x200;
}

static int16_t yaw_toward(Vec from, Vec to)
{
    return wrap_s16(mu_atan2(to.x - from.x, to.z - from.z) - 0x8000);
}

static float look_height(const Sim *sim, float y)
{
    double height = sim->game == GAME_SMB2 ? 0.8 + (sim->stage->stage_id == SMB2_STAGE_LABYRINTH ? 0.0 : 0.18) : 0.5;
    return (float)((double)y + height);
}

int16_t camera_ready_yaw(const Sim *sim)
{
    const Stage *stage = sim->stage;
    Vec look = {stage->start_pos.x, (float)((double)stage->start_pos.y + 0.5), stage->start_pos.z};
    Mtx m = mtx_translation(look);
    mtx_rotate_y(&m, stage->start_rot.y);
    return yaw_toward(mtx_tf_point(&m, (Vec){0.0f, 1.0f, 3.0f}), look);
}

void camera_init(Sim *sim, int16_t start_yaw)
{
    const Ball *b = &sim->ball;
    Camera *c = &sim->camera;
    c->look = (Vec){b->pos.x, look_height(sim, b->pos.y), b->pos.z};
    Mtx m = mtx_translation(c->look);
    mtx_rotate_y(&m, start_yaw);
    c->eye = mtx_tf_point(&m, (Vec){0.0f, 1.0f, 3.0f});
    c->boom = mtx_tf_point(&m, (Vec){0.0f, 0.0f, 3.0f});
    c->eye_vel = (Vec){0.0f, 0.0f, 0.0f};
    c->yaw = yaw_toward(c->eye, c->look);
    c->pitch = 0;
    c->yaw_turn = 0;
    c->rot_x = sim->game == GAME_SMB2 ? wrap_s16(-0x900 - pitch_base(sim)) : 0;
    c->rot_z = 0;
    c->standstill = 0;
}

static void camera_level_smb2(Sim *sim)
{
    const Ball *b = &sim->ball;
    Camera *c = &sim->camera;
    if (sim->ape.animation == APE_ANIM_IDLE) {
        if (c->standstill < 60) c->standstill++;
    } else if (c->standstill > 0) c->standstill--;
    Vec d = {c->boom.x - c->look.x, c->boom.y - c->look.y, c->boom.z - c->look.z};
    float sq = vec_sq_len(d);
    if (sq > FLT_EPSILON) {
        float k = mu_rsqrt(sim->game, sq);
        d.x *= k;
        d.y *= k;
        d.z *= k;
    } else d = (Vec){1.0f, 0.0f, 0.0f};
    Vec trail = {(float)(0.75 * (double)d.x + (double)c->look.x),
                 (float)(0.75 * (double)d.y + (double)c->look.y),
                 (float)(0.75 * (double)d.z + (double)c->look.z)};
    c->look = (Vec){b->pos.x, look_height(sim, b->pos.y), b->pos.z};
    trail = (Vec){c->look.x - trail.x, c->look.y - trail.y, c->look.z - trail.z};
    int pitch = b->frames < 60 ? 0 : mu_atan2(trail.y, mu_sqrt(sim->game, sum_sq2(trail.x, trail.z)));
    int turn = wrap_s16(mu_atan2(trail.x, trail.z) - 0x8000 - c->yaw);
    turn = fctiw((double)turn * 0.6, ROUND_TOWARD_ZERO);
    turn = turn < -0x1a0 ? -0x1a0 : turn > 0x1a0 ? 0x1a0 : turn;
    int16_t yaw = wrap_s16(c->yaw + turn);
    if (b->flags & BALL_FLAG_COLLIDED) {
        int deadzone = fctiw((1.0 - (double)((float)c->standstill / 60.0f)) * 4096.0, ROUND_TOWARD_ZERO);
        int off = wrap_s16(b->facing_yaw - yaw);
        off = off > deadzone ? off - deadzone : off < -deadzone ? off + deadzone : 0;
        float speed = vec_len(sim->game, b->vel), k;
        if ((double)speed < 0.18518518518518517) k = 1.0f;
        else if ((double)speed < 0.2777777777777778)
            k = (float)(((double)speed - 0.18518518518518517) / 0.09259259259259259);
        else k = 0.0f;
        yaw = wrap_s16(yaw + (fctiw((float)off * k, ROUND_TOWARD_ZERO) >> 7));
    }
    turn = wrap_s16(yaw - c->yaw);
    turn = turn < -0x300 ? -0x300 : turn > 0x300 ? 0x300 : turn;
    yaw = wrap_s16(c->yaw + turn);
    int base = pitch_base(sim);
    if (pitch < base - 0x3000) pitch = base - 0x3000;
    else if (pitch > base + 0x3000) pitch = base + 0x3000;
    int16_t smoothed = wrap_s16(fctiw((double)c->pitch * (c->pitch < 0 ? 0.99 : 0.95), ROUND_TOWARD_ZERO));
    smoothed = wrap_s16(fctiw((double)smoothed + (double)(pitch - smoothed) * 0.2, ROUND_TOWARD_ZERO));
    c->pitch = smoothed;
    Mtx m = mtx_translation(c->look);
    mtx_rotate_y(&m, yaw);
    mtx_rotate_x(&m, smoothed);
    c->boom = mtx_tf_point(&m, (Vec){0.0f, 0.0f, 3.0f});
    c->yaw_turn = wrap_s16(yaw - c->yaw);
    c->yaw = yaw;
    c->rot_x = wrap_s16(smoothed - (0x900 + base));
    c->rot_z = wrap_s16(fctiw((float)c->rot_z * 0.95f, ROUND_TOWARD_ZERO));
    Vec prev_eye = c->eye;
    m = mtx_translation(c->look);
    mtx_rotate_y(&m, c->yaw);
    mtx_rotate_x(&m, c->rot_x);
    c->eye = mtx_tf_point(&m, (Vec){0.0f, 0.0f, mu_sqrt(sim->game, 10.0f)});
    c->eye_vel = (Vec){c->eye.x - prev_eye.x, c->eye.y - prev_eye.y, c->eye.z - prev_eye.z};
}

void camera_level(Sim *sim)
{
    if (sim->game == GAME_SMB2) {
        camera_level_smb2(sim);
        return;
    }
    int game = sim->game;
    const Ball *b = &sim->ball;
    Camera *c = &sim->camera;
    Vec d = {c->boom.x - c->look.x, c->boom.y - c->look.y, c->boom.z - c->look.z};
    float sq = vec_sq_len(d);
    if (sq > FLT_EPSILON) {
        float k = mu_rsqrt(game, sq);
        d.x *= k;
        d.y *= k;
        d.z *= k;
    } else {
        d = (Vec){1.0f, 0.0f, 0.0f};
    }
    Vec trail = {(float)(0.75 * (double)d.x + (double)c->look.x), (float)(0.75 * (double)d.y + (double)c->look.y),
                 (float)(0.75 * (double)d.z + (double)c->look.z)};
    c->look = (Vec){b->pos.x, (float)(0.5 + (double)b->pos.y), b->pos.z};
    trail = (Vec){c->look.x - trail.x, c->look.y - trail.y, c->look.z - trail.z};
    int pitch = b->frames < 60 ? 0 : mu_atan2(trail.y, mu_sqrt(game, sum_sq2(trail.x, trail.z)));
    int yaw = mu_atan2(trail.x, trail.z) - 0x8000;
    int turn = wrap_s16(yaw - c->yaw);
    yaw = c->yaw + (turn < -0x200 ? -0x200 : turn > 0x200 ? 0x200 : turn);
    if (!(b->flags & BALL_FLAG_GOAL)) {
        int off = wrap_s16(b->facing_yaw - yaw);
        if (off > 0x800) off -= 0x800;
        else if (off < -0x800) off += 0x800;
        else off = 0;
        off >>= 7;
        int extra = c->yaw_turn;
        if (off == 0) extra = 0;
        else if ((extra < 0 && off > 0) || (extra > 0 && off < 0)) extra = 0;
        else if (off < 0) extra = off < extra - 4 ? extra - 4 : off;
        else extra = off > extra + 4 ? extra + 4 : off;
        yaw += extra;
        turn = wrap_s16(yaw - c->yaw);
        turn = turn < -0x300 ? -0x300 : turn > 0x300 ? 0x300 : turn;
        yaw = c->yaw + turn;
    }
    if (pitch < -0x1800) pitch = -0x1800;
    else if (pitch > 0x1800) pitch = 0x1800;
    int16_t smoothed = wrap_s16(fctiw((double)c->pitch + 0.2 * (double)(pitch - c->pitch), ROUND_TOWARD_ZERO));
    c->pitch = smoothed;
    Mtx m = mtx_translation(c->look);
    mtx_rotate_y(&m, wrap_s16(yaw));
    mtx_rotate_x(&m, smoothed);
    c->boom = mtx_tf_point(&m, (Vec){0.0f, 0.0f, 3.0f});
    c->yaw_turn = wrap_s16(yaw - c->yaw);
    c->yaw = wrap_s16(yaw);
    Vec prev_eye = c->eye;
    m = mtx_translation(c->look);
    mtx_rotate_y(&m, c->yaw);
    mtx_rotate_x(&m, wrap_s16(smoothed + 62208));
    c->eye = mtx_tf_point(&m, (Vec){0.0f, 0.0f, mu_sqrt(game, sum_sq2(3.0f, 1.0f))});
    c->eye_vel = (Vec){c->eye.x - prev_eye.x, c->eye.y - prev_eye.y, c->eye.z - prev_eye.z};
}

void camera_fallout(Sim *sim)
{
    const Ball *b = &sim->ball;
    Camera *c = &sim->camera;
    c->eye_vel.x = (float)((double)c->eye_vel.x * 0.97);
    c->eye_vel.y = (float)((double)c->eye_vel.y * 0.955);
    c->eye_vel.z = (float)((double)c->eye_vel.z * 0.97);
    c->eye.x += c->eye_vel.x;
    c->eye.y += c->eye_vel.y;
    c->eye.z += c->eye_vel.z;
    c->look = b->pos;
    c->yaw = yaw_toward(c->eye, c->look);
    if (sim->game == GAME_SMB2) {
        Vec d = {c->look.x - c->eye.x, c->look.y - c->eye.y, c->look.z - c->eye.z};
        float sq = (float)((double)d.z * (double)d.z + (double)(float)((double)d.x * (double)d.x));
        c->rot_x = mu_atan2(d.y, mu_sqrt(sim->game, sq));
        c->rot_z = 0;
    }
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
