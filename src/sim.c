#include <stdlib.h>
#include <string.h>

#include "sim.h"

const char *sim_init(Sim *sim, const MathUtil *mu, const Stage *stage)
{
    memset(sim, 0, sizeof *sim);
    if (stage->game != GAME_SMB1) return "only SMB1 can be simulated so far";
    sim->mu = mu;
    sim->stage = stage;
    sim->groups = calloc(stage->group_count ? (size_t)stage->group_count : 1, sizeof *sim->groups);
    if (!sim->groups) return "out of memory";
    for (int i = 0; i < stage->group_count; i++) {
        Vec conveyor = stage->groups[i].conveyor;
        sim->groups[i].transform = mtx_identity();
        sim->groups[i].prev_transform = mtx_identity();
        mtx_translate(&sim->groups[i].prev_transform, (Vec){-conveyor.x, -conveyor.y, -conveyor.z});
    }
    return NULL;
}

void sim_free(Sim *sim)
{
    free(sim->groups);
    sim->groups = NULL;
}

void sim_ready(Sim *sim)
{
    ball_ready(sim);
    ape_init(sim, sim->stage->start_rot.y);
    sim->frame = 0;
    for (int i = 0; i < SIM_READY_FRAMES; i++) {
        ball_step(sim, 0, 0, 0);
        ball_update_facing(sim);
        ape_step(sim);
    }
}

void sim_step(Sim *sim, int16_t tilt_x, int16_t tilt_z)
{
    Ball *b = &sim->ball;
    ball_step(sim, tilt_x, tilt_z, sim->camera.yaw);
    ball_update_facing(sim);
    sim->recorded = *b;
    int fell_before = (b->flags & BALL_FLAG_FALLOUT) != 0;
    if (!fell_before && ball_fell_out(sim, b)) b->flags |= BALL_FLAG_FALLOUT;
    ball_update_facing(sim);
    if (sim->frame == 0) camera_init(sim, sim->stage->start_rot.y);
    else if (fell_before) camera_fallout(sim);
    else camera_level(sim);
    ape_step(sim);
    sim->frame++;
}
