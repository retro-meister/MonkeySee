#include "sim.h"

#define MAX_GOALS 8

static const float banana_radius[4] = {0.5f, 0.75f, 0.5f, 0.75f};

static void add_stobj(Sim *sim, int group)
{
    if (sim->stobj_count < SIM_MAX_STOBJS) sim->stobj_groups[sim->stobj_count++] = group;
}

void objects_reset(Sim *sim)
{
    const Stage *stage = sim->stage;
    sim->stobj_count = 0;
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].bumper_count; j++) add_stobj(sim, i);
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].jamabar_count; j++) add_stobj(sim, i);
    for (int pass = 0; pass < 2; pass++) {
        int goals = 0;
        for (int i = 0; i < stage->group_count; i++)
            for (int j = 0; j < stage->groups[i].goal_count && goals < MAX_GOALS; j++, goals++) add_stobj(sim, i);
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

void objects_collide(Sim *sim)
{
    Ball *ball = &sim->ball;
    PhysBall pb = physball_from_ball(ball);
    for (int i = 0; i < sim->stobj_count; i++)
        if (pb.group != sim->stobj_groups[i]) physball_to_group(sim, &pb, sim->stobj_groups[i]);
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
