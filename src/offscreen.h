#ifndef MONKEYSEE_OFFSCREEN_H
#define MONKEYSEE_OFFSCREEN_H

#include <stdint.h>

#include "sokol_gfx.h"

typedef struct {
    const void *device;
    const void *context;
    const void *buffer;
    sg_image color;
    sg_image depth;
    sg_image resolve;
    sg_attachments attachments;
    int width;
    int height;
    int samples;
} Offscreen;

const char *offscreen_environment(Offscreen *offscreen, int samples, sg_environment *environment);
const char *offscreen_targets(Offscreen *offscreen, int width, int height);
const char *offscreen_read(Offscreen *offscreen, uint8_t *pixels, int stride);
void offscreen_free(Offscreen *offscreen);

#endif
