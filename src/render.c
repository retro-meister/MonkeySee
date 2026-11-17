#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "offscreen.h"
#include "overlay.h"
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

const char *renderer_init(Renderer *r, const Stage *stage, sg_environment environment)
{
    r->mesh_count = stage->group_count;
    r->meshes = calloc(r->mesh_count ? (size_t)r->mesh_count : 1, sizeof *r->meshes);
    if (!r->meshes) return "out of memory";
    int vertices = 262144;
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
    sg_setup(&(sg_desc){.environment = environment, .logger = {.func = render_log, .user_data = r}});
    r->initialized = 1;
    if (!sg_isvalid() || r->error) return "graphics initialization failed";
    sgl_setup(&(sgl_desc_t){.max_vertices = vertices, .logger = {.func = render_log, .user_data = r}});
    r->initialized = 2;
    if (r->error || sgl_error().any) return "geometry renderer initialization failed";
    sdtx_setup(&(sdtx_desc_t){.fonts[0] = sdtx_font_oric(), .logger = {.func = render_log, .user_data = r}});
    r->initialized = 3;
    r->hud = sdtx_make_context(&(sdtx_context_desc_t){.char_buf_size = 128});
    r->scene = sgl_make_pipeline(&(sg_pipeline_desc){.depth = {.compare = SG_COMPAREFUNC_LESS_EQUAL, .write_enabled = true}});
    r->overlay = sgl_make_pipeline(&(sg_pipeline_desc){
        .depth.compare = SG_COMPAREFUNC_ALWAYS,
        .colors[0].blend = {.enabled = true, .src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, .src_factor_alpha = SG_BLENDFACTOR_ONE,
            .dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA},
    });
    if (r->error || !r->hud.id || !r->scene.id || !r->overlay.id) return "graphics resource creation failed";
    return NULL;
}

void renderer_free(Renderer *r)
{
    if (r->meshes) {
        for (int i = 0; i < r->mesh_count; i++) {
            free(r->meshes[i].vertices);
            free(r->meshes[i].shades);
        }
        free(r->meshes);
    }
    r->meshes = NULL;
    if (r->initialized >= 3) sdtx_shutdown();
    if (r->initialized >= 2) sgl_shutdown();
    if (r->initialized >= 1) sg_shutdown();
    r->initialized = 0;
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

static void scene(Renderer *r, const Sim *sim, int wireframe)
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
        if (wireframe) {
            sgl_c3f(0.16f, 0.28f, 0.34f); sgl_begin_lines();
            for (int i = 0; i < mesh->count; i++) {
                const Vec *p = &mesh->vertices[i * 3];
                line(p[0], p[1]); line(p[1], p[2]); line(p[2], p[0]);
            }
            sgl_end();
        }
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

static void disc(float x, float y, float radius, int filled)
{
    if (filled) sgl_begin_triangles(); else sgl_begin_lines();
    for (int i = 0; i < 48; i++) {
        float a = 2.0f * PI_F * (float)i / 48.0f, b = 2.0f * PI_F * (float)(i + 1) / 48.0f;
        if (filled) sgl_v2f(x, y);
        sgl_v2f(x + radius * cosf(a), y + radius * sinf(a));
        sgl_v2f(x + radius * cosf(b), y + radius * sinf(b));
    }
    sgl_end();
}

static int known_input(const Playback *p, int frame)
{
    return frame >= 0 && frame < p->verified && p->inputs[frame].input_applied && p->inputs[frame].candidates == 1;
}

static void stroke(float ax, float ay, float bx, float by, float width, Vec color, float alpha)
{
    float dx = bx - ax, dy = by - ay, length = sqrtf(dx * dx + dy * dy);
    if (length == 0.0f) return;
    float x = -dy / length * width * 0.5f, y = dx / length * width * 0.5f;
    sgl_c4f(color.x, color.y, color.z, alpha);
    sgl_begin_quads();
    sgl_v2f(ax + x, ay + y); sgl_v2f(bx + x, by + y);
    sgl_v2f(bx - x, by - y); sgl_v2f(ax - x, ay - y);
    sgl_end();
}

static void overlay(Renderer *r, const Playback *p, float w, float h, int paused, float speed,
                     const char *error, const char *notice, int saved_frame)
{
    const Vec grid = {90.0f / 255, 96.0f / 255, 110.0f / 255};
    const Vec gate = {150.0f / 255, 156.0f / 255, 170.0f / 255};
    const Vec white = {250.0f / 255, 250.0f / 255, 250.0f / 255};
    const Vec blue = {90.0f / 255, 170.0f / 255, 1};
    const Vec amber = {1, 190.0f / 255, 70.0f / 255};
    const Vec red = {1, 60.0f / 255, 60.0f / 255};
    int frame = p->next_frame ? p->next_frame - 1 : 0;
    const RecoveredFrame *input = &p->inputs[frame];
    float left = 0, panel = w * 0.25f;
    float scale = fminf(panel / 480.0f, h / 1080.0f);
    float x = left + panel * 0.5f, y = 300 * scale, radius = 190 * scale;
    float g0 = left + panel * 0.05f, g1 = panel * 0.95f, gt = 580 * scale, gb = 850 * scale;
    float mid = (gt + gb) * 0.5f;
    int jump = input_teleport(p->inputs, p->verified, frame, 0) || input_teleport(p->inputs, p->verified, frame, 1), teleports = 0;
    for (int i = 1; i <= frame; i++) teleports += input_teleport(p->inputs, p->verified, i, 0) || input_teleport(p->inputs, p->verified, i, 1);
    sgl_load_pipeline(r->overlay);
    sgl_matrix_mode_projection(); sgl_load_identity(); sgl_ortho(0, w, h, 0, -1, 1);
    sgl_matrix_mode_modelview(); sgl_load_identity();
    sgl_c3f(12.0f / 255, 14.0f / 255, 20.0f / 255); rectangle(left, 0, panel, h);
    stroke(x - radius, y - radius, x + radius, y - radius, 2, gate, 1);
    stroke(x + radius, y - radius, x + radius, y + radius, 2, gate, 1);
    stroke(x + radius, y + radius, x - radius, y + radius, 2, gate, 1);
    stroke(x - radius, y + radius, x - radius, y - radius, 2, gate, 1);
    stroke(x - radius, y, x + radius, y, 1, grid, 0.65f);
    stroke(x, y - radius, x, y + radius, 1, grid, 0.65f);
    for (int k = INPUT_TRAIL; k >= 1; k--) {
        int a = frame - k, b = a + 1;
        if (!known_input(p, a) || !known_input(p, b)) continue;
        StickInput from = p->inputs[a].stick, to = p->inputs[b].stick;
        Vec color = input_teleport(p->inputs, p->verified, b, 0) || input_teleport(p->inputs, p->verified, b, 1) ? red : white;
        stroke(x + from.x * radius / STICK_MAX, y - from.y * radius / STICK_MAX,
               x + to.x * radius / STICK_MAX, y - to.y * radius / STICK_MAX,
               2, color, 0.86f * (float)(INPUT_TRAIL + 1 - k) / (INPUT_TRAIL + 1));
    }
    if (known_input(p, frame)) {
        Vec color = jump ? red : white;
        sgl_c3f(color.x, color.y, color.z);
        disc(x + input->stick.x * radius / STICK_MAX, y - input->stick.y * radius / STICK_MAX, 9 * scale, 1);
    }
    sgl_c3f(0.02f, 0.025f, 0.035f); rectangle(g0, gt, g1 - g0, gb - gt);
    stroke(g0, mid, g1, mid, 1, grid, 0.65f);
    stroke(g0, gt, g1, gt, 1, grid, 0.35f);
    stroke(g0, gb, g1, gb, 1, grid, 0.35f);
    for (int k = INPUT_HISTORY - 1; k >= 1; k--) {
        int a = frame - k, b = a + 1;
        if (!known_input(p, a) || !known_input(p, b)) continue;
        float ax = g1 - (float)k * (g1 - g0) / (INPUT_HISTORY - 1);
        float bx = ax + (g1 - g0) / (INPUT_HISTORY - 1);
        StickInput from = p->inputs[a].stick, to = p->inputs[b].stick;
        float amount = (gb - gt) * 0.5f / STICK_MAX;
        int teleport_x = input_teleport(p->inputs, p->verified, b, 0), teleport_y = input_teleport(p->inputs, p->verified, b, 1);
        stroke(ax, mid - from.x * amount, bx, mid - to.x * amount, teleport_x ? 3 : 2, teleport_x ? red : blue, 1);
        stroke(ax, mid - from.y * amount, bx, mid - to.y * amount, teleport_y ? 3 : 2, teleport_y ? red : amber, 1);
    }
    if (jump) {
        sgl_c3f(red.x, red.y, red.z);
        rectangle(left, 0, panel, 3); rectangle(left, h - 3, panel, 3);
    }
    float font = scale * 1.875f, cell = 8 * font;
    sdtx_canvas(w / font, h / font); sdtx_origin(0, 0);
    sdtx_color3f(0.92f, 0.92f, 0.92f);
    sdtx_pos((left + panel * 0.08f) / cell, 30 * scale / cell);
    sdtx_printf("MONKEYSEE  SMB%d  %s", p->replay.game, p->replay.label);
    sdtx_pos((left + panel * 0.08f) / cell, 54 * scale / cell);
    sdtx_color3f(amber.x, amber.y, amber.z);
    if (p->replay.crc_ok && p->replay.stage_score >= 0 && p->replay.stage_score <= 999999999)
        sdtx_printf("FINAL SCORE %d", p->replay.stage_score);
    else sdtx_puts("FINAL SCORE --");
    sdtx_color3f(0.92f, 0.92f, 0.92f);
    float row = 525 * scale / cell;
    sdtx_pos(g0 / cell, row); sdtx_printf("F %d", frame);
    sdtx_color3f(blue.x, blue.y, blue.z); sdtx_pos((g0 + (g1 - g0) * 0.37f) / cell, row);
    if (known_input(p, frame)) sdtx_printf("X %d", input->stick.x); else sdtx_puts("X --");
    sdtx_color3f(amber.x, amber.y, amber.z); sdtx_pos((g0 + (g1 - g0) * 0.72f) / cell, row);
    if (known_input(p, frame)) sdtx_printf("Y %d", input->stick.y); else sdtx_puts("Y --");
    Vec count_color = teleports > 0 ? red : white;
    sdtx_color3f(count_color.x, count_color.y, count_color.z);
    sdtx_pos(g0 / cell, (gb + 15 * scale) / cell);
    sdtx_printf("TELEPORTS %d", teleports);
    sdtx_color3f(0.92f, 0.92f, 0.92f);
    sdtx_pos(g0 / cell, (gb + 40 * scale) / cell);
    sdtx_printf("%.2fs  %gx  %s", (double)frame / 60, (double)speed, paused ? "PAUSED" : "PLAYING");
    sdtx_pos(g0 / cell, (gb + 65 * scale) / cell);
    sdtx_printf("VERIFIED %d/%d", p->verified, p->replay.frame_count);
    sdtx_pos(g0 / cell, (gb + 90 * scale) / cell);
    if (error) { sdtx_color3f(1, 0.4f, 0.3f); sdtx_puts(error); }
    else if (notice) sdtx_puts(notice);
    else if (!known_input(p, frame)) sdtx_puts(input->input_applied ? "INPUT AMBIGUOUS" : "INPUT IGNORED BY GAME");
    if (p->mismatch.damaged_rotations) {
        sdtx_pos(g0 / cell, (gb + 115 * scale) / cell);
        sdtx_printf("%d DAMAGED ROTATIONS", p->mismatch.damaged_rotations);
    }
    sdtx_color3f(0.65f, 0.7f, 0.76f);
    sdtx_pos(g0 / cell, (h - 94 * scale) / cell); sdtx_puts("SPACE PAUSE / ARROWS STEP");
    sdtx_pos(g0 / cell, (h - 70 * scale) / cell); sdtx_puts("R RESTART / , . SPEED / W WIRE");
    sdtx_pos(g0 / cell, (h - 46 * scale) / cell); sdtx_puts("F5 SAVE / F9 LOAD");
    if (saved_frame >= 0) sdtx_printf("  [F %d]", saved_frame);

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

void renderer_scene(Renderer *r, const Playback *p, int x, int y, int width, int height, int wireframe)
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
    scene(r, &p->session.sim, wireframe);
}

const char *renderer_frame(Renderer *r, const Playback *p, int paused, float speed, int wireframe,
                     const char *error, const char *notice, int saved_frame)
{
    int width = sapp_width(), height = sapp_height();
    if (width < 1 || height < 1) return r->error;
    float dpi = sapp_dpi_scale(), w = (float)width / dpi, h = (float)height / dpi;
    int panel_width = width / 4, game_width = width - panel_width;
    int scene_width = game_width, scene_height = scene_width * 3 / 4;
    if (scene_height > height) { scene_height = height; scene_width = scene_height * 4 / 3; }
    if (scene_width < 1) scene_width = 1;
    if (scene_height < 1) scene_height = 1;
    renderer_scene(r, p, panel_width + (game_width - scene_width) / 2, (height - scene_height) / 2, scene_width,
                   scene_height, wireframe);
    sgl_viewport(0, 0, width, height, true);
    overlay(r, p, w, h, paused, speed, error, notice, saved_frame);
    game_hud(r, p, w, h, (float)(panel_width + (game_width - scene_width) / 2) / dpi,
             (float)(height - scene_height) / (2 * dpi), (float)scene_width / dpi);
    if (sgl_error().any) r->error = "GEOMETRY BUFFER LIMIT REACHED";
    sg_pass_action action = {.colors[0] = {.load_action = SG_LOADACTION_CLEAR, .clear_value = {0.08f, 0.12f, 0.18f, 1}}};
    sg_begin_pass(&(sg_pass){.action = action, .swapchain = sglue_swapchain()});
    sgl_draw(); sdtx_draw(); sdtx_context_draw(r->hud); sg_end_pass(); sg_commit();
    return r->error;
}

typedef struct {
    Renderer renderer;
    Offscreen offscreen;
    Overlay overlay;
    Playback *playback;
    uint8_t *panel;
    int width;
    int scene_x;
    int scene_y;
    int panel_x;
    int panel_y;
    int panel_width;
    int panel_height;
} SimVideo;

static const char *draw_sim_frame(void *data, int frame, uint8_t *pixels)
{
    SimVideo *v = data;
    Playback *p = v->playback;
    const char *err = playback_step(p);
    if (err) return err;
    renderer_scene(&v->renderer, p, 0, 0, v->offscreen.width, v->offscreen.height, 0);
    if (sgl_error().any) return "geometry buffer limit reached";
    sg_pass_action action = {.colors[0] = {.load_action = SG_LOADACTION_CLEAR, .clear_value = {0.08f, 0.12f, 0.18f, 1}}};
    sg_begin_pass(&(sg_pass){.action = action, .attachments = v->offscreen.attachments});
    sgl_draw();
    sg_end_pass();
    sg_commit();
    if (v->renderer.error) return v->renderer.error;
    err = offscreen_read(&v->offscreen, pixels + ((size_t)v->scene_y * v->width + v->scene_x) * 4, v->width * 4);
    if (err) return err;
    overlay_draw(&v->overlay, v->panel, p->inputs, p->verified, frame, p->replay.label);
    for (int y = 0; y < v->panel_height; y++)
        memcpy(pixels + ((size_t)(v->panel_y + y) * v->width + v->panel_x) * 4,
               v->panel + (size_t)y * v->panel_width * 4, (size_t)v->panel_width * 4);
    return NULL;
}

const char *render_video(Playback *p, int wide, const char *out_path)
{
    SimVideo v = {.playback = p};
    int scene_width, scene_height, height;
    if (wide) {
        v.panel_width = OVERLAY_WIDE_WIDTH;
        v.panel_height = OVERLAY_WIDE_HEIGHT;
        scene_width = 1440;
        scene_height = 1080;
        v.scene_x = v.panel_width;
        v.width = v.panel_width + scene_width;
        height = scene_height;
    } else {
        v.panel_width = OVERLAY_WIDTH;
        v.panel_height = OVERLAY_HEIGHT;
        scene_width = 640;
        scene_height = 480;
        v.panel_y = scene_height;
        v.width = scene_width;
        height = scene_height + v.panel_height;
    }
    sg_environment environment;
    const char *err = playback_seek(p, 0);
    if (!err) err = offscreen_environment(&v.offscreen, VIDEO_SAMPLES, &environment);
    if (!err) err = renderer_init(&v.renderer, &p->session.stage, environment);
    if (!err) err = offscreen_targets(&v.offscreen, scene_width, scene_height);
    if (!err) err = overlay_init(&v.overlay, wide, p->inputs, p->verified);
    if (!err) {
        v.panel = malloc((size_t)v.panel_width * v.panel_height * 4);
        if (!v.panel) err = "out of memory";
    }
    if (!err) err = video_encode(v.width, height, p->verified, draw_sim_frame, &v, out_path);
    free(v.panel);
    overlay_free(&v.overlay);
    renderer_free(&v.renderer);
    offscreen_free(&v.offscreen);
    return err;
}
