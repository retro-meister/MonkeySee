#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "iso.h"
#include "stick_overlay.h"

enum { TEX_SIZE = 128, MAX_TRIANGLES = 512, MAX_DRAW_VERTICES = 128 };
enum { SIZE = STICK_OVERLAY_SIZE, SAMPLES = SIZE * 2, SUBPIXEL = 256 };

typedef struct {
    Vec position, normal;
    float u, v;
} Vertex;

typedef struct {
    Vertex vertices[3];
    float r, g, b;
    int moving, textured, unlit;
} Triangle;

typedef struct {
    int x, y;
    float depth, u, v, light;
} ScreenVertex;

struct StickOverlay {
    Triangle triangles[MAX_TRIANGLES];
    int count;
    uint8_t texture[TEX_SIZE * TEX_SIZE * 4];
    uint8_t pixels[SIZE * SIZE * 4];
    uint8_t samples[SAMPLES * SAMPLES * 4];
    float depth[SAMPLES * SAMPLES];
    StickInput pose;
    int rendered;
};

static const uint8_t *find_model(const uint8_t *gma, size_t size, const char *name, size_t *length)
{
    if (size < 8) return NULL;
    size_t count = be32(gma), data = be32(gma + 4);
    if (data > size || data < 8 || count > (data - 8) / 8) return NULL;
    size_t names = 8 + 8 * count;
    size_t name_size = strlen(name) + 1;
    for (size_t i = 0; i < count; i++) {
        size_t model = be32(gma + 8 + 8 * i), offset = be32(gma + 12 + 8 * i);
        if (model >= size - data || offset > data - names || name_size > data - names - offset ||
            memcmp(gma + names + offset, name, name_size) != 0) continue;
        size_t end = size - data;
        for (size_t j = 0; j < count; j++) {
            size_t next = be32(gma + 8 + 8 * j);
            if (next > model && next < end) end = next;
        }
        *length = end - model;
        return gma + data + model;
    }
    return NULL;
}

static int read_vertex(Vertex *v, const uint8_t *data, int packed, int textured)
{
    float values[8] = {0};
    for (int i = 0; i < (textured ? 8 : 6); i++) {
        float value = packed ? (float)(int16_t)be16(data + 2 * i) / 8192 : bef32(data + 4 * i);
        if (!isfinite(value) || fabsf(value) > 64) return 0;
        values[i] = value;
    }
    v->position = (Vec){values[0], values[1], values[2]};
    v->normal = (Vec){values[3], values[4], values[5]};
    float length = sqrtf(vec_sq_len(v->normal));
    if (length == 0) return 0;
    v->normal = (Vec){values[3] / length, values[4] / length, values[5] / length};
    v->u = values[6];
    v->v = values[7];
    return 1;
}

static int add_triangle(StickOverlay *s, Triangle material, Vertex a, Vertex b, Vertex c)
{
    Vec ab = {b.position.x - a.position.x, b.position.y - a.position.y, b.position.z - a.position.z};
    Vec ac = {c.position.x - a.position.x, c.position.y - a.position.y, c.position.z - a.position.z};
    Vec normal = vec_cross(ab, ac);
    if (vec_sq_len(normal) == 0) return 1;
    if (s->count == MAX_TRIANGLES) return 0;
    material.vertices[0] = a;
    material.vertices[1] = b;
    material.vertices[2] = c;
    s->triangles[s->count++] = material;
    return 1;
}

static int read_display_list(StickOverlay *s, Triangle material, const uint8_t *data, size_t size)
{
    if (!size || data[0] != 0) return 0;
    size_t offset = 1;
    while (offset < size && data[offset]) {
        if (size - offset < 3) return 0;
        int command = data[offset], count = be16(data + offset + 1), packed = command & 7;
        int stride = (material.textured ? 8 : 6) * (packed ? 2 : 4);
        offset += 3;
        if (packed > 1 || count > MAX_DRAW_VERTICES || (size_t)count > (size - offset) / (size_t)stride) return 0;
        Vertex v[MAX_DRAW_VERTICES];
        for (int i = 0; i < count; i++, offset += (size_t)stride)
            if (!read_vertex(&v[i], data + offset, packed, material.textured)) return 0;
        switch (command & 0xf8) {
        case 0x80:
            if (count % 4) return 0;
            for (int i = 0; i < count; i += 4)
                if (!add_triangle(s, material, v[i], v[i+1], v[i+2]) ||
                    !add_triangle(s, material, v[i], v[i+2], v[i+3])) return 0;
            break;
        case 0x90:
            if (count % 3) return 0;
            for (int i = 0; i < count; i += 3)
                if (!add_triangle(s, material, v[i], v[i+1], v[i+2])) return 0;
            break;
        case 0x98:
            for (int i = 2; i < count; i++)
                if (!add_triangle(s, material, v[i-2], v[i-1], v[i])) return 0;
            break;
        case 0xa0:
            for (int i = 2; i < count; i++)
                if (!add_triangle(s, material, v[0], v[i-1], v[i])) return 0;
            break;
        default: return 0;
        }
    }
    while (offset < size)
        if (data[offset++]) return 0;
    return 1;
}

static int read_model(StickOverlay *s, const uint8_t *gma, size_t size, const char *name, int moving, int *texture_id)
{
    size_t length;
    const uint8_t *model = find_model(gma, size, name, &length);
    if (!model || length < 0x40 || memcmp(model, "GCMF", 4) || (be32(model + 4) & ~1u) ||
        be16(model + 0x1c) || model[0x1e]) return 0;
    int layers = be16(model + 0x18), shapes = be16(model + 0x1a);
    size_t offset = be32(model + 0x20);
    if (layers > 1 || offset < 0x40u + 0x20u * (unsigned)layers || offset > length) return 0;
    int before = s->count;
    for (int i = 0; i < shapes; i++) {
        if (length - offset < 0x60) return 0;
        const uint8_t *shape = model + offset;
        int textured = shape[0x12] == 1;
        int flags = shape[0x13];
        if ((!textured && shape[0x12]) || (textured && (layers != 1 || be16(shape + 0x16) != 0)) ||
            be32(shape + 0x1c) != (textured ? 0x2600u : 0x600u) || !flags || (flags & ~3)) return 0;
        if (textured) {
            int index = be16(model + 0x44);
            if (*texture_id >= 0 && *texture_id != index) return 0;
            *texture_id = index;
        }
        Triangle material = {.r = shape[4] / 255.0f, .g = shape[5] / 255.0f, .b = shape[6] / 255.0f,
                             .moving = moving, .textured = textured, .unlit = be32(shape) & 1};
        offset += 0x60;
        for (int j = 0; j < 2; j++) {
            size_t bytes = be32(shape + 0x28 + 4 * j);
            if (bytes > length - offset) return 0;
            if ((flags & (1 << j)) && !read_display_list(s, material, model + offset, bytes)) return 0;
            offset += bytes;
        }
    }
    return s->count > before;
}

static void rgb565(uint8_t *color, unsigned value)
{
    unsigned r = value >> 11, g = (value >> 5) & 63, b = value & 31;
    color[0] = (uint8_t)((r << 3) | (r >> 2));
    color[1] = (uint8_t)((g << 2) | (g >> 4));
    color[2] = (uint8_t)((b << 3) | (b >> 2));
    color[3] = 255;
}

static int read_texture(StickOverlay *s, const uint8_t *tpl, size_t size, int index)
{
    if (index < 0 || size < 4 || (uint32_t)index >= be32(tpl) || (size_t)index >= (size - 4) / 16) return 0;
    const uint8_t *entry = tpl + 4 + 16 * (size_t)index;
    size_t offset = be32(entry + 4);
    if (be32(entry) != 14 || be16(entry + 8) != TEX_SIZE || be16(entry + 10) != TEX_SIZE ||
        offset > size || size - offset < TEX_SIZE * TEX_SIZE / 2) return 0;
    const uint8_t *block = tpl + offset;
    for (int y = 0; y < TEX_SIZE; y += 8)
        for (int x = 0; x < TEX_SIZE; x += 8)
            for (int sub = 0; sub < 4; sub++, block += 8) {
                unsigned a = be16(block), b = be16(block + 2);
                uint8_t palette[4][4] = {{0}};
                rgb565(palette[0], a);
                rgb565(palette[1], b);
                for (int k = 0; k < 3; k++) {
                    int c = palette[0][k], d = palette[1][k];
                    palette[2][k] = (uint8_t)(a > b ? (5 * c + 3 * d) / 8 : (c + d) / 2);
                    palette[3][k] = (uint8_t)(a > b ? (3 * c + 5 * d) / 8 : (c + d) / 2);
                }
                palette[2][3] = 255;
                palette[3][3] = a > b ? 255 : 0;
                for (int row = 0; row < 4; row++)
                    for (int col = 0; col < 4; col++) {
                        int tx = x + 4 * (sub % 2) + col, ty = y + 4 * (sub / 2) + row;
                        int color = (block[4 + row] >> (6 - 2 * col)) & 3;
                        memcpy(s->texture + 4 * (ty * TEX_SIZE + tx), palette[color], 4);
                    }
            }
    return 1;
}

static const char *read_archive(Iso *iso, const char *path, int compressed, uint8_t **data, size_t *size)
{
    if (!compressed) return iso_read_file(iso, path, data, size);
    uint8_t *raw = NULL;
    size_t length;
    const char *err = iso_read_file(iso, path, &raw, &length);
    if (!err) err = lz_decompress(raw, length, data, size);
    free(raw);
    return err;
}

StickOverlay *stick_overlay_load(const char *iso_path)
{
    Iso iso;
    if (!iso_path || iso_open(iso_path, &iso)) return NULL;
    int game = iso_game(&iso), smb1 = game == GAME_SMB1;
    uint8_t *gma = NULL, *tpl = NULL;
    size_t gma_size, tpl_size;
    int loaded = game && !read_archive(&iso, smb1 ? "/test/init/common.gma.lz" : "/init/common.gma", smb1, &gma, &gma_size) &&
                 !read_archive(&iso, smb1 ? "/test/init/common.tpl.lz" : "/init/common.tpl", smb1, &tpl, &tpl_size);
    iso_close(&iso);
    StickOverlay *s = loaded ? calloc(1, sizeof *s) : NULL;
    int texture_id = -1;
    if (s && (!read_model(s, gma, gma_size, "lever_analogue", 1, &texture_id) ||
              !read_model(s, gma, gma_size, "lever_analogue_base", 0, &texture_id) ||
              !read_texture(s, tpl, tpl_size, texture_id))) {
        free(s);
        s = NULL;
    }
    free(gma);
    free(tpl);
    return s;
}

void stick_overlay_free(StickOverlay *stick)
{
    free(stick);
}

static Vec rotate(Vec p, float cx, float sx, float cz, float sz)
{
    Vec q = {cz * p.x - sz * p.y, sz * p.x + cz * p.y, p.z};
    return (Vec){q.x, cx * q.y - sx * q.z, sx * q.y + cx * q.z};
}

static ScreenVertex project(Vertex v, const Triangle *t, float cx, float sx, float cz, float sz)
{
    if (t->moving) {
        v.position = rotate(v.position, cx, sx, cz, sz);
        v.position.y -= 2.7f;
        v.normal = rotate(v.normal, cx, sx, cz, sz);
    }
    float key = fmaxf(0, -0.28f * v.normal.x + 0.87f * v.normal.y + 0.40f * v.normal.z);
    float scale = SAMPLES / 9.45f;
    return (ScreenVertex){
        (int)lroundf((SAMPLES * 0.5f + scale * v.position.x) * SUBPIXEL),
        (int)lroundf((SAMPLES * 0.5f + scale * v.position.z) * SUBPIXEL),
        v.position.y, v.u, v.v, t->unlit ? 1 : 0.68f + 0.40f * key
    };
}

static int64_t edge(ScreenVertex a, ScreenVertex b, int x, int y)
{
    return (int64_t)(b.x - a.x) * (y - a.y) - (int64_t)(b.y - a.y) * (x - a.x);
}

static uint8_t channel(float value)
{
    return (uint8_t)(fminf(fmaxf(value, 0), 1) * 255 + 0.5f);
}

static void rasterize(StickOverlay *s, const Triangle *t, ScreenVertex a, ScreenVertex b, ScreenVertex c)
{
    int64_t area = edge(a, b, c.x, c.y);
    if (!area) return;
    if (area < 0) {
        ScreenVertex swap = b;
        b = c;
        c = swap;
        area = -area;
    }
    float inv = 1.0f / (float)area;
    int x0 = (int)fmaxf(0, floorf(fminf((float)a.x, fminf((float)b.x, (float)c.x)) / SUBPIXEL));
    int x1 = (int)fminf(SAMPLES - 1, ceilf(fmaxf((float)a.x, fmaxf((float)b.x, (float)c.x)) / SUBPIXEL));
    int y0 = (int)fmaxf(0, floorf(fminf((float)a.y, fminf((float)b.y, (float)c.y)) / SUBPIXEL));
    int y1 = (int)fminf(SAMPLES - 1, ceilf(fmaxf((float)a.y, fmaxf((float)b.y, (float)c.y)) / SUBPIXEL));
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int sx = x * SUBPIXEL + SUBPIXEL / 2, sy = y * SUBPIXEL + SUBPIXEL / 2;
            int64_t ea = edge(b, c, sx, sy), eb = edge(c, a, sx, sy), ec = edge(a, b, sx, sy);
            if (ea < 0 || eb < 0 || ec < 0) continue;
            float wa = (float)ea * inv, wb = (float)eb * inv, wc = (float)ec * inv;
            int at = y * SAMPLES + x;
            float depth = wa * a.depth + wb * b.depth + wc * c.depth;
            if (depth <= s->depth[at]) continue;
            float light = wa * a.light + wb * b.light + wc * c.light;
            float red = t->r * light, green = t->g * light, blue = t->b * light;
            if (t->textured) {
                float u = wa * a.u + wb * b.u + wc * c.u, v = wa * a.v + wb * b.v + wc * c.v;
                int tx = (int)fminf(TEX_SIZE - 1, fmaxf(0, u * TEX_SIZE));
                int ty = (int)fminf(TEX_SIZE - 1, fmaxf(0, v * TEX_SIZE));
                const uint8_t *texel = s->texture + 4 * (ty * TEX_SIZE + tx);
                if (texel[3] < 128) continue;
                red *= texel[0] / 255.0f;
                green *= texel[1] / 255.0f;
                blue *= texel[2] / 255.0f;
            }
            s->depth[at] = depth;
            s->samples[at * 4] = channel(red);
            s->samples[at * 4 + 1] = channel(green);
            s->samples[at * 4 + 2] = channel(blue);
            s->samples[at * 4 + 3] = 255;
        }
}

const uint8_t *stick_overlay_pixels(StickOverlay *s, const RecoveredFrame *frame)
{
    StickInput pose = frame && frame->input_applied ? frame->stick : (StickInput){0, 0};
    if (s->rendered && s->pose.x == pose.x && s->pose.y == pose.y) return s->pixels;
    s->pose = pose;
    s->rendered = 1;
    float radians = 0.3926990817f / STICK_MAX;
    float cx = cosf(-pose.y * radians), sx = sinf(-pose.y * radians);
    float cz = cosf(-pose.x * radians), sz = sinf(-pose.x * radians);
    for (int i = 0; i < SAMPLES * SAMPLES; i++) s->depth[i] = -1000;
    memset(s->samples, 0, sizeof s->samples);
    for (int i = 0; i < s->count; i++) {
        const Triangle *t = &s->triangles[i];
        rasterize(s, t, project(t->vertices[0], t, cx, sx, cz, sz),
                        project(t->vertices[1], t, cx, sx, cz, sz),
                        project(t->vertices[2], t, cx, sx, cz, sz));
    }
    for (int y = 0; y < SIZE; y++)
        for (int x = 0; x < SIZE; x++) {
            const uint8_t *a = &s->samples[(y * 2 * SAMPLES + x * 2) * 4], *b = a + SAMPLES * 4;
            int covered = (a[3] + a[7] + b[3] + b[7]) / 255;
            uint8_t *out = &s->pixels[(y * SIZE + x) * 4];
            out[3] = (uint8_t)((covered * 255 + 2) / 4);
            for (int i = 0; i < 3; i++) out[i] = covered ? (uint8_t)((a[i] + a[i+4] + b[i] + b[i+4]) / covered) : 0;
        }
    return s->pixels;
}
