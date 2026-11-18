#ifndef MONKEYSEE_RECOVER_H
#define MONKEYSEE_RECOVER_H

#include "input.h"
#include "replay.h"
#include "sim.h"

enum { MISMATCH_PHYSICS, MISMATCH_TILT, MISMATCH_AMBIGUOUS };

typedef struct {
    int frame;
    int kind;
    int candidates;
    int16_t sim_delta[3];
    int16_t sim_rot[3];
    int8_t sim_contact_normal[3];
    int8_t sim_hardest_speed;
    uint32_t sim_flags;
    int damaged_rotations;
} Mismatch;

int verify_frame(int game, int damaged_save, const Ball *ball, const ReplayFrame *frame, float recon[3],
                 Mismatch *mismatch);
const char *verify_replay(Sim *sim, const Replay *replay, int *verified, Mismatch *mismatch);

typedef struct {
    int16_t camera_yaw;
    StickInput stick;
    Tilt tilt;
    int candidates;
    int input_applied;
} RecoveredFrame;

int input_teleport(const RecoveredFrame *inputs, int count, int frame, int axis);
float input_jitter(const RecoveredFrame *inputs, int count);
const char *recover_replay(Sim *sim, const Replay *replay, RecoveredFrame *frames, int *recovered,
                           Mismatch *mismatch);

#endif
