#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include "sokol_app.h"
#include "sokol_log.h"
#include "browser.h"
#include "jitter.h"
#include "native.h"
#include "render.h"
#include "settings.h"
#include "ui.h"
#include "sokol_glue.h"
#include "viewer.h"
#ifndef __EMSCRIPTEN__
#include "app_icon.h"
#include "export.h"
#define VIEWER_EXPORT
#endif

typedef struct {
    Library *library;
    Browser browser;
    Playback *playback;
    Panel panel;
    Renderer renderer;
    PlaybackState saved;
    double accumulator;
    int speed;
    int paused;
    int initialized;
    int failed;
    int pending;
    int pending_shown;
    int seek_target;
    int dialog;
    int dialog_kinds;
    int play_all;
    int scan;
    int current;
    double hold;
    int advance;
    Ui ui;
    const char *error;
    const char *notice;
    char status[LIBRARY_PATH_SIZE + 128];
    char export_label[64];
#ifdef VIEWER_EXPORT
    Export export;
    int export_sim;
    int pending_export_sim;
#else
    int web_recording;
    double web_record_tail;
#endif
} Viewer;

static const float speeds[] = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f};

static void set_status(Viewer *v, const char *text)
{
    snprintf(v->status, sizeof v->status, "%s", text ? text : "");
}

static void close_playback(Viewer *v)
{
#ifndef VIEWER_EXPORT
    if (v->web_recording) {
        native_web_record_stop(0);
        v->web_recording = 0;
        v->web_record_tail = 0;
    }
#endif
    v->seek_target = 0;
    if (!v->playback) return;
    panel_free(&v->panel);
    playback_free_state(&v->saved);
    playback_free(v->playback);
    free(v->playback);
    v->playback = NULL;
}

static void open_replay(Viewer *v, int index)
{
    const Replay *r = &v->library->replays.items[index];
    if (!v->library->discs.score[r->game]) {
        snprintf(v->status, sizeof v->status, "NO SMB%d DISC IMAGE", r->game);
        return;
    }
    Playback *p = calloc(1, sizeof *p);
    const char *err = p ? playback_load(v->library->discs.path[r->game], r, p) : "out of memory";
    if (err) {
        free(p);
        set_status(v, err);
        return;
    }
    err = renderer_stage(&v->renderer, &p->session.stage);
    if (!err) err = playback_seek(p, 1);
    if (!err) err = panel_init(&v->panel, p->inputs, p->verified);
    if (err) {
        panel_free(&v->panel);
        playback_free(p);
        free(p);
        set_status(v, err);
        return;
    }
    browser_set_result(&v->browser, index, p->verified, input_jitter(p->inputs, p->verified));
    renderer_load_stick(&v->renderer, v->library->discs.path[r->game]);
    v->current = index;
    v->hold = 0;
    set_status(v, NULL);
    v->playback = p;
    v->paused = 0;
    v->accumulator = 0;
    v->error = NULL;
    v->notice = NULL;
}

static void scan_replays(Viewer *v)
{
    clock_t start = clock();
    const Replays *list = &v->library->replays;
    while (v->scan < list->count && (clock() - start) * 1000 < 8 * (clock_t)CLOCKS_PER_SEC) {
        int index = v->scan++;
        const Replay *r = &list->items[index];
        if (v->browser.verified[index] != -1 || !v->library->discs.score[r->game]) continue;
        Playback *p = calloc(1, sizeof *p);
        const char *err = p ? playback_load(v->library->discs.path[r->game], r, p) : "out of memory";
        if (err) browser_set_result(&v->browser, index, 0, 0);
        else {
            browser_set_result(&v->browser, index, p->verified, input_jitter(p->inputs, p->verified));
            playback_free(p);
        }
        free(p);
    }
}

static void play_from(Viewer *v, int index)
{
    close_playback(v);
    while (index >= 0 && !v->playback) {
        open_replay(v, index);
        if (!v->playback) index = browser_next(&v->browser, index);
    }
    v->play_all = v->playback != NULL;
}

static void viewer_init(void *data)
{
    Viewer *v = data;
    native_maximize();
    const char *err = renderer_init(&v->renderer, sglue_environment());
    if (!err) err = browser_refresh(&v->browser);
    v->initialized = !err;
    if (err) {
        v->failed = 1;
        fprintf(stderr, "monkeysee: %s\n", err);
        sapp_request_quit();
    }
}

static const char *update_export(Viewer *v)
{
#ifdef VIEWER_EXPORT
    if (export_finished(&v->export)) {
        set_status(v, v->export.message);
        v->notice = v->export.message;
    }
    if (!v->export.running) return "EXPORT ALL TO VIDEO";
    if (sapp_frame_count() % 30 == 0) export_progress(&v->export);
    snprintf(v->export_label, sizeof v->export_label, "RECORDING %s", v->export.progress);
    return v->export_label;
#else
    (void)v;
    return NULL;
#endif
}

static void added(Viewer *v)
{
    v->scan = 0;
    settings_save(v->library);
    const char *err = browser_refresh(&v->browser);
    if (err) set_status(v, err);
#ifdef __EMSCRIPTEN__
    native_release(v->library);
    if (native_skipped()) set_status(v, "SKIPPED UNREADABLE FILES");
#endif
}

static void clear_library(Viewer *v, int game)
{
    if (game) library_clear_disc(v->library, game);
    else {
        v->pending = -1;
        library_clear_cards(v->library);
        v->browser.known_count = 0;
        v->browser.selected = -1;
    }
    set_status(v, NULL);
    added(v);
}

#ifdef VIEWER_EXPORT
static void export_chosen(void *data, const char *path)
{
    Viewer *v = data;
    v->dialog = 0;
    if (!path || !v->playback) return;
    const Replay *r = &v->playback->replay;
    const char *source = v->pending_export_sim ? "sim" : "dolphin";
    const char *args[] = {"video", "--source", source, v->library->discs.path[r->game],
                          v->library->replays.cards[r->card], r->name};
    v->export_sim = v->pending_export_sim;
    v->notice = export_start(&v->export, args, 6, path);
}

static void export_all_chosen(void *data, const char *path)
{
    Viewer *v = data;
    v->dialog = 0;
    if (!path) return;
    const char *args[EXPORT_MAX_ARGS];
    int n = 0;
    args[n++] = "videos";
    args[n++] = "--source";
    args[n++] = "dolphin";
    args[n++] = "--combine";
    for (int game = GAME_SMB1; game <= GAME_SMB2; game++)
        if (v->library->discs.score[game]) args[n++] = v->library->discs.path[game];
    if (n + v->library->source_count + 3 > EXPORT_MAX_ARGS) {
        set_status(v, "TOO MANY MEMORY CARDS LOADED TO EXPORT AT ONCE");
        return;
    }
    for (int i = 0; i < v->library->source_count; i++) args[n++] = v->library->sources[i];
    v->export_sim = 0;
    const char *err = export_start(&v->export, args, n, path);
    set_status(v, err ? err : NULL);
}

static void start_export_all(Viewer *v)
{
    if (v->dialog || v->export.running) return;
    if (!v->library->replays.count) {
        set_status(v, "NO REPLAYS LOADED");
        return;
    }
    v->dialog = 1;
    if (native_save("MonkeySee.mp4", export_all_chosen, v) == NATIVE_UNSUPPORTED) {
        v->dialog = 0;
        set_status(v, "NO SAVE DIALOG ON THIS PLATFORM");
    }
}
#endif

static void start_export(Viewer *v, int sim)
{
    Playback *p = v->playback;
    char name[64];
    snprintf(name, sizeof name, "SMB%d-%s.mp4", p->replay.game, p->replay.label);
#ifdef VIEWER_EXPORT
    if (v->dialog || v->export.running) return;
    v->paused = 1;
    v->dialog = 1;
    v->pending_export_sim = sim;
    if (native_save(name, export_chosen, v) == NATIVE_UNSUPPORTED) {
        v->dialog = 0;
        v->notice = "NO SAVE DIALOG ON THIS PLATFORM";
    }
#else
    if (!sim || !native_web_record_available()) {
        v->notice = "DESKTOP VERSION REQUIRED";
        return;
    }
    if (v->web_recording) return;
    const char *err = playback_seek(p, 1);
    if (err) {
        v->error = err;
        v->paused = 1;
        return;
    }
    if (!native_web_record_start(name)) {
        v->notice = "CANNOT START VIDEO EXPORT";
        return;
    }
    v->play_all = 0;
    v->speed = 2;
    v->paused = 0;
    v->seek_target = 0;
    v->accumulator = 0;
    v->error = NULL;
    v->notice = NULL;
    v->web_recording = 1;
    v->web_record_tail = 0;
#endif
}

static void playback_frame(Viewer *v)
{
    Playback *p = v->playback;
    if (v->seek_target > 0 && !v->error) {
        if (v->seek_target != p->next_frame) v->error = playback_seek(p, v->seek_target);
        v->seek_target = 0;
        v->accumulator = 0;
    }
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
    const char *err = renderer_frame(&v->renderer, p, &v->panel, v->paused, speeds[v->speed], v->error, v->notice,
                                     v->saved.saved ? v->saved.next_frame - 1 : -1);
    if (err) { v->error = err; v->paused = 1; }
    if (v->error) v->play_all = 0;
    v->hold = v->play_all && p->next_frame == p->verified ? v->hold + sapp_frame_duration() : 0;
    if (v->hold >= 0.5) {
        v->advance = browser_next(&v->browser, v->current);
        v->play_all = v->advance >= 0;
        if (!v->play_all) close_playback(v);
        return;
    }
    float *seek = v->renderer.seek, value = p->verified > 1 ? (float)(p->next_frame - 1) / (float)(p->verified - 1) : 1;
    if (value < 0) value = 0;
#ifndef VIEWER_EXPORT
    if (v->web_recording) {
        int status = native_web_record_status();
        if (v->error || status != NATIVE_RECORD_ACTIVE) {
            if (v->error) native_web_record_stop(0);
            v->web_recording = 0;
            v->web_record_tail = 0;
            v->paused = 1;
            if (!v->error) v->notice = status == NATIVE_RECORD_READY ? "VIDEO READY TO DOWNLOAD" : "VIDEO EXPORT FAILED";
        } else if (p->next_frame >= p->verified) {
            double before = v->web_record_tail;
            v->web_record_tail += sapp_frame_duration();
            if (before < 0.25 && v->web_record_tail >= 0.25) native_web_record_stop(1);
        } else native_web_record_progress(p->next_frame, p->verified);
    }
#endif
#ifndef VIEWER_EXPORT
    if (!v->web_recording)
#endif
    if (ui_slider(&v->ui, 1, seek[0], seek[1], seek[2], seek[3], &value)) {
        v->paused = 1;
        v->seek_target = 1 + (int)(value * (float)(p->verified - 1) + 0.5f);
    }
    float *button = v->renderer.button;
    float *button_sim = v->renderer.button_sim;
#ifdef VIEWER_EXPORT
    if (v->export.running) {
        if (v->export_sim) {
            ui_button_off(&v->ui, button[0], button[1], button[2], button[3], v->renderer.panel_cell,
                          "EXPORT VIDEO (DOLPHIN)", "RECORDING SIM...");
            ui_button(&v->ui, button_sim[0], button_sim[1], button_sim[2], button_sim[3], v->renderer.panel_cell,
                      "RECORDING SIM...");
        } else {
            ui_button(&v->ui, button[0], button[1], button[2], button[3], v->renderer.panel_cell,
                      "RECORDING IN DOLPHIN...");
            ui_button_off(&v->ui, button_sim[0], button_sim[1], button_sim[2], button_sim[3], v->renderer.panel_cell,
                          "EXPORT VIDEO (SIM)", "RECORDING IN DOLPHIN...");
        }
    } else {
        if (ui_button(&v->ui, button[0], button[1], button[2], button[3], v->renderer.panel_cell,
                      "EXPORT VIDEO (DOLPHIN)"))
            start_export(v, 0);
        if (ui_button(&v->ui, button_sim[0], button_sim[1], button_sim[2], button_sim[3], v->renderer.panel_cell,
                      "EXPORT VIDEO (SIM)"))
            start_export(v, 1);
    }
#else
    ui_button_off(&v->ui, button[0], button[1], button[2], button[3], v->renderer.panel_cell,
                  "EXPORT VIDEO (DOLPHIN)", "DESKTOP VERSION REQUIRED");
    if (v->web_recording) {
        const char *label = v->web_record_tail >= 0.25 ? "FINISHING SIM..." : "RECORDING SIM...";
        ui_button_off(&v->ui, button_sim[0], button_sim[1], button_sim[2], button_sim[3], v->renderer.panel_cell,
                      label, label);
    } else if (!native_web_record_available()) {
        ui_button_off(&v->ui, button_sim[0], button_sim[1], button_sim[2], button_sim[3], v->renderer.panel_cell,
                      "EXPORT VIDEO (SIM)", "DESKTOP VERSION REQUIRED");
    } else if (ui_button(&v->ui, button_sim[0], button_sim[1], button_sim[2], button_sim[3], v->renderer.panel_cell,
                         "EXPORT VIDEO (SIM)")) {
        start_export(v, 1);
    }
#endif
}

static void open_files(Viewer *v, int kind);

static void viewer_frame(void *data)
{
    Viewer *v = data;
    if (!v->initialized) return;
    const char *export_label = update_export(v);
    if (v->advance >= 0) {
        int index = v->advance;
        v->advance = -1;
        play_from(v, index);
    }
    if (v->pending >= 0 && v->pending_shown) {
        int index = v->pending;
        v->pending = -1;
        if (v->play_all) play_from(v, index);
        else open_replay(v, index);
    }
    v->pending_shown = v->pending >= 0;
    if (v->playback) {
        playback_frame(v);
    } else {
        if (v->pending < 0) scan_replays(v);
        int action = browser_draw(&v->browser, &v->renderer, &v->ui, v->status[0] ? v->status : NULL, export_label);
        if (action == BROWSER_OPEN_CARDS) open_files(v, NATIVE_CARDS);
        else if (action == BROWSER_OPEN_DISCS) open_files(v, NATIVE_DISCS);
        else if (action == BROWSER_PLAY_ALL && v->pending < 0) {
            v->pending = browser_next(&v->browser, -1);
            v->play_all = v->pending >= 0;
            if (v->play_all)
                snprintf(v->status, sizeof v->status, "LOADING %s", v->library->replays.items[v->pending].label);
        }
        else if (action == BROWSER_CLEAR_CARDS) clear_library(v, 0);
        else if (action == BROWSER_CLEAR_DISC(GAME_SMB1)) clear_library(v, GAME_SMB1);
        else if (action == BROWSER_CLEAR_DISC(GAME_SMB2)) clear_library(v, GAME_SMB2);
#ifdef VIEWER_EXPORT
        else if (action == BROWSER_EXPORT_ALL) start_export_all(v);
#endif
        else if (action >= 0 && v->pending < 0) {
            v->pending = action;
            snprintf(v->status, sizeof v->status, "LOADING %s", v->library->replays.items[action].label);
        }
    }
    renderer_present(&v->renderer);
#ifndef VIEWER_EXPORT
    if (v->web_recording) native_web_record_frame();
#endif
    ui_end_frame(&v->ui);
}

static int add_path(Viewer *v, const char *path, int kinds)
{
    const char *err = library_add(v->library, path, kinds);
    if (err) set_status(v, err);
    return !err;
}

static void drop_files(Viewer *v)
{
    set_status(v, NULL);
    int loaded = 0;
    for (int i = 0; i < sapp_get_num_dropped_files(); i++)
        loaded |= add_path(v, sapp_get_dropped_file_path(i), LIBRARY_DISCS | LIBRARY_CARDS);
    if (loaded) set_status(v, NULL);
    added(v);
}

#ifdef __EMSCRIPTEN__
static void files_dropped(void *data, char (*paths)[LIBRARY_PATH_SIZE], int count)
{
    Viewer *v = data;
    set_status(v, NULL);
    int loaded = 0;
    for (int i = 0; i < count; i++) loaded |= add_path(v, paths[i], LIBRARY_DISCS | LIBRARY_CARDS);
    if (loaded) set_status(v, NULL);
    added(v);
}
#endif

static void files_chosen(void *data, char (*paths)[LIBRARY_PATH_SIZE], int count)
{
    Viewer *v = data;
    v->dialog = 0;
    set_status(v, NULL);
    int loaded = 0;
    for (int i = 0; i < count; i++) loaded |= add_path(v, paths[i], v->dialog_kinds);
    if (loaded) set_status(v, NULL);
    added(v);
}

static void open_files(Viewer *v, int kind)
{
#ifndef __EMSCRIPTEN__
    if (v->dialog) return;
#endif
    v->dialog = 1;
    v->dialog_kinds = kind == NATIVE_DISCS ? LIBRARY_DISCS : LIBRARY_CARDS;
    if (native_open(kind, files_chosen, v) == NATIVE_UNSUPPORTED) {
        v->dialog = 0;
        set_status(v, "NO FILE PICKER ON THIS PLATFORM; DROP FILES ON THE WINDOW");
    }
}

static void playback_event(Viewer *v, const sapp_event *event)
{
    if (event->type != SAPP_EVENTTYPE_KEY_DOWN) return;
#ifndef VIEWER_EXPORT
    if (v->web_recording) {
        if (event->key_code == SAPP_KEYCODE_ESCAPE) {
            native_web_record_stop(0);
            v->web_recording = 0;
            v->web_record_tail = 0;
            v->paused = 1;
            v->notice = "RECORDING CANCELLED";
            sapp_consume_event();
        }
        return;
    }
#endif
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
    case SAPP_KEYCODE_G: v->panel.square = !v->panel.square; break;
    case SAPP_KEYCODE_COMMA: if (v->speed > 0) v->speed--; break;
    case SAPP_KEYCODE_PERIOD: if (v->speed < 4) v->speed++; break;
    case SAPP_KEYCODE_V:
#ifdef VIEWER_EXPORT
        start_export(v, 0);
#else
        start_export(v, 1);
#endif
        sapp_consume_event();
        return;
    case SAPP_KEYCODE_ESCAPE:
        v->play_all = 0;
        v->advance = -1;
        close_playback(v);
        sapp_consume_event();
        return;
    default: return;
    }
    v->accumulator = 0;
    if (target != p->next_frame) v->error = playback_seek(p, target);
    if (v->error) v->paused = 1;
    sapp_consume_event();
}

static void viewer_event(const sapp_event *event, void *data)
{
    Viewer *v = data;
    if (!v->initialized) return;
    if (event->type == SAPP_EVENTTYPE_UNFOCUSED) {
#ifndef VIEWER_EXPORT
        if (!v->web_recording)
#endif
        { v->paused = 1; v->accumulator = 0; }
    }
    ui_event(&v->ui, event);
    if (event->type == SAPP_EVENTTYPE_FILES_DROPPED) {
        drop_files(v);
        return;
    }
    if (v->playback) {
        playback_event(v, event);
        return;
    }
    if (v->pending >= 0) return;
    int result = browser_event(&v->browser, event);
    if (result == BROWSER_QUIT) sapp_request_quit();
    else if (result >= 0) {
        v->pending = result;
        snprintf(v->status, sizeof v->status, "LOADING %s", v->library->replays.items[result].label);
    }
}

static void viewer_cleanup(void *data)
{
    Viewer *v = data;
#ifdef VIEWER_EXPORT
    export_cancel(&v->export);
#endif
    close_playback(v);
    renderer_free(&v->renderer);
    browser_free(&v->browser);
    library_free(v->library);
    free(v->library);
#ifdef __EMSCRIPTEN__
    free(v);
#endif
}

int viewer_run(Library *library, int open)
{
    Viewer *v = calloc(1, sizeof *v);
    if (!v) {
        fprintf(stderr, "monkeysee: out of memory\n");
        library_free(library);
        free(library);
        return 1;
    }
    v->library = library;
    settings_load(library);
    settings_save(library);
    browser_init(&v->browser, library);
    v->speed = 2;
    v->pending = open;
    v->advance = -1;
#ifdef __EMSCRIPTEN__
    native_on_drop(files_dropped, v);
#endif
    if (open >= 0) snprintf(v->status, sizeof v->status, "LOADING %s", library->replays.items[open].label);
    sapp_desc desc = {
        .user_data = v,
        .init_userdata_cb = viewer_init,
        .frame_userdata_cb = viewer_frame,
        .event_userdata_cb = viewer_event,
        .cleanup_userdata_cb = viewer_cleanup,
        .width = 1280, .height = 720,
        .sample_count = 4,
        .high_dpi = true,
#ifndef __EMSCRIPTEN__
        .icon.images[0] = {.width = 128, .height = 128, .pixels = {monkeysee_icon_rgba, sizeof monkeysee_icon_rgba}},
        .enable_dragndrop = true,
        .max_dropped_files = NATIVE_MAX_FILES,
        .max_dropped_file_path_length = LIBRARY_PATH_SIZE,
#endif
        .window_title = "MonkeySee",
        .logger.func = slog_func,
    };
    sapp_run(&desc);
#ifdef __EMSCRIPTEN__
    return 0;
#else
    int code = v->failed ? 1 : 0;
    free(v);
    return code;
#endif
}
