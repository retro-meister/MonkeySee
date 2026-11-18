#ifndef MONKEYSEE_PANEL_H
#define MONKEYSEE_PANEL_H

#include "sokol_gfx.h"
#include "util/sokol_gl.h"
#include "recover.h"

#define PANEL_TALL_WIDTH 480
#define PANEL_TALL_HEIGHT 1080
#define PANEL_SHORT_WIDTH 640
#define PANEL_SHORT_HEIGHT 260

typedef struct {
    const RecoveredFrame *inputs;
    int count;
    int *jumps;
    int square;
} Panel;

typedef struct {
    float x;
    float y;
    float scale;
    float target_width;
    float target_height;
    float width;
} PanelPlace;

const char *panel_init(Panel *panel, const RecoveredFrame *inputs, int count);
void panel_free(Panel *panel);
float panel_canvas(const PanelPlace *place, float size);
void panel_text(const PanelPlace *place, float x, float y, float size, const char *text, float r, float g, float b);
void panel_draw(const Panel *panel, sgl_pipeline pipeline, const PanelPlace *place, int tall, int frame,
                const char *label);

#endif
