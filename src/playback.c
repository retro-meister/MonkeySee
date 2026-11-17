#include <stdlib.h>
#include <string.h>

#include "playback.h"

static int banana_score(const Playback *p)
{
    const Sim *sim = &p->session.sim;
    int score = 0, banana = 0;
    for (int i = 0; i < sim->stage->group_count; i++) {
        const StageGroup *group = &sim->stage->groups[i];
        for (int j = 0; j < group->banana_count && banana < sim->banana_count; j++, banana++)
            if (!sim->bananas[banana].collectable) score += group->bananas[j].type & 1 ? 1000 : 100;
    }
    return score;
}

int playback_score(const Playback *p)
{
    const Sim *sim = &p->session.sim;
    if (!sim->finished || sim->bonus) return banana_score(p);
    return p->goal_score < 0 ? -1 : banana_score(p) + p->goal_score;
}

void playback_free(Playback *p)
{
    session_free(&p->session);
    replay_free(&p->replay);
    free(p->inputs);
    p->inputs = NULL;
}

static const char *rewind_playback(Playback *p)
{
    const char *err = sim_ready_duration(&p->session.sim, p->replay.stage_timer - p->replay.frame_count, p->ready_frames);
    if (err) return err;
    world_reset(&p->world);
    memcpy(p->recon, p->replay.start, sizeof p->recon);
    p->next_frame = 0;
    return NULL;
}

const char *playback_load(const char *iso_path, const Replay *replay, Playback *p)
{
    memset(p, 0, sizeof *p);
    p->goal_score = -1;
    p->replay = *replay;
    size_t count = replay->frame_count ? (size_t)replay->frame_count : 1;
    p->replay.frames = malloc(count * sizeof *p->replay.frames);
    p->inputs = calloc(count, sizeof *p->inputs);
    const char *err = !p->replay.frames || !p->inputs ? "out of memory" : NULL;
    if (!err) memcpy(p->replay.frames, replay->frames, (size_t)replay->frame_count * sizeof *replay->frames);
    if (!err) err = session_load(iso_path, replay, &p->session);
    if (!err) err = recover_replay(&p->session.sim, &p->replay, p->inputs, &p->verified, &p->mismatch);
    if (!err && !p->verified) err = "no replay frames could be recovered and verified";
    if (!err) {
        if (p->verified == replay->frame_count && replay->crc_ok && (replay->flags & REPLAY_GOAL) &&
            p->session.sim.finished && !p->session.sim.bonus) {
            int collected = banana_score(p);
            if (replay->stage_score >= collected && replay->stage_score <= 999999999)
                p->goal_score = replay->stage_score - collected;
        }
        p->ready_frames = p->session.sim.ready_frames;
        err = rewind_playback(p);
    }
    if (err) playback_free(p);
    return err;
}

const char *playback_step(Playback *p)
{
    if (p->next_frame >= p->verified) return NULL;
    Sim *sim = &p->session.sim;
    const RecoveredFrame *input = &p->inputs[p->next_frame];
    int reset = p->next_frame == 0 || (sim->game == GAME_SMB1 && sim->bonus && sim->finished && sim->bonus_clear <= 1);
    if (reset) world_reset(&p->world);
    else world_step(sim->game, &p->world, sim->camera.yaw, input->stick, input->input_applied);
    if (p->world.tilt.x != input->tilt.x || p->world.tilt.z != input->tilt.z)
        return "playback input update differs from recovery";
    sim_step_world(sim, &p->world);
    Mismatch mismatch = {0};
    if (!verify_frame(sim->game, !p->replay.crc_ok, &sim->recorded, &p->replay.frames[p->next_frame], p->recon, &mismatch))
        return "playback physics differs from recovery";
    p->next_frame++;
    return NULL;
}

const char *playback_seek(Playback *p, int frame)
{
    if (frame < 0 || frame > p->verified) return "playback frame is out of range";
    const char *err = frame < p->next_frame ? rewind_playback(p) : NULL;
    while (!err && p->next_frame < frame) err = playback_step(p);
    return err;
}

const char *playback_save_state(const Playback *p, PlaybackState *state)
{
    if (state->saved && state->sim.stage != &p->session.stage) playback_free_state(state);
    if (state->saved) sim_copy(&state->sim, &p->session.sim);
    else {
        const char *err = sim_clone(&state->sim, &p->session.sim);
        if (err) return err;
    }
    state->world = p->world;
    memcpy(state->recon, p->recon, sizeof state->recon);
    state->next_frame = p->next_frame;
    state->saved = 1;
    return NULL;
}

const char *playback_load_state(Playback *p, const PlaybackState *state)
{
    if (!state->saved) return "no saved state";
    if (state->sim.stage != &p->session.stage) return "saved state belongs to another replay";
    sim_copy(&p->session.sim, &state->sim);
    p->world = state->world;
    memcpy(p->recon, state->recon, sizeof p->recon);
    p->next_frame = state->next_frame;
    return NULL;
}

void playback_free_state(PlaybackState *state)
{
    sim_free(&state->sim);
    state->saved = 0;
}
