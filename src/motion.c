#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "motion.h"

#define MTA_CLIP_COUNT 0x00
#define MTA_NAMES 0x04
#define MTA_CLIPS 0x08
#define MTA_CLIP_SIZE 4

#define MAL_RECORD_COUNT 0x04
#define MAL_MOTION_COUNT 0x06
#define MAL_RECORDS 0x08
#define MAL_NAMES 0x1C
#define MAL_MOTIONS 0x24
#define MAL_HEADER_SIZE 0x28
#define MAL_MOTION_SIZE 8
#define MAL_MOTION_FIRST 0x00
#define MAL_MOTION_VARIANTS 0x02
#define MAL_RECORD_SIZE 0x24
#define MAL_RECORD_BLEND 0x04
#define MAL_RECORD_SPEED 0x10
#define MAL_RECORD_NAME 0x1C

static int clip_frames(const uint8_t *data, size_t size, const char *label, uint16_t *frames)
{
    if (size < MTA_CLIPS) return 0;
    uint32_t count = be32(data + MTA_CLIP_COUNT), names = be32(data + MTA_NAMES);
    if (count > (size - MTA_CLIPS) / MTA_CLIP_SIZE || names >= size) return 0;
    size_t at = names;
    for (uint32_t i = 0; i < count; i++) {
        if (at >= size) return 0;
        const uint8_t *end = memchr(data + at, 0, size - at);
        if (!end) return 0;
        if (strcmp((const char *)data + at, label) == 0) {
            uint32_t offset = be32(data + MTA_CLIPS + MTA_CLIP_SIZE * i);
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
    if (ml < MAL_HEADER_SIZE || mal[MAL_MOTION_COUNT] < MOTION_COUNT) return "character motion header is truncated";
    uint32_t records = be32(mal + MAL_RECORDS), names = be32(mal + MAL_NAMES), motions = be32(mal + MAL_MOTIONS);
    uint16_t record_count = be16(mal + MAL_RECORD_COUNT);
    if (records > ml || record_count > (ml - records) / MAL_RECORD_SIZE || names >= ml ||
        motions > ml || MOTION_COUNT > (ml - motions) / MAL_MOTION_SIZE)
        return "character motion tables are truncated";
    for (int m = 0; m < MOTION_COUNT; m++) {
        const uint8_t *motion = mal + motions + m * MAL_MOTION_SIZE;
        uint16_t first = be16(motion + MAL_MOTION_FIRST), count = be16(motion + MAL_MOTION_VARIANTS);
        if (count == 0 || count > MOTION_VARIANTS || first > record_count || count > record_count - first)
            return "character motion has invalid variants";
        for (int v = 0; v < count; v++) {
            const uint8_t *record = mal + records + (size_t)(first + v) * MAL_RECORD_SIZE;
            out->blend_frames[m][v] = be16(record + MAL_RECORD_BLEND);
            out->speed_thresholds[m][v] = bef32(record + MAL_RECORD_SPEED);
            int clip = m == 0 && v == 0 ? 0 : m == 3 && v < 3 ? v + 1 : -1;
            if (clip >= 0) {
                uint32_t offset = be32(record + MAL_RECORD_NAME);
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
