#ifndef MONKEYSEE_OVERLAY_H
#define MONKEYSEE_OVERLAY_H

#include <stdint.h>

#include "recover.h"

#define OVERLAY_WIDTH 640
#define OVERLAY_HEIGHT 260
#define OVERLAY_WIDE_WIDTH 480
#define OVERLAY_WIDE_HEIGHT 1080

typedef struct {
    uint8_t *base;
    int *jumps;
    int wide;
    int width;
    int height;
} Overlay;

const char *overlay_init(Overlay *overlay, int wide, const RecoveredFrame *inputs, int count);
void overlay_free(Overlay *overlay);
void overlay_draw(const Overlay *overlay, uint8_t *pixels, const RecoveredFrame *inputs, int count, int frame,
                  const char *label);

#endif
