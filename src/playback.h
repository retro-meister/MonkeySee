#ifndef MONKEYSEE_PLAYBACK_H
#define MONKEYSEE_PLAYBACK_H

#include "recover.h"
#include "session.h"

typedef struct {
    Session session;
    Replay replay;
    RecoveredFrame *inputs;
    Mismatch mismatch;
    World world;
    float recon[3];
    int verified;
    int ready_frames;
    int next_frame;
    int goal_score;
} Playback;

typedef struct {
    Sim sim;
    World world;
    float recon[3];
    int next_frame;
    int saved;
} PlaybackState;

const char *playback_load(const char *iso_path, const Replay *replay, Playback *playback);
void playback_free(Playback *playback);
const char *playback_step(Playback *playback);
const char *playback_seek(Playback *playback, int frame);
int playback_score(const Playback *playback);
const char *playback_save_state(const Playback *playback, PlaybackState *state);
const char *playback_load_state(Playback *playback, const PlaybackState *state);
void playback_free_state(PlaybackState *state);

#endif
