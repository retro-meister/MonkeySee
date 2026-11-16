#include <stdlib.h>
#include <string.h>

#include "sim.h"

const char *sim_init(Sim *sim, int game, const Stage *stage)
{
    memset(sim, 0, sizeof *sim);
    if (game != GAME_SMB1) return "only SMB1 can be simulated so far";
    if (stage->stage_id == 92) return "Bonus Wave's moving floor can't be simulated yet";
    if (stage->has_race_data) return "Monkey Race stage data can't be simulated yet";
    sim->game = game;
    sim->stage = stage;
    static const int bonus_stages[] = {91, 92, 93, 94, 95, 134};
    for (size_t i = 0; i < sizeof bonus_stages / sizeof bonus_stages[0]; i++)
        if (stage->stage_id == bonus_stages[i]) sim->bonus = 1;
    for (int i = 0; i < stage->group_count; i++)
        for (int j = 0; j < stage->groups[i].banana_count; j++)
            if (stage->groups[i].bananas[j].type > 3) return "stage has an unknown banana type";
    sim->groups = calloc(stage->group_count ? (size_t)stage->group_count : 1, sizeof *sim->groups);
    if (!sim->groups) return "out of memory";
    return NULL;
}

void sim_free(Sim *sim)
{
    free(sim->groups);
    sim->groups = NULL;
}

const char *sim_ready(Sim *sim, int stage_timer)
{
    if (stage_timer < SIM_READY_FRAMES) return "replay header has an invalid stage timer";
    if (sim->game == GAME_SMB2 && !sim->motion.loaded) return "character motion data is not loaded";
    stage_reset(sim);
    objects_reset(sim);
    sim->stage_timer = 0x77;
    sim->finished = 0;
    sim->bonus_clear = 0;
    sim->world_down = (Vec){0.0f, -1.0f, 0.0f};
    ape_init(sim, sim->stage->start_rot.y);
    stage_animate_ready(sim, 0);
    ball_ready(sim);
    objects_update(sim);
    objects_collide(sim);
    if (sim->game == GAME_SMB1) ape_step(sim);
    int timer = 1;
    for (; timer < stage_timer - SIM_READY_FRAMES; timer++) {
        stage_animate_ready(sim, timer);
        ball_wait(sim);
        objects_update(sim);
        objects_collide(sim);
        if (sim->game == GAME_SMB1) ape_step(sim);
    }
    stage_animate_ready(sim, timer);
    ball_drop(sim);
    objects_update(sim);
    objects_collide(sim);
    if (sim->game == GAME_SMB1) ape_step(sim);
    int16_t camera_yaw = camera_ready_yaw(sim);
    for (int i = 0; i < SIM_READY_FRAMES; i++) {
        stage_animate_ready(sim, ++timer);
        ball_step(sim, 0, 0, camera_yaw);
        if (sim->game == GAME_SMB2) {
            ball_update_facing(sim);
            ape_step(sim);
        }
        objects_update(sim);
        objects_collide(sim);
        if (sim->game == GAME_SMB1) ape_step(sim);
    }
    sim->frame = 0;
    sim->stage_timer = stage_timer;
    sim->camera.yaw = camera_yaw;
    return NULL;
}

void sim_step(Sim *sim, int16_t tilt_x, int16_t tilt_z)
{
    Ball *b = &sim->ball;
    if (sim->bonus_clear > 0 && --sim->bonus_clear == 0) {
        b->state = BALL_STATE_GOAL_INIT;
        b->flags |= BALL_FLAG_NO_GRAVITY | BALL_FLAG_GOAL_SLOWDOWN;
    }
    Mtx tilt = mtx_identity();
    mtx_rotate_x(&tilt, tilt_x);
    mtx_rotate_z(&tilt, tilt_z);
    sim->world_down = mtx_rigid_inv_tf_vec(&tilt, (Vec){0.0f, -1.0f, 0.0f});
    stage_animate(sim, sim->stage_timer);
    ball_step(sim, tilt_x, tilt_z, sim->camera.yaw);
    ball_update_facing(sim);
    if (sim->game == GAME_SMB2) ape_step(sim);
    objects_update(sim);
    sim->recorded = *b;
    objects_collide(sim);
    int fell_before = (b->flags & BALL_FLAG_FALLOUT) != 0;
    goal_check(sim);
    if (sim->bonus && !sim->finished && !bananas_left(sim)) {
        sim->finished = 1;
        sim->bonus_clear = 2;
        b->flags |= BALL_FLAG_13;
    }
    if (!sim->finished && !fell_before && ball_fell_out(sim, b)) b->flags |= BALL_FLAG_FALLOUT;
    ball_update_facing(sim);
    if (sim->frame == 0) camera_init(sim, sim->stage->start_rot.y);
    else if (fell_before) camera_fallout(sim);
    else camera_level(sim);
    if (sim->game == GAME_SMB1) ape_step(sim);
    sim->frame++;
    sim->stage_timer++;
}
