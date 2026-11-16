#ifndef MONKEYSEE_RECOVER_H
#define MONKEYSEE_RECOVER_H

#include "verify.h"

typedef struct {
    int8_t x;
    int8_t y;
} StickInput;

typedef struct {
    int16_t x;
    int16_t z;
} Tilt;

typedef struct {
    int16_t camera_yaw;
    StickInput stick;
    Tilt tilt;
    int candidates;
    int input_applied;
} RecoveredFrame;

Tilt stick_tilt(const MathUtil *mu, int16_t camera_yaw, Tilt previous, StickInput stick);
int recover_sticks(const MathUtil *mu, int16_t camera_yaw, Tilt previous, Tilt recorded,
                   StickInput *candidates, int capacity);
const char *recover_replay(Sim *sim, const Replay *replay, RecoveredFrame *frames, int *recovered,
                           Mismatch *mismatch);

#endif
