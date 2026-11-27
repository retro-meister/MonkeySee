#ifndef MONKEYSEE_RENDER_H
#define MONKEYSEE_RENDER_H

#include "sokol_gfx.h"
#include "util/sokol_gl.h"
#include "util/sokol_debugtext.h"
#include "playback.h"
#include "offscreen.h"
#include "panel.h"
#include "stick_overlay.h"

typedef struct {
    Vec *vertices;
    float *shades;
    int count;
} RenderMesh;

typedef struct {
    RenderMesh *meshes;
    int mesh_count;
    int max_vertices;
    float panel_cell;
    float button[4];
    float button_sim[4];
    float seek[4];
    int initialized;
    const char *error;
    sgl_pipeline scene;
    sgl_pipeline overlay;
    sdtx_context hud;
    StickOverlay *stick;
    sg_image stick_image;
    sg_view stick_view;
    sg_sampler stick_sampler;
} Renderer;

#define RENDER_BASE_VERTICES 262144

const char *renderer_init(Renderer *renderer, sg_environment environment);
const char *renderer_stage(Renderer *renderer, const Stage *stage);
void renderer_load_stick(Renderer *renderer, const char *iso_path);
void renderer_present(Renderer *renderer);
void renderer_free(Renderer *renderer);
const char *render_video(Playback *playback, const char *iso_path, int wide, const char *out_path);
void renderer_scene(Renderer *renderer, const Playback *playback, int x, int y, int width, int height);
const char *renderer_frame(Renderer *renderer, const Playback *playback, const Panel *panel, int paused, float speed,
                           const char *error, const char *notice, int saved_frame);

typedef struct {
    Renderer renderer;
    Offscreen offscreen;
    Panel panel;
    StickOverlay *stick;
    const char *label;
    int tall;
    int width;
    int height;
} PanelVideo;

const char *panel_video_init(PanelVideo *video, int wide, const char *label, const RecoveredFrame *inputs, int count);
const char *panel_video_frame(void *data, int frame, uint8_t *pixels);
void panel_video_free(PanelVideo *video);

#endif
