#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "offscreen.h"
#include "panel.h"
#include "render.h"
#include "video.h"
#include "sokol_app.h"
#include "sokol_glue.h"
#include "sokol_log.h"
#include "util/sokol_debugtext.h"

#define PI_F 3.14159265358979323846f
#define INPUT_HISTORY 120
#define INPUT_TRAIL 20
#define VIDEO_SAMPLES 4

static void render_log(const char *tag, uint32_t level, uint32_t item, const char *message,
                       uint32_t line, const char *filename, void *data)
{
    Renderer *r = data;
    if (level <= 1) r->error = "GRAPHICS ERROR (SEE CONSOLE)";
    slog_func(tag, level, item, message, line, filename, NULL);
}

static void matrix(const Mtx *m)
{
    float values[16] = {0};
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 4; col++) values[col * 4 + row] = m->m[row][col];
    values[15] = 1.0f;
    sgl_mult_matrix(values);
}

static void vertex(Vec p)
{
    sgl_v3f(p.x, p.y, p.z);
}

static void line(Vec a, Vec b)
{
    vertex(a);
    vertex(b);
}

static Vec sphere_point(Vec p, float radius, float latitude, float longitude)
{
    float r = radius * cosf(latitude);
    return (Vec){p.x + r * cosf(longitude), p.y + radius * sinf(latitude), p.z + r * sinf(longitude)};
}

static void sphere(Vec p, float radius, Vec color, int segments, int rings)
{
    sgl_begin_triangles();
    for (int y = 0; y < rings; y++) {
        float a = -PI_F * 0.5f + PI_F * (float)y / (float)rings;
        float b = -PI_F * 0.5f + PI_F * (float)(y + 1) / (float)rings;
        for (int x = 0; x < segments; x++) {
            float c = 2.0f * PI_F * (float)x / (float)segments;
            float d = 2.0f * PI_F * (float)(x + 1) / (float)segments;
            float shade = 0.65f + 0.3f * (float)(y + 1) / (float)rings + 0.05f * (float)(x & 1);
            sgl_c3f(color.x * shade, color.y * shade, color.z * shade);
            Vec v0 = sphere_point(p, radius, a, c), v1 = sphere_point(p, radius, a, d);
            Vec v2 = sphere_point(p, radius, b, c), v3 = sphere_point(p, radius, b, d);
            vertex(v0); vertex(v1); vertex(v2);
            vertex(v2); vertex(v1); vertex(v3);
        }
    }
    sgl_end();
}

static void cylinder(float radius, float height)
{
    sgl_begin_lines();
    for (int i = 0; i < 16; i++) {
        float a = 2.0f * PI_F * (float)i / 16.0f, b = 2.0f * PI_F * (float)(i + 1) / 16.0f;
        Vec p = {radius * cosf(a), -height * 0.5f, radius * sinf(a)};
        Vec q = {radius * cosf(b), p.y, radius * sinf(b)};
        line(p, q);
        p.y = q.y = height * 0.5f;
        line(p, q);
        q.y = -q.y;
        line(p, q);
    }
    sgl_end();
}

static const char *setup_geometry(Renderer *r, int vertices)
{
    if (r->initialized >= 3) sgl_shutdown();
    r->initialized = 2;
    sgl_setup(&(sgl_desc_t){.max_vertices = vertices, .logger = {.func = render_log, .user_data = r}});
    r->initialized = 3;
    r->max_vertices = vertices;
    if (r->error || sgl_error().any) return "geometry renderer initialization failed";
    r->scene = sgl_make_pipeline(&(sg_pipeline_desc){.depth = {.compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = true}});
    r->overlay = sgl_make_pipeline(&(sg_pipeline_desc){
        .depth.compare = SG_COMPAREFUNC_ALWAYS,
        .colors[0].blend = {.enabled = true, .src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, .src_factor_alpha = SG_BLENDFACTOR_ONE,
            .dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA},
    });
    if (r->error || !r->scene.id || !r->overlay.id) return "graphics resource creation failed";
    return NULL;
}

const char *renderer_init(Renderer *r, sg_environment environment)
{
    sg_setup(&(sg_desc){.environment = environment, .logger = {.func = render_log, .user_data = r}});
    r->initialized = 1;
    if (!sg_isvalid() || r->error) return "graphics initialization failed";
    sdtx_setup(&(sdtx_desc_t){.fonts[0] = sdtx_font_oric(), .logger = {.func = render_log, .user_data = r}});
    r->initialized = 2;
    r->hud = sdtx_make_context(&(sdtx_context_desc_t){.char_buf_size = 128});
    if (r->error || !r->hud.id) return "text renderer initialization failed";
    return setup_geometry(r, RENDER_BASE_VERTICES);
}

static void free_meshes(Renderer *r)
{
    if (r->meshes) {
        for (int i = 0; i < r->mesh_count; i++) {
            free(r->meshes[i].vertices);
            free(r->meshes[i].shades);
        }
        free(r->meshes);
    }
    r->meshes = NULL;
    r->mesh_count = 0;
}

const char *renderer_stage(Renderer *r, const Stage *stage)
{
    free_meshes(r);
    r->meshes = calloc(stage->group_count ? (size_t)stage->group_count : 1, sizeof *r->meshes);
    if (!r->meshes) return "out of memory";
    r->mesh_count = stage->group_count;
    int vertices = RENDER_BASE_VERTICES;
    for (int id = 0; id < r->mesh_count; id++) {
        const StageGroup *g = &stage->groups[id];
        RenderMesh *mesh = &r->meshes[id];
        mesh->count = g->triangle_count;
        mesh->vertices = malloc((mesh->count ? (size_t)mesh->count * 3 : 1) * sizeof *mesh->vertices);
        mesh->shades = malloc((mesh->count ? (size_t)mesh->count : 1) * sizeof *mesh->shades);
        if (!mesh->vertices || !mesh->shades) return "out of memory";
        vertices += mesh->count * 9 + (g->sphere_count + g->cylinder_count + g->cone_count) * 256;
        for (int i = 0; i < mesh->count; i++) {
            const StageTriangle *t = &g->triangles[i];
            Mtx m = mtx_translation(t->pos);
            mtx_rotate_y(&m, t->rot.y);
            mtx_rotate_x(&m, t->rot.x);
            mtx_rotate_z(&m, t->rot.z);
            mesh->vertices[i * 3] = t->pos;
            mesh->vertices[i * 3 + 1] = mtx_tf_point(&m, (Vec){t->vert2[0], t->vert2[1], 0.0f});
            mesh->vertices[i * 3 + 2] = mtx_tf_point(&m, (Vec){t->vert3[0], t->vert3[1], 0.0f});
            mesh->shades[i] = 0.45f + 0.4f * fabsf(t->normal.y) + 0.12f * t->normal.z;
        }
    }
    return vertices > r->max_vertices ? setup_geometry(r, vertices) : NULL;
}

void renderer_free(Renderer *r)
{
    free_meshes(r);
    stick_overlay_free(r->stick);
    if (r->initialized >= 3) sgl_shutdown();
    if (r->initialized >= 2) sdtx_shutdown();
    if (r->initialized >= 1) sg_shutdown();
    r->initialized = 0;
}

void renderer_load_stick(Renderer *r, const char *iso_path)
{
    stick_overlay_free(r->stick);
    r->stick = stick_overlay_load(iso_path);
    if (!r->stick || r->stick_image.id) return;
    r->stick_image = sg_make_image(&(sg_image_desc){.width = STICK_OVERLAY_SIZE, .height = STICK_OVERLAY_SIZE,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .usage.write_transient = true});
    r->stick_view = sg_make_view(&(sg_view_desc){.texture.image = r->stick_image});
    r->stick_sampler = sg_make_sampler(&(sg_sampler_desc){.min_filter = SG_FILTER_LINEAR, .mag_filter = SG_FILTER_LINEAR,
        .wrap_u = SG_WRAP_CLAMP_TO_EDGE, .wrap_v = SG_WRAP_CLAMP_TO_EDGE});
}

void renderer_present(Renderer *r)
{
    if (sgl_error().any) r->error = "GEOMETRY BUFFER LIMIT REACHED";
    sg_pass_action action = {.colors[0] = {.load_action = SG_LOADACTION_CLEAR, .clear_value = {0.08f, 0.12f, 0.18f, 1}}};
    sg_begin_pass(&(sg_pass){.action = action, .swapchain = sglue_swapchain()});
    sgl_draw(); sdtx_draw(); sdtx_context_draw(r->hud); sg_end_pass(); sg_commit();
}

static void group_shapes(const StageGroup *g)
{
    sgl_c3f(0.9f, 0.8f, 0.3f);
    for (int i = 0; i < g->cylinder_count; i++) {
        const StageCylinder *c = &g->cylinders[i];
        Mtx m = object_mtx(c->pos, c->rot);
        sgl_push_matrix(); matrix(&m); cylinder(c->radius, c->height); sgl_pop_matrix();
    }
    for (int i = 0; i < g->sphere_count; i++)
        sphere(g->spheres[i].pos, g->spheres[i].radius, (Vec){0.65f, 0.75f, 0.45f}, 8, 4);
    for (int i = 0; i < g->cone_count; i++) {
        const StagePlacement *c = &g->cones[i];
        Mtx m = object_mtx(c->pos, c->rot);
        sgl_push_matrix(); matrix(&m); sgl_c3f(0.9f, 0.8f, 0.3f); sgl_begin_lines();
        for (int k = 0; k < 16; k++) {
            float a = 2.0f * PI_F * (float)k / 16.0f, b = 2.0f * PI_F * (float)(k + 1) / 16.0f;
            Vec p = {c->scale.x * cosf(a), 0.0f, c->scale.x * sinf(a)};
            line(p, (Vec){c->scale.x * cosf(b), 0.0f, c->scale.x * sinf(b)});
            line(p, (Vec){0.0f, c->scale.y, 0.0f});
        }
        sgl_end(); sgl_pop_matrix();
    }
    for (int i = 0; i < g->goal_count; i++) {
        const StageGoal *goal = &g->goals[i];
        Mtx m = object_mtx(goal->pos, goal->rot);
        sgl_push_matrix(); matrix(&m);
        if (goal->type == 'R') sgl_c3f(1.0f, 0.3f, 0.3f);
        else if (goal->type == 'G') sgl_c3f(0.3f, 1.0f, 0.5f);
        else sgl_c3f(0.3f, 0.65f, 1.0f);
        sgl_begin_lines();
        line((Vec){-1.1f, 0, 0}, (Vec){-1.1f, 1.5f, 0});
        line((Vec){1.1f, 0, 0}, (Vec){1.1f, 1.5f, 0});
        for (int k = 0; k < 32; k++) {
            float a = 2.0f * PI_F * (float)k / 32.0f, b = 2.0f * PI_F * (float)(k + 1) / 32.0f;
            line((Vec){2.25f * cosf(a), 3.2f + 2.25f * sinf(a), 0},
                 (Vec){2.25f * cosf(b), 3.2f + 2.25f * sinf(b), 0});
        }
        sgl_end(); sgl_pop_matrix();
    }
    for (int i = 0; i < g->wormhole_count; i++) {
        const StageWormhole *w = &g->wormholes[i];
        Mtx m = object_mtx(w->pos, w->rot);
        sgl_push_matrix(); matrix(&m); sgl_c3f(0.65f, 0.4f, 1.0f); sgl_begin_lines();
        line((Vec){-2, 0, 0}, (Vec){2, 0, 0}); line((Vec){2, 0, 0}, (Vec){2, 4, 0});
        line((Vec){2, 4, 0}, (Vec){-2, 4, 0}); line((Vec){-2, 4, 0}, (Vec){-2, 0, 0});
        sgl_end(); sgl_pop_matrix();
    }
}

static void scene(Renderer *r, const Sim *sim)
{
    sgl_load_pipeline(r->scene);
    for (int id = 0; id < r->mesh_count; id++) {
        const RenderMesh *mesh = &r->meshes[id];
        sgl_push_matrix(); matrix(&sim->groups[id].transform);
        sgl_begin_triangles();
        for (int i = 0; i < mesh->count; i++) {
            float shade = mesh->shades[i];
            sgl_c3f(shade * (id ? 0.55f : 0.45f), shade * 0.8f, shade * (id ? 0.65f : 0.95f));
            vertex(mesh->vertices[i * 3]); vertex(mesh->vertices[i * 3 + 1]); vertex(mesh->vertices[i * 3 + 2]);
        }
        sgl_end();
        group_shapes(&sim->stage->groups[id]);
        for (int i = 0; i < sim->stobj_count; i++) {
            const Stobj *o = &sim->stobjs[i];
            if (o->group != id) continue;
            if (o->type == STOBJ_GOAL_TAPE) {
                Mtx m = object_mtx(o->pos, o->rot);
                const GoalTape *t = &sim->tapes[o->tape];
                sgl_push_matrix(); matrix(&m); sgl_c3f(1, 0.85f, 0.25f); sgl_begin_lines();
                for (int k = 0; k < 7; k++) if (t->nodes[k].flags & 4) line(t->nodes[k].pos, t->nodes[k + 1].pos);
                sgl_end(); sgl_pop_matrix();
            } else if (o->type == STOBJ_BUMPER) sphere(o->position, o->radius, (Vec){1, 0.3f, 0.65f}, 10, 5);
            else if (o->type == STOBJ_GOAL_BAG) sphere(o->position, o->radius, (Vec){0.95f, 0.7f, 0.2f}, 8, 4);
            else if (o->type == STOBJ_BUTTON) {
                Mtx m = object_mtx(o->pos, o->rot);
                sgl_push_matrix(); matrix(&m); sgl_c3f(1, 0.6f, 0.3f); cylinder(o->radius, 0.3f); sgl_pop_matrix();
            } else if (o->type == STOBJ_JAMABAR) {
                Mtx m = mtx_translation(o->pos);
                mtx_rotate_x(&m, o->rot.x); mtx_rotate_y(&m, o->rot.y); mtx_rotate_z(&m, o->rot.z);
                sgl_push_matrix(); matrix(&m); sgl_c3f(1, 0.3f, 0.65f); sgl_begin_lines();
                line((Vec){0, 0.5f, -1.75f}, (Vec){0, 0.5f, 1.75f}); sgl_end(); sgl_pop_matrix();
            }
        }
        for (int i = 0; i < sim->banana_count; i++) {
            const Banana *b = &sim->bananas[i];
            if (b->group == id && b->collectable) sphere(b->pos, 0.2f, (Vec){1, 0.85f, 0.15f}, 6, 3);
        }
        sgl_pop_matrix();
    }
    sgl_push_matrix(); matrix(&sim->ball.transform);
    sphere((Vec){0, 0, 0}, sim->ball.radius, (Vec){0.95f, 0.95f, 1}, 18, 10);
    sgl_c3f(1, 0.25f, 0.2f); sgl_begin_lines();
    line((Vec){0, 0, 0}, (Vec){0, 0, -sim->ball.radius * 1.1f});
    sgl_end(); sgl_pop_matrix();
}

static void rectangle(float x, float y, float w, float h)
{
    sgl_begin_quads();
    sgl_v2f(x, y); sgl_v2f(x + w, y); sgl_v2f(x + w, y + h); sgl_v2f(x, y + h);
    sgl_end();
}

#define VIEWER_PANEL_HEIGHT 1504.0f

static float panel_column(float w, float h)
{
    float unit = h / VIEWER_PANEL_HEIGHT, column = w - h * 4.0f / 3.0f;
    column = fmaxf(column, unit * PANEL_TALL_WIDTH);
    return fminf(column, w * 0.5f);
}

static void viewer_panel(Renderer *r, const Playback *p, const Panel *panel, float w, float h, int paused, float speed,
                         const char *error, const char *notice, int saved_frame)
{
    float column = panel_column(w, h), s = fminf(h / VIEWER_PANEL_HEIGHT, column / PANEL_TALL_WIDTH);
    PanelPlace at = {0, 0, s, w, h, column / s};
    sgl_load_pipeline(r->overlay);
    sgl_matrix_mode_projection(); sgl_load_identity(); sgl_ortho(0, w, h, 0, -1, 1);
    sgl_matrix_mode_modelview(); sgl_load_identity();
    sgl_c3f(12.0f / 255, 14.0f / 255, 20.0f / 255);
    rectangle(0, 0, column, h);
    int frame = p->next_frame ? p->next_frame - 1 : 0;
    char text[64];
    snprintf(text, sizeof text, "SMB%d %s", p->replay.game, p->replay.label);
    panel_draw(panel, r->overlay, &at, 1, frame, text);
    if (p->replay.crc_ok && p->replay.stage_score >= 0 && p->replay.stage_score <= 999999999)
        snprintf(text, sizeof text, "FINAL SCORE %d", p->replay.stage_score);
    else snprintf(text, sizeof text, "FINAL SCORE --");
    panel_text(&at, 24, 1078, 22, text, 1, 0.75f, 0.27f);
    snprintf(text, sizeof text, "%.2fs  %gx  %s", (double)frame / 60, (double)speed, paused ? "PAUSED" : "PLAYING");
    panel_text(&at, 24, 1116, 22, text, 0.92f, 0.92f, 0.92f);
    snprintf(text, sizeof text, "VERIFIED %d/%d", p->verified, p->replay.frame_count);
    panel_text(&at, 24, 1154, 22, text, 0.92f, 0.92f, 0.92f);
    if (error) panel_text(&at, 24, 1192, 22, error, 1, 0.4f, 0.3f);
    else if (notice) panel_text(&at, 24, 1192, 22, notice, 0.92f, 0.92f, 0.92f);
    if (p->mismatch.damaged_rotations) {
        snprintf(text, sizeof text, "%d DAMAGED ROTATIONS", p->mismatch.damaged_rotations);
        panel_text(&at, 24, 1230, 22, text, 0.92f, 0.92f, 0.92f);
    }
    r->button[0] = 24 * s; r->button[1] = 1258 * s; r->button[2] = (at.width - 48) * s; r->button[3] = 44 * s;
    r->button_sim[0] = 24 * s; r->button_sim[1] = 1312 * s; r->button_sim[2] = (at.width - 48) * s; r->button_sim[3] = 44 * s;
    float legend_size = fminf(22.0f, (at.width - 48) / 27.0f);
    const char *legend[] = {"ESC LIST / V VIDEO / G GATE", "SPACE PAUSE / ARROWS STEP",
                            "R RESTART / , . SPEED", "F5 SAVE / F9 LOAD"};
    for (int i = 0; i < 4; i++) panel_text(&at, 24, 1370 + 30.0f * (float)i, legend_size, legend[i], 0.65f, 0.7f, 0.76f);
    if (saved_frame >= 0) {
        snprintf(text, sizeof text, "[F %d]", saved_frame);
        panel_text(&at, 24 + legend_size * 19, 1370 + 30 * 3, legend_size, text, 0.65f, 0.7f, 0.76f);
    }
    r->panel_cell = panel_canvas(&at, fminf(22.0f, (at.width - 48) / 25.0f));
}

static void game_hud(Renderer *r, const Playback *p, float w, float h, float x, float y, float width)
{
    float font = width / 320.0f, cell = 8 * font;
    sdtx_set_context(r->hud);
    sdtx_canvas(w / font, h / font);
    sdtx_origin(0, 0);
    sdtx_pos(x / cell + 1, y / cell + 1);
    sdtx_color3f(1, 0.82f, 0.25f);
    sdtx_puts("SCORE");
    sdtx_pos(x / cell + 1, y / cell + 2.25f);
    sdtx_color3f(1, 1, 1);
    int score = playback_score(p);
    if (score >= 0) sdtx_printf("%08d", score);
    else sdtx_puts("--------");
    sdtx_set_context(SDTX_DEFAULT_CONTEXT);
}

static void game_stick(Renderer *r, const Playback *p, float x, float y, float h)
{
    if (!r->stick || !r->stick_view.id || !r->stick_sampler.id) return;
    const RecoveredFrame *frame = p->next_frame > 0 ? &p->inputs[p->next_frame - 1] : NULL;
    const uint8_t *pixels = stick_overlay_pixels(r->stick, frame);
    sg_write_image_transient(&(sg_write_image_desc){
        .src.data = {pixels, STICK_OVERLAY_SIZE * STICK_OVERLAY_SIZE * 4}, .dst.image = r->stick_image});
    float scale = h / 1080.0f, size = STICK_OVERLAY_SIZE * scale;
    x += STICK_OVERLAY_X * scale;
    y += h - size - STICK_OVERLAY_BOTTOM * scale;
    sgl_load_pipeline(r->overlay);
    sgl_enable_texture();
    sgl_texture(r->stick_view, r->stick_sampler);
    sgl_c3f(1, 1, 1);
    sgl_begin_quads();
    sgl_v2f_t2f(x, y, 0, 0);
    sgl_v2f_t2f(x + size, y, 1, 0);
    sgl_v2f_t2f(x + size, y + size, 1, 1);
    sgl_v2f_t2f(x, y + size, 0, 1);
    sgl_end();
    sgl_disable_texture();
}

void renderer_scene(Renderer *r, const Playback *p, int x, int y, int width, int height)
{
    sgl_defaults();
    sgl_viewport(x, y, width, height, true);
    sgl_matrix_mode_projection(); sgl_perspective(sgl_rad(59.996337f), (float)width / (float)height, 0.1f, 20000.0f);
    sgl_matrix_mode_modelview();
    const Camera *c = &p->session.sim.camera;
    sgl_lookat(c->eye.x, c->eye.y, c->eye.z, c->look.x, c->look.y, c->look.z, 0, 1, 0);
    Mtx tilt = mtx_translation(p->session.sim.ball.pos);
    mtx_rotate_x(&tilt, (int16_t)((double)p->world.tilt.x * 0.6));
    mtx_rotate_z(&tilt, (int16_t)((double)p->world.tilt.z * 0.6));
    Vec pos = p->session.sim.ball.pos;
    mtx_translate(&tilt, (Vec){-pos.x, -pos.y, -pos.z});
    matrix(&tilt);
    scene(r, &p->session.sim);
}

const char *renderer_frame(Renderer *r, const Playback *p, const Panel *panel, int paused, float speed,
                           const char *error, const char *notice, int saved_frame)
{
    int width = sapp_width(), height = sapp_height();
    if (width < 1 || height < 1) return r->error;
    float dpi = sapp_dpi_scale(), w = (float)width / dpi, h = (float)height / dpi;
    int panel_width = (int)(panel_column(w, h) * dpi), game_width = width - panel_width;
    int scene_width = game_width, scene_height = scene_width * 3 / 4;
    if (scene_height > height) { scene_height = height; scene_width = scene_height * 4 / 3; }
    if (scene_width < 1) scene_width = 1;
    if (scene_height < 1) scene_height = 1;
    int scene_x = panel_width + (game_width - scene_width) / 2, scene_y = (height - scene_height) / 2;
    renderer_scene(r, p, scene_x, scene_y, scene_width, scene_height);
    sgl_viewport(0, 0, width, height, true);
    viewer_panel(r, p, panel, w, h, paused, speed, error, notice, saved_frame);
    game_stick(r, p, (float)scene_x / dpi, (float)scene_y / dpi, (float)scene_height / dpi);
    r->seek[0] = (float)scene_x / dpi + 24; r->seek[1] = (float)(scene_y + scene_height) / dpi - 32;
    r->seek[2] = (float)scene_width / dpi - 48; r->seek[3] = 8;
    game_hud(r, p, w, h, (float)scene_x / dpi, (float)scene_y / dpi, (float)scene_width / dpi);
    return r->error;
}

static const char *read_frame(Renderer *r, Offscreen *offscreen, uint8_t *pixels, int stride)
{
    if (sgl_error().any) return "geometry buffer limit reached";
    sg_pass_action action = {.colors[0] = {.load_action = SG_LOADACTION_CLEAR, .clear_value = {0.08f, 0.12f, 0.18f, 1}}};
    sg_begin_pass(&(sg_pass){.action = action, .attachments = offscreen->attachments});
    sgl_draw();
    sdtx_draw();
    sg_end_pass();
    sg_commit();
    if (r->error) return r->error;
    return offscreen_read(offscreen, pixels, stride);
}

static const char *offscreen_start(Renderer *r, Offscreen *offscreen, int width, int height)
{
    sg_environment environment;
    const char *err = offscreen_environment(offscreen, VIDEO_SAMPLES, &environment);
    if (!err) err = renderer_init(r, environment);
    if (!err) err = offscreen_targets(offscreen, width, height);
    return err;
}

const char *panel_video_init(PanelVideo *v, int wide, const char *label, const RecoveredFrame *inputs, int count)
{
    memset(v, 0, sizeof *v);
    v->tall = wide;
    v->label = label;
    v->width = wide ? PANEL_TALL_WIDTH : PANEL_SHORT_WIDTH;
    v->height = wide ? PANEL_TALL_HEIGHT : PANEL_SHORT_HEIGHT;
    const char *err = panel_init(&v->panel, inputs, count);
    if (!err) err = offscreen_start(&v->renderer, &v->offscreen, v->width, v->height);
    if (err) panel_video_free(v);
    return err;
}

const char *panel_video_frame(void *data, int frame, uint8_t *pixels)
{
    PanelVideo *v = data;
    sgl_defaults();
    sgl_viewport(0, 0, v->width, v->height, true);
    PanelPlace at = {0, 0, 1, (float)v->width, (float)v->height, 0};
    panel_draw(&v->panel, v->renderer.overlay, &at, v->tall, frame, v->label);
    int stride = (v->width + (v->stick ? STICK_OVERLAY_SIZE : 0)) * 4;
    const char *err = read_frame(&v->renderer, &v->offscreen, pixels, stride);
    if (!err && v->stick) {
        const uint8_t *stick = stick_overlay_pixels(v->stick, &v->panel.inputs[frame]);
        for (int y = 0; y < STICK_OVERLAY_SIZE; y++)
            memcpy(pixels + (size_t)y * stride + v->width * 4, stick + y * STICK_OVERLAY_SIZE * 4, STICK_OVERLAY_SIZE * 4);
    }
    return err;
}

void panel_video_free(PanelVideo *v)
{
    renderer_free(&v->renderer);
    offscreen_free(&v->offscreen);
    panel_free(&v->panel);
    stick_overlay_free(v->stick);
}

typedef struct {
    Renderer renderer;
    Offscreen offscreen;
    Panel panel;
    Playback *playback;
    int wide;
    int scene_x;
    int scene_y;
    int scene_width;
    int scene_height;
    float panel_x;
    float panel_y;
} SimVideo;

static const char *draw_sim_frame(void *data, int frame, uint8_t *pixels)
{
    SimVideo *v = data;
    Playback *p = v->playback;
    const char *err = playback_step(p);
    if (err) return err;
    renderer_scene(&v->renderer, p, v->scene_x, v->scene_y, v->scene_width, v->scene_height);
    sgl_viewport(0, 0, v->offscreen.width, v->offscreen.height, true);
    PanelPlace at = {v->panel_x, v->panel_y, 1, (float)v->offscreen.width, (float)v->offscreen.height, 0};
    panel_draw(&v->panel, v->renderer.overlay, &at, v->wide, frame, p->replay.label);
    game_stick(&v->renderer, p, (float)v->scene_x, (float)v->scene_y, (float)v->scene_height);
    return read_frame(&v->renderer, &v->offscreen, pixels, v->offscreen.width * 4);
}

const char *render_video(Playback *p, const char *iso_path, int wide, const char *out_path)
{
    SimVideo v = {.playback = p, .wide = wide};
    int width, height;
    if (wide) {
        v.scene_x = PANEL_TALL_WIDTH;
        v.scene_width = 1440;
        v.scene_height = 1080;
        width = PANEL_TALL_WIDTH + v.scene_width;
        height = v.scene_height;
    } else {
        v.scene_width = 640;
        v.scene_height = 480;
        v.panel_y = (float)v.scene_height;
        width = v.scene_width;
        height = v.scene_height + PANEL_SHORT_HEIGHT;
    }
    const char *err = panel_init(&v.panel, p->inputs, p->verified);
    if (!err) err = offscreen_start(&v.renderer, &v.offscreen, width, height);
    if (!err) err = renderer_stage(&v.renderer, &p->session.stage);
    if (!err) renderer_load_stick(&v.renderer, iso_path);
    if (!err) err = video_encode(width, height, p->verified, draw_sim_frame, &v, out_path);
    renderer_free(&v.renderer);
    offscreen_free(&v.offscreen);
    panel_free(&v.panel);
    return err;
}
