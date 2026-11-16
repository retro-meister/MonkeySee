#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "card.h"
#include "iso.h"
#include "replay.h"
#include "stage.h"

enum { EXIT_OK = 0, EXIT_ERROR = 1, EXIT_USAGE = 2 };

static void usage(FILE *out)
{
    fprintf(out,
            "usage: monkeysee <command> [args]\n"
            "\n"
            "commands:\n"
            "  list <card>    list the replays on a memory card image (.raw) or .gci\n"
            "  dump <card>    print every decoded field of every replay (for debugging)\n"
            "  stage <iso> <stage-id>    summarise a stage's data\n");
}

static int cmd_stage(const char *iso_path, const char *id_text)
{
    char *end;
    long stage_id = strtol(id_text, &end, 10);
    if (*id_text == '\0' || *end != '\0' || stage_id < 0 || stage_id > 999) {
        fprintf(stderr, "monkeysee: invalid stage id %s\n", id_text);
        return EXIT_USAGE;
    }
    Iso iso;
    const char *err = iso_open(iso_path, &iso);
    if (err) {
        fprintf(stderr, "monkeysee: %s: %s\n", iso_path, err);
        return EXIT_ERROR;
    }
    Stage stage;
    err = stage_load(&iso, (int)stage_id, &stage);
    iso_close(&iso);
    if (err) {
        fprintf(stderr, "monkeysee: stage %ld: %s\n", stage_id, err);
        return EXIT_ERROR;
    }

    printf("stage %d (SMB%d)\n", stage.stage_id, stage.game);
    printf("loop      %g..%g s\n", stage.loop_start_seconds, stage.loop_end_seconds);
    printf("start     (%g, %g, %g) rot (%d, %d, %d)\n", stage.start_pos.x, stage.start_pos.y, stage.start_pos.z,
           stage.start_rot.x, stage.start_rot.y, stage.start_rot.z);
    if (stage.has_fallout) printf("fallout   y = %g\n", stage.fallout_y);
    else printf("fallout   none\n");
    printf("groups    %d\n\n", stage.group_count);
    printf("  #  triangles  grid       animated  flags  conveyor\n");
    for (int i = 0; i < stage.group_count; i++) {
        const StageGroup *g = &stage.groups[i];
        char grid[16];
        snprintf(grid, sizeof grid, "%dx%d", g->grid.cells_x, g->grid.cells_z);
        printf("%3d  %9d  %-9s  %-8s  %04x   (%g, %g, %g)\n", i, g->triangle_count, grid,
               g->has_animation ? "yes" : "no", g->anim_flags, g->conveyor.x, g->conveyor.y, g->conveyor.z);
    }
    printf("\n  #  goals  bumpers  jamabars  bananas  cones  spheres  cylinders  fallout  buttons  wormholes\n");
    for (int i = 0; i < stage.group_count; i++) {
        const StageGroup *g = &stage.groups[i];
        printf("%3d  %5d  %7d  %8d  %7d  %5d  %7d  %9d  %7d  %7d  %9d\n", i, g->goal_count, g->bumper_count,
               g->jamabar_count, g->banana_count, g->cone_count, g->sphere_count, g->cylinder_count,
               g->fallout_volume_count, g->button_count, g->wormhole_count);
    }
    stage_free(&stage);
    return EXIT_OK;
}

static uint8_t *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "monkeysee: cannot open %s\n", path);
        return NULL;
    }
    uint8_t *buf = NULL;
    long len = -1;
    if (fseek(f, 0, SEEK_END) == 0) len = ftell(f);
    if (len >= 0 && fseek(f, 0, SEEK_SET) == 0) buf = malloc(len ? (size_t)len : 1);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
        fprintf(stderr, "monkeysee: cannot read %s\n", path);
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)len;
    return buf;
}

static int load_card(const char *path, Card *card)
{
    size_t size;
    uint8_t *buf = read_file(path, &size);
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
    int character_count = (int)(sizeof characters / sizeof characters[0]);
    printf("  #  label  outcome   frames  character  stage  crc\n");
    for (int i = 0; i < count; i++) {
        const Replay *r = &replays[i];
        const char *character = r->character < character_count ? characters[r->character] : "?";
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
    if (strcmp(argv[1], "stage") == 0 && argc == 4) return cmd_stage(argv[2], argv[3]);

    usage(stderr);
    return EXIT_USAGE;
}
