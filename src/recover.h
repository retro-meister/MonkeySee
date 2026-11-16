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

int recover_sticks(const MathUtil *mu, int16_t camera_yaw, Tilt previous, Tilt recorded,
                   StickInput *candidates, int capacity);
int recover_sticks_smb2(const MathUtil *mu, int16_t camera_yaw, Vec up, Tilt recorded, uint16_t tilt_z_mask,
                        StickInput *candidates, int capacity);
const char *recover_replay(Sim *sim, const Replay *replay, RecoveredFrame *frames, int *recovered,
                           Mismatch *mismatch);

#endif
