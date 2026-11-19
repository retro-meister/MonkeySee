#include "replay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "bytes.h"

#define SAVE_CRC 0x0
#define GAMECUBE_EPOCH 946684800

#define HEADER_FLAGS 0x00
#define HEADER_STAGE_SCORE 0x10
#define HEADER_TIMER_START 0x18
#define HEADER_FRAME_COUNT 0x1A
#define HEADER_TIMER_END 0x1C
#define HEADER_GOAL_ENTERED 0x1E

#define SMB1_SAVE_TIME 0x0C
#define SMB1_RLE 0x2050
#define SMB1_RLE_FLAGS 0x2
#define SMB1_RLE_SIZE 0x4
#define SMB1_RLE_RUNS 0x8
#define SMB1_RLE_STORED 0x1
#define SMB1_STAGE_ID 0x02
#define SMB1_DIFFICULTY 0x03
#define SMB1_FLOOR 0x04
#define SMB1_CHARACTER 0x05
#define SMB1_PLAYER 0x06
#define SMB1_STAGE_TIMER 0x22
#define SMB1_START_POS 0x38
#define SMB1_HEADER_SIZE 0x44

#define SMB2_SAVE_TIME 0x2070
#define SMB2_RLE 0x2078
#define SMB2_RLE_SIZE 0x0
#define SMB2_RLE_RUNS 0x4
#define SMB2_STAGE_ID 0x02
#define SMB2_DIFFICULTY 0x04
#define SMB2_FLOOR 0x05
#define SMB2_CHARACTER 0x06
#define SMB2_START_POS 0x3C
#define SMB2_STAGE_TIMER 0xA8
#define SMB2_HEADER_SIZE 0xB8
#define SMB2_MAX_BYTES_PER_FRAME 256

#define PLANE_DPOS 0
#define PLANE_ROT 6
#define PLANE_CONTACT_NORMAL 12
#define PLANE_HARDEST_SPEED 15
#define PLANE_BALL_FLAGS 16
#define PLANE_TILT_X 20
#define PLANE_TILT_Z 22
#define PLANE_COUNT 24

#define SMB1_DECODED_SIZE (SMB1_HEADER_SIZE + PLANE_COUNT * REPLAY_MAX_FRAMES)
#define SMB2_DECODED_SIZE (SMB2_HEADER_SIZE + SMB2_MAX_BYTES_PER_FRAME * REPLAY_MAX_FRAMES)

enum {
    RANK_BEGINNER,
    RANK_BEGINNER_EXTRA,
    RANK_ADVANCED,
    RANK_ADVANCED_EXTRA,
    RANK_EXPERT,
    RANK_EXPERT_EXTRA,
    RANK_MASTER,
    RANK_MASTER_EXTRA,
    RANK_UNKNOWN,
    RANK_STORY,
};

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
            uint8_t control = src[p++];
            int repeat = control & 0x80;
            size_t count = control & 0x7F;
            if (count > size - n) count = size - n;
            if (repeat) {
                if (p >= src_len) break;
                memset(dst + n, src[p++], count);
            } else {
                if (count > src_len - p) count = src_len - p;
                memcpy(dst + n, src + p, count);
                p += count;
            }
            n += count;
        }
    }
    *decoded = n;
    return p;
}

static int crc_matches(const uint8_t *data, size_t len, size_t end)
{
    uint16_t crc = be16(data + SAVE_CRC);
    if (crc16(data + 2, len - 2) == crc) return 1;
    return end <= len && crc16(data + 2, end - 2) == crc;
}

static void make_label(Replay *r)
{
    static const char *courses[] = {"B", "A", "E"};
    static const char *extra_courses[] = {"BX", "AX", "EX"};
    if (r->game == GAME_SMB2 && (r->flags & REPLAY_STORY)) {
        snprintf(r->label, sizeof r->label, "W%d-%d", r->difficulty + 1, r->floor + 1);
        return;
    }
    const char *course = "?";
    if (r->game == GAME_SMB2 && (r->flags & REPLAY_MASTER_EXTRA)) course = "MX";
    else if (r->flags & REPLAY_MASTER) course = "M";
    else if (r->difficulty < 3) course = (r->flags & REPLAY_EXTRA) ? extra_courses[r->difficulty] : courses[r->difficulty];
    else if (r->flags & REPLAY_EXTRA) course = "?X";
    snprintf(r->label, sizeof r->label, "%s%02d", course, r->floor);
}

static uint8_t plane_u8(const uint8_t *planes, size_t stride, int plane, int frame)
{
    return planes[plane * stride + (size_t)frame];
}

static int16_t plane_s16(const uint8_t *planes, size_t stride, int plane, int frame)
{
    return (int16_t)(plane_u8(planes, stride, plane, frame) | plane_u8(planes, stride, plane + 1, frame) << 8);
}

static uint32_t plane_u32(const uint8_t *planes, size_t stride, int plane, int frame)
{
    return (uint32_t)(uint16_t)plane_s16(planes, stride, plane, frame) |
           (uint32_t)(uint16_t)plane_s16(planes, stride, plane + 2, frame) << 16;
}

static void read_frames(Replay *r, const uint8_t *planes, size_t stride)
{
    for (int f = 0; f < r->frame_count; f++) {
        ReplayFrame *frame = &r->frames[f];
        for (int k = 0; k < 3; k++) {
            frame->dpos[k] = plane_s16(planes, stride, PLANE_DPOS + 2 * k, f);
            frame->rot[k] = plane_s16(planes, stride, PLANE_ROT + 2 * k, f);
            frame->contact_normal[k] = (int8_t)plane_u8(planes, stride, PLANE_CONTACT_NORMAL + k, f);
        }
        frame->hardest_speed = (int8_t)plane_u8(planes, stride, PLANE_HARDEST_SPEED, f);
        frame->ball_flags = plane_u32(planes, stride, PLANE_BALL_FLAGS, f);
        frame->tilt_x = plane_s16(planes, stride, PLANE_TILT_X, f);
        frame->tilt_z = plane_s16(planes, stride, PLANE_TILT_Z, f);
        frame->tilt_z_mask = 0xFFFF;
    }
}

static const char *alloc_frames(Replay *r, int16_t count)
{
    if (count < 0) return "replay has an invalid frame count";
    if (count > REPLAY_MAX_FRAMES) return "replay has too many frames";
    r->frame_count = count;
    r->frames = calloc(count ? (size_t)count : 1, sizeof *r->frames);
    return r->frames ? NULL : "out of memory";
}

static void read_common_header(Replay *r, const uint8_t *header)
{
    r->flags = be16(header + HEADER_FLAGS);
    r->stage_score = (int32_t)be32(header + HEADER_STAGE_SCORE);
    r->timer_start = (int16_t)be16(header + HEADER_TIMER_START);
    r->timer_end = (int16_t)be16(header + HEADER_TIMER_END);
    r->goal_entered = (int16_t)be16(header + HEADER_GOAL_ENTERED);
}

static const char *parse_smb1(const CardFile *file, Replay *r, uint8_t *decoded_data)
{
    const uint8_t *data = file->data;
    size_t len = file->size;
    if (len < SMB1_RLE + SMB1_RLE_RUNS) return "replay file too small";
    const uint8_t *rle = data + SMB1_RLE;
    if (be16(rle) != 0) return "bad replay compression header";
    size_t size = be32(rle + SMB1_RLE_SIZE);
    if (size > SMB1_DECODED_SIZE) return "replay data too large";
    int stored = be16(rle + SMB1_RLE_FLAGS) & SMB1_RLE_STORED;
    size_t decoded;
    size_t end = SMB1_RLE + rle_decode(rle, len - SMB1_RLE, SMB1_RLE_RUNS, stored, size, decoded_data, &decoded);
    if (decoded < SMB1_HEADER_SIZE) return "replay header is truncated";

    const uint8_t *header = decoded_data;
    read_common_header(r, header);
    r->stage_id = header[SMB1_STAGE_ID];
    r->difficulty = header[SMB1_DIFFICULTY];
    r->floor = header[SMB1_FLOOR];
    r->character = header[SMB1_CHARACTER];
    memcpy(r->player, header + SMB1_PLAYER, 4);
    r->stage_timer = (int16_t)be16(header + SMB1_STAGE_TIMER);
    for (int k = 0; k < 3; k++) r->start[k] = bef32(header + SMB1_START_POS + 4 * k);
    r->save_time = be32(data + SMB1_SAVE_TIME);
    r->crc_ok = crc_matches(data, len, end);

    const char *err = alloc_frames(r, (int16_t)be16(header + HEADER_FRAME_COUNT));
    if (err) return err;
    size_t required = SMB1_HEADER_SIZE;
    if (r->frame_count > 0) required += (PLANE_COUNT - 1) * REPLAY_MAX_FRAMES + (size_t)r->frame_count;
    if (decoded < required) return "replay data is truncated";
    read_frames(r, decoded_data + SMB1_HEADER_SIZE, REPLAY_MAX_FRAMES);
    return NULL;
}

static const char *parse_smb2(const CardFile *file, Replay *r, uint8_t *decoded_data)
{
    const uint8_t *data = file->data;
    size_t len = file->size;
    if (len < SMB2_RLE + SMB2_RLE_RUNS) return "replay file too small";
    const uint8_t *rle = data + SMB2_RLE;
    size_t size = be32(rle + SMB2_RLE_SIZE);
    if (size > SMB2_DECODED_SIZE) return "replay data too large";
    size_t decoded;
    size_t end = SMB2_RLE + rle_decode(rle, len - SMB2_RLE, SMB2_RLE_RUNS, 0, size, decoded_data, &decoded);
    if (decoded < SMB2_HEADER_SIZE) return "replay header is truncated";

    const uint8_t *header = decoded_data;
    read_common_header(r, header);
    r->stage_id = be16(header + SMB2_STAGE_ID);
    r->difficulty = header[SMB2_DIFFICULTY];
    r->floor = header[SMB2_FLOOR];
    r->character = header[SMB2_CHARACTER];
    r->stage_timer = (int16_t)be32(header + SMB2_STAGE_TIMER);
    for (int k = 0; k < 3; k++) r->start[k] = bef32(header + SMB2_START_POS + 4 * k);
    r->save_time = be32(data + SMB2_SAVE_TIME);
    r->crc_ok = crc_matches(data, len, end);
    r->truncated_bytes = (int)(size - decoded);

    const char *err = alloc_frames(r, (int16_t)be16(header + HEADER_FRAME_COUNT));
    if (err) return err;
    size_t n = (size_t)r->frame_count;
    size_t last_plane = SMB2_HEADER_SIZE + (PLANE_COUNT - 1) * n;
    if (decoded < last_plane) return "replay data is truncated";
    read_frames(r, decoded_data + SMB2_HEADER_SIZE, n);
    for (size_t f = 0; f < n; f++) {
        int tilt_z_high_byte_saved = last_plane + f < decoded;
        if (!tilt_z_high_byte_saved) r->frames[f].tilt_z_mask = 0x00FF;
    }
    return NULL;
}

int replay_game(const CardFile *file)
{
    if (memcmp(file->game, "GMB", 3) == 0 && memcmp(file->name, "smkb", 4) == 0) return GAME_SMB1;
    if (memcmp(file->game, "GM2", 3) == 0 && memcmp(file->name, "rep0", 4) == 0) return GAME_SMB2;
    return 0;
}

const char *replay_parse(const CardFile *file, Replay *replay)
{
    memset(replay, 0, sizeof *replay);
    replay->game = replay_game(file);
    if (!replay->game) return "not a replay";
    snprintf(replay->name, sizeof replay->name, "%s", file->name);

    size_t cap = replay->game == GAME_SMB1 ? SMB1_DECODED_SIZE : SMB2_DECODED_SIZE;
    uint8_t *decoded_data = calloc(cap, 1);
    if (!decoded_data) return "out of memory";
    const char *err = replay->game == GAME_SMB1 ? parse_smb1(file, replay, decoded_data)
                                                : parse_smb2(file, replay, decoded_data);
    free(decoded_data);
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
    if (r->game == GAME_SMB2 && (r->flags & REPLAY_STORY)) return RANK_STORY;
    if (r->game == GAME_SMB2 && (r->flags & REPLAY_MASTER_EXTRA)) return RANK_MASTER_EXTRA;
    if (r->flags & REPLAY_MASTER) return RANK_MASTER;
    if (r->difficulty > 2) return RANK_UNKNOWN;
    return RANK_BEGINNER + r->difficulty * 2 + ((r->flags & REPLAY_EXTRA) ? 1 : 0);
}

const char *replay_course(const Replay *r)
{
    static const char *names[] = {"BEGINNER", "BEGINNER EXTRA", "ADVANCED", "ADVANCED EXTRA", "EXPERT",
                                  "EXPERT EXTRA", "MASTER", "MASTER EXTRA", "OTHER", "STORY"};
    return names[course_rank(r) - RANK_BEGINNER];
}

const char *replay_character(const Replay *r)
{
    static const char *names[] = {"AiAi", "MeeMee", "Baby", "GonGon"};
    return r->character < sizeof names / sizeof names[0] ? names[r->character] : "?";
}

int replay_has_save_date(const Replay *r)
{
    return r->crc_ok && r->save_time != 0 && r->save_time != UINT32_MAX;
}

static void format_save_time(const Replay *r, char *out, size_t size, const char *format)
{
    if (replay_has_save_date(r)) {
        int64_t seconds = (int64_t)r->save_time + GAMECUBE_EPOCH;
        time_t time = (time_t)seconds;
        // The console clock supplies calendar time without a time zone.
        const struct tm *date = (int64_t)time == seconds ? gmtime(&time) : NULL;
        if (date && strftime(out, size, format, date)) return;
    }
    strcpy(out, "--");
}

void replay_format_date(const Replay *r, char out[REPLAY_DATE_SIZE])
{
    format_save_time(r, out, REPLAY_DATE_SIZE, "%Y-%m-%d");
}

void replay_format_datetime(const Replay *r, char out[REPLAY_DATETIME_SIZE])
{
    format_save_time(r, out, REPLAY_DATETIME_SIZE, "%Y-%m-%d %H:%M:%S");
}

static int compare_numbers(long a, long b)
{
    return a < b ? -1 : a > b;
}

int replay_compare(const Replay *a, const Replay *b)
{
    int rank_a = course_rank(a), rank_b = course_rank(b);
    if (a->game != b->game) return compare_numbers(a->game, b->game);
    if (rank_a != rank_b) return compare_numbers(rank_a, rank_b);
    if (rank_a == RANK_STORY && a->difficulty != b->difficulty) return compare_numbers(a->difficulty, b->difficulty);
    if (a->floor != b->floor) return compare_numbers(a->floor, b->floor);
    if (a->save_time != b->save_time) return compare_numbers((long)a->save_time, (long)b->save_time);
    return strcmp(a->name, b->name);
}

int replay_time_left(const Replay *replay)
{
    int ends = REPLAY_GOAL | REPLAY_FALLOUT | REPLAY_TIMEOVER;
    if (replay->game == GAME_SMB1 && (replay->flags & REPLAY_BONUS) && !(replay->flags & ends)) {
        for (int i = 0; i < replay->frame_count; i++)
            if (replay->frames[i].ball_flags & REPLAY_BALL_BONUS_CLEAR) return replay->timer_start - i + 1;
        return -1;
    }
    if (replay->timer_end < 0 || replay->timer_end > replay->timer_start) return -1;
    return replay->timer_end;
}

const char *replay_outcome(const Replay *replay)
{
    if (replay->flags & REPLAY_GOAL) return replay->flags & REPLAY_BONUS && replay->game == GAME_SMB2 ? "perfect" : "goal";
    if (replay->flags & REPLAY_FALLOUT) return "fallout";
    if (replay->flags & REPLAY_TIMEOVER) return "timeover";
    if (replay->flags & REPLAY_BONUS) return "perfect";
    return "?";
}
