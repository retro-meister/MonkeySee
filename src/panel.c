#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "panel.h"
#include "util/sokol_debugtext.h"

#define HISTORY_FRAMES 120
#define TRAIL_FRAMES 20
#define PI_F 3.14159265358979323846f

typedef struct {
    float r, g, b, a;
} Color;

static const Color BACKGROUND = {12 / 255.0f, 14 / 255.0f, 20 / 255.0f, 1}, GRID = {90 / 255.0f, 96 / 255.0f, 110 / 255.0f, 1},
                   GATE = {150 / 255.0f, 156 / 255.0f, 170 / 255.0f, 1}, STICK = {250 / 255.0f, 250 / 255.0f, 250 / 255.0f, 1},
                   X_COLOR = {90 / 255.0f, 170 / 255.0f, 1, 1}, Y_COLOR = {1, 190 / 255.0f, 70 / 255.0f, 1},
                   JUMP = {1, 60 / 255.0f, 60 / 255.0f, 1}, TEXT = {235 / 255.0f, 235 / 255.0f, 235 / 255.0f, 1},
                   SHADE = {0, 0, 0, 90 / 255.0f};

const char *panel_init(Panel *p, const RecoveredFrame *inputs, int count)
{
    p->inputs = inputs;
    p->count = count;
    p->jumps = calloc(count > 0 ? (size_t)count : 1, sizeof *p->jumps);
    if (!p->jumps) return "out of memory";
    for (int i = 1; i < count; i++)
        p->jumps[i] = p->jumps[i - 1] + (input_teleport(inputs, count, i, 0) || input_teleport(inputs, count, i, 1));
    return NULL;
}

void panel_free(Panel *p)
{
    free(p->jumps);
    p->jumps = NULL;
}

static void color(Color c)
{
    sgl_c4f(c.r, c.g, c.b, c.a);
}

static void rect(const PanelPlace *at, float x0, float y0, float x1, float y1, Color c)
{
    float s = at->scale;
    color(c);
    sgl_begin_quads();
    sgl_v2f(at->x + x0 * s, at->y + y0 * s);
    sgl_v2f(at->x + x1 * s, at->y + y0 * s);
    sgl_v2f(at->x + x1 * s, at->y + y1 * s);
    sgl_v2f(at->x + x0 * s, at->y + y1 * s);
    sgl_end();
}

static void line(const PanelPlace *at, float x0, float y0, float x1, float y1, float width, Color c)
{
    float dx = x1 - x0, dy = y1 - y0, length = sqrtf(dx * dx + dy * dy);
    if (length == 0.0f) return;
    float s = at->scale, nx = -dy / length * width * 0.5f, ny = dx / length * width * 0.5f;
    color(c);
    sgl_begin_quads();
    sgl_v2f(at->x + (x0 + nx) * s, at->y + (y0 + ny) * s);
    sgl_v2f(at->x + (x1 + nx) * s, at->y + (y1 + ny) * s);
    sgl_v2f(at->x + (x1 - nx) * s, at->y + (y1 - ny) * s);
    sgl_v2f(at->x + (x0 - nx) * s, at->y + (y0 - ny) * s);
    sgl_end();
}

static void disc(const PanelPlace *at, float cx, float cy, float radius, Color c)
{
    float s = at->scale;
    color(c);
    sgl_begin_triangles();
    for (int i = 0; i < 32; i++) {
        float a = 2.0f * PI_F * (float)i / 32.0f, b = 2.0f * PI_F * (float)(i + 1) / 32.0f;
        sgl_v2f(at->x + cx * s, at->y + cy * s);
        sgl_v2f(at->x + (cx + radius * cosf(a)) * s, at->y + (cy + radius * sinf(a)) * s);
        sgl_v2f(at->x + (cx + radius * cosf(b)) * s, at->y + (cy + radius * sinf(b)) * s);
    }
    sgl_end();
}

float panel_canvas(const PanelPlace *at, float size)
{
    float font = fmaxf(1.0f, roundf(size * at->scale / 8.0f));
    sdtx_canvas(at->target_width / font, at->target_height / font);
    sdtx_origin(0, 0);
    return font * 8.0f;
}

void panel_text(const PanelPlace *at, float x, float y, float size, const char *text, float r, float g, float b)
{
    float cell = panel_canvas(at, size);
    sdtx_pos(roundf(at->x + x * at->scale) / cell, roundf(at->y + y * at->scale) / cell);
    sdtx_color3f(r, g, b);
    sdtx_puts(text);
}

static void text(const PanelPlace *at, float x, float y, float size, const char *s, Color c)
{
    panel_text(at, x, y, size, s, c.r, c.g, c.b);
}

static void bold(const PanelPlace *at, float x, float y, float size, const char *s, Color c)
{
    float pixel = fmaxf(1.0f, roundf(size * at->scale / 8.0f)), shift = fmaxf(1.0f, floorf(pixel / 2.0f));
    text(at, x, y, size, s, c);
    text(at, x + shift / at->scale, y, size, s, c);
}

static void stick_point(const Panel *p, StickInput s, float *x, float *y)
{
    *x = (float)s.x;
    *y = (float)s.y;
    if (p->square) return;
    if (!stick_gate_map(stick_square_gate, stick_octagon_gate, (float)stick_travel(s.x), (float)stick_travel(s.y), x, y)) {
        *x = 0;
        *y = 0;
        return;
    }
    *x *= (float)STICK_MAX / stick_octagon_gate[0][0];
    *y *= (float)STICK_MAX / stick_octagon_gate[0][0];
}

static StickInput stick_at(const Panel *p, int i)
{
    return p->inputs[i].input_applied ? p->inputs[i].stick : (StickInput){0, 0};
}

static int teleport(const Panel *p, int i)
{
    return input_teleport(p->inputs, p->count, i, 0) || input_teleport(p->inputs, p->count, i, 1);
}

void panel_draw(const Panel *p, sgl_pipeline pipeline, const PanelPlace *at, int tall, int frame, const char *label)
{
    float width = tall ? (at->width > 0 ? at->width : PANEL_TALL_WIDTH) : PANEL_SHORT_WIDTH;
    float height = tall ? PANEL_TALL_HEIGHT : PANEL_SHORT_HEIGHT;
    float gx = tall ? width / 2 : 130, gy = tall ? 300 : 130, gs = (tall ? 190.0f : 100.0f) / STICK_MAX;
    float g0 = tall ? 24 : 260, g1 = tall ? width - 24 : 625, gt = tall ? 600 : 40, gb = tall ? 980 : 230;
    float tx = tall ? 24 : g0, ty = tall ? 530 : 12, cy = tall ? 1010 : 238;
    if (frame >= p->count) frame = p->count - 1;
    if (frame < 0) frame = 0;
    sgl_load_pipeline(pipeline);
    sgl_matrix_mode_projection(); sgl_load_identity(); sgl_ortho(0, at->target_width, at->target_height, 0, -1, 1);
    sgl_matrix_mode_modelview(); sgl_load_identity();
    rect(at, 0, 0, width, height, BACKGROUND);
    float r = STICK_MAX * gs;
    for (int i = 0; i < 8; i++) {
        const int8_t(*gate)[2] = p->square ? stick_square_gate : stick_octagon_gate;
        float unit = r / gate[0][0];
        const int8_t *a = gate[i], *b = gate[(i + 1) % 8];
        line(at, gx + a[0] * unit, gy - a[1] * unit, gx + b[0] * unit, gy - b[1] * unit, 2, GATE);
    }
    line(at, gx - r, gy, gx + r, gy, 1, GRID);
    line(at, gx, gy - r, gx, gy + r, 1, GRID);
    rect(at, g0, gt, g1, gb, SHADE);
    line(at, g0, (gt + gb) / 2.0f, g1, (gt + gb) / 2.0f, 1, GRID);
    if (p->count <= 0) return;
    int jump = teleport(p, frame);
    if (jump) {
        rect(at, 0, 0, width, 4, JUMP);
        rect(at, 0, height - 4, width, height, JUMP);
        rect(at, 0, 0, 4, height, JUMP);
        rect(at, width - 4, 0, width, height, JUMP);
    }
    for (int k = TRAIL_FRAMES; k >= 1; k--) {
        int a = frame - k, b = a + 1;
        if (a < 0) continue;
        float ax, ay, bx, by;
        stick_point(p, stick_at(p, a), &ax, &ay);
        stick_point(p, stick_at(p, b), &bx, &by);
        Color c = teleport(p, b) ? JUMP : STICK;
        c.a = 220.0f / 255.0f * (float)(TRAIL_FRAMES + 1 - k) / (TRAIL_FRAMES + 1);
        line(at, gx + ax * gs, gy - ay * gs, gx + bx * gs, gy - by * gs, 2, c);
    }
    StickInput now = stick_at(p, frame);
    float nx, ny;
    stick_point(p, now, &nx, &ny);
    disc(at, gx + nx * gs, gy - ny * gs, 9, jump ? JUMP : STICK);
    float mid = (gt + gb) / 2.0f, step = (g1 - g0) / (HISTORY_FRAMES - 1), unit = (gb - gt) / 2.0f / STICK_MAX;
    for (int k = HISTORY_FRAMES - 1; k >= 1; k--) {
        int a = frame - k, b = a + 1;
        if (a < 0) continue;
        StickInput sa = stick_at(p, a), sb = stick_at(p, b);
        float xa = g1 - (float)k * step, xb = xa + step;
        int hx = input_teleport(p->inputs, p->count, b, 0), hy = input_teleport(p->inputs, p->count, b, 1);
        line(at, xa, mid - sa.x * unit, xb, mid - sb.x * unit, hx ? 3 : 2, hx ? JUMP : X_COLOR);
        line(at, xa, mid - sa.y * unit, xb, mid - sb.y * unit, hy ? 3 : 2, hy ? JUMP : Y_COLOR);
    }
    char buf[64];
    if (label) {
        float size = tall ? 24 : 16;
        text(at, tall ? gx - size * (float)strlen(label) * 0.5f : 30, tall ? 40 : 9, size, label, TEXT);
    }
    float row = tall ? fminf(26, (width - 48) / 20) : 18;
    float fx = tall ? (width - 20 * row) / 2 : tx, xx = tall ? fx + 8 * row : tx + 125, yx = tall ? xx + 7 * row : tx + 250;
    snprintf(buf, sizeof buf, "F %d", frame);
    bold(at, fx, ty, row, buf, TEXT);
    snprintf(buf, sizeof buf, "X %d", now.x);
    bold(at, xx, ty, row, buf, X_COLOR);
    snprintf(buf, sizeof buf, "Y %d", now.y);
    bold(at, yx, ty, row, buf, Y_COLOR);
    snprintf(buf, sizeof buf, "TELEPORTS %d", p->jumps[frame]);
    float size = tall ? 24 : 14;
    text(at, tall ? gx - size * (float)strlen(buf) * 0.5f : tx, cy, size, buf, p->jumps[frame] ? JUMP : TEXT);
}
