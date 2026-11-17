#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "card.h"
#include "iso.h"
#include "replay.h"
#include "mathutil.h"
#include "sim.h"
#include "stage.h"
#include "recover.h"
#include "session.h"
#include "video.h"
#ifdef MONKEYSEE_VIEWER
#include "render.h"
#include "viewer.h"
#endif

enum { EXIT_OK = 0, EXIT_ERROR = 1, EXIT_USAGE = 2, EXIT_DESYNC = 3 };
enum { SOURCE_DOLPHIN, SOURCE_INPUTS, SOURCE_SIM };

static void usage(FILE *out)
{
    fprintf(out,
            "usage: monkeysee <command> [args]\n"
            "\n"
            "commands:\n"
            "  list <card>    list the replays on a memory card image (.raw), a .gci, or a folder of them\n"
            "  dump <card>    print every decoded field of every replay (for debugging)\n"
            "  stage <iso> <stage-id>    summarise a stage's data\n"
            "  verify <iso> <card> <replay>    re-simulate a replay and check it frame by frame\n"
            "  recover <iso> <card> <replay>   write verified inputs as CSV to stdout\n"
            "  play <iso> <card> <replay>      recover inputs and open the playback viewer\n"
            "  video [--stacked] [--source dolphin|sim|inputs] <iso> <card> <replay> <out.mp4>\n"
            "                                  recover inputs and record them in Dolphin,\n"
            "                                  (--source sim draws our own simulation instead,\n"
            "                                  --source inputs only the input panel)\n"
            "                                  (replay = index from list, or a unique label)\n"
            "  videos [--stacked] [--source dolphin|sim|inputs] <iso> <card> <out-dir>\n"
            "  videos [--stacked] [--source dolphin|sim|inputs] --combine <iso> <card> <out.mp4>\n"
            "                                  record every replay on the card, SMB1 then SMB2,\n"
            "                                  as separate videos or joined into one\n"
            "                                  (iso = a disc image, or a folder holding SMB1 and/or SMB2 discs)\n"
            "\n"
            "Recovered axes are effective values from -60 to 60.\n"
            "Ambiguous and ignored inputs have blank stick axes in the CSV.\n");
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
    int game = iso_game(&iso);
    Stage stage;
    err = stage_load(&iso, (int)stage_id, &stage);
    iso_close(&iso);
    if (err) {
        fprintf(stderr, "monkeysee: stage %ld: %s\n", stage_id, err);
        return EXIT_ERROR;
    }

    printf("stage %d (SMB%d)\n", stage.stage_id, game);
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
               "timer_start=%d timer_end=%d goal_entered=%d stage_timer=%d save=%08x crc=%d trunc=%d n=%d\n",
               r.name, r.label, r.game, r.flags, r.stage_id, r.difficulty, r.floor, r.character, r.player,
               float_bits(r.start[0]), float_bits(r.start[1]), float_bits(r.start[2]), r.timer_start,
               r.timer_end, r.goal_entered, r.stage_timer, r.save_time, r.crc_ok,
               r.truncated_bytes, r.frame_count);
        for (int f = 0; f < r.frame_count; f++) {
            const ReplayFrame *fr = &r.frames[f];
            printf("%d %d,%d,%d %d,%d,%d %d,%d,%d %d %08x %d %d %04x\n", f, fr->dpos[0], fr->dpos[1], fr->dpos[2],
                   fr->rot[0], fr->rot[1], fr->rot[2], fr->contact_normal[0], fr->contact_normal[1],
                   fr->contact_normal[2], fr->hardest_speed, fr->ball_flags, fr->tilt_x, fr->tilt_z, fr->tilt_z_mask);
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

static int add_card(const char *path, Replay **replays, int *count, int *capacity)
{
    Card card;
    if (!load_card(path, &card)) return 0;
    for (int i = 0; i < card.count; i++) {
        if (!replay_game(&card.files[i])) continue;
        if (*count == *capacity) {
            int grown = *capacity ? *capacity * 2 : 64;
            Replay *more = realloc(*replays, (size_t)grown * sizeof *more);
            if (!more) {
                fprintf(stderr, "monkeysee: out of memory\n");
                card_free(&card);
                return 0;
            }
            *replays = more;
            *capacity = grown;
        }
        Replay *r = &(*replays)[*count];
        const char *err = replay_parse(&card.files[i], r);
        if (err) {
            fprintf(stderr, "monkeysee: %s: %s: %s\n", path, card.files[i].name, err);
            continue;
        }
        int duplicate = 0;
        for (int k = 0; k < *count && !duplicate; k++) {
            const Replay *o = &(*replays)[k];
            duplicate = o->game == r->game && o->save_time == r->save_time && o->frame_count == r->frame_count &&
                        strcmp(o->name, r->name) == 0;
        }
        if (duplicate) replay_free(r);
        else (*count)++;
    }
    card_free(&card);
    return 1;
}

static int has_extension(const char *name, const char *ext)
{
    size_t n = strlen(name), m = strlen(ext);
    if (n <= m || name[n - m - 1] != '.') return 0;
    for (size_t i = 0; i < m; i++)
        if ((name[n - m + i] | 0x20) != ext[i]) return 0;
    return 1;
}

typedef void (*FileVisitor)(const char *path, const char *name, void *context);

static int walk_folder(const char *dir, FileVisitor visit, void *context)
{
    char path[4096];
#ifdef _WIN32
    WIN32_FIND_DATAA found;
    if (snprintf(path, sizeof path, "%s\\*", dir) >= (int)sizeof path) return 0;
    HANDLE h = FindFirstFileA(path, &found);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        const char *name = found.cFileName;
        if (name[0] == '.') continue;
        if (snprintf(path, sizeof path, "%s\\%s", dir, name) >= (int)sizeof path) continue;
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) walk_folder(path, visit, context);
        } else {
            visit(path, name, context);
        }
    } while (FindNextFileA(h, &found));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        if (snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path) continue;
        struct stat st;
        if (lstat(path, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) walk_folder(path, visit, context);
        else if (!S_ISLNK(st.st_mode) || (stat(path, &st) == 0 && !S_ISDIR(st.st_mode))) visit(path, e->d_name, context);
    }
    closedir(d);
#endif
    return 1;
}

typedef struct {
    Replay **replays;
    int *count;
    int *capacity;
} CardSearch;

static void visit_card(const char *path, const char *name, void *context)
{
    CardSearch *search = context;
    if (has_extension(name, "gci") || has_extension(name, "raw"))
        add_card(path, search->replays, search->count, search->capacity);
}

typedef struct {
    char path[3][4096];
    int score[3];
} Discs;

static int add_disc(const char *path, Discs *discs)
{
    char id[3];
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    int known = fread(id, 1, 3, f) == 3 && (memcmp(id, "GMB", 3) == 0 || memcmp(id, "GM2", 3) == 0);
    fclose(f);
    if (!known) return 0;
    Iso iso;
    if (iso_open(path, &iso)) return 0;
    int game = iso_game(&iso), score = iso.game_id[3] == 'E' ? 2 : 1;
    iso_close(&iso);
    if (game != GAME_SMB1 && game != GAME_SMB2) return 0;
    if (score > discs->score[game]) {
        discs->score[game] = score;
        snprintf(discs->path[game], sizeof discs->path[game], "%s", path);
    }
    return 1;
}

static void visit_disc(const char *path, const char *name, void *context)
{
    if (has_extension(name, "iso") || has_extension(name, "gcm")) add_disc(path, context);
}

static int find_discs(const char *path, Discs *discs)
{
    memset(discs, 0, sizeof *discs);
    if (walk_folder(path, visit_disc, discs)) {
        if (discs->score[GAME_SMB1] || discs->score[GAME_SMB2]) return 1;
        fprintf(stderr, "monkeysee: %s: no Super Monkey Ball 1 or 2 disc image found\n", path);
        return 0;
    }
    if (add_disc(path, discs)) return 1;
    fprintf(stderr, "monkeysee: %s: not a Super Monkey Ball 1 or 2 disc image\n", path);
    return 0;
}

static const char *disc_for(const Discs *discs, const char *where, int game)
{
    if (discs->score[game]) return discs->path[game];
    fprintf(stderr, "monkeysee: %s: no SMB%d disc image\n", where, game);
    return NULL;
}

static int load_replays(const char *path, Replay **out)
{
    Replay *replays = NULL;
    int count = 0, capacity = 0;
    CardSearch search = {&replays, &count, &capacity};
    int ok = walk_folder(path, visit_card, &search) || add_card(path, &replays, &count, &capacity);
    if (!ok) {
        for (int i = 0; i < count; i++) replay_free(&replays[i]);
        free(replays);
        return -1;
    }
    if (count) qsort(replays, (size_t)count, sizeof *replays, compare_replays);
    *out = replays;
    return count;
}

static void free_replays(Replay *replays, int count)
{
    for (int i = 0; i < count; i++) replay_free(&replays[i]);
    free(replays);
}

static int cmd_list(const char *path)
{
    Replay *replays;
    int count = load_replays(path, &replays);
    if (count < 0) return EXIT_ERROR;

    static const char *characters[] = {"AiAi", "MeeMee", "Baby", "GonGon"};
    int character_count = (int)(sizeof characters / sizeof characters[0]);
    printf("  #  label  outcome   frames  character  stage  crc\n");
    for (int i = 0; i < count; i++) {
        const Replay *r = &replays[i];
        const char *character = r->character < character_count ? characters[r->character] : "?";
        printf("%3d  %-5s  %-8s  %6d  %-9s  %5u  %s\n", i, r->label, replay_outcome(r), r->frame_count, character,
               r->stage_id, r->crc_ok ? "ok" : "bad");
    }
    free_replays(replays, count);
    return EXIT_OK;
}

static int select_replay(const Replay *replays, int count, const char *selector)
{
    char *end;
    long index = strtol(selector, &end, 10);
    if (*selector != '\0' && *end == '\0') {
        if (index >= 0 && index < count) return (int)index;
        fprintf(stderr, "monkeysee: no replay #%s\n", selector);
        return -1;
    }
    int found = -1, matches = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(replays[i].label, selector) != 0) continue;
        if (found < 0) found = i;
        matches++;
    }
    if (matches == 1) return found;
    if (matches == 0) fprintf(stderr, "monkeysee: no replay labelled %s\n", selector);
    else fprintf(stderr, "monkeysee: %d replays are labelled %s; use the index from list\n", matches, selector);
    return -1;
}

static void print_mismatch(FILE *out, const Replay *r, const Mismatch *m)
{
    if (m->kind == MISMATCH_TILT) {
        fprintf(out, "frame %d: recorded tilt has no compatible input update\n", m->frame);
        return;
    }
    if (m->kind == MISMATCH_AMBIGUOUS) {
        fprintf(out, "frame %d: %d inputs still match tilt and physics; recovery is unresolved\n",
                m->frame, m->candidates);
        return;
    }
    const ReplayFrame *f = &r->frames[m->frame];
    fprintf(out, "frame %d differs:\n", m->frame);
    fprintf(out, "  position delta  sim %d %d %d  replay %d %d %d\n", m->sim_delta[0], m->sim_delta[1],
            m->sim_delta[2], f->dpos[0], f->dpos[1], f->dpos[2]);
    fprintf(out, "  rotation        sim %d %d %d  replay %d %d %d\n", m->sim_rot[0], m->sim_rot[1], m->sim_rot[2],
            f->rot[0], f->rot[1], f->rot[2]);
    fprintf(out, "  contact normal  sim %d %d %d  replay %d %d %d\n", m->sim_contact_normal[0],
            m->sim_contact_normal[1], m->sim_contact_normal[2], f->contact_normal[0], f->contact_normal[1],
            f->contact_normal[2]);
    fprintf(out, "  hardest speed   sim %d  replay %d\n", m->sim_hardest_speed, f->hardest_speed);
    fprintf(out, "  ball flags      sim %08x  replay %08x\n", m->sim_flags, f->ball_flags);
}

static int write_inputs(const RecoveredFrame *frames, int count)
{
    printf("frame,camera_yaw,stick_x,stick_y,candidates,input_applied,tilt_x,tilt_z\n");
    int unique = 0, ambiguous = 0, ignored = 0;
    for (int i = 0; i < count; i++) {
        const RecoveredFrame *f = &frames[i];
        printf("%d,%d,", i, f->camera_yaw);
        if (f->input_applied && f->candidates == 1) {
            printf("%d,%d,", f->stick.x, f->stick.y);
            unique++;
        } else {
            printf(",,");
            if (f->input_applied) ambiguous++;
            else ignored++;
        }
        printf("%d,%d,%d,%d\n", f->candidates, f->input_applied, f->tilt.x, f->tilt.z);
    }
    fprintf(stderr, "inputs: %d unique, %d ambiguous, %d ignored\n", unique, ambiguous, ignored);
    return fflush(stdout) == 0 && !ferror(stdout);
}

static int run_replay(const char *iso_path, const Replay *r, int recover)
{
    Session session;
    const char *err = session_load(iso_path, r, &session);
    if (err) {
        fprintf(stderr, "monkeysee: %s: %s\n", iso_path, err);
        return EXIT_ERROR;
    }

    int code = EXIT_ERROR;
    Sim *sim = &session.sim;
    Mismatch m;
    int verified = 0;
    RecoveredFrame *inputs = NULL;
    if (!err && recover) {
        inputs = calloc(r->frame_count ? (size_t)r->frame_count : 1, sizeof *inputs);
        if (!inputs) err = "out of memory";
    }
    if (!err) {
        if (recover) err = recover_replay(sim, r, inputs, &verified, &m);
        else err = verify_replay(sim, r, &verified, &m);
    }
    if (err) {
        fprintf(stderr, "monkeysee: %s\n", err);
    } else {
        FILE *out = recover ? stderr : stdout;
        fprintf(out, "%s: %d/%d frames %s\n", r->label, verified, r->frame_count,
                recover ? "recovered and verified" : "verified");
        if (m.damaged_rotations)
            fprintf(out, "save fails its checksum: %d frames accepted a saved rotation with cleared bits\n",
                    m.damaged_rotations);
        code = EXIT_OK;
        if (verified < r->frame_count) {
            print_mismatch(out, r, &m);
            code = EXIT_DESYNC;
        }
        if (recover && !write_inputs(inputs, verified)) {
            fprintf(stderr, "monkeysee: cannot write input CSV\n");
            code = EXIT_ERROR;
        }
    }
    free(inputs);
    session_free(&session);
    return code;
}

static int cmd_simulate(const char *iso_path, const char *card_path, const char *selector, int recover)
{
    Discs discs;
    if (!find_discs(iso_path, &discs)) return EXIT_ERROR;
    Replay *replays;
    int count = load_replays(card_path, &replays);
    if (count < 0) return EXIT_ERROR;
    int index = select_replay(replays, count, selector);
    const char *disc = index < 0 ? NULL : disc_for(&discs, iso_path, replays[index].game);
    int code = index < 0 ? EXIT_USAGE : !disc ? EXIT_ERROR : run_replay(disc, &replays[index], recover);
    free_replays(replays, count);
    return code;
}

static int record_sim(const char *iso_path, const Replay *r, int wide, const char *out_path)
{
#ifdef MONKEYSEE_VIEWER
    Playback *p = calloc(1, sizeof *p);
    const char *err = p ? playback_load(iso_path, r, p) : "out of memory";
    if (err) {
        fprintf(stderr, "monkeysee: %s: %s\n", iso_path, err);
        free(p);
        return EXIT_ERROR;
    }
    fprintf(stderr, "%s: %d/%d frames recovered and verified\n", r->label, p->verified, r->frame_count);
    if (p->verified < r->frame_count) print_mismatch(stderr, &p->replay, &p->mismatch);
    err = render_video(p, wide, out_path);
    int code = err ? EXIT_ERROR : p->verified < r->frame_count ? EXIT_DESYNC : EXIT_OK;
    if (err) fprintf(stderr, "monkeysee: %s\n", err);
    else fprintf(stderr, "video: %s\n", out_path);
    playback_free(p);
    free(p);
    return code;
#else
    (void)iso_path;
    (void)r;
    (void)wide;
    (void)out_path;
    fprintf(stderr, "monkeysee: sim video needs the viewer; build with MONKEYSEE_VIEWER=ON\n");
    return EXIT_ERROR;
#endif
}

static int record_replay(const char *iso_path, const Replay *r, int wide, int source, const char *out_path)
{
    if (source == SOURCE_SIM) return record_sim(iso_path, r, wide, out_path);
    Session session;
    const char *err = session_load(iso_path, r, &session);
    if (err) {
        fprintf(stderr, "monkeysee: %s: %s\n", iso_path, err);
        return EXIT_ERROR;
    }
    RecoveredFrame *inputs = calloc(r->frame_count ? (size_t)r->frame_count : 1, sizeof *inputs);
    int verified = 0;
    Mismatch m;
    err = inputs ? recover_replay(&session.sim, r, inputs, &verified, &m) : "out of memory";
    int code = EXIT_ERROR;
    if (!err) {
        fprintf(stderr, "%s: %d/%d frames recovered and verified\n", r->label, verified, r->frame_count);
        if (verified < r->frame_count) print_mismatch(stderr, r, &m);
        if (source == SOURCE_INPUTS) {
            err = video_inputs(r, inputs, verified, wide, out_path);
        } else {
            fprintf(stderr, "recording in Dolphin...\n");
            err = video_record(iso_path, r, inputs, verified, session.sim.ready_frames, wide, out_path);
        }
    }
    if (err) {
        fprintf(stderr, "monkeysee: %s\n", err);
    } else {
        fprintf(stderr, "video: %s\n", out_path);
        code = verified < r->frame_count ? EXIT_DESYNC : EXIT_OK;
    }
    free(inputs);
    session_free(&session);
    return code;
}

static int cmd_video(const char *iso_path, const char *card_path, const char *selector, const char *out_path,
                     int wide, int source)
{
    Discs discs;
    if (!find_discs(iso_path, &discs)) return EXIT_ERROR;
    Replay *replays;
    int count = load_replays(card_path, &replays);
    if (count < 0) return EXIT_ERROR;
    int index = select_replay(replays, count, selector);
    const char *disc = index < 0 ? NULL : disc_for(&discs, iso_path, replays[index].game);
    int code = index < 0 ? EXIT_USAGE : !disc ? EXIT_ERROR : record_replay(disc, &replays[index], wide, source, out_path);
    free_replays(replays, count);
    return code;
}

static int cmd_videos(const char *iso_path, const char *card_path, const char *out, int wide, int source,
                      int combine)
{
    Discs discs;
    if (!find_discs(iso_path, &discs)) return EXIT_ERROR;
    char clip_dir[VIDEO_PATH_SIZE];
    if (combine ? !video_temp_dir(clip_dir) : !video_make_dir(out)) {
        fprintf(stderr, "monkeysee: cannot create %s\n", combine ? "a temporary folder" : out);
        return EXIT_ERROR;
    }
    if (!combine) snprintf(clip_dir, sizeof clip_dir, "%s", out);
    Replay *replays;
    int count = load_replays(card_path, &replays);
    char (*clips)[VIDEO_PATH_SIZE] = count < 0 ? NULL : calloc(count ? (size_t)count : 1, sizeof *clips);
    const char **clip_list = clips ? calloc(count ? (size_t)count : 1, sizeof *clip_list) : NULL;
    if (!clip_list) {
        if (count >= 0) fprintf(stderr, "monkeysee: out of memory\n");
        if (count >= 0) free_replays(replays, count);
        free(clips);
        if (combine) video_remove_dir(clip_dir);
        return EXIT_ERROR;
    }
    int made = 0, partial = 0, failed = 0, skipped = 0;
    for (int i = 0; i < count; i++) {
        const Replay *r = &replays[i];
        if (!discs.score[r->game]) {
            skipped++;
            continue;
        }
        int same = 0, order = 0;
        for (int k = 0; k < count; k++) {
            if (replays[k].game != r->game || strcmp(replays[k].label, r->label) != 0) continue;
            same++;
            if (k <= i) order++;
        }
        char *clip = clips[made + partial];
        if (same > 1) snprintf(clip, VIDEO_PATH_SIZE, "%s/SMB%d-%s_%d.mp4", clip_dir, r->game, r->label, order);
        else snprintf(clip, VIDEO_PATH_SIZE, "%s/SMB%d-%s.mp4", clip_dir, r->game, r->label);
        fprintf(stderr, "[%d/%d] ", i + 1, count);
        int code = record_replay(discs.path[r->game], r, wide, source, clip);
        if (code == EXIT_OK || code == EXIT_DESYNC) clip_list[made + partial] = clip;
        if (code == EXIT_OK) made++;
        else if (code == EXIT_DESYNC) partial++;
        else failed++;
    }
    free_replays(replays, count);
    fprintf(stderr, "%d videos, %d partial, %d failed", made + partial, partial, failed);
    if (skipped) fprintf(stderr, ", %d skipped (no disc for their game)", skipped);
    fprintf(stderr, "\n");
    int code = failed ? EXIT_ERROR : partial ? EXIT_DESYNC : EXIT_OK;
    if (combine) {
        const char *err = made + partial ? video_combine(clip_list, made + partial, out) : "no videos to combine";
        if (err) {
            fprintf(stderr, "monkeysee: %s\n", err);
            code = EXIT_ERROR;
        } else {
            fprintf(stderr, "video: %s\n", out);
        }
        video_remove_dir(clip_dir);
    }
    free(clip_list);
    free(clips);
    return code;
}

static int cmd_play(const char *iso_path, const char *card_path, const char *selector)
{
#ifdef MONKEYSEE_VIEWER
    Replay *replays;
    int count = load_replays(card_path, &replays);
    if (count < 0) return EXIT_ERROR;
    int index = select_replay(replays, count, selector);
    if (index < 0) {
        free_replays(replays, count);
        return EXIT_USAGE;
    }
    Discs discs;
    const char *disc = find_discs(iso_path, &discs) ? disc_for(&discs, iso_path, replays[index].game) : NULL;
    if (!disc) {
        free_replays(replays, count);
        return EXIT_ERROR;
    }
    Playback *playback = calloc(1, sizeof *playback);
    const char *err = playback ? playback_load(disc, &replays[index], playback) : "out of memory";
    free_replays(replays, count);
    if (err) {
        fprintf(stderr, "monkeysee: %s\n", err);
        free(playback);
        return EXIT_ERROR;
    }
    fprintf(stderr, "%s: %d/%d frames recovered and verified\n", playback->replay.label,
            playback->verified, playback->replay.frame_count);
    if (playback->verified < playback->replay.frame_count)
        print_mismatch(stderr, &playback->replay, &playback->mismatch);
    return viewer_run(playback);
#else
    (void)iso_path;
    (void)card_path;
    (void)selector;
    fprintf(stderr, "monkeysee: viewer is disabled; build with MONKEYSEE_VIEWER=ON\n");
    return EXIT_ERROR;
#endif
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
    if (strcmp(argv[1], "verify") == 0 && argc == 5) return cmd_simulate(argv[2], argv[3], argv[4], 0);
    if (strcmp(argv[1], "recover") == 0 && argc == 5) return cmd_simulate(argv[2], argv[3], argv[4], 1);

    if (strcmp(argv[1], "play") == 0 && argc == 5) return cmd_play(argv[2], argv[3], argv[4]);
    if (strcmp(argv[1], "video") == 0 || strcmp(argv[1], "videos") == 0) {
        int many = strcmp(argv[1], "videos") == 0;
        int wide = 1, source = SOURCE_DOLPHIN, combine = 0, first = 2, bad = 0;
        for (; first < argc && strncmp(argv[first], "--", 2) == 0 && !bad; first++) {
            if (strcmp(argv[first], "--stacked") == 0) wide = 0;
            else if (strcmp(argv[first], "--combine") == 0 && many) combine = 1;
            else if (strcmp(argv[first], "--source") == 0 && first + 1 < argc) {
                first++;
                if (strcmp(argv[first], "inputs") == 0) source = SOURCE_INPUTS;
                else if (strcmp(argv[first], "sim") == 0) source = SOURCE_SIM;
                else if (strcmp(argv[first], "dolphin") == 0) source = SOURCE_DOLPHIN;
                else bad = 1;
            } else bad = 1;
        }
        if (!bad && !many && argc - first == 4)
            return cmd_video(argv[first], argv[first + 1], argv[first + 2], argv[first + 3], wide, source);
        if (!bad && many && argc - first == 3)
            return cmd_videos(argv[first], argv[first + 1], argv[first + 2], wide, source, combine);
    }

    usage(stderr);
    return EXIT_USAGE;
}
