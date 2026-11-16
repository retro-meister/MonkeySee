#include "sim.h"

#define MAX_GOALS 8

static const float banana_radius[4] = {0.5f, 0.75f, 0.5f, 0.75f};

static Stobj *add_stobj(Sim *sim, int type, int group)
{
    if (sim->stobj_count >= SIM_MAX_STOBJS) return NULL;
    Stobj *o = &sim->stobjs[sim->stobj_count++];
    *o = (Stobj){0};
    o->type = type;
    o->group = group;
    return o;
}

static Vec stobj_position(const Sim *sim, const Stobj *o)
{
    Mtx m = mtx_translation(o->pos);
    mtx_rotate_z(sim->mu, &m, o->rot.z);
    mtx_rotate_y(sim->mu, &m, o->rot.y);
    mtx_rotate_x(sim->mu, &m, o->rot.x);
    return mtx_tf_point(&m, o->origin);
}

void objects_reset(Sim *sim)
{
    const Stage *stage = sim->stage;
    sim->stobj_count = 0;
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].bumper_count; j++) {
            const StagePlacement *p = &stage->groups[i].bumpers[j];
            Stobj *o = add_stobj(sim, STOBJ_BUMPER, i);
            if (!o) continue;
            o->pos = p->pos;
            o->rot = p->rot;
            o->model_radius = stage->bumper_model.radius;
            o->radius = 0.75f * o->model_radius;
            o->origin = stage->bumper_model.center;
        }
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].jamabar_count; j++) {
            const StagePlacement *p = &stage->groups[i].jamabars[j];
            Stobj *o = add_stobj(sim, STOBJ_JAMABAR, i);
            if (!o) continue;
            o->spawn_pos = p->pos;
            o->pos = p->pos;
            o->rot = p->rot;
            o->model_radius = stage->jamabar_model.radius;
            o->radius = o->model_radius * p->scale.x;
            o->origin = stage->jamabar_model.center;
        }
    for (int pass = 0; pass < 2; pass++) {
        int goals = 0;
        for (int i = 0; i < stage->group_count; i++)
            for (int j = 0; j < stage->groups[i].goal_count && goals < MAX_GOALS; j++, goals++)
                add_stobj(sim, STOBJ_GOAL, i);
    }
    for (int i = 0; i < sim->stobj_count; i++) {
        Stobj *o = &sim->stobjs[i];
        o->position = stobj_position(sim, o);
        o->prev_position = o->position;
    }
    sim->banana_count = 0;
    for (int i = 0; i < stage->group_count; i++) {
        const StageGroup *g = &stage->groups[i];
        for (int j = 0; j < g->banana_count && sim->banana_count < SIM_MAX_BANANAS; j++) {
            Banana *b = &sim->bananas[sim->banana_count++];
            b->group = i;
            b->pos = g->bananas[j].pos;
            b->radius = banana_radius[g->bananas[j].type];
            b->collectable = 1;
        }
    }
}

static void jamabar_update(Sim *sim, Stobj *o)
{
    const MathUtil *mu = sim->mu;
    Mtx m = mtx_translation(o->spawn_pos);
    mtx_rotate_z(mu, &m, o->rot.z);
    mtx_rotate_y(mu, &m, o->rot.y);
    mtx_rotate_x(mu, &m, o->rot.x);
    Mtx world = mtx_mult(&sim->groups[o->group].transform, &m);
    Vec down = mtx_rigid_inv_tf_vec(&world, sim->world_down);
    down.z = (float)((double)down.z * 0.016);
    o->local_vel.z += down.z;
    o->local_vel.z = (float)((double)o->local_vel.z * 0.97);
    o->local_pos.z += o->local_vel.z;
    if ((double)o->local_pos.z < -2.5) {
        o->local_pos.z = -2.5f;
        if ((double)o->local_vel.z < 0.0) o->local_vel.z = -o->local_vel.z;
    } else if ((double)o->local_pos.z > 0.0) {
        o->local_pos.z = 0.0f;
        if ((double)o->local_vel.z > 0.0) o->local_vel.z = -o->local_vel.z;
    }
    o->pos = mtx_tf_point(&m, o->local_pos);
}

void objects_update(Sim *sim)
{
    for (int i = 0; i < sim->stobj_count; i++) {
        Stobj *o = &sim->stobjs[i];
        if (o->type == STOBJ_JAMABAR) jamabar_update(sim, o);
        o->prev_position = o->position;
        o->position = stobj_position(sim, o);
    }
}

static int moving_spheres_touch(Vec prev, Vec pos, Vec other_prev, Vec other_pos, float radius, float other_radius)
{
    float x = prev.x - other_prev.x, y = prev.y - other_prev.y, z = prev.z - other_prev.z;
    float dx = (pos.x - other_pos.x) - x, dy = (pos.y - other_pos.y) - y, dz = (pos.z - other_pos.z) - z;
    float a = (dx * dx + dy * dy) + dz * dz;
    if (a == 0.0f) return 0;
    float reach = radius + other_radius;
    float b = (x * dx + y * dy) + z * dz;
    float c = ((x * x + y * y) + z * z) - reach * reach;
    if (0.0f > b * b - a * c) return 0;
    if (0.0f >= c) return 1;
    if (0.0f >= ((a + b) + b) + c) return 1;
    if (0.0f <= b) return 0;
    if (-b >= a) return 0;
    return 1;
}

static void moving_spheres_contact(const Sim *sim, Vec prev, Vec *pos, Vec other_prev, Vec *other_pos, float radius,
                                   float other_radius)
{
    float x = prev.x - other_prev.x, y = prev.y - other_prev.y, z = prev.z - other_prev.z;
    float dx = (pos->x - other_pos->x) - x, dy = (pos->y - other_pos->y) - y, dz = (pos->z - other_pos->z) - z;
    float a = (dx * dx + dy * dy) + dz * dz;
    if (a == 0.0f) return;
    float reach = radius + other_radius;
    float b = (x * dx + y * dy) + z * dz;
    float c = ((x * x + y * y) + z * z) - reach * reach;
    float disc = b * b - a * c;
    if (0.0f > disc) return;
    if (0.0f >= c) {
        *pos = prev;
        *other_pos = other_prev;
        return;
    }
    if (!(0.0f >= ((a + b) + b) + c)) {
        if (0.0f <= b) return;
        if (-b >= a) return;
    }
    float t = -(b + mu_sqrt(sim->mu, disc)) / a;
    pos->x = prev.x + t * (pos->x - prev.x);
    pos->y = prev.y + t * (pos->y - prev.y);
    pos->z = prev.z + t * (pos->z - prev.z);
    other_pos->x = other_prev.x + t * (other_pos->x - other_prev.x);
    other_pos->y = other_prev.y + t * (other_pos->y - other_prev.y);
    other_pos->z = other_prev.z + t * (other_pos->z - other_prev.z);
}

static void collide_bumper(Sim *sim, PhysBall *pb, const Stobj *o)
{
    Vec contact = o->position;
    moving_spheres_contact(sim, pb->prev_pos, &pb->pos, o->prev_position, &contact, pb->radius, o->model_radius);
    Vec d = {pb->pos.x - o->position.x, pb->pos.y - o->position.y, pb->pos.z - o->position.z};
    vec_normalize_len(sim->mu, &d);
    float push = (float)(-1.5 * (double)((d.x * pb->vel.x + d.y * pb->vel.y) + d.z * pb->vel.z));
    if ((double)push > 0.0) {
        pb->vel.x += push * d.x;
        pb->vel.y += push * d.y;
        pb->vel.z += push * d.z;
    }
    pb->vel.x = (float)((double)pb->vel.x + 0.05 * (double)d.x);
    pb->vel.y = (float)((double)pb->vel.y + 0.05 * (double)d.y);
    pb->vel.z = (float)((double)pb->vel.z + 0.05 * (double)d.z);
    float reach = (float)((double)(o->radius + pb->radius) + 0.01);
    pb->pos.x = o->position.x + d.x * reach;
    pb->pos.y = o->position.y + d.y * reach;
    pb->pos.z = o->position.z + d.z * reach;
    sim->ball.flags |= BALL_FLAG_5;
}

void objects_collide(Sim *sim)
{
    Ball *ball = &sim->ball;
    PhysBall pb = physball_from_ball(ball);
    for (int i = 0; i < sim->stobj_count; i++) {
        Stobj *o = &sim->stobjs[i];
        if (pb.group != o->group) physball_to_group(sim, &pb, o->group);
        if (o->type == STOBJ_GOAL) continue;
        if (!moving_spheres_touch(pb.prev_pos, pb.pos, o->prev_position, o->position, pb.radius, o->radius)) continue;
        if (o->type == STOBJ_BUMPER) collide_bumper(sim, &pb, o);
        else collide_ball_with_jamabar(sim, &pb, o);
    }
    for (int i = 0; i < sim->banana_count; i++) {
        Banana *b = &sim->bananas[i];
        if (!b->collectable) continue;
        if (pb.group != b->group) physball_to_group(sim, &pb, b->group);
        if (moving_spheres_touch(pb.prev_pos, pb.pos, b->pos, b->pos, pb.radius, b->radius)) b->collectable = 0;
    }
    if (pb.group != 0) physball_to_group(sim, &pb, 0);
    if (pb.flags & BALL_FLAG_COLLIDED) ball->flags |= BALL_FLAG_COLLIDED;
    ball->pos = pb.pos;
    ball->vel = pb.vel;
}
