#include <math.h>
#include <stdlib.h>

#include "jitter.h"

#define JITTER_HELD_FRAMES 3
#define JITTER_MIN_JUMP 8
#define JITTER_FULL_JUMP 30
#define JITTER_RIM 54
#define JITTER_CENTRE 2
#define JITTER_MIN_FRAMES 300
#define JITTER_STEEPNESS 2
#define FRAMES_PER_SECOND 60

#define WEIGHT_MIDDLE_MIDDLE 1.0f
#define WEIGHT_MIDDLE_RIM 0.8f
#define WEIGHT_RIM_RIM 0.8f
#define WEIGHT_CENTRE_MIDDLE 0.6f
#define WEIGHT_CENTRE_RIM 0.05f

enum { ZONE_CENTRE, ZONE_MIDDLE, ZONE_RIM };

static int usable(const RecoveredFrame *input)
{
    return input->input_applied && input->candidates == 1;
}

static int axis_value(const RecoveredFrame *input, int axis)
{
    return axis ? input->stick.y : input->stick.x;
}

static int zone(int value)
{
    value = abs(value);
    if (value >= JITTER_RIM) return ZONE_RIM;
    if (value <= JITTER_CENTRE) return ZONE_CENTRE;
    return ZONE_MIDDLE;
}

static float weight(int from, int to)
{
    int low = from < to ? from : to, high = from < to ? to : from;
    if (low == ZONE_MIDDLE && high == ZONE_MIDDLE) return WEIGHT_MIDDLE_MIDDLE;
    if (low == ZONE_MIDDLE && high == ZONE_RIM) return WEIGHT_MIDDLE_RIM;
    if (low == ZONE_RIM) return WEIGHT_RIM_RIM;
    if (high == ZONE_MIDDLE) return WEIGHT_CENTRE_MIDDLE;
    if (high == ZONE_RIM) return WEIGHT_CENTRE_RIM;
    return 0;
}

static int held_frames(const RecoveredFrame *inputs, int count, int frame, int axis, int step)
{
    int value = axis_value(&inputs[frame], axis), held = 0;
    for (int i = frame; i >= 0 && i < count && usable(&inputs[i]) && axis_value(&inputs[i], axis) == value; i += step)
        held++;
    return held;
}

float input_jitter(const RecoveredFrame *inputs, int count)
{
    int frames = 0;
    float total = 0;
    for (int i = 0; i < count; i++) frames += usable(&inputs[i]);
    for (int i = 1; i < count; i++) {
        for (int axis = 0; axis < 2; axis++) {
            int before = axis_value(&inputs[i - 1], axis), after = axis_value(&inputs[i], axis);
            int jump = abs(after - before);
            if (jump < JITTER_MIN_JUMP) continue;
            if (held_frames(inputs, count, i - 1, axis, -1) < JITTER_HELD_FRAMES) continue;
            if (held_frames(inputs, count, i, axis, 1) < JITTER_HELD_FRAMES) continue;
            total += weight(zone(before), zone(after)) * fminf((float)jump / JITTER_FULL_JUMP, 1);
        }
    }
    float rate = total * FRAMES_PER_SECOND / (float)(frames > JITTER_MIN_FRAMES ? frames : JITTER_MIN_FRAMES);
    return 1 - expf(-JITTER_STEEPNESS * rate);
}
