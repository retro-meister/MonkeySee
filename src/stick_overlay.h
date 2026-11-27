#ifndef MONKEYSEE_STICK_OVERLAY_H
#define MONKEYSEE_STICK_OVERLAY_H

#include "recover.h"

#define STICK_OVERLAY_SIZE 240
#define STICK_OVERLAY_X 24
#define STICK_OVERLAY_BOTTOM 176

typedef struct StickOverlay StickOverlay;

StickOverlay *stick_overlay_load(const char *iso_path);
void stick_overlay_free(StickOverlay *stick);
const uint8_t *stick_overlay_pixels(StickOverlay *stick, const RecoveredFrame *frame);

#endif
