#ifndef MONKEYSEE_INPUT_H
#define MONKEYSEE_INPUT_H

#include "mathutil.h"

#define STICK_MAX 60
#define STICK_STEPS (2 * STICK_MAX + 1)
#define STICK_PAIRS (STICK_STEPS * STICK_STEPS)
#define STICK_MAX_TILT 4187
#define STICK_TRAVEL_MAX 99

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

extern const int8_t stick_square_gate[8][2];
extern const int8_t stick_octagon_gate[8][2];

int stick_response(int travel);
int stick_travel(int value);
int stick_gate_map(const int8_t from[8][2], const int8_t to[8][2], float x, float y, float *out_x, float *out_y);
void world_reset(World *world);
void world_set_tilt(World *world, Tilt tilt);
void world_step(int game, World *world, int16_t camera_yaw, StickInput stick, int input_applied);
Tilt stick_tilt(int game, int16_t camera_yaw, Tilt previous, StickInput stick);
Tilt stick_tilt_smb2(int game, int16_t camera_yaw, Vec *up, StickInput stick);
int recover_sticks(int game, int16_t camera_yaw, Tilt previous, Tilt recorded, StickInput *candidates, int capacity);
int recover_sticks_smb2(int game, int16_t camera_yaw, Vec up, Tilt recorded, uint16_t tilt_z_mask,
                        StickInput *candidates, int capacity);

#endif
