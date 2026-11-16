#ifndef MONKEYSEE_MOTION_H
#define MONKEYSEE_MOTION_H

#include "iso.h"

#define MOTION_COUNT 10
#define MOTION_VARIANTS 13

typedef struct {
    uint16_t blend_frames[MOTION_COUNT][MOTION_VARIANTS];
    float speed_thresholds[MOTION_COUNT][MOTION_VARIANTS];
    uint16_t clip_frames[4];
    int loaded;
} MotionData;

const char *motion_load(Iso *iso, int character, MotionData *motion);

#endif
