#ifndef MONKEYSEE_RENDER_H
#define MONKEYSEE_RENDER_H

#include "sokol_gfx.h"
#include "util/sokol_gl.h"
#include "util/sokol_debugtext.h"
#include "playback.h"

typedef struct {
    Vec *vertices;
    float *shades;
    int count;
} RenderMesh;

typedef struct {
    RenderMesh *meshes;
    int mesh_count;
    int initialized;
    const char *error;
    sgl_pipeline scene;
    sgl_pipeline overlay;
    sdtx_context hud;
} Renderer;

const char *renderer_init(Renderer *renderer, const Stage *stage);
void renderer_free(Renderer *renderer);
const char *renderer_frame(Renderer *renderer, const Playback *playback, int paused, float speed, int wireframe,
                     const char *error, const char *notice, int saved_frame);

#endif
