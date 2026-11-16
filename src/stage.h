#ifndef MONKEYSEE_STAGE_H
#define MONKEYSEE_STAGE_H

#include <stdint.h>

#include "iso.h"
#include "vec.h"

enum { TRACK_ROT_X, TRACK_ROT_Y, TRACK_ROT_Z, TRACK_POS_X, TRACK_POS_Y, TRACK_POS_Z, TRACK_COUNT };

typedef struct {
    int32_t ease;
    float time;
    float value;
    float tangent_in;
    float tangent_out;
} Keyframe;

typedef struct {
    int present;
    int count;
    Keyframe *keys;
} KeyframeTrack;

typedef struct {
    Vec pos;
    Vec normal;
    S16Vec rot;
    uint16_t flags;
    float vert2[2];
    float vert3[2];
    float edge2_normal[2];
    float edge3_normal[2];
} StageTriangle;

typedef struct {
    float origin_x, origin_z;
    float step_x, step_z;
    int32_t cells_x, cells_z;
    int32_t *cell_start;
    int16_t *cell_triangles;
} StageGrid;

typedef struct {
    Vec pos;
    S16Vec rot;
    uint8_t type;
} StageGoal;

typedef struct {
    Vec pos;
    S16Vec rot;
    Vec scale;
} StagePlacement;

typedef struct {
    Vec pos;
    uint32_t type;
} StageBanana;

typedef struct {
    Vec pos;
    float radius;
} StageSphere;

typedef struct {
    Vec pos;
    float radius;
    float height;
    S16Vec rot;
} StageCylinder;

typedef struct {
    Vec pos;
    Vec size;
    S16Vec rot;
} StageFalloutVolume;

typedef struct {
    Vec pos;
    S16Vec rot;
    uint16_t playback_state;
    uint16_t anim_group_id;
} StageButton;

typedef struct {
    uint32_t flags;
    Vec pos;
    S16Vec rot;
    int dest_group;
    int dest_index;
} StageWormhole;

typedef struct {
    Vec origin;
    S16Vec rot;
    uint16_t anim_flags;
    int has_animation;
    KeyframeTrack tracks[TRACK_COUNT];
    Vec conveyor;
    int triangle_count;
    StageTriangle *triangles;
    StageGrid grid;
    int goal_count;
    StageGoal *goals;
    int bumper_count;
    StagePlacement *bumpers;
    int jamabar_count;
    StagePlacement *jamabars;
    int banana_count;
    StageBanana *bananas;
    int cone_count;
    StagePlacement *cones;
    int sphere_count;
    StageSphere *spheres;
    int cylinder_count;
    StageCylinder *cylinders;
    int has_shape_lists;
    int fallout_volume_count;
    StageFalloutVolume *fallout_volumes;
    int button_count;
    StageButton *buttons;
    int wormhole_count;
    StageWormhole *wormholes;
    uint16_t anim_group_id;
    uint32_t initial_playback_state;
    float loop_start_seconds;
    float loop_end_seconds;
    int has_bound_sphere;
    Vec bound_center;
    float bound_radius;
    float seesaw_sensitivity;
    float seesaw_friction;
    float seesaw_spring;
} StageGroup;

typedef struct {
    Vec center;
    float radius;
} ModelBound;

typedef struct {
    int stage_id;
    float loop_start_seconds;
    float loop_end_seconds;
    Vec start_pos;
    S16Vec start_rot;
    int has_fallout;
    float fallout_y;
    int has_race_data;
    int group_count;
    StageGroup *groups;
    ModelBound bumper_model;
    ModelBound jamabar_model;
    ModelBound button_models[5];
    ModelBound goal_model;
    ModelBound goal_tape_model;
    ModelBound goal_bag_model;
} Stage;

const char *stage_load(Iso *iso, int stage_id, Stage *stage);
void stage_free(Stage *stage);
const char *stage_load_models(Iso *iso, Stage *stage);
const char *stage_load_goal_models(Iso *iso, Stage *stage);

#endif
