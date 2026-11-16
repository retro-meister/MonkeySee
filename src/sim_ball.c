#include <float.h>
#include <string.h>

#include "sim.h"

#define BALL_GRAVITY 0.009799992f

PhysBall physball_from_ball(const Ball *b)
{
    PhysBall pb;
    memset(&pb, 0, sizeof pb);
    pb.pos = b->pos;
    pb.prev_pos = b->prev_pos;
    pb.vel = b->vel;
    pb.radius = b->radius;
    pb.gravity = b->gravity;
    pb.restitution = b->restitution;
    pb.friction = 0.01f;
    return pb;
}

static void spin_update(Sim *sim);

static void begin_frame(Ball *b)
{
    b->prev_transform = b->transform;
    b->prev_flags = b->flags;
    b->flags &= ~(BALL_FLAG_COLLIDED | BALL_FLAG_HARD_HIT);
    b->flags &= ~(BALL_FLAG_HIT_EARLY | BALL_FLAG_HIT_HARDEST | BALL_FLAG_HIT_HARD | BALL_FLAG_HIT_MEDIUM | BALL_FLAG_HIT_SOFT);
}

void ball_ready(Sim *sim)
{
    const Stage *stage = sim->stage;
    Ball *b = &sim->ball;
    memset(b, 0, sizeof *b);
    b->radius = 0.5f;
    b->gravity = BALL_GRAVITY;
    b->restitution = 0.5f;
    b->pos.x = stage->start_pos.x;
    b->pos.y = (float)((double)stage->start_pos.y + 0.5 * (24.0 * (24.0 * (double)b->gravity)));
    b->pos.z = stage->start_pos.z;
    b->prev_pos = b->pos;
    b->transform = mtx_translation(b->pos);
    b->prev_transform = mtx_identity();
    b->spin = (Quat){0.0f, 0.0f, 0.0f, 1.0f};
    b->ape_spin = b->spin;
    spin_update(sim);
}

void ball_wait(Sim *sim)
{
    Ball *b = &sim->ball;
    begin_frame(b);
    b->vel = (Vec){0.0f, 0.0f, 0.0f};
    b->angular_vel[0] = 0;
    b->angular_vel[1] = 0;
    b->angular_vel[2] = 0;
    spin_update(sim);
}

void ball_drop(Sim *sim)
{
    int game = sim->game;
    const Stage *stage = sim->stage;
    Ball *b = &sim->ball;
    begin_frame(b);
    b->prev_pos = b->pos;
    float frames = (float)SIM_READY_FRAMES;
    float fall = (stage->start_pos.y - b->pos.y) / frames;
    b->vel.x = 0.0f;
    b->vel.y = (float)(0.5 * (double)(b->gravity * frames) + (double)fall);
    b->vel.z = 0.0f;
    b->rot_x = 0x2000;
    b->rot_y = wrap_s16(stage->start_rot.y - 0x4000);
    b->rot_z = 0;
    b->transform = mtx_translation(b->pos);
    mtx_rotate_y(&b->transform, b->rot_y);
    mtx_rotate_x(&b->transform, b->rot_x);
    mtx_rotate_z(&b->transform, b->rot_z);
    b->prev_transform = b->transform;
    b->flags |= BALL_FLAG_14;
    b->contact_offset_len = 0.0f;
    b->speed = 0.0f;
    b->contact_offset = (Vec){0.0f, 0.0f, 0.0f};
    b->spin = (Quat){0.0f, 0.0f, 0.0f, 1.0f};
    b->ape_spin = mtx_to_quat(game, &b->transform);
    spin_update(sim);
}

static void linear_kinematics(Sim *sim, PhysBall *pb, int16_t tilt_x, int16_t tilt_z, int16_t camera_yaw, int goal)
{
    int game = sim->game;
    Ball *b = &sim->ball;
    b->prev_pos = b->pos;
    b->speed = vec_len(game, b->vel);
    b->flags &= ~BALL_FLAG_5;
    Vec accel = {0.0f, -b->gravity, 0.0f};
    if (b->flags & BALL_FLAG_REVERSE_GRAVITY) accel.y = -accel.y;
    else if (b->flags & BALL_FLAG_NO_GRAVITY) accel.y = 0.0f;
    if (!(b->flags & BALL_FLAG_16) && !goal && (b->prev_flags & BALL_FLAG_COLLIDED)) {
        float vx = b->vel.x, vz = b->vel.z;
        float sq = sum_sq2(vx, vz);
        if (sq > FLT_EPSILON) {
            float k = (float)(1.0 / (double)mu_sqrt(game, sq));
            vx = vx * k;
            vz = vz * k;
            float facing = vx * -mu_sin(camera_yaw) + vz * -mu_sin(wrap_s16(camera_yaw + 0x4000));
            if ((double)facing < 0.0) {
                float scale = (float)(1.0 + -0.65 * (double)-facing);
                accel.x *= scale;
                accel.y *= scale;
                accel.z *= scale;
            }
        }
    }
    if (game == GAME_SMB2) {
        Quat q = quat_from_dirs(game, (Vec){0.0f, -1.0f, 0.0f}, sim->world_down);
        Mtx m = mtx_from_quat(q);
        accel = mtx_tf_vec(&m, accel);
    } else {
        Mtx m = mtx_identity();
        mtx_rotate_x(&m, tilt_x);
        mtx_rotate_z(&m, tilt_z);
        accel = mtx_rigid_inv_tf_vec(&m, accel);
    }
    b->vel.x += accel.x;
    b->vel.y += accel.y;
    b->vel.z += accel.z;
    b->pos.x += b->vel.x;
    b->pos.y += b->vel.y;
    b->pos.z += b->vel.z;

    *pb = physball_from_ball(b);
    collide_ball_with_stage(sim, pb);
    if (pb->flags & BALL_FLAG_COLLIDED) b->flags |= BALL_FLAG_COLLIDED;
    b->pos = pb->pos;
    b->vel = pb->vel;
    if (pb->flags & BALL_FLAG_COLLIDED) {
        Vec n = pb->hardest_plane.normal;
        if (pb->hardest_group != 0) n = mtx_tf_vec(&sim->groups[pb->hardest_group].transform, n);
        b->contact_normal = (Vec){-n.x, -n.y, -n.z};
    }
}

static Vec remove_platform_motion(const Sim *sim, const PhysBall *pb, Vec d)
{
    const Ball *b = &sim->ball;
    const GroupState *g = &sim->groups[pb->hardest_group];
    Vec p = mtx_tf_point(&g->transform, pb->hardest_plane.point);
    Vec n = mtx_tf_vec(&g->transform, pb->hardest_plane.normal);
    Vec s = {p.x - b->pos.x, p.y - b->pos.y, p.z - b->pos.z};
    Vec c = {b->pos.x + s.x * n.x, b->pos.y + s.y * n.y, b->pos.z + s.z * n.z};
    s = mtx_rigid_inv_tf_point(&g->transform, c);
    Vec q = mtx_tf_point(&g->prev_transform, s);
    d.x = d.x - (c.x - q.x);
    d.y = d.y - (c.y - q.y);
    d.z = d.z - (c.z - q.z);
    return d;
}

static void goal_friction(Sim *sim, const PhysBall *pb, Vec d, Vec c, const Mtx *m)
{
    Ball *b = &sim->ball;
    Vec n = pb->hardest_plane.normal;
    float along = vec_dot(d, n);
    Vec onto = {along * n.x, along * n.y, along * n.z};
    Vec kept = {(float)((double)onto.x + (double)(d.x - onto.x) * 0.92),
                (float)((double)onto.y + (double)(d.y - onto.y) * 0.92),
                (float)((double)onto.z + (double)(d.z - onto.z) * 0.92)};
    Vec change = {kept.x - d.x, kept.y - d.y, kept.z - d.z};
    b->vel.x += change.x;
    b->vel.y += change.y;
    b->vel.z += change.z;
    Vec torque = {(float)((double)change.x * -50.0), (float)((double)change.y * -50.0),
                  (float)((double)change.z * -50.0)};
    torque = mtx_rigid_inv_tf_vec(m, torque);
    Vec axis = vec_cross(c, torque);
    float k = 0.0f;
    if (b->radius > FLT_EPSILON) k = (float)(10430.380520449504 / (double)(b->radius * b->radius));
    float target[3] = {axis.x * k, axis.y * k, axis.z * k};
    for (int i = 0; i < 3; i++) {
        float now = (float)b->angular_vel[i];
        double v = (double)(target[i] - now) * 0.15 + (double)now;
        b->angular_vel[i] = wrap_s16(fctiw(v, ROUND_TOWARD_ZERO));
    }
}

static void rotational_kinematics(Sim *sim, const PhysBall *pb, int goal)
{
    int game = sim->game;
    Ball *b = &sim->ball;
    int contact = goal || game == GAME_SMB2 ? (double)pb->hardest_speed < 0.0 :
                                            (pb->flags & BALL_FLAG_COLLIDED) != 0;
    if (!contact) {
        if (b->flags & BALL_FLAG_GOAL_SLOWDOWN) {
            b->vel.x = (float)((double)b->vel.x * 0.95);
            b->vel.y = (float)((double)b->vel.y * 0.95);
            b->vel.z = (float)((double)b->vel.z * 0.95);
            if (b->spin.w > 0.99971997737884521f) {
                b->spin = (Quat){0.0f, 0.0f, 0.0f, 1.0f};
            } else {
                b->spin.w /= 0.95f;
                b->spin.x *= 0.95f;
                b->spin.y *= 0.95f;
                b->spin.z *= 0.95f;
            }
        }
        return;
    }
    Vec d = {b->pos.x - b->prev_pos.x, b->pos.y - b->prev_pos.y, b->pos.z - b->prev_pos.z};
    if ((!goal || game == GAME_SMB2) && pb->hardest_group > 0) d = remove_platform_motion(sim, pb, d);
    Vec n = mtx_tf_vec(&sim->groups[pb->hardest_group].transform, pb->hardest_plane.normal);
    Vec c = {-n.x * b->radius, -n.y * b->radius, -n.z * b->radius};
    Mtx m = mtx_from_rotate_y(b->rot_y);
    mtx_rotate_x(&m, b->rot_x);
    mtx_rotate_z(&m, b->rot_z);
    c = mtx_rigid_inv_tf_vec(&m, c);
    Vec back = mtx_rigid_inv_tf_vec(&m, (Vec){-d.x, -d.y, -d.z});
    Vec axis = vec_cross(c, back);
    float k = 0.0f;
    if (b->radius > FLT_EPSILON) k = (float)(10430.380520449504 / (double)(b->radius * b->radius));
    b->angular_vel[0] = wrap_s16(fctiw(axis.x * k, ROUND_TOWARD_ZERO));
    b->angular_vel[1] = wrap_s16(fctiw(axis.y * k, ROUND_TOWARD_ZERO));
    b->angular_vel[2] = wrap_s16(fctiw(axis.z * k, ROUND_TOWARD_ZERO));
    if (b->flags & BALL_FLAG_GOAL_SLOWDOWN) goal_friction(sim, pb, d, c, &m);
    if (b->radius > FLT_EPSILON && vec_len(game, axis) != 0.0f) {
        float len = vec_normalize_len(game, &axis);
        double turn = 10430.3779296875 * ((double)(2.0f * len) / (3.14159265 * (double)(b->radius * b->radius)));
        b->spin = quat_from_axis_angle(game, axis, wrap_s16(fctiw(turn, ROUND_TOWARD_ZERO)));
    }
}

static void ape_transform(Sim *sim, const PhysBall *pb)
{
    int game = sim->game;
    Ball *b = &sim->ball;
    Mtx m = mtx_from_quat(b->spin);
    if (game == GAME_SMB2) {
        m = mtx_mult(&b->transform, &m);
        mtx_to_euler_yxz(game, &m, &b->rot_y, &b->rot_x, &b->rot_z);
        m = mtx_from_rotate_y(b->rot_y);
        mtx_rotate_x(&m, b->rot_x);
        mtx_rotate_z(&m, b->rot_z);
    } else {
        mtx_normalize_basis(game, &m);
        m = mtx_mult(&b->transform, &m);
    }
    m.m[0][3] = b->pos.x;
    m.m[1][3] = b->pos.y;
    m.m[2][3] = b->pos.z;
    b->transform = m;
    if (game == GAME_SMB1) mtx_to_euler_yxz(game, &m, &b->rot_y, &b->rot_x, &b->rot_z);
    b->hardest_speed = pb->hardest_speed;
    if ((b->flags & BALL_FLAG_COLLIDED) && pb->hardest_speed < -0.11f) b->flags |= BALL_FLAG_HARD_HIT;
    if (pb->hardest_speed < -0.15f) b->flags |= BALL_FLAG_5;
    if ((b->flags & BALL_FLAG_COLLIDED) && (double)pb->hardest_speed < -0.054999999701976776) {
        if (sim->stage_timer + 1 < 0xF0) b->flags |= BALL_FLAG_HIT_EARLY;
        else if ((double)pb->hardest_speed < -0.18699999898672104) b->flags |= BALL_FLAG_HIT_HARDEST;
        else if ((double)pb->hardest_speed < -0.14299999922513962) b->flags |= BALL_FLAG_HIT_HARD;
        else if ((double)pb->hardest_speed < -0.098999999463558197) b->flags |= BALL_FLAG_HIT_MEDIUM;
        else b->flags |= BALL_FLAG_HIT_SOFT;
    }
}

static void spin_update(Sim *sim)
{
    int game = sim->game;
    Ball *b = &sim->ball;
    Vec up = {0.0f, 1.0f, 0.0f}, ex = {1.0f, 0.0f, 0.0f}, ez = {0.0f, 0.0f, 1.0f};
    b->contact_offset_len = vec_len(game, b->contact_offset);
    Vec now = mtx_tf_vec(&b->transform, up);
    Vec now_x = mtx_tf_vec(&b->transform, ex);
    Vec now_z = mtx_tf_vec(&b->transform, ez);
    Vec contact = mtx_rigid_inv_tf_vec(&b->transform, (Vec){0.0f, -b->radius, 0.0f});
    b->contact_offset = mtx_tf_vec(&b->prev_transform, contact);
    b->contact_offset.y += b->radius;
    Vec before = mtx_tf_vec(&b->prev_transform, up);
    Vec before_x = mtx_tf_vec(&b->prev_transform, ex);
    Vec before_z = mtx_tf_vec(&b->prev_transform, ez);
    float least = vec_dot_normalized(game, before, now);
    float dot = vec_dot_normalized(game, before_x, now_x);
    if (least > dot) {
        least = dot;
        before = before_x;
        now = now_x;
    }
    dot = vec_dot_normalized(game, before_z, now_z);
    if (least > dot) {
        least = dot;
        before = before_z;
        now = now_z;
    }
    if (least > -0.9998f && least < 0.9998f) b->ape_spin = quat_from_dirs(game, before, now);
    else b->ape_spin = (Quat){0.0f, 0.0f, 0.0f, 1.0f};
}

void ball_step(Sim *sim, int16_t tilt_x, int16_t tilt_z, int16_t camera_yaw)
{
    Ball *b = &sim->ball;
    PhysBall pb;
    begin_frame(b);
    if (b->state == BALL_STATE_GOAL_INIT) {
        b->state = BALL_STATE_GOAL_MAIN;
        b->flags |= BALL_FLAG_NO_GRAVITY | BALL_FLAG_GOAL_SLOWDOWN;
        if (b->flags & (BALL_FLAG_GOAL | BALL_FLAG_13)) b->flags |= BALL_FLAG_6;
        b->contact_offset_len = 0.0f;
        b->speed = 0.0f;
        b->contact_offset = (Vec){0.0f, 0.0f, 0.0f};
        b->ape_spin = (Quat){0.0f, 0.0f, 0.0f, 1.0f};
        b->spin = b->ape_spin;
    }
    int goal = b->state == BALL_STATE_GOAL_MAIN;
    linear_kinematics(sim, &pb, tilt_x, tilt_z, camera_yaw, goal);
    rotational_kinematics(sim, &pb, goal);
    ape_transform(sim, &pb);
    b->frames++;
    spin_update(sim);
}
