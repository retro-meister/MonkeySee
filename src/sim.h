#ifndef MONKEYSEE_SIM_H
#define MONKEYSEE_SIM_H

#include <stdint.h>

#include "mathutil.h"
#include "stage.h"
#include "vec.h"

enum {
    BALL_FLAG_COLLIDED = 1 << 0,
    BALL_FLAG_HARD_HIT = 1 << 2,
    BALL_FLAG_5 = 1 << 5,
    BALL_FLAG_NO_GRAVITY = 1 << 8,
    BALL_FLAG_REVERSE_GRAVITY = 1 << 9,
    BALL_FLAG_GOAL_SLOWDOWN = 1 << 10,
    BALL_FLAG_14 = 1 << 14,
    BALL_FLAG_16 = 1 << 16,
};

typedef struct {
    Vec point;
    Vec normal;
} ColiPlane;

typedef struct {
    uint32_t flags;
    Vec pos;
    Vec prev_pos;
    Vec vel;
    float radius;
    float gravity;
    float restitution;
    float hardest_speed;
    ColiPlane hardest_plane;
    int hardest_group;
    float friction;
    int group;
} PhysBall;

typedef struct {
    Mtx transform;
    Mtx prev_transform;
} GroupState;

typedef struct {
    uint32_t flags;
    uint32_t prev_flags;
    Vec pos;
    Vec prev_pos;
    Vec vel;
    int16_t rot_x, rot_y, rot_z;
    int16_t angular_vel[3];
    float gravity;
    float radius;
    float restitution;
    Mtx transform;
    Mtx prev_transform;
    Quat spin;
    Quat ape_spin;
    Vec contact_offset;
    float contact_offset_len;
    float speed;
    Vec contact_normal;
    float hardest_speed;
    int frames;
    int16_t facing_yaw;
} Ball;

typedef struct {
    const MathUtil *mu;
    const Stage *stage;
    int game;
    GroupState *groups;
    Ball ball;
} Sim;

const char *sim_init(Sim *sim, const MathUtil *mu, const Stage *stage);
void sim_free(Sim *sim);
void sim_ready(Sim *sim);
void sim_ball_step(Sim *sim, int16_t tilt_x, int16_t tilt_z, int16_t camera_yaw);

void collide_ball_with_stage(const Sim *sim, PhysBall *b);
void collide_ball_with_plane(const Sim *sim, PhysBall *b, const ColiPlane *plane);

#endif
