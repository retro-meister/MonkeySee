#include "stage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "game.h"

#define FILE_LOOP_START 0x00
#define FILE_LOOP_END 0x04
#define FILE_GROUP_COUNT 0x08
#define FILE_GROUPS 0x0C
#define FILE_START 0x10
#define FILE_FALLOUT 0x14
#define SMB1_FILE_RACE_DATA 0x78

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
#define SMB1_GROUP_GOALS 0x3C
#define SMB1_GROUP_FALLOUT_VOLUMES 0x84

#define SMB2_GROUP_SIZE 0x49C
#define SMB2_GROUP_CONVEYOR 0x18
#define SMB2_GROUP_TRIANGLES 0x24
#define SMB2_GROUP_GRID 0x28
#define SMB2_GROUP_GRID_LAYOUT 0x2C
#define SMB2_GROUP_GOALS 0x44
#define SMB2_GROUP_FALLOUT_VOLUMES 0x7C
#define SMB2_GROUP_BUTTONS 0xA8
#define SMB2_GROUP_WORMHOLES 0xC4
#define SMB2_GROUP_ANIM_GROUP_ID 0xA4
#define SMB2_GROUP_BOUND_SPHERE 0xB4
#define SMB2_GROUP_SEESAW_SENSITIVITY 0xB8
#define SMB2_GROUP_SEESAW_FRICTION 0xBC
#define SMB2_GROUP_SEESAW_SPRING 0xC0
#define SMB2_GROUP_PLAYBACK_STATE 0xCC
#define SMB2_GROUP_LOOP_START 0xD0
#define SMB2_GROUP_LOOP_END 0xD4

#define GROUP_BUMPERS 0x4C
#define GROUP_JAMABARS 0x54
#define GROUP_BANANAS 0x5C
#define GROUP_CONES 0x64
#define GROUP_SPHERES 0x6C
#define GROUP_CYLINDERS 0x74

#define GRID_ORIGIN_X 0x00
#define GRID_ORIGIN_Z 0x04
#define GRID_STEP_X 0x08
#define GRID_STEP_Z 0x0C
#define GRID_CELLS_X 0x10
#define GRID_CELLS_Z 0x14

#define TRACK_SIZE 8
#define KEYFRAME_SIZE 20
#define TRIANGLE_SIZE 0x40
#define GOAL_SIZE 0x14
#define PLACEMENT_SIZE 0x20
#define BANANA_SIZE 0x10
#define SPHERE_SIZE 0x14
#define CYLINDER_SIZE 0x1C
#define FALLOUT_VOLUME_SIZE 0x20
#define BUTTON_SIZE 0x18
#define WORMHOLE_SIZE 0x1C
#define WORMHOLE_DESTINATION 0x18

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

static uint8_t read_u8(Reader *r, uint32_t offset)
{
    return in_range(r, offset, 1) ? r->data[offset] : 0;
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

static int read_list(Reader *r, uint32_t header, uint32_t item_size, uint32_t *items)
{
    int32_t count = (int32_t)read_u32(r, header);
    *items = read_u32(r, header + 4);
    if (count <= 0 || !*items) return 0;
    if (!in_range(r, *items, (size_t)count * item_size)) return 0;
    return count;
}

static void *alloc_items(int count, size_t size)
{
    return calloc(count ? (size_t)count : 1, size);
}

static int read_goals(Reader *r, uint32_t header, StageGroup *g)
{
    uint32_t items;
    int count = read_list(r, header, GOAL_SIZE, &items);
    g->goals = alloc_items(count, sizeof *g->goals);
    if (!g->goals) return 0;
    g->goal_count = count;
    for (int i = 0; i < count; i++) {
        uint32_t o = items + (uint32_t)i * GOAL_SIZE;
        g->goals[i].pos = read_vec(r, o);
        g->goals[i].rot = read_s16vec(r, o + 0x0C);
        g->goals[i].type = read_u8(r, o + 0x12);
    }
    return 1;
}

static int read_placements(Reader *r, uint32_t header, int *count_out, StagePlacement **out)
{
    uint32_t items;
    int count = read_list(r, header, PLACEMENT_SIZE, &items);
    StagePlacement *p = alloc_items(count, sizeof *p);
    if (!p) return 0;
    *out = p;
    *count_out = count;
    for (int i = 0; i < count; i++) {
        uint32_t o = items + (uint32_t)i * PLACEMENT_SIZE;
        p[i].pos = read_vec(r, o);
        p[i].rot = read_s16vec(r, o + 0x0C);
        p[i].scale = read_vec(r, o + 0x14);
    }
    return 1;
}

static int read_bananas(Reader *r, uint32_t header, StageGroup *g)
{
    uint32_t items;
    int count = read_list(r, header, BANANA_SIZE, &items);
    g->bananas = alloc_items(count, sizeof *g->bananas);
    if (!g->bananas) return 0;
    g->banana_count = count;
    for (int i = 0; i < count; i++) {
        uint32_t o = items + (uint32_t)i * BANANA_SIZE;
        g->bananas[i].pos = read_vec(r, o);
        g->bananas[i].type = read_u32(r, o + 0x0C);
    }
    return 1;
}

static int read_spheres(Reader *r, uint32_t header, StageGroup *g)
{
    uint32_t items;
    int count = read_list(r, header, SPHERE_SIZE, &items);
    g->spheres = alloc_items(count, sizeof *g->spheres);
    if (!g->spheres) return 0;
    g->sphere_count = count;
    for (int i = 0; i < count; i++) {
        uint32_t o = items + (uint32_t)i * SPHERE_SIZE;
        g->spheres[i].pos = read_vec(r, o);
        g->spheres[i].radius = read_f32(r, o + 0x0C);
    }
    return 1;
}

static int read_cylinders(Reader *r, uint32_t header, StageGroup *g)
{
    uint32_t items;
    int count = read_list(r, header, CYLINDER_SIZE, &items);
    g->cylinders = alloc_items(count, sizeof *g->cylinders);
    if (!g->cylinders) return 0;
    g->cylinder_count = count;
    for (int i = 0; i < count; i++) {
        uint32_t o = items + (uint32_t)i * CYLINDER_SIZE;
        g->cylinders[i].pos = read_vec(r, o);
        g->cylinders[i].radius = read_f32(r, o + 0x0C);
        g->cylinders[i].height = read_f32(r, o + 0x10);
        g->cylinders[i].rot = read_s16vec(r, o + 0x14);
    }
    return 1;
}

static int read_fallout_volumes(Reader *r, uint32_t header, StageGroup *g)
{
    uint32_t items;
    int count = read_list(r, header, FALLOUT_VOLUME_SIZE, &items);
    g->fallout_volumes = alloc_items(count, sizeof *g->fallout_volumes);
    if (!g->fallout_volumes) return 0;
    g->fallout_volume_count = count;
    for (int i = 0; i < count; i++) {
        uint32_t o = items + (uint32_t)i * FALLOUT_VOLUME_SIZE;
        g->fallout_volumes[i].pos = read_vec(r, o);
        g->fallout_volumes[i].size = read_vec(r, o + 0x0C);
        g->fallout_volumes[i].rot = read_s16vec(r, o + 0x18);
    }
    return 1;
}

static int read_buttons(Reader *r, uint32_t header, StageGroup *g)
{
    uint32_t items;
    int count = read_list(r, header, BUTTON_SIZE, &items);
    g->buttons = alloc_items(count, sizeof *g->buttons);
    if (!g->buttons) return 0;
    g->button_count = count;
    for (int i = 0; i < count; i++) {
        uint32_t o = items + (uint32_t)i * BUTTON_SIZE;
        g->buttons[i].pos = read_vec(r, o);
        g->buttons[i].rot = read_s16vec(r, o + 0x0C);
        g->buttons[i].playback_state = read_u16(r, o + 0x12);
        g->buttons[i].anim_group_id = read_u16(r, o + 0x14);
    }
    return 1;
}

static int read_wormholes(Reader *r, uint32_t header, StageGroup *g)
{
    uint32_t items;
    int count = read_list(r, header, WORMHOLE_SIZE, &items);
    g->wormholes = alloc_items(count, sizeof *g->wormholes);
    if (!g->wormholes) return 0;
    g->wormhole_count = count;
    for (int i = 0; i < count; i++) {
        uint32_t o = items + (uint32_t)i * WORMHOLE_SIZE;
        g->wormholes[i].flags = read_u32(r, o);
        g->wormholes[i].pos = read_vec(r, o + 0x04);
        g->wormholes[i].rot = read_s16vec(r, o + 0x10);
        g->wormholes[i].dest_group = -1;
        g->wormholes[i].dest_index = -1;
    }
    return 1;
}

static uint32_t wormhole_items(Reader *r, uint32_t groups, int group)
{
    return read_u32(r, groups + (uint32_t)group * SMB2_GROUP_SIZE + SMB2_GROUP_WORMHOLES + 4);
}

static void link_wormholes(Reader *r, Stage *stage, uint32_t groups)
{
    for (int g = 0; g < stage->group_count; g++) {
        uint32_t items = wormhole_items(r, groups, g);
        for (int i = 0; i < stage->groups[g].wormhole_count; i++) {
            uint32_t dest = read_u32(r, items + (uint32_t)i * WORMHOLE_SIZE + WORMHOLE_DESTINATION);
            for (int d = 0; d < stage->group_count; d++) {
                uint32_t list = wormhole_items(r, groups, d);
                uint32_t list_size = (uint32_t)stage->groups[d].wormhole_count * WORMHOLE_SIZE;
                if (dest < list || dest - list >= list_size || (dest - list) % WORMHOLE_SIZE) continue;
                stage->groups[g].wormholes[i].dest_group = d;
                stage->groups[g].wormholes[i].dest_index = (int)((dest - list) / WORMHOLE_SIZE);
                break;
            }
        }
    }
}

static int read_group(Reader *r, int game, const Stage *stage, uint32_t base, StageGroup *g)
{
    int smb2 = game == GAME_SMB2;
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
    if (max_triangle >= 0 && !triangles) return 0;
    if (triangles && !read_triangles(r, triangles, max_triangle + 1, g)) return 0;

    if (!read_goals(r, base + (smb2 ? SMB2_GROUP_GOALS : SMB1_GROUP_GOALS), g)) return 0;
    if (!read_placements(r, base + GROUP_BUMPERS, &g->bumper_count, &g->bumpers)) return 0;
    if (!read_placements(r, base + GROUP_JAMABARS, &g->jamabar_count, &g->jamabars)) return 0;
    if (!read_bananas(r, base + GROUP_BANANAS, g)) return 0;
    if (!read_placements(r, base + GROUP_CONES, &g->cone_count, &g->cones)) return 0;
    if (!read_spheres(r, base + GROUP_SPHERES, g)) return 0;
    if (!read_cylinders(r, base + GROUP_CYLINDERS, g)) return 0;
    g->has_shape_lists = read_u32(r, base + (smb2 ? SMB2_GROUP_GOALS : SMB1_GROUP_GOALS) + 4) || read_u32(r, base + GROUP_CONES + 4) ||
                         read_u32(r, base + GROUP_SPHERES + 4) || read_u32(r, base + GROUP_CYLINDERS + 4);

    if (!read_fallout_volumes(r, base + (smb2 ? SMB2_GROUP_FALLOUT_VOLUMES : SMB1_GROUP_FALLOUT_VOLUMES), g)) return 0;
    if (!smb2) {
        g->loop_start_seconds = stage->loop_start_seconds;
        g->loop_end_seconds = stage->loop_end_seconds;
        return !r->bad;
    }
    if (!read_buttons(r, base + SMB2_GROUP_BUTTONS, g)) return 0;
    if (!read_wormholes(r, base + SMB2_GROUP_WORMHOLES, g)) return 0;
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

static const char *parse_stage(Reader *r, int game, Stage *stage)
{
    if (game == GAME_SMB2) {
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
    if (game == GAME_SMB1) stage->has_race_data = read_u32(r, SMB1_FILE_RACE_DATA) != 0;

    uint32_t group_size = game == GAME_SMB2 ? SMB2_GROUP_SIZE : SMB1_GROUP_SIZE;
    if (group_count < 0 || !in_range(r, groups, (size_t)group_count * group_size)) return "stage file is corrupt";
    stage->groups = calloc(group_count ? (size_t)group_count : 1, sizeof *stage->groups);
    if (!stage->groups) return "out of memory";
    stage->group_count = group_count;
    for (int i = 0; i < group_count; i++)
        if (!read_group(r, game, stage, groups + (uint32_t)i * group_size, &stage->groups[i])) return "stage file is corrupt";
    if (game == GAME_SMB2) link_wormholes(r, stage, groups);
    return r->bad ? "stage file is corrupt" : NULL;
}

const char *stage_load(Iso *iso, int stage_id, Stage *stage)
{
    memset(stage, 0, sizeof *stage);
    int game = iso_game(iso);
    stage->stage_id = stage_id;
    if (!game) return "disc is not Super Monkey Ball 1 or 2";

    char path[64];
    if (game == GAME_SMB2) snprintf(path, sizeof path, "/stage/STAGE%03d.lz", stage_id);
    else snprintf(path, sizeof path, "/test/st%03d/STAGE%03d.lz", stage_id, stage_id);

    uint8_t *compressed, *data;
    size_t compressed_size, size;
    const char *err = iso_read_file(iso, path, &compressed, &compressed_size);
    if (err) return err;
    err = lz_decompress(compressed, compressed_size, &data, &size);
    free(compressed);
    if (err) return err;

    Reader r = {data, size, 0};
    err = parse_stage(&r, game, stage);
    free(data);
    int objects = 0, goals = 0;
    for (int i = 0; !err && i < stage->group_count; i++) {
        objects += stage->groups[i].bumper_count + stage->groups[i].jamabar_count + stage->groups[i].button_count;
        goals += stage->groups[i].goal_count;
    }
    if (!err && objects) err = stage_load_models(iso, stage);
    if (!err && goals) err = stage_load_goal_models(iso, stage);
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
        free(g->goals);
        free(g->bumpers);
        free(g->jamabars);
        free(g->bananas);
        free(g->cones);
        free(g->spheres);
        free(g->cylinders);
        free(g->fallout_volumes);
        free(g->buttons);
        free(g->wormholes);
    }
    free(stage->groups);
    stage->groups = NULL;
    stage->group_count = 0;
}
