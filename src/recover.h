#ifndef MONKEYSEE_RECOVER_H
#define MONKEYSEE_RECOVER_H

#include "verify.h"
#include "input.h"

typedef struct {
    int16_t camera_yaw;
    StickInput stick;
    Tilt tilt;
    int candidates;
    int input_applied;
} RecoveredFrame;

const char *recover_replay(Sim *sim, const Replay *replay, RecoveredFrame *frames, int *recovered,
                           Mismatch *mismatch);

#endif
