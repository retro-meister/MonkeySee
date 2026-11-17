#ifndef MONKEYSEE_SIM_H
#define MONKEYSEE_SIM_H

#include <stdint.h>

#include "game.h"
#include "input.h"
#include "mathutil.h"
#include "motion.h"
#include "stage.h"
#include "vec.h"

#define SIM_READY_FRAMES 23
#define SIM_READY_RETRY 120
#define SIM_READY_FIRST_ENTRY 360
#define SIM_MAX_STOBJS 144
#define SMB1_MAX_STOBJS 128
#define SIM_MAX_GOALS 16
#define SIM_MAX_BANANAS 256

enum {
    BALL_FLAG_COLLIDED = 1 << 0,
    BALL_FLAG_EDGE = 1 << 1,
    BALL_FLAG_HARD_HIT = 1 << 2,
    BALL_FLAG_5 = 1 << 5,
    BALL_FLAG_6 = 1 << 6,
    BALL_FLAG_NO_GRAVITY = 1 << 8,
    BALL_FLAG_REVERSE_GRAVITY = 1 << 9,
    BALL_FLAG_GOAL_SLOWDOWN = 1 << 10,
    BALL_FLAG_FALLOUT = 1 << 11,
    BALL_FLAG_GOAL = 1 << 12,
    BALL_FLAG_13 = 1 << 13,
    BALL_FLAG_14 = 1 << 14,
    BALL_FLAG_16 = 1 << 16,
    BALL_FLAG_HIT_EARLY = 1 << 27,
    BALL_FLAG_HIT_HARDEST = 1 << 28,
    BALL_FLAG_HIT_HARD = 1 << 29,
    BALL_FLAG_HIT_MEDIUM = 1 << 30,
    BALL_FLAG_HIT_SOFT = 1u << 31,
};

enum { BALL_STATE_PLAY, BALL_STATE_GOAL_INIT, BALL_STATE_GOAL_MAIN };

enum { APE_ANIM_LANDING = 0, APE_ANIM_ROLLING = 1, APE_ANIM_IDLE = 4, APE_ANIM_START = 5 };

typedef struct {
    Vec point;
    Vec normal;
} ColiPlane;

typedef struct {
    Vec pos;
    Vec normal;
    float width;
    float height;
} ColiRect;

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
    Vec pos;
    Vec prev_pos;
    S16Vec rot;
    S16Vec prev_rot;
    Mtx transform;
    Mtx prev_transform;
    int anim_frame;
    uint32_t playback_state;
    float seesaw_angle;
    float seesaw_prev_angle;
    float seesaw_velocity;
    Mtx seesaw_transform;
    Mtx seesaw_inverse;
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
    int state;
} Ball;

typedef struct {
    Vec look;
    Vec boom;
    Vec eye;
    Vec eye_vel;
    int16_t yaw;
    int16_t pitch;
    int16_t yaw_turn;
    int16_t rot_x, rot_z;
    int standstill;
} Camera;

typedef struct {
    Quat orientation;
    uint32_t flags;
    int animation;
    int step;
    int landing;
    int force_motion;
    int requested_motion, requested_variant;
    int current_motion, current_variant;
    int blend_count, blend_length;
    int motion_frame;
    float ground_y;
} Ape;

typedef struct {
    int group;
    Vec pos;
    float radius;
    int collectable;
} Banana;

enum { STOBJ_BUMPER, STOBJ_JAMABAR, STOBJ_BUTTON, STOBJ_GOAL_TAPE, STOBJ_GOAL_BAG, STOBJ_RETURN_GATE };

typedef struct {
    Vec pos;
    Vec dir;
    Vec vel;
    uint32_t flags;
    float length;
} TapeNode;

typedef struct {
    float floor_y;
    float end_y;
    float target_y;
    int broken;
    TapeNode nodes[8];
} GoalTape;

typedef struct {
    int type;
    int group;
    Vec spawn_pos;
    Vec pos;
    S16Vec rot;
    Vec origin;
    float radius;
    float model_radius;
    Vec position;
    Vec prev_position;
    Vec local_pos;
    Vec local_vel;
    int rotate_yxz;
    S16Vec goal_rot;
    int tape;
    int opened;
    uint32_t button_mode;
    int button_playback;
    int button_target;
} Stobj;

typedef struct {
    int game;
    const Stage *stage;
    GroupState *groups;
    Ball ball;
    Ball recorded;
    Camera camera;
    Ape ape;
    MotionData motion;
    int frame;
    int stage_timer;
    int anim_timer;
    int ready_frames;
    int finished;
    int bonus;
    int bonus_wave;
    int bonus_clear;
    Vec world_down;
    int stobj_count;
    Stobj stobjs[SIM_MAX_STOBJS];
    GoalTape tapes[SIM_MAX_GOALS];
    int banana_count;
    Banana bananas[SIM_MAX_BANANAS];
} Sim;

const char *sim_init(Sim *sim, int game, const Stage *stage, const MotionData *motion);
void sim_free(Sim *sim);
const char *sim_clone(Sim *dst, const Sim *src);
void sim_copy(Sim *dst, const Sim *src);
const char *sim_ready(Sim *sim, int stage_timer);
const char *sim_ready_duration(Sim *sim, int stage_timer, int ready_frames);
void sim_step(Sim *sim, int16_t tilt_x, int16_t tilt_z);
void sim_step_world(Sim *sim, const World *world);

void stage_reset(Sim *sim);
void stage_animate(Sim *sim, int timer);
void stage_animate_ready(Sim *sim, int timer);
void seesaw_impulse(Sim *sim, int group, Vec point, Vec force);

void ball_ready(Sim *sim);
void ball_wait(Sim *sim);
void ball_drop(Sim *sim);
void ball_step(Sim *sim, int16_t tilt_x, int16_t tilt_z, int16_t camera_yaw);
PhysBall physball_from_ball(const Ball *b);

void objects_reset(Sim *sim);
void objects_update(Sim *sim);
void objects_collide(Sim *sim);
void wormhole_teleport(Sim *sim);
void goal_check(Sim *sim);
int bananas_left(const Sim *sim);

void physball_to_group(const Sim *sim, PhysBall *b, int group);
Mtx object_mtx(Vec pos, S16Vec rot);
void collide_ball_with_stage(Sim *sim, PhysBall *b);
void collide_ball_with_plane(int game, PhysBall *b, const ColiPlane *plane);
void collide_rect(const Sim *sim, PhysBall *b, const ColiRect *r);
void collide_ball_with_cylinder(const Sim *sim, PhysBall *b, const StageCylinder *c);
int moving_spheres_touch(Vec prev, Vec pos, Vec other_prev, Vec other_pos, float radius, float other_radius);
int raycast_stage_down(const Sim *sim, Vec pos, Vec *hit, Vec *normal);
int ball_fell_out(const Sim *sim, const Ball *ball);

int16_t camera_ready_yaw(const Sim *sim);
void camera_init(Sim *sim, int16_t start_yaw);
void camera_level(Sim *sim);
void camera_fallout(Sim *sim);
void ape_init(Sim *sim, int16_t start_yaw);
void ape_step(Sim *sim);
void ape_animate(Sim *sim);
void ball_update_facing(Sim *sim);

#endif
