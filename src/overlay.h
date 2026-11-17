#ifndef MONKEYSEE_OVERLAY_H
#define MONKEYSEE_OVERLAY_H

#include <stdint.h>

#include "recover.h"

#define OVERLAY_WIDTH 640
#define OVERLAY_HEIGHT 260
#define OVERLAY_WIDE_WIDTH 480
#define OVERLAY_WIDE_HEIGHT 1080

void overlay_draw(uint8_t *pixels, int wide, const RecoveredFrame *inputs, int count, int frame, const char *label);

#endif
