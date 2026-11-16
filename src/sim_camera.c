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
