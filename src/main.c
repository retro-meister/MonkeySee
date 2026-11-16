#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "card.h"
#include "replay.h"

enum { EXIT_OK = 0, EXIT_ERROR = 1, EXIT_USAGE = 2 };

static void usage(FILE *out)
{
    fprintf(out,
            "usage: monkeysee <command> [args]\n"
            "\n"
            "commands:\n"
            "  list <card>    list the replays on a memory card image (.raw) or .gci\n");
}

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "monkeysee: cannot open %s\n", path);
        return NULL;
    }
    unsigned char *buf = NULL;
    size_t len = 0, cap = 0;
    for (;;) {
        if (len == cap) {
            cap = cap ? cap * 2 : 1 << 20;
            unsigned char *grown = realloc(buf, cap);
            if (!grown) {
                fprintf(stderr, "monkeysee: out of memory reading %s\n", path);
                free(buf);
                fclose(f);
                return NULL;
            }
            buf = grown;
        }
        size_t got = fread(buf + len, 1, cap - len, f);
        len += got;
        if (got == 0) break;
    }
    int failed = ferror(f);
    fclose(f);
    if (failed) {
        fprintf(stderr, "monkeysee: error reading %s\n", path);
        free(buf);
        return NULL;
    }
    *size = len;
    return buf;
}

static int load_card(const char *path, Card *card)
{
    size_t size;
    unsigned char *buf = read_file(path, &size);
    if (!buf) return 0;
    const char *err = card_parse(buf, size, card);
    free(buf);
    if (err) {
        fprintf(stderr, "monkeysee: %s: %s\n", path, err);
        return 0;
    }
    return 1;
}

static uint32_t float_bits(float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof u);
    return u;
}

static int cmd_dump(const char *path)
{
    Card card;
    if (!load_card(path, &card)) return EXIT_ERROR;
    for (int i = 0; i < card.count; i++) {
        if (!replay_game(&card.files[i])) continue;
        Replay r;
        const char *err = replay_parse(&card.files[i], &r);
        if (err) {
            printf("%s error %s\n", card.files[i].name, err);
            continue;
        }
        printf("%s %s g%d flags=%04x stage=%u diff=%u floor=%u char=%u player=%s start=%08x,%08x,%08x "
               "timers=%d,%d,%d,%d stage_timer=%d save=%08x crc=%d trunc=%d n=%d\n",
               r.name, r.label, r.game, r.flags, r.stage_id, r.difficulty, r.floor, r.character, r.player,
               float_bits(r.start[0]), float_bits(r.start[1]), float_bits(r.start[2]), r.timer_start,
               r.frame_count, r.timer_end, r.goal_entered, r.stage_timer, r.save_time, r.crc_ok,
               r.truncated_bytes, r.frame_count);
        for (int f = 0; f < r.frame_count; f++) {
            const ReplayFrame *fr = &r.frames[f];
            printf("%d %d,%d,%d %d,%d,%d %d,%d,%d %d %08x %d %d %04x\n", f, fr->dpos[0], fr->dpos[1], fr->dpos[2],
                   fr->rot[0], fr->rot[1], fr->rot[2], fr->normal[0], fr->normal[1], fr->normal[2], fr->unk130,
                   fr->ball_flags, fr->tilt_x, fr->tilt_z, fr->tilt_z_mask);
        }
        replay_free(&r);
    }
    card_free(&card);
    return EXIT_OK;
}

static int compare_replays(const void *a, const void *b)
{
    return replay_compare(a, b);
}

static int cmd_list(const char *path)
{
    Card card;
    if (!load_card(path, &card)) return EXIT_ERROR;

    Replay *replays = calloc(card.count ? (size_t)card.count : 1, sizeof *replays);
    if (!replays) {
        fprintf(stderr, "monkeysee: out of memory\n");
        card_free(&card);
        return EXIT_ERROR;
    }
    int count = 0;
    for (int i = 0; i < card.count; i++) {
        if (!replay_game(&card.files[i])) continue;
        const char *err = replay_parse(&card.files[i], &replays[count]);
        if (err) {
            fprintf(stderr, "monkeysee: %s: %s\n", card.files[i].name, err);
            continue;
        }
        count++;
    }
    qsort(replays, (size_t)count, sizeof *replays, compare_replays);

    static const char *characters[] = {"AiAi", "MeeMee", "Baby", "GonGon"};
    printf("  #  label  outcome   frames  character  stage  crc\n");
    for (int i = 0; i < count; i++) {
        const Replay *r = &replays[i];
        const char *character = r->character < 4 ? characters[r->character] : "?";
        printf("%3d  %-5s  %-8s  %6d  %-9s  %5u  %s\n", i, r->label, replay_outcome(r), r->frame_count, character,
               r->stage_id, r->crc_ok ? "ok" : "bad");
        replay_free(&replays[i]);
    }
    free(replays);
    card_free(&card);
    return EXIT_OK;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage(stderr);
        return EXIT_USAGE;
    }
    if (strcmp(argv[1], "list") == 0 && argc == 3) return cmd_list(argv[2]);
    if (strcmp(argv[1], "dump") == 0 && argc == 3) return cmd_dump(argv[2]);

    usage(stderr);
    return EXIT_USAGE;
}
