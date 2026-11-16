#include "replay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bytes.h"

#define PLANES 24

#define SMB1_RLE_OFFSET 0x2050
#define SMB1_HEADER_SIZE 0x44
#define SMB1_DECODED_SIZE (SMB1_HEADER_SIZE + PLANES * REPLAY_MAX_FRAMES)

#define SMB2_SAVE_TIME_OFFSET 0x2070
#define SMB2_RLE_OFFSET 0x2078
#define SMB2_HEADER_SIZE 0xB8
#define SMB2_DECODED_SIZE (SMB2_HEADER_SIZE + 256 * REPLAY_MAX_FRAMES)

static uint16_t crc16(const uint8_t *p, size_t n)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < n; i++) {
        crc ^= (uint16_t)(p[i] << 8);
        for (int k = 0; k < 8; k++) crc = (crc & 0x8000) ? (uint16_t)(crc << 1 ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return (uint16_t)~crc;
}

static size_t rle_decode(const uint8_t *src, size_t src_len, size_t p, int stored, size_t size, uint8_t *dst,
                         size_t *decoded)
{
    size_t n = 0;
    if (stored) {
        size_t have = p < src_len ? src_len - p : 0;
        if (have > size) have = size;
        memcpy(dst, src + p, have);
        n = have;
        p += have;
    } else {
        while (n < size && p < src_len) {
            uint8_t c = src[p++];
            size_t k = c & 0x7F;
            if (k > size - n) k = size - n;
            if (c & 0x80) {
                if (p >= src_len) break;
                memset(dst + n, src[p++], k);
            } else {
                if (k > src_len - p) k = src_len - p;
                memcpy(dst + n, src + p, k);
                p += k;
            }
            n += k;
        }
    }
    *decoded = n;
    return p;
}

static int crc_matches(const uint8_t *data, size_t len, size_t end)
{
    uint16_t crc = be16(data);
    if (crc16(data + 2, len - 2) == crc) return 1;
    return end <= len && crc16(data + 2, end - 2) == crc;
}

static void make_label(Replay *r)
{
    if (r->game == 2 && (r->flags & REPLAY_STORY)) {
        snprintf(r->label, sizeof r->label, "W%d-%d", r->difficulty + 1, r->floor + 1);
        return;
    }
    if (r->game == 2 && (r->flags & REPLAY_MASTER_EXTRA)) {
        snprintf(r->label, sizeof r->label, "MX%02d", r->floor);
        return;
    }
    const char *d = r->difficulty == 0 ? "B" : r->difficulty == 1 ? "A" : r->difficulty == 2 ? "E" : "?";
    if (r->flags & REPLAY_MASTER) d = "M";
    else if (r->flags & REPLAY_EXTRA) d = r->difficulty == 0 ? "BX" : r->difficulty == 1 ? "AX" : r->difficulty == 2 ? "EX" : "?X";
    snprintf(r->label, sizeof r->label, "%s%02d", d, r->floor);
}

static void read_frames(Replay *r, const uint8_t *planes, size_t stride)
{
    for (int f = 0; f < r->frame_count; f++) {
        const uint8_t *p[PLANES];
        for (int i = 0; i < PLANES; i++) p[i] = planes + i * stride + f;
        ReplayFrame *fr = &r->frames[f];
        for (int k = 0; k < 3; k++) {
            fr->dpos[k] = (int16_t)(*p[2 * k] | *p[2 * k + 1] << 8);
            fr->rot[k] = (int16_t)(*p[6 + 2 * k] | *p[7 + 2 * k] << 8);
            fr->normal[k] = (int8_t)*p[12 + k];
        }
        fr->unk130 = (int8_t)*p[15];
        fr->ball_flags = (uint32_t)*p[16] | (uint32_t)*p[17] << 8 | (uint32_t)*p[18] << 16 | (uint32_t)*p[19] << 24;
        fr->tilt_x = (int16_t)(*p[20] | *p[21] << 8);
        fr->tilt_z = (int16_t)(*p[22] | *p[23] << 8);
        fr->tilt_z_mask = 0xFFFF;
    }
}

static const char *alloc_frames(Replay *r, int n)
{
    if (n < 0) n = 0;
    if (n > REPLAY_MAX_FRAMES) return "replay has too many frames";
    r->frame_count = n;
    r->frames = calloc(n ? (size_t)n : 1, sizeof *r->frames);
    return r->frames ? NULL : "out of memory";
}

static const char *parse_smb1(const CardFile *file, Replay *r, uint8_t *raw)
{
    const uint8_t *data = file->data;
    size_t len = file->size;
    if (len < SMB1_RLE_OFFSET + 8) return "replay file too small";
    const uint8_t *rle = data + SMB1_RLE_OFFSET;
    if (be16(rle) != 0) return "bad replay compression header";
    size_t size = be32(rle + 4);
    if (size > SMB1_DECODED_SIZE) return "replay data too large";
    size_t decoded;
    size_t end = SMB1_RLE_OFFSET + rle_decode(rle, len - SMB1_RLE_OFFSET, 8, be16(rle + 2) & 1, size, raw, &decoded);

    r->flags = be16(raw);
    r->stage_id = raw[2];
    r->difficulty = raw[3];
    r->floor = raw[4];
    r->character = raw[5];
    memcpy(r->player, raw + 6, 4);
    r->timer_start = (int16_t)be16(raw + 0x18);
    r->timer_end = (int16_t)be16(raw + 0x1C);
    r->goal_entered = (int16_t)be16(raw + 0x1E);
    r->stage_timer = (int16_t)be16(raw + 0x22);
    for (int k = 0; k < 3; k++) r->start[k] = bef32(raw + 0x38 + 4 * k);
    r->save_time = be32(data + 0xC);
    r->crc_ok = crc_matches(data, len, end);

    const char *err = alloc_frames(r, (int16_t)be16(raw + 0x1A));
    if (err) return err;
    read_frames(r, raw + SMB1_HEADER_SIZE, REPLAY_MAX_FRAMES);
    return NULL;
}

static const char *parse_smb2(const CardFile *file, Replay *r, uint8_t *raw)
{
    const uint8_t *data = file->data;
    size_t len = file->size;
    if (len < SMB2_RLE_OFFSET + 8) return "replay file too small";
    const uint8_t *rle = data + SMB2_RLE_OFFSET;
    size_t size = be32(rle);
    if (size > SMB2_DECODED_SIZE) return "replay data too large";
    size_t decoded;
    size_t end = SMB2_RLE_OFFSET + rle_decode(rle, len - SMB2_RLE_OFFSET, 4, 0, size, raw, &decoded);

    r->flags = be16(raw);
    r->stage_id = be16(raw + 2);
    r->difficulty = raw[4];
    r->floor = raw[5];
    r->character = raw[6];
    r->timer_start = (int16_t)be16(raw + 0x18);
    r->timer_end = (int16_t)be16(raw + 0x1C);
    r->goal_entered = (int16_t)be16(raw + 0x1E);
    r->stage_timer = (int16_t)be32(raw + 0xA8);
    for (int k = 0; k < 3; k++) r->start[k] = bef32(raw + 0x3C + 4 * k);
    r->save_time = be32(data + SMB2_SAVE_TIME_OFFSET);
    r->crc_ok = crc_matches(data, len, end);
    r->truncated_bytes = (int)(size - decoded);

    const char *err = alloc_frames(r, (int16_t)be16(raw + 0x1A));
    if (err) return err;
    size_t n = (size_t)r->frame_count;
    if (decoded < SMB2_HEADER_SIZE + (PLANES - 1) * n) return "replay data is truncated";
    read_frames(r, raw + SMB2_HEADER_SIZE, n);
    for (size_t f = 0; f < n; f++)
        if (SMB2_HEADER_SIZE + (PLANES - 1) * n + f >= decoded) r->frames[f].tilt_z_mask = 0x00FF;
    return NULL;
}

int replay_game(const CardFile *file)
{
    if (memcmp(file->game, "GMB", 3) == 0 && memcmp(file->name, "smkb", 4) == 0) return 1;
    if (memcmp(file->game, "GM2", 3) == 0 && memcmp(file->name, "rep0", 4) == 0) return 2;
    return 0;
}

const char *replay_parse(const CardFile *file, Replay *replay)
{
    memset(replay, 0, sizeof *replay);
    replay->game = replay_game(file);
    if (!replay->game) return "not a replay";
    snprintf(replay->name, sizeof replay->name, "%s", file->name);

    size_t cap = replay->game == 1 ? SMB1_DECODED_SIZE : SMB2_DECODED_SIZE;
    uint8_t *raw = calloc(cap, 1);
    if (!raw) return "out of memory";
    const char *err = replay->game == 1 ? parse_smb1(file, replay, raw) : parse_smb2(file, replay, raw);
    free(raw);
    if (err) {
        replay_free(replay);
        return err;
    }
    make_label(replay);
    return NULL;
}

void replay_free(Replay *replay)
{
    free(replay->frames);
    replay->frames = NULL;
    replay->frame_count = 0;
}

static int course_rank(const Replay *r)
{
    if (r->game == 2 && (r->flags & REPLAY_STORY)) return 100 + r->difficulty;
    if (r->game == 2 && (r->flags & REPLAY_MASTER_EXTRA)) return 7;
    if (r->flags & REPLAY_MASTER) return 6;
    if (r->difficulty > 2) return 50;
    return r->difficulty * 2 + ((r->flags & REPLAY_EXTRA) ? 1 : 0);
}

int replay_compare(const Replay *a, const Replay *b)
{
    if (a->game != b->game) return a->game < b->game ? -1 : 1;
    int ra = course_rank(a), rb = course_rank(b);
    if (ra != rb) return ra < rb ? -1 : 1;
    if (a->floor != b->floor) return a->floor < b->floor ? -1 : 1;
    if (a->save_time != b->save_time) return a->save_time < b->save_time ? -1 : 1;
    return strcmp(a->name, b->name);
}

const char *replay_outcome(const Replay *replay)
{
    if (replay->flags & REPLAY_GOAL) return "goal";
    if (replay->flags & REPLAY_FALLOUT) return "fallout";
    if (replay->flags & REPLAY_TIMEOVER) return "timeover";
    return "?";
}
