#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "game.h"
#include "stage.h"

#define SMB1_STAGE_BACKGROUNDS 0x801B991C
#define SMB1_BG_FILE_NAMES 0x801B97C0
#define SMB1_BG_COUNT 28
#define SMB1_COMMON_BUMPER 0x51
#define SMB1_COMMON_JAMABAR 0x53
#define SMB1_COMMON_GOAL_BAG 0x20
#define SMB1_NL_GOAL 4
#define SMB1_NL_GOAL_TAPE 14
#define SMB2_COMMON_GOAL 0x29
#define SMB2_COMMON_GOAL_BAG 0x3E
#define SMB2_NL_GOAL_TAPE 3

typedef struct {
    uint8_t *data;
    size_t size;
} Gma;

static void gma_load(Iso *iso, const char *path, int compressed, Gma *gma)
{
    gma->data = NULL;
    gma->size = 0;
    uint8_t *raw;
    size_t raw_size;
    if (iso_read_file(iso, path, &raw, &raw_size)) return;
    if (!compressed) {
        gma->data = raw;
        gma->size = raw_size;
        return;
    }
    if (lz_decompress(raw, raw_size, &gma->data, &gma->size)) gma->data = NULL;
    free(raw);
}

static int gma_model(const Gma *gma, int index, ModelBound *bound)
{
    const uint8_t *d = gma->data;
    size_t n = gma->size;
    if (!d || n < 8) return 0;
    uint32_t count = be32(d), base = be32(d + 4);
    if (index < 0 || (uint32_t)index >= count || 8 + 8 * (size_t)count > n) return 0;
    uint32_t offset = be32(d + 8 + 8 * (size_t)index);
    if (offset == 0xFFFFFFFFu || (size_t)base + offset + 24 > n) return 0;
    const uint8_t *m = d + base + offset;
    bound->center = (Vec){bef32(m + 8), bef32(m + 12), bef32(m + 16)};
    bound->radius = bef32(m + 20);
    return 1;
}

static int gma_find(const Gma *gma, const char *name, int last, ModelBound *bound)
{
    const uint8_t *d = gma->data;
    size_t n = gma->size;
    if (!d || n < 8) return 0;
    uint32_t count = be32(d);
    size_t names = 8 + 8 * (size_t)count;
    if (names > n) return 0;
    int found = 0;
    for (uint32_t i = 0; i < count; i++) {
        size_t at = names + be32(d + 12 + 8 * (size_t)i);
        if (at + 4 >= n || !memchr(d + at + 4, 0, n - at - 4) || strcmp((const char *)d + at + 4, name) != 0)
            continue;
        if (!gma_model(gma, (int)i, bound)) continue;
        found = 1;
        if (!last) break;
    }
    return found;
}

static int nl_model(const Gma *nl, int index, ModelBound *bound)
{
    const uint8_t *d = nl->data;
    size_t n = nl->size;
    if (!d || 8 + 4 * (size_t)index > n) return 0;
    uint32_t offset = be32(d + 4 + 4 * (size_t)index);
    if ((size_t)offset + 24 > n) return 0;
    const uint8_t *m = d + offset;
    bound->center = (Vec){bef32(m + 8), bef32(m + 12), bef32(m + 16)};
    bound->radius = bef32(m + 20);
    return 1;
}

static const char *background_name(Iso *iso, int stage_id, char *name, size_t name_size)
{
    name[0] = '\0';
    if (strcmp(iso->game_id, "GMBE8P") != 0) return "stage objects need the NTSC-U Super Monkey Ball disc";
    uint8_t *dol;
    size_t size;
    const char *err = iso_read_dol(iso, &dol, &size);
    if (err) return err;
    const uint8_t *bg = dol_address(dol, size, SMB1_STAGE_BACKGROUNDS + (uint32_t)stage_id, 1);
    int id = bg ? bg[0] : 0;
    if (id > SMB1_BG_COUNT - 1) id = SMB1_BG_COUNT - 1;
    const uint8_t *entry = dol_address(dol, size, SMB1_BG_FILE_NAMES + 4 * (uint32_t)id, 4);
    uint32_t at = entry ? be32(entry) : 0;
    const uint8_t *s = at ? dol_address(dol, size, at, 1) : NULL;
    if (s) {
        size_t i = 0;
        for (; i + 1 < name_size && dol_address(dol, size, at + (uint32_t)i, 1) && s[i]; i++) name[i] = (char)s[i];
        name[i] = '\0';
    }
    free(dol);
    return NULL;
}

const char *stage_load_goal_models(Iso *iso, Stage *stage)
{
    Gma nl, common;
    if (iso_game(iso) == GAME_SMB2) {
        gma_load(iso, "/init/common_p.lz", 1, &nl);
        gma_load(iso, "/init/common.gma", 0, &common);
        int ok = gma_model(&common, SMB2_COMMON_GOAL, &stage->goal_model) &&
                 nl_model(&nl, SMB2_NL_GOAL_TAPE, &stage->goal_tape_model) &&
                 gma_model(&common, SMB2_COMMON_GOAL_BAG, &stage->goal_bag_model);
        free(nl.data);
        free(common.data);
        return ok ? NULL : "goal models not found on disc";
    }
    gma_load(iso, "/test/init/common_p.lz", 1, &nl);
    gma_load(iso, "/test/init/common.gma.lz", 1, &common);
    int ok = nl_model(&nl, SMB1_NL_GOAL, &stage->goal_model) && nl_model(&nl, SMB1_NL_GOAL_TAPE, &stage->goal_tape_model) &&
             gma_model(&common, SMB1_COMMON_GOAL_BAG, &stage->goal_bag_model);
    free(nl.data);
    free(common.data);
    return ok ? NULL : "goal models not found on disc";
}

const char *stage_load_models(Iso *iso, Stage *stage)
{
    char bg[32];
    const char *err = background_name(iso, stage->stage_id, bg, sizeof bg);
    if (err) return err;
    char path[64];
    Gma gmas[2];
    snprintf(path, sizeof path, "/test/st%03d/st%03d.gma", stage->stage_id, stage->stage_id);
    gma_load(iso, path, 0, &gmas[0]);
    gmas[1].data = NULL;
    gmas[1].size = 0;
    if (bg[0]) {
        snprintf(path, sizeof path, "/test/bg/%s.gma", bg);
        gma_load(iso, path, 0, &gmas[1]);
    }
    Gma common;
    gma_load(iso, "/test/init/common.gma.lz", 1, &common);

    int bumper = 0;
    for (int level = 1; level <= 4 && !bumper; level++) {
        char name[16];
        snprintf(name, sizeof name, "BUMPER_L%d", level);
        for (int g = 0; g < 2 && !bumper; g++) bumper = gma_find(&gmas[g], name, 1, &stage->bumper_model);
    }
    if (!bumper) bumper = gma_model(&common, SMB1_COMMON_BUMPER, &stage->bumper_model);
    int jamabar = 0;
    for (int g = 0; g < 2 && !jamabar; g++) jamabar = gma_find(&gmas[g], "JAMABAR", 0, &stage->jamabar_model);
    if (!jamabar) jamabar = gma_model(&common, SMB1_COMMON_JAMABAR, &stage->jamabar_model);

    free(gmas[0].data);
    free(gmas[1].data);
    free(common.data);
    if (!bumper || !jamabar) return "bumper or jamabar model not found on disc";
    return NULL;
}
