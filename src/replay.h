#ifndef MONKEYSEE_REPLAY_H
#define MONKEYSEE_REPLAY_H

#include <stdint.h>

#include "card.h"
#include "game.h"

#define REPLAY_MAX_FRAMES 3840
#define REPLAY_DATE_SIZE 11
#define REPLAY_DATETIME_SIZE 20

#define REPLAY_GOAL 0x0001
#define REPLAY_FALLOUT 0x0002
#define REPLAY_TIMEOVER 0x0004
#define REPLAY_BONUS 0x0008
#define REPLAY_EXTRA 0x0020
#define REPLAY_MASTER 0x0040
#define REPLAY_MASTER_EXTRA 0x0800
#define REPLAY_STORY 0x1000

#define REPLAY_BALL_BONUS_CLEAR 0x2000

typedef struct {
    int16_t dpos[3];
    int16_t rot[3];
    int8_t contact_normal[3];
    int8_t hardest_speed;
    uint32_t ball_flags;
    int16_t tilt_x;
    int16_t tilt_z;
    uint16_t tilt_z_mask;
} ReplayFrame;

typedef struct {
    int game;
    char name[33];
    char label[8];
    uint16_t flags;
    uint16_t stage_id;
    uint8_t difficulty;
    uint8_t floor;
    uint8_t character;
    char player[5];
    float start[3];
    int16_t timer_start;
    int16_t timer_end;
    int16_t goal_entered;
    int16_t stage_timer;
    int32_t stage_score;
    uint32_t save_time;
    int crc_ok;
    int truncated_bytes;
    int frame_count;
    int source;
    int card;
    ReplayFrame *frames;
} Replay;

int replay_game(const CardFile *file);
const char *replay_parse(const CardFile *file, Replay *replay);
void replay_free(Replay *replay);
const char *replay_outcome(const Replay *replay);
int replay_time_left(const Replay *replay);
int replay_has_save_date(const Replay *replay);
void replay_format_date(const Replay *replay, char out[REPLAY_DATE_SIZE]);
void replay_format_datetime(const Replay *replay, char out[REPLAY_DATETIME_SIZE]);
const char *replay_course(const Replay *replay);
const char *replay_character(const Replay *replay);
int replay_compare(const Replay *a, const Replay *b);

#endif
