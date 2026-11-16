#include "stage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "lz.h"
#include "replay.h"

#define FILE_LOOP_START 0x00
#define FILE_LOOP_END 0x04
#define FILE_GROUP_COUNT 0x08
#define FILE_GROUPS 0x0C
#define FILE_START 0x10
#define FILE_FALLOUT 0x14

#define START_POS 0x00
#define START_ROT 0x0C

#define GROUP_ORIGIN 0x00
#define GROUP_ROT 0x0C
#define GROUP_ANIM_FLAGS 0x12
#define GROUP_ANIM 0x14

#define SMB1_GROUP_SIZE 0xC4
#define SMB1_GROUP_TRIANGLES 0x1C
#define SMB1_GROUP_GRID 0x20
#define SMB1_GROUP_GRID_LAYOUT 0x24
#define SMB1_GROUP_CONVEYOR 0xB8

#define SMB2_GROUP_SIZE 0x49C
#define SMB2_GROUP_CONVEYOR 0x18
#define SMB2_GROUP_TRIANGLES 0x24
#define SMB2_GROUP_GRID 0x28
#define SMB2_GROUP_GRID_LAYOUT 0x2C
#define SMB2_GROUP_ANIM_GROUP_ID 0xA4
#define SMB2_GROUP_BOUND_SPHERE 0xB4
#define SMB2_GROUP_SEESAW_SENSITIVITY 0xB8
#define SMB2_GROUP_SEESAW_FRICTION 0xBC
#define SMB2_GROUP_SEESAW_SPRING 0xC0
#define SMB2_GROUP_PLAYBACK_STATE 0xCC
#define SMB2_GROUP_LOOP_START 0xD0
#define SMB2_GROUP_LOOP_END 0xD4

#define GRID_ORIGIN_X 0x00
#define GRID_ORIGIN_Z 0x04
#define GRID_STEP_X 0x08
#define GRID_STEP_Z 0x0C
#define GRID_CELLS_X 0x10
#define GRID_CELLS_Z 0x14

#define TRACK_SIZE 8
#define KEYFRAME_SIZE 20
#define TRIANGLE_SIZE 0x40

typedef struct {
    const uint8_t *data;
    size_t size;
    int bad;
} Reader;

static int in_range(Reader *r, uint32_t offset, size_t len)
{
    if (offset > r->size || len > r->size - offset) {
        r->bad = 1;
        return 0;
    }
    return 1;
}

static uint32_t read_u32(Reader *r, uint32_t offset)
{
    return in_range(r, offset, 4) ? be32(r->data + offset) : 0;
}

static uint16_t read_u16(Reader *r, uint32_t offset)
{
    return in_range(r, offset, 2) ? be16(r->data + offset) : 0;
}

static int16_t read_s16(Reader *r, uint32_t offset)
{
    return (int16_t)read_u16(r, offset);
}

static float read_f32(Reader *r, uint32_t offset)
{
    return in_range(r, offset, 4) ? bef32(r->data + offset) : 0.0f;
}

static Vec read_vec(Reader *r, uint32_t offset)
{
    Vec v = {read_f32(r, offset), read_f32(r, offset + 4), read_f32(r, offset + 8)};
    return v;
}

static S16Vec read_s16vec(Reader *r, uint32_t offset)
{
    S16Vec v = {read_s16(r, offset), read_s16(r, offset + 2), read_s16(r, offset + 4)};
    return v;
}

static int read_tracks(Reader *r, uint32_t anim, StageGroup *g)
{
    for (int t = 0; t < TRACK_COUNT; t++) {
        uint32_t count = read_u32(r, anim + t * TRACK_SIZE);
        uint32_t keys = read_u32(r, anim + t * TRACK_SIZE + 4);
        KeyframeTrack *track = &g->tracks[t];
        track->present = keys != 0;
        if (!keys) continue;
        if (!in_range(r, keys, (size_t)count * KEYFRAME_SIZE)) return 0;
        track->count = (int)count;
        track->keys = calloc(count ? count : 1, sizeof *track->keys);
        if (!track->keys) return 0;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t k = keys + i * KEYFRAME_SIZE;
            Keyframe *key = &track->keys[i];
            key->ease = (int32_t)read_u32(r, k);
            key->time = read_f32(r, k + 4);
            key->value = read_f32(r, k + 8);
            key->tangent_in = read_f32(r, k + 12);
            key->tangent_out = read_f32(r, k + 16);
        }
    }
    return 1;
}

static int read_grid(Reader *r, uint32_t layout, uint32_t cells, StageGrid *grid, int *max_triangle)
{
    grid->origin_x = read_f32(r, layout + GRID_ORIGIN_X);
    grid->origin_z = read_f32(r, layout + GRID_ORIGIN_Z);
    grid->step_x = read_f32(r, layout + GRID_STEP_X);
    grid->step_z = read_f32(r, layout + GRID_STEP_Z);
    grid->cells_x = (int32_t)read_u32(r, layout + GRID_CELLS_X);
    grid->cells_z = (int32_t)read_u32(r, layout + GRID_CELLS_Z);
    *max_triangle = -1;
    if (!cells) return 1;
    if (grid->cells_x < 0 || grid->cells_z < 0) return 0;
    size_t cell_count = (size_t)grid->cells_x * (size_t)grid->cells_z;
    if (!in_range(r, cells, cell_count * 4)) return 0;

    size_t total = 0;
    for (size_t c = 0; c < cell_count; c++) {
        uint32_t list = read_u32(r, cells + (uint32_t)(c * 4));
        if (!list) continue;
        for (uint32_t i = list;; i += 2) {
            int16_t triangle = read_s16(r, i);
            if (r->bad) return 0;
            if (triangle < 0) break;
            total++;
        }
    }

    grid->cell_start = calloc(cell_count + 1, sizeof *grid->cell_start);
    grid->cell_triangles = calloc(total ? total : 1, sizeof *grid->cell_triangles);
    if (!grid->cell_start || !grid->cell_triangles) return 0;
    int32_t n = 0;
    for (size_t c = 0; c < cell_count; c++) {
        grid->cell_start[c] = n;
        uint32_t list = read_u32(r, cells + (uint32_t)(c * 4));
        if (!list) continue;
        for (uint32_t i = list;; i += 2) {
            int16_t triangle = read_s16(r, i);
            if (triangle < 0) break;
            grid->cell_triangles[n++] = triangle;
            if (triangle > *max_triangle) *max_triangle = triangle;
        }
    }
    grid->cell_start[cell_count] = n;
    return 1;
}

static int read_triangles(Reader *r, uint32_t triangles, int count, StageGroup *g)
{
    if (!in_range(r, triangles, (size_t)count * TRIANGLE_SIZE)) return 0;
    g->triangle_count = count;
    g->triangles = calloc(count ? (size_t)count : 1, sizeof *g->triangles);
    if (!g->triangles) return 0;
    for (int i = 0; i < count; i++) {
        uint32_t t = triangles + (uint32_t)i * TRIANGLE_SIZE;
        StageTriangle *tri = &g->triangles[i];
        tri->pos = read_vec(r, t);
        tri->normal = read_vec(r, t + 0x0C);
        tri->rot = read_s16vec(r, t + 0x18);
        tri->flags = read_u16(r, t + 0x1E);
        for (int k = 0; k < 2; k++) {
            tri->vert2[k] = read_f32(r, t + 0x20 + 4 * k);
            tri->vert3[k] = read_f32(r, t + 0x28 + 4 * k);
            tri->edge2_normal[k] = read_f32(r, t + 0x30 + 4 * k);
            tri->edge3_normal[k] = read_f32(r, t + 0x38 + 4 * k);
        }
    }
    return 1;
}

static int read_group(Reader *r, const Stage *stage, uint32_t base, StageGroup *g)
{
    int smb2 = stage->game == GAME_SMB2;
    g->origin = read_vec(r, base + GROUP_ORIGIN);
    g->rot = read_s16vec(r, base + GROUP_ROT);
    g->anim_flags = read_u16(r, base + GROUP_ANIM_FLAGS);
    uint32_t anim = read_u32(r, base + GROUP_ANIM);
    g->has_animation = anim != 0;
    if (anim && !read_tracks(r, anim, g)) return 0;
    g->conveyor = read_vec(r, base + (smb2 ? SMB2_GROUP_CONVEYOR : SMB1_GROUP_CONVEYOR));

    uint32_t triangles = read_u32(r, base + (smb2 ? SMB2_GROUP_TRIANGLES : SMB1_GROUP_TRIANGLES));
    uint32_t cells = read_u32(r, base + (smb2 ? SMB2_GROUP_GRID : SMB1_GROUP_GRID));
    uint32_t layout = base + (smb2 ? SMB2_GROUP_GRID_LAYOUT : SMB1_GROUP_GRID_LAYOUT);
    int max_triangle;
    if (!read_grid(r, layout, cells, &g->grid, &max_triangle)) return 0;
    if (triangles && !read_triangles(r, triangles, max_triangle + 1, g)) return 0;

    if (!smb2) {
        g->loop_start_seconds = stage->loop_start_seconds;
        g->loop_end_seconds = stage->loop_end_seconds;
        return !r->bad;
    }
    g->anim_group_id = read_u16(r, base + SMB2_GROUP_ANIM_GROUP_ID);
    g->seesaw_sensitivity = read_f32(r, base + SMB2_GROUP_SEESAW_SENSITIVITY);
    g->seesaw_friction = read_f32(r, base + SMB2_GROUP_SEESAW_FRICTION);
    g->seesaw_spring = read_f32(r, base + SMB2_GROUP_SEESAW_SPRING);
    g->initial_playback_state = read_u32(r, base + SMB2_GROUP_PLAYBACK_STATE);
    g->loop_start_seconds = read_f32(r, base + SMB2_GROUP_LOOP_START);
    g->loop_end_seconds = read_f32(r, base + SMB2_GROUP_LOOP_END);
    if (g->loop_start_seconds == 0.0f && g->loop_end_seconds == 0.0f) {
        g->loop_start_seconds = stage->loop_start_seconds;
        g->loop_end_seconds = stage->loop_end_seconds;
    }
    uint32_t bound = read_u32(r, base + SMB2_GROUP_BOUND_SPHERE);
    g->has_bound_sphere = bound != 0;
    if (bound) {
        g->bound_center = read_vec(r, bound);
        g->bound_radius = read_f32(r, bound + 12);
    }
    return !r->bad;
}

static const char *parse_stage(Reader *r, Stage *stage)
{
    if (stage->game == GAME_SMB2) {
        stage->loop_start_seconds = read_f32(r, FILE_LOOP_START);
        stage->loop_end_seconds = read_f32(r, FILE_LOOP_END);
    } else {
        stage->loop_start_seconds = (float)(int32_t)read_u32(r, FILE_LOOP_START);
        stage->loop_end_seconds = (float)(int32_t)read_u32(r, FILE_LOOP_END);
    }
    int32_t group_count = (int32_t)read_u32(r, FILE_GROUP_COUNT);
    uint32_t groups = read_u32(r, FILE_GROUPS);
    uint32_t start = read_u32(r, FILE_START);
    uint32_t fallout = read_u32(r, FILE_FALLOUT);
    if (r->bad) return "stage file is too small";
    if (!start) return "stage file is corrupt";

    stage->start_pos = read_vec(r, start + START_POS);
    stage->start_rot = read_s16vec(r, start + START_ROT);
    stage->has_fallout = fallout != 0;
    if (fallout) stage->fallout_y = read_f32(r, fallout);

    uint32_t group_size = stage->game == GAME_SMB2 ? SMB2_GROUP_SIZE : SMB1_GROUP_SIZE;
    if (group_count < 0 || !in_range(r, groups, (size_t)group_count * group_size)) return "stage file is corrupt";
    stage->groups = calloc(group_count ? (size_t)group_count : 1, sizeof *stage->groups);
    if (!stage->groups) return "out of memory";
    stage->group_count = group_count;
    for (int i = 0; i < group_count; i++)
        if (!read_group(r, stage, groups + (uint32_t)i * group_size, &stage->groups[i])) return "stage file is corrupt";
    return r->bad ? "stage file is corrupt" : NULL;
}

static int disc_game(const Iso *iso)
{
    if (memcmp(iso->game_id, "GMB", 3) == 0) return GAME_SMB1;
    if (memcmp(iso->game_id, "GM2", 3) == 0) return GAME_SMB2;
    return 0;
}

const char *stage_load(Iso *iso, int stage_id, Stage *stage)
{
    memset(stage, 0, sizeof *stage);
    stage->game = disc_game(iso);
    stage->stage_id = stage_id;
    if (!stage->game) return "disc is not Super Monkey Ball 1 or 2";

    char path[64];
    if (stage->game == GAME_SMB2) snprintf(path, sizeof path, "/stage/STAGE%03d.lz", stage_id);
    else snprintf(path, sizeof path, "/test/st%03d/STAGE%03d.lz", stage_id, stage_id);

    uint8_t *compressed, *data;
    size_t compressed_size, size;
    const char *err = iso_read_file(iso, path, &compressed, &compressed_size);
    if (err) return err;
    err = lz_decompress(compressed, compressed_size, &data, &size);
    free(compressed);
    if (err) return err;

    Reader r = {data, size, 0};
    err = parse_stage(&r, stage);
    free(data);
    if (err) stage_free(stage);
    return err;
}

void stage_free(Stage *stage)
{
    for (int i = 0; i < stage->group_count; i++) {
        StageGroup *g = &stage->groups[i];
        for (int t = 0; t < TRACK_COUNT; t++) free(g->tracks[t].keys);
        free(g->triangles);
        free(g->grid.cell_start);
        free(g->grid.cell_triangles);
    }
    free(stage->groups);
    stage->groups = NULL;
    stage->group_count = 0;
}
