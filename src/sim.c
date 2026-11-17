#include <stdlib.h>
#include <string.h>

#include "sim.h"

#define SMB1_STAGE_BONUS_WAVE 92
#define READY_STAGE_TIMER 0x77

const char *sim_init(Sim *sim, int game, const Stage *stage, const MotionData *motion)
{
    memset(sim, 0, sizeof *sim);
    if (game != GAME_SMB1 && game != GAME_SMB2) return "unknown game";
    if (game == GAME_SMB2 && (!motion || !motion->loaded)) return "character motion data is not loaded";
    if (game == GAME_SMB1 && stage->stage_id == SMB1_STAGE_BONUS_WAVE) return "Bonus Wave's moving floor can't be simulated yet";
    if (stage->has_race_data) return "Monkey Race stage data can't be simulated yet";
    sim->game = game;
    sim->stage = stage;
    if (motion) sim->motion = *motion;
    static const int smb1_bonus_stages[] = {91, 92, 93, 94, 95, 134};
    if (game == GAME_SMB1)
        for (size_t i = 0; i < sizeof smb1_bonus_stages / sizeof smb1_bonus_stages[0]; i++)
            if (stage->stage_id == smb1_bonus_stages[i]) sim->bonus = 1;
    if (game == GAME_SMB2) {
        for (int i = 0; i < stage->group_count; i++) {
            const StageGroup *g = &stage->groups[i];
            if (g->jamabar_count) return "SMB2 jamabars can't be simulated yet";
            for (int j = 0; j < g->button_count; j++)
                if (g->buttons[j].playback_state > 4) return "stage has an invalid button";
        }
    }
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

static size_t groups_size(const Sim *sim)
{
    return (sim->stage->group_count ? (size_t)sim->stage->group_count : 1) * sizeof *sim->groups;
}

const char *sim_clone(Sim *dst, const Sim *src)
{
    *dst = *src;
    dst->groups = malloc(groups_size(src));
    if (!dst->groups) return "out of memory";
    memcpy(dst->groups, src->groups, groups_size(src));
    return NULL;
}

void sim_copy(Sim *dst, const Sim *src)
{
    GroupState *groups = dst->groups;
    *dst = *src;
    dst->groups = groups;
    memcpy(dst->groups, src->groups, groups_size(src));
}

const char *sim_ready(Sim *sim, int stage_timer)
{
    return sim_ready_duration(sim, stage_timer, stage_timer);
}

static void ready_objects(Sim *sim)
{
    objects_update(sim);
    objects_collide(sim);
}

static void ready_finish(Sim *sim, int stage_timer, int16_t camera_yaw)
{
    sim->frame = 0;
    sim->stage_timer = stage_timer;
    sim->camera.yaw = camera_yaw;
}

static void ready_smb1(Sim *sim, int timer, int stage_timer)
{
    stage_animate_ready(sim, timer);
    ball_ready(sim);
    ready_objects(sim);
    ape_step(sim);
    for (timer++; timer < stage_timer - SIM_READY_FRAMES; timer++) {
        stage_animate_ready(sim, timer);
        ball_wait(sim);
        ready_objects(sim);
        ape_step(sim);
    }
    stage_animate_ready(sim, timer);
    ball_drop(sim);
    ready_objects(sim);
    ape_step(sim);
    int16_t camera_yaw = camera_ready_yaw(sim);
    for (int i = 0; i < SIM_READY_FRAMES; i++) {
        stage_animate_ready(sim, ++timer);
        ball_step(sim, 0, 0, camera_yaw);
        ready_objects(sim);
        ape_step(sim);
    }
    ready_finish(sim, stage_timer, camera_yaw);
}

static void ready_smb2(Sim *sim, int timer, int stage_timer)
{
    stage_animate_ready(sim, timer);
    ball_ready(sim);
    ready_objects(sim);
    for (timer++; timer < stage_timer - SIM_READY_FRAMES; timer++) {
        stage_animate_ready(sim, timer);
        ball_wait(sim);
        ready_objects(sim);
    }
    stage_animate_ready(sim, timer);
    ball_drop(sim);
    ready_objects(sim);
    int16_t camera_yaw = camera_ready_yaw(sim);
    for (int i = 0; i < SIM_READY_FRAMES; i++) {
        stage_animate_ready(sim, ++timer);
        ball_step(sim, 0, 0, camera_yaw);
        ball_update_facing(sim);
        ape_step(sim);
        ready_objects(sim);
    }
    ready_finish(sim, stage_timer, camera_yaw);
    camera_init(sim, sim->stage->start_rot.y);
}

const char *sim_ready_duration(Sim *sim, int stage_timer, int ready_frames)
{
    if (ready_frames < SIM_READY_FRAMES || stage_timer < ready_frames)
        return "replay header has an invalid stage timer";
    sim->ready_frames = ready_frames;
    stage_reset(sim);
    objects_reset(sim);
    sim->stage_timer = READY_STAGE_TIMER;
    sim->finished = 0;
    sim->bonus_clear = 0;
    sim->world_down = (Vec){0.0f, -1.0f, 0.0f};
    ape_init(sim, sim->stage->start_rot.y);
    if (sim->game == GAME_SMB1) ready_smb1(sim, stage_timer - ready_frames, stage_timer);
    else ready_smb2(sim, stage_timer - ready_frames, stage_timer);
    return NULL;
}

void sim_step(Sim *sim, int16_t tilt_x, int16_t tilt_z)
{
    World world;
    world_reset(&world);
    world_set_tilt(&world, (Tilt){tilt_x, tilt_z});
    sim_step_world(sim, &world);
}

static void frame_begin(Sim *sim, const World *world)
{
    Ball *b = &sim->ball;
    if (sim->bonus_clear > 0 && --sim->bonus_clear == 0) {
        b->state = BALL_STATE_GOAL_INIT;
        b->flags |= BALL_FLAG_NO_GRAVITY | BALL_FLAG_GOAL_SLOWDOWN;
    }
    sim->world_down = world->down;
}

static int frame_info(Sim *sim)
{
    Ball *b = &sim->ball;
    int fell_before = (b->flags & BALL_FLAG_FALLOUT) != 0;
    goal_check(sim);
    if (sim->bonus && !sim->finished && !bananas_left(sim)) {
        sim->finished = 1;
        sim->bonus_clear = 2;
        b->flags |= BALL_FLAG_13;
    }
    if (!sim->finished && !fell_before && ball_fell_out(sim, b)) b->flags |= BALL_FLAG_FALLOUT;
    return fell_before;
}

static void frame_camera(Sim *sim, int fell_before)
{
    if (sim->frame == 0) camera_init(sim, sim->stage->start_rot.y);
    else if (fell_before) camera_fallout(sim);
    else camera_level(sim);
}

static void step_smb1(Sim *sim, const World *world)
{
    frame_begin(sim, world);
    stage_animate(sim, sim->stage_timer);
    ball_step(sim, world->tilt.x, world->tilt.z, sim->camera.yaw);
    ball_update_facing(sim);
    objects_update(sim);
    sim->recorded = sim->ball;
    objects_collide(sim);
    int fell_before = frame_info(sim);
    ball_update_facing(sim);
    frame_camera(sim, fell_before);
    ape_step(sim);
}

static void step_smb2(Sim *sim, const World *world)
{
    frame_begin(sim, world);
    stage_animate(sim, sim->stage_timer + 1);
    ball_step(sim, world->tilt.x, world->tilt.z, sim->camera.yaw);
    ball_update_facing(sim);
    ape_step(sim);
    objects_update(sim);
    sim->recorded = sim->ball;
    objects_collide(sim);
    wormhole_teleport(sim);
    int fell_before = frame_info(sim);
    ball_update_facing(sim);
    frame_camera(sim, fell_before);
}

void sim_step_world(Sim *sim, const World *world)
{
    if (sim->game == GAME_SMB1) step_smb1(sim, world);
    else step_smb2(sim, world);
    sim->frame++;
    sim->stage_timer++;
}
