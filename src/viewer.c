#include <stdio.h>
#include <stdlib.h>

#include "sokol_app.h"
#include "sokol_log.h"
#include "render.h"
#include "sokol_glue.h"
#include "viewer.h"

typedef struct {
    Playback *playback;
    Renderer renderer;
    PlaybackState saved;
    double accumulator;
    int speed;
    int paused;
    int wireframe;
    int initialized;
    const char *error;
    const char *notice;
} Viewer;

static const float speeds[] = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f};

static void viewer_init(void *data)
{
    Viewer *v = data;
    v->error = renderer_init(&v->renderer, &v->playback->session.stage, sglue_environment());
    v->initialized = !v->error;
    if (v->error) { fprintf(stderr, "monkeysee: %s\n", v->error); sapp_request_quit(); }
}

static void viewer_frame(void *data)
{
    Viewer *v = data;
    if (!v->initialized) return;
    Playback *p = v->playback;
    if (!v->paused && !v->error) {
        double elapsed = sapp_frame_duration();
        if (elapsed > 0.25) elapsed = 0.25;
        v->accumulator += elapsed * (double)speeds[v->speed];
        while (v->accumulator >= 1.0 / 60.0 && p->next_frame < p->verified && !v->error) {
            v->error = playback_step(p);
            v->accumulator -= 1.0 / 60.0;
        }
        if (v->error || p->next_frame == p->verified) v->paused = 1;
    }
    const char *err = renderer_frame(&v->renderer, p, v->paused, speeds[v->speed], v->wireframe, v->error, v->notice,
                                     v->saved.saved ? v->saved.next_frame - 1 : -1);
    if (err) { v->error = err; v->paused = 1; }
}

static void viewer_event(const sapp_event *event, void *data)
{
    Viewer *v = data;
    if (event->type == SAPP_EVENTTYPE_UNFOCUSED) { v->paused = 1; v->accumulator = 0; }
    if (event->type != SAPP_EVENTTYPE_KEY_DOWN || !v->initialized) return;
    if (event->key_repeat && event->key_code != SAPP_KEYCODE_LEFT && event->key_code != SAPP_KEYCODE_RIGHT) return;
    if (event->key_code != SAPP_KEYCODE_F5 && event->key_code != SAPP_KEYCODE_F9) v->notice = NULL;
    Playback *p = v->playback;
    int target = p->next_frame;
    switch (event->key_code) {
    case SAPP_KEYCODE_F5:
        v->error = playback_save_state(p, &v->saved);
        v->notice = v->error ? NULL : "STATE SAVED";
        break;
    case SAPP_KEYCODE_F9:
        if (!v->saved.saved) v->notice = "NO SAVED STATE";
        else {
            v->error = playback_load_state(p, &v->saved);
            v->notice = v->error ? NULL : "STATE LOADED";
            target = p->next_frame;
        }
        break;
    case SAPP_KEYCODE_SPACE:
        if (p->next_frame == p->verified) target = 1;
        v->paused = !v->paused;
        break;
    case SAPP_KEYCODE_LEFT: v->paused = 1; if (target > 1) target--; break;
    case SAPP_KEYCODE_RIGHT: v->paused = 1; if (target < p->verified) target++; break;
    case SAPP_KEYCODE_R:
    case SAPP_KEYCODE_HOME: target = 1; break;
    case SAPP_KEYCODE_END: target = p->verified; v->paused = 1; break;
    case SAPP_KEYCODE_COMMA: if (v->speed > 0) v->speed--; break;
    case SAPP_KEYCODE_PERIOD: if (v->speed < 4) v->speed++; break;
    case SAPP_KEYCODE_W: v->wireframe = !v->wireframe; break;
    case SAPP_KEYCODE_ESCAPE: sapp_request_quit(); break;
    default: return;
    }
    v->accumulator = 0;
    if (target != p->next_frame) v->error = playback_seek(p, target);
    if (v->error) v->paused = 1;
    sapp_consume_event();
}

static void viewer_cleanup(void *data)
{
    Viewer *v = data;
    renderer_free(&v->renderer);
    playback_free_state(&v->saved);
    playback_free(v->playback);
    free(v->playback);
#ifdef __EMSCRIPTEN__
    free(v);
#endif
}

int viewer_run(Playback *playback)
{
    Viewer *v = calloc(1, sizeof *v);
    const char *err = v ? playback_seek(playback, 1) : "out of memory";
    if (err) {
        fprintf(stderr, "monkeysee: %s\n", err);
        playback_free(playback); free(playback); free(v);
        return 1;
    }
    v->playback = playback;
    v->speed = 2;
    sapp_desc desc = {
        .user_data = v,
        .init_userdata_cb = viewer_init,
        .frame_userdata_cb = viewer_frame,
        .event_userdata_cb = viewer_event,
        .cleanup_userdata_cb = viewer_cleanup,
        .width = 1280, .height = 720,
        .sample_count = 4,
        .high_dpi = true,
        .window_title = "MonkeySee",
        .logger.func = slog_func,
    };
    sapp_run(&desc);
#ifdef __EMSCRIPTEN__
    return 0;
#else
    int code = v->error ? 1 : 0;
    free(v);
    return code;
#endif
}
