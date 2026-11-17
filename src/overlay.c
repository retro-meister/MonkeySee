#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "overlay.h"

#define HISTORY_FRAMES 120
#define TRAIL_FRAMES 20

typedef struct {
    uint8_t r, g, b, a;
} Color;

typedef struct {
    uint8_t *pixels;
    int width;
    int height;
} Canvas;

static const Color BACKGROUND = {12, 14, 20, 175}, GRID = {90, 96, 110, 255}, GATE = {150, 156, 170, 255},
                   STICK = {250, 250, 250, 255}, X_COLOR = {90, 170, 255, 255}, Y_COLOR = {255, 190, 70, 255},
                   JUMP = {255, 60, 60, 255}, TEXT = {235, 235, 235, 255}, SHADE = {0, 0, 0, 90};

static void blend(Canvas *c, int x, int y, Color color, float coverage)
{
    if (x < 0 || y < 0 || x >= c->width || y >= c->height || coverage <= 0) return;
    if (coverage > 1) coverage = 1;
    uint8_t *p = c->pixels + 4 * ((size_t)y * c->width + x);
    float a = color.a / 255.0f * coverage, ia = 1 - a, da = p[3] / 255.0f, oa = a + da * ia;
    if (oa <= 0) return;
    p[0] = (uint8_t)((color.r * a + p[0] * da * ia) / oa);
    p[1] = (uint8_t)((color.g * a + p[1] * da * ia) / oa);
    p[2] = (uint8_t)((color.b * a + p[2] * da * ia) / oa);
    p[3] = (uint8_t)(oa * 255);
}

static void rect(Canvas *c, int x0, int y0, int x1, int y1, Color color)
{
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) blend(c, x, y, color, 1);
}

static void disc(Canvas *c, float cx, float cy, float r, Color color)
{
    for (int y = (int)(cy - r - 1); y <= (int)(cy + r + 1); y++)
        for (int x = (int)(cx - r - 1); x <= (int)(cx + r + 1); x++)
            blend(c, x, y, color, r + 0.5f - hypotf(x + 0.5f - cx, y + 0.5f - cy));
}

static void line(Canvas *c, float x0, float y0, float x1, float y1, float width, Color color)
{
    float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    int xa = (int)fminf(x0, x1) - 3, xb = (int)fmaxf(x0, x1) + 3;
    int ya = (int)fminf(y0, y1) - 3, yb = (int)fmaxf(y0, y1) + 3;
    for (int y = ya; y <= yb; y++) {
        for (int x = xa; x <= xb; x++) {
            float px = x + 0.5f - x0, py = y + 0.5f - y0, t = len2 > 0 ? (px * dx + py * dy) / len2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            blend(c, x, y, color, width / 2 + 0.5f - hypotf(px - t * dx, py - t * dy));
        }
    }
}

static const char *glyph(char ch)
{
    switch (ch) {
    case '0': return "01110100011001110101110011000101110";
    case '1': return "00100011000010000100001000010001110";
    case '2': return "01110100010000100010001000100011111";
    case '3': return "11110000010000101110000010000111110";
    case '4': return "00010001100101010010111110001000010";
    case '5': return "11111100001111000001000011000101110";
    case '6': return "00110010001000011110100011000101110";
    case '7': return "11111000010001000100010000100001000";
    case '8': return "01110100011000101110100011000101110";
    case '9': return "01110100011000101111000010001001100";
    case '-': return "00000000000000011111000000000000000";
    case '.': return "00000000000000000000000000110001100";
    case '(': return "00010001000100001000010000010000010";
    case ')': return "01000001000001000010000100010001000";
    case ':': return "00000011000110000000011000110000000";
    case '/': return "00001000010001000100010001000010000";
    case '+': return "00000001000010011111001000010000000";
    case 'A': return "01110100011000111111100011000110001";
    case 'B': return "11110100011000111110100011000111110";
    case 'C': return "01110100011000010000100001000101110";
    case 'D': return "11100100101000110001100011001011100";
    case 'E': return "11111100001000011110100001000011111";
    case 'F': return "11111100001000011110100001000010000";
    case 'G': return "01110100011000010111100011000101111";
    case 'H': return "10001100011000111111100011000110001";
    case 'I': return "01110001000010000100001000010001110";
    case 'J': return "00111000100001000010000101001001100";
    case 'K': return "10001100101010011000101001001010001";
    case 'L': return "10000100001000010000100001000011111";
    case 'M': return "10001110111010110101100011000110001";
    case 'N': return "10001100011100110101100111000110001";
    case 'O': return "01110100011000110001100011000101110";
    case 'P': return "11110100011000111110100001000010000";
    case 'Q': return "01110100011000110001101011001001101";
    case 'R': return "11110100011000111110101001001010001";
    case 'S': return "01111100001000001110000010000111110";
    case 'T': return "11111001000010000100001000010000100";
    case 'U': return "10001100011000110001100011000101110";
    case 'V': return "10001100011000110001100010101000100";
    case 'W': return "10001100011000110101101011010101010";
    case 'X': return "10001100010101000100010101000110001";
    case 'Y': return "10001100010101000100001000010000100";
    case 'Z': return "11111000010001000100010001000011111";
    }
    return NULL;
}

static void text(Canvas *c, int x, int y, int scale, const char *s, Color color)
{
    for (; *s; s++, x += 6 * scale) {
        char ch = *s >= 'a' && *s <= 'z' ? (char)(*s - 32) : *s;
        const char *g = glyph(ch);
        if (!g) continue;
        for (int r = 0; r < 7; r++)
            for (int k = 0; k < 5; k++)
                if (g[r * 5 + k] == '1')
                    rect(c, x + k * scale, y + r * scale, x + (k + 1) * scale, y + (r + 1) * scale, color);
    }
}

static StickInput stick_at(const RecoveredFrame *inputs, int i)
{
    return inputs[i].input_applied ? inputs[i].stick : (StickInput){0, 0};
}

static int teleport(const RecoveredFrame *inputs, int count, int i)
{
    return input_teleport(inputs, count, i, 0) || input_teleport(inputs, count, i, 1);
}

static void layout(int wide, float *gx, float *gy, float *gs, int *g0, int *g1, int *gt, int *gb)
{
    *gx = wide ? 240 : 130;
    *gy = wide ? 300 : 130;
    *gs = (wide ? 190.0f : 100.0f) / STICK_MAX;
    *g0 = wide ? 24 : 260;
    *g1 = wide ? 456 : 625;
    *gt = wide ? 600 : 40;
    *gb = wide ? 980 : 230;
}

const char *overlay_init(Overlay *o, int wide, const RecoveredFrame *inputs, int count)
{
    o->wide = wide;
    o->width = wide ? OVERLAY_WIDE_WIDTH : OVERLAY_WIDTH;
    o->height = wide ? OVERLAY_WIDE_HEIGHT : OVERLAY_HEIGHT;
    o->base = calloc((size_t)o->width * o->height, 4);
    o->jumps = calloc(count > 0 ? (size_t)count : 1, sizeof *o->jumps);
    if (!o->base || !o->jumps) {
        overlay_free(o);
        return "out of memory";
    }
    for (int i = 1; i < count; i++) o->jumps[i] = o->jumps[i - 1] + teleport(inputs, count, i);
    float gx, gy, gs;
    int g0, g1, gt, gb;
    layout(wide, &gx, &gy, &gs, &g0, &g1, &gt, &gb);
    Canvas c = {o->base, o->width, o->height};
    rect(&c, 0, 0, c.width, c.height, BACKGROUND);
    float r = STICK_MAX * gs;
    line(&c, gx - r, gy - r, gx + r, gy - r, 2, GATE);
    line(&c, gx + r, gy - r, gx + r, gy + r, 2, GATE);
    line(&c, gx + r, gy + r, gx - r, gy + r, 2, GATE);
    line(&c, gx - r, gy + r, gx - r, gy - r, 2, GATE);
    line(&c, gx - r, gy, gx + r, gy, 1, GRID);
    line(&c, gx, gy - r, gx, gy + r, 1, GRID);
    rect(&c, g0, gt, g1, gb, SHADE);
    line(&c, g0, (gt + gb) / 2.0f, g1, (gt + gb) / 2.0f, 1, GRID);
    return NULL;
}

void overlay_free(Overlay *o)
{
    free(o->base);
    free(o->jumps);
    o->base = NULL;
    o->jumps = NULL;
}

void overlay_draw(const Overlay *o, uint8_t *pixels, const RecoveredFrame *inputs, int count, int frame,
                  const char *label)
{
    int wide = o->wide;
    Canvas c = {pixels, o->width, o->height};
    memcpy(pixels, o->base, (size_t)c.width * c.height * 4);
    float gx, gy, gs;
    int g0, g1, gt, gb;
    layout(wide, &gx, &gy, &gs, &g0, &g1, &gt, &gb);
    const int tx = wide ? 24 : g0, ty = wide ? 530 : 12, cy = wide ? 1010 : 238, ly = wide ? 40 : 9, lx = 30;
    int jumps = o->jumps[frame];
    int jump = teleport(inputs, count, frame);
    if (jump) {
        rect(&c, 0, 0, c.width, 4, JUMP);
        rect(&c, 0, c.height - 4, c.width, c.height, JUMP);
        rect(&c, 0, 0, 4, c.height, JUMP);
        rect(&c, c.width - 4, 0, c.width, c.height, JUMP);
    }
    for (int k = TRAIL_FRAMES; k >= 1; k--) {
        int a = frame - k, b = a + 1;
        if (a < 0) continue;
        StickInput sa = stick_at(inputs, a), sb = stick_at(inputs, b);
        Color color = teleport(inputs, count, b) ? JUMP : STICK;
        color.a = (uint8_t)(220 * (TRAIL_FRAMES + 1 - k) / (TRAIL_FRAMES + 1));
        line(&c, gx + sa.x * gs, gy - sa.y * gs, gx + sb.x * gs, gy - sb.y * gs, 2, color);
    }
    StickInput now = stick_at(inputs, frame);
    disc(&c, gx + now.x * gs, gy - now.y * gs, 9, jump ? JUMP : STICK);
    float mid = (gt + gb) / 2.0f, step = (float)(g1 - g0) / (HISTORY_FRAMES - 1), unit = (gb - gt) / 2.0f / STICK_MAX;
    for (int k = HISTORY_FRAMES - 1; k >= 1; k--) {
        int a = frame - k, b = a + 1;
        if (a < 0) continue;
        StickInput sa = stick_at(inputs, a), sb = stick_at(inputs, b);
        float xa = g1 - k * step, xb = xa + step;
        int hx = input_teleport(inputs, count, b, 0), hy = input_teleport(inputs, count, b, 1);
        line(&c, xa, mid - sa.x * unit, xb, mid - sb.x * unit, hx ? 3 : 2, hx ? JUMP : X_COLOR);
        line(&c, xa, mid - sa.y * unit, xb, mid - sb.y * unit, hy ? 3 : 2, hy ? JUMP : Y_COLOR);
    }
    if (label) {
        int n = (int)strlen(label);
        text(&c, wide ? (int)gx - (6 * 3 * n - 3) / 2 : lx, ly, wide ? 3 : 2, label, TEXT);
    }
    char buf[64];
    snprintf(buf, sizeof buf, "F %d", frame);
    text(&c, tx, ty, 3, buf, TEXT);
    snprintf(buf, sizeof buf, "X %d", now.x);
    text(&c, tx + 150, ty, 3, buf, X_COLOR);
    snprintf(buf, sizeof buf, "Y %d", now.y);
    text(&c, tx + 290 - (wide ? 0 : 30), ty, 3, buf, Y_COLOR);
    snprintf(buf, sizeof buf, "TELEPORTS %d", jumps);
    text(&c, wide ? (int)gx - (18 * (int)strlen(buf) - 3) / 2 : tx, cy, wide ? 3 : 2, buf, jumps ? JUMP : TEXT);
}
