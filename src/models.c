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
#define SMB2_COMMON_BUTTON 0x5C
#define SMB2_COMMON_BUMPER 100
#define SMB2_COMMON_JAMABAR 0x66
#define SMB2_REL_DATA_SECTION 5
#define SMB2_REL_STAGE_THEMES 0x30DE8
#define SMB2_REL_THEME_BG_NAMES 0x30BE4
#define SMB2_STAGE_COUNT 428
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

static int gma_find_suffix(const Gma *gma, const char *suffix, ModelBound *bound)
{
    const uint8_t *d = gma->data;
    size_t n = gma->size;
    if (!d || n < 8) return 0;
    uint32_t count = be32(d);
    size_t names = 8 + 8 * (size_t)count, len = strlen(suffix);
    if (names > n) return 0;
    for (uint32_t i = 0; i < count; i++) {
        size_t at = names + be32(d + 12 + 8 * (size_t)i);
        if (at >= n || !memchr(d + at, 0, n - at)) continue;
        const char *name = (const char *)d + at;
        size_t name_len = strlen(name);
        if (name_len < len || strcmp(name + name_len - len, suffix) != 0) continue;
        if (gma_model(gma, (int)i, bound)) return 1;
    }
    return 0;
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

static const char *background_name_smb2(Iso *iso, int stage_id, char *name, size_t name_size)
{
    name[0] = '\0';
    uint8_t *rel;
    size_t size;
    const char *err = iso_read_file(iso, "/mkb2.main_loop.rel", &rel, &size);
    if (err) return err;
    err = "main_loop.rel has an unexpected layout";
    if (size < 0x30 || stage_id < 0 || stage_id >= SMB2_STAGE_COUNT) goto done;
    uint32_t module = be32(rel), sections = be32(rel + 0x10), imports = be32(rel + 0x28), import_size = be32(rel + 0x2C);
    if ((size_t)sections + 8 * (SMB2_REL_DATA_SECTION + 1) > size || (size_t)imports + import_size > size) goto done;
    uint32_t data = be32(rel + sections + 8 * SMB2_REL_DATA_SECTION) & ~1u;
    if ((size_t)data + SMB2_REL_STAGE_THEMES + SMB2_STAGE_COUNT > size) goto done;
    uint32_t target = SMB2_REL_THEME_BG_NAMES + 4 * rel[data + SMB2_REL_STAGE_THEMES + stage_id];
    for (uint32_t k = 0; k + 8 <= import_size; k += 8) {
        if (be32(rel + imports + k) != module) continue;
        uint32_t at = be32(rel + imports + k + 4), offset = 0;
        int section = 0;
        for (; (size_t)at + 8 <= size; at += 8) {
            const uint8_t *r = rel + at;
            if (r[2] == 203) break;
            if (r[2] == 202) {
                section = r[3];
                offset = 0;
                continue;
            }
            offset += be16(r);
            if (section != SMB2_REL_DATA_SECTION || offset != target || r[2] != 1) continue;
            if ((size_t)sections + 8 * (size_t)r[3] + 8 > size) goto done;
            size_t s = (size_t)(be32(rel + sections + 8 * (size_t)r[3]) & ~1u) + be32(r + 4);
            if (s >= size || !memchr(rel + s, 0, size - s) || strlen((const char *)rel + s) >= name_size) goto done;
            strcpy(name, (const char *)rel + s);
            err = NULL;
            goto done;
        }
    }
    err = NULL;
done:
    free(rel);
    return err;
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
    int smb2 = iso_game(iso) == GAME_SMB2;
    char bg[32];
    const char *err = smb2 ? background_name_smb2(iso, stage->stage_id, bg, sizeof bg)
                           : background_name(iso, stage->stage_id, bg, sizeof bg);
    if (err) return err;
    char path[64];
    Gma gmas[2];
    snprintf(path, sizeof path, smb2 ? "/stage/st%03d.gma" : "/test/st%03d/st%03d.gma", stage->stage_id, stage->stage_id);
    gma_load(iso, path, 0, &gmas[0]);
    gmas[1].data = NULL;
    gmas[1].size = 0;
    if (bg[0]) {
        snprintf(path, sizeof path, smb2 ? "/bg/%s.gma" : "/test/bg/%s.gma", bg);
        gma_load(iso, path, 0, &gmas[1]);
    }
    Gma common;
    if (smb2) gma_load(iso, "/init/common.gma", 0, &common);
    else gma_load(iso, "/test/init/common.gma.lz", 1, &common);

    int bumper = 0;
    for (int level = 1; level <= 4 && !bumper; level++) {
        char name[16];
        snprintf(name, sizeof name, "BUMPER_L%d", level);
        for (int g = 0; g < 2 && !bumper; g++) bumper = gma_find(&gmas[g], name, 1, &stage->bumper_model);
    }
    if (!bumper) bumper = gma_model(&common, smb2 ? SMB2_COMMON_BUMPER : SMB1_COMMON_BUMPER, &stage->bumper_model);
    int jamabar = 0;
    for (int g = 0; g < 2 && !jamabar; g++) jamabar = gma_find(&gmas[g], "JAMABAR", 0, &stage->jamabar_model);
    if (!jamabar) jamabar = gma_model(&common, smb2 ? SMB2_COMMON_JAMABAR : SMB1_COMMON_JAMABAR, &stage->jamabar_model);
    static const char *const button_names[5] = {"BUTTON_P", "BUTTON_S", "BUTTON_R", "BUTTON_FF", "BUTTON_FR"};
    int buttons = 1;
    for (int i = 0; smb2 && i < 5; i++) {
        int found = 0;
        for (int g = 0; g < 2 && !found; g++) found = gma_find_suffix(&gmas[g], button_names[i], &stage->button_models[i]);
        if (!found) found = gma_model(&common, SMB2_COMMON_BUTTON, &stage->button_models[i]);
        if (!found) buttons = 0;
    }

    free(gmas[0].data);
    free(gmas[1].data);
    free(common.data);
    if (!bumper || !jamabar || !buttons) return "stage object models not found on disc";
    return NULL;
}
