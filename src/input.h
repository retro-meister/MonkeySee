#ifndef MONKEYSEE_INPUT_H
#define MONKEYSEE_INPUT_H

#include "mathutil.h"

typedef struct {
    int8_t x;
    int8_t y;
} StickInput;

typedef struct {
    int16_t x;
    int16_t z;
} Tilt;

typedef struct {
    Tilt tilt;
    Vec up;
    Vec down;
} World;

void world_reset(World *world);
void world_step(int game, World *world, int16_t camera_yaw, StickInput stick, int input_applied);
Tilt stick_tilt(int game, int16_t camera_yaw, Tilt previous, StickInput stick);
Tilt stick_tilt_smb2(int game, int16_t camera_yaw, Vec *up, StickInput stick);

#endif
