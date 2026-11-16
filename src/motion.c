#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "motion.h"

static int clip_frames(const uint8_t *data, size_t size, const char *label, uint16_t *frames)
{
    if (size < 8) return 0;
    uint32_t count = be32(data), names = be32(data + 4);
    if (count > (size - 8) / 4 || names >= size) return 0;
    size_t at = names;
    for (uint32_t i = 0; i < count; i++) {
        if (at >= size) return 0;
        const uint8_t *end = memchr(data + at, 0, size - at);
        if (!end) return 0;
        if (strcmp((const char *)data + at, label) == 0) {
            uint32_t offset = be32(data + 8 + 4 * i);
            if (offset > size - 2) return 0;
            *frames = be16(data + offset);
            return *frames >= 2;
        }
        at = (size_t)(end - data) + 1;
    }
    return 0;
}

static const char *parse_motion(const uint8_t *mal, size_t ml, const uint8_t *mta, size_t tl, MotionData *out)
{
    if (ml < 0x28 || mal[6] < MOTION_COUNT) return "character motion header is truncated";
    uint32_t records = be32(mal + 8), names = be32(mal + 0x1c), motions = be32(mal + 0x24);
    uint16_t record_count = be16(mal + 4);
    if (records > ml || record_count > (ml - records) / 0x24 || names >= ml ||
        motions > ml || MOTION_COUNT > (ml - motions) / 8)
        return "character motion tables are truncated";
    for (int m = 0; m < MOTION_COUNT; m++) {
        uint16_t first = be16(mal + motions + m * 8), count = be16(mal + motions + m * 8 + 2);
        if (count == 0 || count > MOTION_VARIANTS || first > record_count || count > record_count - first)
            return "character motion has invalid variants";
        for (int v = 0; v < count; v++) {
            size_t r = records + (size_t)(first + v) * 0x24;
            out->blend_frames[m][v] = be16(mal + r + 4);
            out->speed_thresholds[m][v] = bef32(mal + r + 0x10);
            int clip = m == 0 && v == 0 ? 0 : m == 3 && v < 3 ? v + 1 : -1;
            if (clip >= 0) {
                uint32_t offset = be32(mal + r + 0x1c);
                if (offset >= ml - names || !memchr(mal + names + offset, 0, ml - names - offset) ||
                    !clip_frames(mta, tl, (const char *)mal + names + offset, &out->clip_frames[clip]))
                    return "character motion clip is missing or truncated";
            }
        }
        if ((m == 2 || m == 4) && count < 12) return "character motion has too few rolling variants";
        if (m == 3 && count < 3) return "character motion has too few landing variants";
    }
    out->loaded = 1;
    return NULL;
}

const char *motion_load(Iso *iso, int character, MotionData *motion)
{
    static const char *names[] = {"aiai", "meemee", "baby", "gongon"};
    memset(motion, 0, sizeof *motion);
    if (character < 0 || character >= 4) return "unknown replay character";
    char path[64];
    uint8_t *mal = NULL, *mta = NULL;
    size_t ml = 0, tl = 0;
    snprintf(path, sizeof path, "/ape/%s_common.mal", names[character]);
    const char *err = iso_read_file(iso, path, &mal, &ml);
    snprintf(path, sizeof path, "/ape/%s_main.mta", names[character]);
    if (!err) err = iso_read_file(iso, path, &mta, &tl);
    if (!err) err = parse_motion(mal, ml, mta, tl, motion);
    free(mal);
    free(mta);
    if (err) memset(motion, 0, sizeof *motion);
    return err;
}
