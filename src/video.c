#ifndef _WIN32
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#endif

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define popen _popen
#define pclose _pclose
#else
#include <dirent.h>
#include <ftw.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include "bytes.h"
#include "overlay.h"
#include "video.h"

#ifdef _WIN32
#define DOLPHIN_NAME "DolphinNoGUI.exe"
#define FFMPEG_NAME "ffmpeg.exe"
#else
#define DOLPHIN_NAME "dolphin-emu-nogui"
#define FFMPEG_NAME "ffmpeg"
#endif
#if defined(__APPLE__)
#define DOLPHIN_BACKEND "Metal"
#elif defined(_WIN32)
#define DOLPHIN_BACKEND "D3D"
#define DUMP_FORMAT "avi"
#else
#define DOLPHIN_BACKEND "Vulkan"
#endif
#ifndef DUMP_FORMAT
#define DUMP_FORMAT "mkv"
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
#define DOLPHIN_JIT 4
#else
#define DOLPHIN_JIT 1
#endif

#define DTM_HEADER_SIZE 256
#define DTM_GAME_ID 4
#define DTM_CONTROLLERS 11
#define DTM_FRAME_COUNT 13
#define DTM_INPUT_COUNT 21
#define DTM_TICK_COUNT 237
#define DTM_POLL_SIZE 8
#define DTM_POLL_BUTTONS 0
#define DTM_POLL_STICK_X 4
#define DTM_STICK_CENTER 128

#define PAD_START 0x0001
#define PAD_A 0x0002
#define PAD_B 0x0004
#define PAD_DOWN 0x0080
#define PAD_LEFT 0x0100
#define PAD_RIGHT 0x0200
#define PAD_L 0x0400
#define PAD_R 0x0800
#define PAD_CONNECTED 0x4000
#define PAD_RAW_MAX 127
#define PRESS_POLLS 10

#define POLLS_PER_FRAME 2
#define VI_RATE (60000.0 / 1001.0)
#define LEAD_POLLS 12000
#define RETRY_PAUSE 10
#define RETRY_DOWN 130
#define RETRY_CONFIRM 250
#define TAIL_FRAMES 60
#define DUMP_DELAY_FRAMES 1
#define STOP_MARGIN_FRAMES 10

#define GCI_HEADER 0x40
#define GCI_GAME_ID 0x00
#define GCI_UNUSED 0x06
#define GCI_FILE_NAME 0x08
#define GCI_FILE_NAME_SIZE 32
#define GCI_IMAGE 0x2C
#define GCI_PERMISSIONS 0x34
#define GCI_PUBLIC 0x04
#define GCI_BLOCKS 0x38
#define GCI_UNUSED2 0x3A
#define GCI_COMMENT 0x3C
#define GCI_COMMENT_SIZE 32
#define SAVE_VERSION 0x02

#define SMB1_SAVE_SIZE 0x6040
#define SMB1_SAVE_BLOCKS 3
#define SMB1_SAVE_IMAGE 0x0004
#define SMB1_SAVE_COMMENT 0x5804
#define SMB1_SAVE_VERSION_USA 0x16
#define SMB1_SAVE_VISITED_FLOORS 0x58D4
#define SMB1_SAVE_MODE_CURSOR 0x5889
#define SMB1_MODE_PRACTICE 2
#define SMB1_SAVE_VISITED_FLOORS_SIZE 16
#define SMB1_SAVE_CHECKED 0x5C04
#define SMB1_SAVE_MUSIC_VOLUME 0x5890
#define SMB1_SAVE_SOUND_VOLUME 0x5891
#define SMB1_DEFAULT_MUSIC_VOLUME 0x50
#define SMB1_DEFAULT_SOUND_VOLUME 0x5A
#define SMB1_SAVE_CALIBRATION 0x5848
#define SMB1_SUBMODE_WATCH "802f1b8e:2=50"

#define SMB2_SAVE_SIZE 0x4040
#define SMB2_SAVE_CHECKED 0x4000
#define SMB2_SAVE_BLOCKS 2
#define SMB2_SAVE_IMAGE 0x0060
#define SMB2_SAVE_COMMENT 0x0004
#define SMB2_SAVE_VERSION_USA 0x12
#define SMB2_SAVE_STORY_UNLOCKS 0x2358
#define SMB2_SAVE_STORY_UNLOCKS_SIZE 13
#define SMB2_SAVE_CHALLENGE_UNLOCKS 0x2365
#define SMB2_SAVE_CHALLENGE_UNLOCKS_SIZE 18
#define SMB2_SAVE_CALIBRATION 0x237C
#define SMB2_SAVE_STORY_FILE 0x2060
#define SMB2_STORY_WORLD 0x15
#define SMB2_STORY_BEATEN_COUNT 0x24
#define SMB2_STORY_BEATEN 0x25
#define SMB2_STORY_STAGES 10
#define SMB2_SUBMODE_WATCH "8054dc34:4=50"
#define SMB2_SAVE_MENU_DELAY 608

#define CALIBRATION_SIZE 16
#define CALIBRATED_PADS 4
#define PATH_SIZE VIDEO_PATH_SIZE
#define QUOTED_SIZE (2 * PATH_SIZE)
#define LOG_TAIL 600

static const int8_t stick_response[100] = {
    0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  0,  1,  1,  1,  1,  1,  1,  2,  2,  2,  2,  3,  3,
    3,  4,  4,  4,  5,  5,  5,  6,  6,  7,  7,  7,  8,  8,  9,  9,  10, 10, 11, 11, 12, 12, 13, 14, 14,
    15, 15, 16, 17, 17, 18, 19, 19, 20, 21, 22, 22, 23, 24, 25, 25, 26, 27, 28, 29, 29, 30, 31, 32, 33,
    34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 54, 55, 56, 57, 58, 60,
};

static const int8_t stick_octagon[8][2] = {
    {105, 0}, {105, 105}, {0, 105}, {-105, 105}, {-105, 0}, {-105, -105}, {0, -105}, {105, -105},
};

static const int8_t square_calibration[8][2] = {
    {127, 0}, {127, 127}, {0, 127}, {-127, 127}, {-127, 0}, {-127, -127}, {0, -127}, {127, -127},
};

typedef struct {
    uint16_t at;
    uint8_t size;
    uint32_t value;
} SaveField;

static const SaveField smb1_defaults[] = {
    {0x588A, 1, 0xFF}, {0x588D, 1, 1},  {0x588E, 1, 2},    {0x588F, 1, 3},  {0x5894, 1, 3},  {0x5895, 1, 0x33},
    {0x5896, 1, 5},    {0x5897, 1, 3},  {0x5898, 1, 1},    {0x589C, 2, 3},  {0x589E, 2, 1},  {0x58A0, 2, 3},
    {0x58A2, 2, 1},    {0x58A4, 2, 3},  {0x58A6, 2, 1},    {0x58A8, 2, 3},  {0x58AA, 2, 1},  {0x58AC, 2, 3},
    {0x58AE, 2, 1},    {0x58CC, 2, 3},  {0x58CE, 2, 1},    {0x58E4, 4, 6},  {0x58E8, 1, 5},  {0x58E9, 1, 5},
    {0x58EA, 1, 4},    {0x58EB, 1, 3},  {0x58EC, 1, 4},    {0x58ED, 1, 2},  {0x58F2, 1, 10}, {0x5AF7, 1, 3},
    {0x5AF9, 1, 3},    {0x5AFA, 1, 2},  {0x5AFC, 4, 0x18},
};

typedef struct {
    int8_t x[STICK_STEPS][STICK_STEPS];
    int8_t y[STICK_STEPS][STICK_STEPS];
    uint8_t set[STICK_STEPS][STICK_STEPS];
} RawStickMap;

typedef struct {
    int game;
    const Replay *replay;
    const char *dolphin;
    const char *iso;
    const char *work;
    const uint8_t *save;
    size_t save_size;
    int tab;
    int index;
    int story;
} Job;

typedef struct {
    uint8_t *polls;
    int count;
} Movie;

static char error_text[PATH_SIZE + 128];

static const char *fail(const char *format, const char *detail)
{
    snprintf(error_text, sizeof error_text, format, detail);
    return error_text;
}

static int quote(char *out, const char *s)
{
#ifdef _WIN32
    if (strpbrk(s, "\"%")) return 0;
    return snprintf(out, QUOTED_SIZE, "\"%s\"", s) < QUOTED_SIZE;
#else
    size_t n = 0;
    out[n++] = '\'';
    for (; *s; s++) {
        if (n + 6 > QUOTED_SIZE) return 0;
        if (*s == '\'') {
            memcpy(out + n, "'\\''", 4);
            n += 4;
        } else {
            out[n++] = *s;
        }
    }
    out[n++] = '\'';
    out[n] = '\0';
    return 1;
#endif
}

static int quote_join(char *out, const char *prefix, const char *dir, const char *name)
{
    char text[PATH_SIZE];
    return snprintf(text, sizeof text, "%s%s/%s", prefix, dir, name) < (int)sizeof text && quote(out, text);
}

static const char *log_failure(const char *what, const char *log_path)
{
    char tail[LOG_TAIL + 1] = "";
    FILE *f = fopen(log_path, "rb");
    if (f) {
        long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
        if (size > LOG_TAIL) fseek(f, size - LOG_TAIL, SEEK_SET);
        else fseek(f, 0, SEEK_SET);
        size_t n = fread(tail, 1, LOG_TAIL, f);
        tail[n] = '\0';
        fclose(f);
    }
    snprintf(error_text, sizeof error_text, "%s%s%s", what, *tail ? ":\n" : "", tail);
    return error_text;
}

static int stick_response_at(int r)
{
    int n = r < 0 ? -r : r;
    if (n > 99) n = 99;
    return r < 0 ? -stick_response[n] : stick_response[n];
}

static void calibrate(int *x, int *y)
{
    for (int i = 0; i < 8; i++) {
        int j = (i + 1) % 8;
        float ax = square_calibration[i][0], ay = square_calibration[i][1];
        float bx = square_calibration[j][0], by = square_calibration[j][1];
        float det = ax * by - bx * ay;
        if (fabsf(det) < FLT_EPSILON) continue;
        det = 1.0f / det;
        float u = (by * (float)*x - bx * (float)*y) * det;
        float v = (-ay * (float)*x + ax * (float)*y) * det;
        if (u < 0.0f || v < 0.0f) continue;
        int rx = (int)(u * stick_octagon[i][0] + v * stick_octagon[j][0]);
        int ry = (int)(u * stick_octagon[i][1] + v * stick_octagon[j][1]);
        *x = stick_response_at(rx);
        *y = stick_response_at(ry);
        return;
    }
}

static void raw_stick_map(RawStickMap *map)
{
    memset(map, 0, sizeof *map);
    for (int rx = -PAD_RAW_MAX; rx <= PAD_RAW_MAX; rx++) {
        for (int ry = -PAD_RAW_MAX; ry <= PAD_RAW_MAX; ry++) {
            int x = rx, y = ry;
            calibrate(&x, &y);
            if (x < -STICK_MAX || x > STICK_MAX || y < -STICK_MAX || y > STICK_MAX) continue;
            int a = x + STICK_MAX, b = y + STICK_MAX;
            int old = map->x[a][b] * map->x[a][b] + map->y[a][b] * map->y[a][b];
            if (map->set[a][b] && rx * rx + ry * ry >= old) continue;
            map->x[a][b] = (int8_t)rx;
            map->y[a][b] = (int8_t)ry;
            map->set[a][b] = 1;
        }
    }
}

static const char *movie_alloc(Movie *movie, int count)
{
    movie->count = count;
    movie->polls = calloc((size_t)count, DTM_POLL_SIZE);
    if (!movie->polls) return "out of memory";
    for (int i = 0; i < count; i++) {
        uint8_t *p = movie->polls + (size_t)i * DTM_POLL_SIZE;
        p[1] = PAD_CONNECTED >> 8;
        for (int k = DTM_POLL_STICK_X; k < DTM_POLL_SIZE; k++) p[k] = DTM_STICK_CENTER;
    }
    return NULL;
}

static void pad(Movie *movie, int at, int buttons, int x, int y)
{
    if (at < 0 || at >= movie->count) return;
    uint8_t *p = movie->polls + (size_t)at * DTM_POLL_SIZE;
    p[DTM_POLL_BUTTONS] = (uint8_t)(buttons & 0xFF);
    p[DTM_POLL_BUTTONS + 1] = (uint8_t)((buttons | PAD_CONNECTED) >> 8);
    p[DTM_POLL_STICK_X] = (uint8_t)(DTM_STICK_CENTER + x);
    p[DTM_POLL_STICK_X + 1] = (uint8_t)(DTM_STICK_CENTER + y);
}

static void press(Movie *movie, int at, int buttons, int x, int y)
{
    for (int i = 0; i < PRESS_POLLS; i++) pad(movie, at + i, buttons, x, y);
}

static void le64(uint8_t *p, uint64_t n)
{
    for (int i = 0; i < 8; i++) p[i] = (uint8_t)(n >> 8 * i);
}

static const char *movie_write(const Movie *movie, int game, const char *path)
{
    uint8_t header[DTM_HEADER_SIZE] = {'D', 'T', 'M', 0x1A};
    memcpy(header + DTM_GAME_ID, game == GAME_SMB1 ? "GMBE8P" : "GM2E8P", 6);
    header[DTM_CONTROLLERS] = 1;
    le64(header + DTM_FRAME_COUNT, (uint64_t)(movie->count + 1) / POLLS_PER_FRAME);
    le64(header + DTM_INPUT_COUNT, (uint64_t)movie->count);
    le64(header + DTM_TICK_COUNT, UINT64_MAX);
    FILE *f = fopen(path, "wb");
    if (!f) return fail("cannot create %s", path);
    int ok = fwrite(header, 1, sizeof header, f) == sizeof header &&
             fwrite(movie->polls, DTM_POLL_SIZE, (size_t)movie->count, f) == (size_t)movie->count;
    if (fclose(f) != 0 || !ok) return fail("cannot write %s", path);
    return NULL;
}

static int route_smb1(Movie *movie, const Job *job)
{
    for (int i = 500; i < 1800; i++)
        if (i % 90 < PRESS_POLLS) pad(movie, i, PAD_B, 0, 0);
    press(movie, 1900, PAD_START, 0, 0);
    press(movie, 2100, PAD_START, 0, 0);
    press(movie, 2600, PAD_START, 0, 0);
    for (int i = 2800; i < 3350; i++)
        if (i % 90 < PRESS_POLLS) pad(movie, i, PAD_A, 0, 0);
    for (int i = 0; i < job->replay->character; i++) press(movie, 3400 + 30 * i, 0, PAD_RAW_MAX, 0);
    press(movie, 3540, PAD_A, 0, 0);
    int at = 3840;
    int right = job->tab, left = 0;
    if (right > 3) {
        left = 7 - right;
        right = 0;
    }
    for (int i = 0; i < right; i++, at += 80) press(movie, at, PAD_R, 0, 0);
    for (int i = 0; i < left; i++, at += 80) press(movie, at, PAD_L, 0, 0);
    for (int i = 0; i < job->index % 10; i++, at += 40) press(movie, at, 0, PAD_RAW_MAX, 0);
    for (int i = 0; i < job->index / 10; i++, at += 40) press(movie, at, 0, 0, -PAD_RAW_MAX);
    press(movie, at + 160, PAD_A, 0, 0);
    return at + 160 + PRESS_POLLS;
}

static int route_smb2(Movie *movie, const Job *job)
{
    press(movie, 1100, PAD_START, 0, 0);
    press(movie, 1426, PAD_START, 0, 0);
    press(movie, 1546, PAD_A, 0, 0);
    press(movie, 1666, PAD_START, 0, 0);
    press(movie, 1786, PAD_A, 0, 0);
    int d = SMB2_SAVE_MENU_DELAY;
    press(movie, d + 1700, PAD_A, 0, 0);
    press(movie, d + 2100, PAD_RIGHT, 0, 0);
    press(movie, d + 2250, PAD_RIGHT, 0, 0);
    press(movie, d + 2400, PAD_A, 0, 0);
    for (int i = 0; i < job->replay->character; i++) press(movie, d + 2600 + 50 * i, PAD_RIGHT, 0, 0);
    press(movie, d + 2850, PAD_A, 0, 0);
    if (job->story) {
        press(movie, d + 3192, PAD_B, 0, 0);
        press(movie, d + 3392, PAD_B, 0, 0);
        press(movie, d + 3592, PAD_LEFT, 0, 0);
        press(movie, d + 3742, PAD_LEFT, 0, 0);
        press(movie, d + 3892, PAD_A, 0, 0);
        press(movie, d + 4492, PAD_A, 0, 0);
        press(movie, d + 5400, PAD_A, 0, 0);
        return d + 5400 + PRESS_POLLS;
    }
    for (int i = 0; i < job->tab; i++) press(movie, d + 3200 + 50 * i, PAD_RIGHT, 0, 0);
    press(movie, d + 3700, PAD_A, 0, 0);
    int k = 0;
    for (int i = 0; i < job->index % 10; i++) press(movie, d + 3950 + 50 * k++, PAD_RIGHT, 0, 0);
    for (int i = 0; i < job->index / 10; i++) press(movie, d + 3950 + 50 * k++, PAD_DOWN, 0, 0);
    press(movie, d + 4750, PAD_A, 0, 0);
    return d + 4750 + PRESS_POLLS;
}

int video_make_dir(const char *path)
{
#ifdef _WIN32
    return _mkdir(path) == 0 || errno == EEXIST;
#else
    struct stat st;
    return mkdir(path, 0755) == 0 || (stat(path, &st) == 0 && S_ISDIR(st.st_mode));
#endif
}

static int join(char *out, const char *dir, const char *name)
{
    return snprintf(out, PATH_SIZE, "%s/%s", dir, name) < PATH_SIZE;
}

static const char *write_file(const char *path, const void *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    if (!f) return fail("cannot create %s", path);
    int ok = fwrite(data, 1, size, f) == size;
    if (fclose(f) != 0 || !ok) return fail("cannot write %s", path);
    return NULL;
}

static const char *write_user(const Job *job, const char *dir)
{
    char user[PATH_SIZE], path[PATH_SIZE], config[1024];
    if (!join(user, dir, "User")) return "work path is too long";
    const char *dirs[] = {"", "/Config", "/GC", "/GC/USA", "/GC/USA/Card A"};
    for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
        if (snprintf(path, sizeof path, "%s%s", user, dirs[i]) >= PATH_SIZE) return "work path is too long";
        if (!video_make_dir(path)) return fail("cannot create %s", path);
    }
    int n = snprintf(config, sizeof config,
                     "[Core]\nCPUThread = False\nCPUCore = %d\nFPRF = True\nSkipIPL = True\nDSPHLE = True\n"
                     "SlotA = 8\nSlotB = 255\nSIDevice0 = 6\nSIDevice1 = 0\nSIDevice2 = 0\nSIDevice3 = 0\n"
                     "EnableCheats = False\n[Analytics]\nEnabled = False\nPermissionAsked = True\n"
                     "[Interface]\nConfirmStop = False\nUsePanicHandlers = False\n[DSP]\nVolume = 0\nBackend = No Audio Output\nDumpAudioSilent = True\n",
                     DOLPHIN_JIT);
    const char *err;
    if (!join(path, user, "Config/Dolphin.ini")) return "work path is too long";
    if ((err = write_file(path, config, (size_t)n))) return err;
    static const char gfx[] = "[Settings]\nDumpFormat = " DUMP_FORMAT "\nDumpCodec = ffv1\n";
    if (!join(path, user, "Config/GFX.ini")) return "work path is too long";
    if ((err = write_file(path, gfx, sizeof gfx - 1))) return err;
    const char *card = job->game == GAME_SMB1 ? "GC/USA/Card A/8P-GMBE-super_monkey_ball.sys.gci"
                                              : "GC/USA/Card A/8P-GM2E-super_monkey_ball_2.dat.gci";
    if (!join(path, user, card)) return "work path is too long";
    return write_file(path, job->save, job->save_size);
}

static const char *write_polls(const Movie *movie, const char *dir, const char *name, char *path)
{
    if (!join(path, dir, name)) return "work path is too long";
    return write_file(path, movie->polls, (size_t)movie->count * DTM_POLL_SIZE);
}

static FILE *open_command(const char *command, const char *mode)
{
#ifdef _WIN32
    char wrapped[8 * QUOTED_SIZE + 3];
    if (snprintf(wrapped, sizeof wrapped, "\"%s\"", command) >= (int)sizeof wrapped) return NULL;
    return popen(wrapped, mode[0] == 'w' ? "wb" : mode);
#else
    if (mode[0] == 'w') signal(SIGPIPE, SIG_IGN);
    FILE *f = popen(command, mode);
    if (!f) signal(SIGPIPE, SIG_DFL);
    return f;
#endif
}

static int close_command(FILE *f)
{
    int status = pclose(f);
#ifndef _WIN32
    signal(SIGPIPE, SIG_DFL);
#endif
    return status;
}

static const char *run_dolphin(const Job *job, const char *extra, int *watch_frames, int watch_capacity,
                               int *watch_count, int *dump_frame)
{
    char dolphin[QUOTED_SIZE], iso[QUOTED_SIZE], movie[QUOTED_SIZE], user[QUOTED_SIZE], log[QUOTED_SIZE];
    char log_path[PATH_SIZE], command[8 * QUOTED_SIZE];
    if (!join(log_path, job->work, "dolphin.log")) return "work path is too long";
    if (!quote(dolphin, job->dolphin) || !quote(iso, job->iso) || !quote_join(movie, "", job->work, "movie.dtm") ||
        !quote_join(user, "", job->work, "User") || !quote(log, log_path))
        return "a path contains characters that can't be passed to Dolphin";
    if (snprintf(command, sizeof command,
                 "%s --platform headless -v " DOLPHIN_BACKEND " -u %s -e %s -m %s "
                 "-C Dolphin.Core.EmulationSpeed=0 -C Dolphin.Movie.DumpFramesSilent=True %s 2>%s",
                 dolphin, user, iso, movie, extra, log) >= (int)sizeof command)
        return "Dolphin command is too long";
    FILE *out = open_command(command, "r");
    if (!out) return "cannot run Dolphin";
    char line[256];
    *watch_count = 0;
    while (fgets(line, sizeof line, out)) {
        int poll, value;
        if (sscanf(line, "watch %d %d", &poll, &value) == 2 && *watch_count < watch_capacity)
            watch_frames[(*watch_count)++] = value;
        else if (sscanf(line, "dump %d", &value) == 1)
            *dump_frame = value;
    }
    if (close_command(out) != 0) return log_failure("Dolphin failed", log_path);
    return NULL;
}

static const char *find_dump(const char *dir, const char *sub, const char *suffix, char *path)
{
    char frames[PATH_SIZE];
    if (!join(frames, dir, sub)) return "work path is too long";
#ifdef _WIN32
    char pattern[PATH_SIZE], wildcard[64];
    WIN32_FIND_DATAA found;
    snprintf(wildcard, sizeof wildcard, "*%s", suffix);
    if (!join(pattern, frames, wildcard)) return "work path is too long";
    HANDLE h = FindFirstFileA(pattern, &found);
    if (h == INVALID_HANDLE_VALUE) return "Dolphin wrote no dump";
    FindClose(h);
    if (!join(path, frames, found.cFileName)) return "work path is too long";
    return NULL;
#else
    DIR *d = opendir(frames);
    if (!d) return "Dolphin wrote no dump";
    struct dirent *e;
    const char *err = "Dolphin wrote no dump";
    while ((e = readdir(d))) {
        size_t n = strlen(e->d_name), m = strlen(suffix);
        if (n < m || strcmp(e->d_name + n - m, suffix) != 0) continue;
        err = join(path, frames, e->d_name) ? NULL : "work path is too long";
        break;
    }
    closedir(d);
    return err;
#endif
}

static const char *exe_dir(char *out)
{
#if defined(__APPLE__)
    uint32_t size = PATH_SIZE;
    if (_NSGetExecutablePath(out, &size) != 0) return "cannot find the monkeysee executable";
#elif defined(_WIN32)
    DWORD n = GetModuleFileNameA(NULL, out, PATH_SIZE);
    if (n == 0 || n >= PATH_SIZE) return "cannot find the monkeysee executable";
#else
    ssize_t n = readlink("/proc/self/exe", out, PATH_SIZE - 1);
    if (n <= 0) return "cannot find the monkeysee executable";
    out[n] = '\0';
#endif
    char *slash = strrchr(out, '/');
#ifdef _WIN32
    char *back = strrchr(out, '\\');
    if (!slash || (back && back > slash)) slash = back;
#endif
    if (!slash) return "cannot find the monkeysee executable";
    *slash = '\0';
    return NULL;
}

static void ffmpeg_program(char *out)
{
    char dir[PATH_SIZE], path[PATH_SIZE];
    FILE *f = NULL;
    if (!exe_dir(dir) && join(path, dir, FFMPEG_NAME) && quote(out, path)) f = fopen(path, "rb");
    if (f) fclose(f);
    else strcpy(out, "ffmpeg");
}

static const char *build_movies(const Job *job, const RecoveredFrame *inputs, int count, int *route_end)
{
    RawStickMap *map = malloc(sizeof *map);
    Movie base = {0}, retry = {0}, play = {0};
    int tail = TAIL_FRAMES + STOP_MARGIN_FRAMES;
    const char *err = map ? NULL : "out of memory";
    if (!err) err = movie_alloc(&base, LEAD_POLLS + POLLS_PER_FRAME * (count + tail));
    if (!err) err = movie_alloc(&retry, RETRY_CONFIRM + PRESS_POLLS);
    if (!err) err = movie_alloc(&play, POLLS_PER_FRAME * (count - 1 + tail));
    if (!err) {
        raw_stick_map(map);
        *route_end = job->game == GAME_SMB1 ? route_smb1(&base, job) : route_smb2(&base, job);
        press(&retry, RETRY_PAUSE, PAD_START, 0, 0);
        press(&retry, RETRY_DOWN, PAD_DOWN, 0, 0);
        press(&retry, RETRY_CONFIRM, PAD_A, 0, 0);
    }
    for (int i = 1; i < count && !err; i++) {
        StickInput s = inputs[i].input_applied ? inputs[i].stick : (StickInput){0, 0};
        int a = s.x + STICK_MAX, b = s.y + STICK_MAX;
        if (!map->set[a][b]) err = "a recovered input has no raw controller value";
        for (int k = 0; k < POLLS_PER_FRAME && !err; k++)
            pad(&play, POLLS_PER_FRAME * (i - 1) + k, 0, map->x[a][b], map->y[a][b]);
    }
    char path[PATH_SIZE];
    if (!err) err = join(path, job->work, "movie.dtm") ? movie_write(&base, job->game, path) : "work path is too long";
    if (!err) err = write_polls(&retry, job->work, "retry.bin", path);
    if (!err) err = write_polls(&play, job->work, "play.bin", path);
    free(map);
    free(base.polls);
    free(retry.polls);
    free(play.polls);
    return err;
}

static const char *pipe_overlay(const char *command, const char *label, const RecoveredFrame *inputs, int count,
                                int wide)
{
    size_t size = wide ? (size_t)OVERLAY_WIDE_WIDTH * OVERLAY_WIDE_HEIGHT : (size_t)OVERLAY_WIDTH * OVERLAY_HEIGHT;
    Overlay overlay;
    const char *err = overlay_init(&overlay, wide, inputs, count);
    if (err) return err;
    uint8_t *pixels = malloc(size * 4);
    FILE *ffmpeg = pixels ? open_command(command, "w") : NULL;
    if (!ffmpeg) {
        free(pixels);
        overlay_free(&overlay);
        return pixels ? "cannot run ffmpeg" : "out of memory";
    }
    int ok = 1;
    for (int i = 0; i < count && ok; i++) {
        overlay_draw(&overlay, pixels, inputs, count, i, label);
        ok = fwrite(pixels, 4, size, ffmpeg) == size;
    }
    free(pixels);
    overlay_free(&overlay);
    int status = close_command(ffmpeg);
    if (status != 0 || !ok) return "ffmpeg failed; is it installed?";
    return NULL;
}

static const char *encode(const Job *job, const char *dump, const char *dsp, const char *dtk, double start,
                          const RecoveredFrame *inputs, int count, int ready_frames, int wide, const char *out_path)
{
    int frames = ready_frames + count + TAIL_FRAMES;
    int width = wide ? OVERLAY_WIDE_WIDTH : OVERLAY_WIDTH, height = wide ? OVERLAY_WIDE_HEIGHT : OVERLAY_HEIGHT;
    const char *layout = wide ? "scale=1440:1080:flags=lanczos,pad=1920:1080:480:0:black[g];[g][o]overlay=0:0"
                              : "scale=640:480:flags=lanczos,pad=640:740:0:0:black[g];[g][o]overlay=0:480";
    char ffmpeg_q[QUOTED_SIZE], dump_q[QUOTED_SIZE], dsp_q[QUOTED_SIZE], dtk_q[QUOTED_SIZE], out_q[QUOTED_SIZE];
    char command[8 * QUOTED_SIZE];
    ffmpeg_program(ffmpeg_q);
    if (!quote(dump_q, dump) || !quote(dsp_q, dsp) || !quote(dtk_q, dtk) || !quote(out_q, out_path))
        return "a path contains characters that can't be passed to ffmpeg";
    if (snprintf(command, sizeof command,
                 "%s -loglevel error -y -i %s -f rawvideo -pix_fmt rgba -s %dx%d -r 60 -i - "
                 "-i %s -i %s "
                 "-filter_complex \"[1]settb=1/60,setpts=N,tpad=start=%d:start_mode=clone:stop=-1:stop_mode=clone[o];"
                 "[0]select='gte(t\\,%.6f)',settb=1/60,setpts=N,%s,format=yuv420p[v];"
                 "[2][3]amix=inputs=2:duration=longest:normalize=0,alimiter=limit=0.9,atrim=start=%.6f,asetpts=PTS-STARTPTS,"
                 "atempo=%.9f,apad,atrim=duration=%.6f[a]\" "
                 "-map [v] -map [a] -frames:v %d -r 60 -c:v libx264 -crf 18 -c:a aac -b:a 192k %s",
                 ffmpeg_q, dump_q, width, height, dsp_q, dtk_q, ready_frames, start, layout, start, 60.0 / VI_RATE,
                 frames / 60.0, frames, out_q) >= (int)sizeof command)
        return "ffmpeg command is too long";
    return pipe_overlay(command, job->replay->label, inputs, count, wide);
}

static const char *record(const Job *job, const RecoveredFrame *inputs, int count, int ready_frames, int wide,
                          const char *out_path)
{
    int retry = ready_frames == SIM_READY_RETRY, route_end = 0;
    const char *err = write_user(job, job->work);
    if (!err) err = build_movies(job, inputs, count, &route_end);
    if (err) return err;
    char extra[3 * QUOTED_SIZE], first[QUOTED_SIZE], second[QUOTED_SIZE], dump[PATH_SIZE], dsp[PATH_SIZE], dtk[PATH_SIZE];
    const char *watch_spec = job->game == GAME_SMB1 ? SMB1_SUBMODE_WATCH : SMB2_SUBMODE_WATCH;
    int dump_frame = -1, n;
    if (retry) {
        if (!quote_join(first, "1:", job->work, "retry.bin") || !quote_join(second, "2:", job->work, "play.bin"))
            return "work path is too long";
        n = snprintf(extra, sizeof extra, "--watch %s --splice %s --splice %s --dump-after-watch 1 --stop-after-splices",
                     watch_spec, first, second);
    } else {
        if (!quote_join(first, "1:", job->work, "play.bin")) return "work path is too long";
        dump_frame = route_end / POLLS_PER_FRAME;
        n = snprintf(extra, sizeof extra, "--watch %s --splice %s --dump-from-frame %d --stop-after-splices", watch_spec,
                     first, dump_frame);
    }
    if (n >= (int)sizeof extra) return "work path is too long";
    int watch[4], found;
    if ((err = run_dolphin(job, extra, watch, 4, &found, &dump_frame))) return err;
    if (found < 1 + retry) return "Dolphin never reached the stage; the menu route failed";
    if (dump_frame < 0) return "Dolphin never reported where its recording started";
    int skip = watch[retry] - ready_frames + DUMP_DELAY_FRAMES - dump_frame;
    if (skip < 0) return "Dolphin started recording too late";
    if ((err = find_dump(job->work, "User/Dump/Frames", "." DUMP_FORMAT, dump))) return err;
    if ((err = find_dump(job->work, "User/Dump/Audio", "_dspdump.wav", dsp))) return err;
    if ((err = find_dump(job->work, "User/Dump/Audio", "_dtkdump.wav", dtk))) return err;
    return encode(job, dump, dsp, dtk, (skip - 0.5) / VI_RATE, inputs, count, ready_frames, wide, out_path);
}

static void put_be16(uint8_t *p, uint16_t n)
{
    p[0] = (uint8_t)(n >> 8);
    p[1] = (uint8_t)n;
}

static void put_be32(uint8_t *p, uint32_t n)
{
    put_be16(p, (uint16_t)(n >> 16));
    put_be16(p + 2, (uint16_t)n);
}

static void make_gci(uint8_t *gci, const char *game_id, const char *name, int blocks, uint32_t image,
                     uint32_t comment, const char *title)
{
    memcpy(gci + GCI_GAME_ID, game_id, 6);
    gci[GCI_UNUSED] = 0xFF;
    strncpy((char *)gci + GCI_FILE_NAME, name, GCI_FILE_NAME_SIZE);
    put_be32(gci + GCI_IMAGE, image);
    gci[GCI_PERMISSIONS] = GCI_PUBLIC;
    put_be16(gci + GCI_BLOCKS, (uint16_t)blocks);
    put_be16(gci + GCI_UNUSED2, 0xFFFF);
    put_be32(gci + GCI_COMMENT, comment);
    uint8_t *f = gci + GCI_HEADER;
    strncpy((char *)f + comment, title, GCI_COMMENT_SIZE);
    strncpy((char *)f + comment + GCI_COMMENT_SIZE, "Game Data", GCI_COMMENT_SIZE);
}

static const char *make_smb1_save(Job *job, uint8_t *gci)
{
    const Replay *r = job->replay;
    job->tab = r->flags & REPLAY_MASTER ? 6 : r->flags & REPLAY_EXTRA ? 3 + r->difficulty : r->difficulty;
    job->index = r->floor - 1;
    if (r->difficulty > 2 || job->index < 0 || job->index >= 50 || r->character > 3)
        return "unsupported practice stage";
    make_gci(gci, "GMBE8P", "super_monkey_ball.sys", SMB1_SAVE_BLOCKS, SMB1_SAVE_IMAGE, SMB1_SAVE_COMMENT,
             "Super Monkey Ball");
    uint8_t *f = gci + GCI_HEADER;
    put_be16(f + SAVE_VERSION, SMB1_SAVE_VERSION_USA);
    for (int i = 0; i < CALIBRATED_PADS; i++)
        memcpy(f + SMB1_SAVE_CALIBRATION + CALIBRATION_SIZE * i, square_calibration, CALIBRATION_SIZE);
    memset(f + SMB1_SAVE_VISITED_FLOORS, 0xFF, SMB1_SAVE_VISITED_FLOORS_SIZE);
    for (size_t i = 0; i < sizeof smb1_defaults / sizeof smb1_defaults[0]; i++) {
        const SaveField *d = &smb1_defaults[i];
        if (d->size == 1) f[d->at] = (uint8_t)d->value;
        else if (d->size == 2) put_be16(f + d->at, (uint16_t)d->value);
        else put_be32(f + d->at, d->value);
    }
    f[SMB1_SAVE_MODE_CURSOR] = SMB1_MODE_PRACTICE;
    f[SMB1_SAVE_MUSIC_VOLUME] = SMB1_DEFAULT_MUSIC_VOLUME;
    f[SMB1_SAVE_SOUND_VOLUME] = SMB1_DEFAULT_SOUND_VOLUME;
    put_be16(f, crc16(f + 2, SMB1_SAVE_CHECKED - 2));
    job->save_size = SMB1_SAVE_SIZE;
    return NULL;
}

static const char *make_smb2_save(Job *job, uint8_t *gci)
{
    const Replay *r = job->replay;
    job->story = (r->flags & REPLAY_STORY) != 0;
    job->tab = r->flags & REPLAY_MASTER ? 6 + ((r->flags & REPLAY_MASTER_EXTRA) != 0)
               : r->flags & REPLAY_EXTRA ? 3 + r->difficulty
                                         : r->difficulty;
    job->index = r->floor - 1;
    if (job->story ? r->difficulty > 9 || r->floor >= SMB2_STORY_STAGES || r->character > 3
                   : r->difficulty > 2 || job->index < 0 || job->index >= 50 || r->character > 3)
        return "unsupported stage";
    make_gci(gci, "GM2E8P", "super_monkey_ball_2.dat", SMB2_SAVE_BLOCKS, SMB2_SAVE_IMAGE, SMB2_SAVE_COMMENT,
             "Super Monkey Ball 2");
    uint8_t *f = gci + GCI_HEADER;
    put_be16(f + SAVE_VERSION, SMB2_SAVE_VERSION_USA);
    memset(f + SMB2_SAVE_STORY_UNLOCKS, 0xFF, SMB2_SAVE_STORY_UNLOCKS_SIZE);
    memset(f + SMB2_SAVE_CHALLENGE_UNLOCKS, 0xFF, SMB2_SAVE_CHALLENGE_UNLOCKS_SIZE);
    for (int i = 0; i < CALIBRATED_PADS; i++)
        memcpy(f + SMB2_SAVE_CALIBRATION + CALIBRATION_SIZE * i, square_calibration, CALIBRATION_SIZE);
    if (job->story) {
        uint8_t *story = f + SMB2_SAVE_STORY_FILE;
        story[SMB2_STORY_WORLD] = r->difficulty;
        story[SMB2_STORY_BEATEN_COUNT] = SMB2_STORY_STAGES - 1;
        for (int i = 0, k = 0; i < SMB2_STORY_STAGES; i++)
            if (i != r->floor) story[SMB2_STORY_BEATEN + k++] = (uint8_t)i;
    }
    put_be16(f, crc16(f + 2, SMB2_SAVE_CHECKED - 2));
    job->save_size = SMB2_SAVE_SIZE;
    return NULL;
}

#ifdef _WIN32
int video_temp_dir(char *work)
{
    char tmp[MAX_PATH + 1];
    DWORD n = GetTempPathA(sizeof tmp, tmp);
    if (n == 0 || n > MAX_PATH) return 0;
    for (unsigned i = 0; i < 1000; i++) {
        if (snprintf(work, PATH_SIZE, "%smonkeysee-%lu-%u", tmp, (unsigned long)GetCurrentProcessId(), i) >= PATH_SIZE)
            return 0;
        if (CreateDirectoryA(work, NULL)) return 1;
        if (GetLastError() != ERROR_ALREADY_EXISTS) return 0;
    }
    return 0;
}

void video_remove_dir(const char *work)
{
    char pattern[PATH_SIZE], path[PATH_SIZE];
    WIN32_FIND_DATAA found;
    if (snprintf(pattern, sizeof pattern, "%s\\*", work) >= (int)sizeof pattern) return;
    HANDLE h = FindFirstFileA(pattern, &found);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(found.cFileName, ".") == 0 || strcmp(found.cFileName, "..") == 0) continue;
            if (snprintf(path, sizeof path, "%s\\%s", work, found.cFileName) >= (int)sizeof path) continue;
            if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) video_remove_dir(path);
            else DeleteFileA(path);
        } while (FindNextFileA(h, &found));
        FindClose(h);
    }
    RemoveDirectoryA(work);
}
#else
static int remove_entry(const char *path, const struct stat *st, int type, struct FTW *ftw)
{
    (void)st;
    (void)type;
    (void)ftw;
    return remove(path);
}

int video_temp_dir(char *work)
{
    const char *tmp = getenv("TMPDIR");
    if (snprintf(work, PATH_SIZE, "%s/monkeysee-XXXXXX", tmp && *tmp ? tmp : "/tmp") >= PATH_SIZE) return 0;
    return mkdtemp(work) != NULL;
}

void video_remove_dir(const char *work)
{
    nftw(work, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}
#endif

const char *video_combine(const char *const *paths, int count, const char *out_path)
{
    char ffmpeg_q[QUOTED_SIZE], out_q[QUOTED_SIZE], command[3 * QUOTED_SIZE];
    if (count < 1) return "no videos to combine";
    ffmpeg_program(ffmpeg_q);
    if (!quote(out_q, out_path)) return "the output path contains characters that can't be passed to ffmpeg";
    if (snprintf(command, sizeof command,
                 "%s -loglevel error -y -f concat -safe 0 -protocol_whitelist file,pipe,fd -i - -c copy %s", ffmpeg_q,
                 out_q) >=
        (int)sizeof command)
        return "ffmpeg command is too long";
    FILE *ffmpeg = open_command(command, "w");
    if (!ffmpeg) return "cannot run ffmpeg";
    for (int i = 0; i < count; i++) {
        fputs("file 'file:", ffmpeg);
        for (const char *c = paths[i]; *c; c++) {
            if (*c == '\'') fputs("'\\''", ffmpeg);
            else fputc(*c, ffmpeg);
        }
        fputs("'\n", ffmpeg);
    }
    int ok = !ferror(ffmpeg);
    if (close_command(ffmpeg) != 0 || !ok) return "ffmpeg could not combine the videos";
    return NULL;
}

const char *video_record(const char *iso_path, const Replay *replay, const RecoveredFrame *inputs, int count,
                         int ready_frames, int wide, const char *out_path)
{
    static uint8_t gci[SMB1_SAVE_SIZE];
    char dolphin[PATH_SIZE], dir[PATH_SIZE], work[PATH_SIZE];
    const char *err = exe_dir(dir);
    if (err) return err;
    if (!join(dolphin, dir, DOLPHIN_NAME)) return "Dolphin path is too long";
    FILE *f = fopen(dolphin, "rb");
    if (!f) return fail("bundled Dolphin not found at %s; configure with MONKEYSEE_DOLPHIN=ON and build the dolphin target", dolphin);
    fclose(f);
    if (count < 1) return "no recovered inputs to record";
    char id[4];
    f = fopen(iso_path, "rb");
    int usa = f && fread(id, 1, sizeof id, f) == sizeof id && id[3] == 'E';
    if (f) fclose(f);
    if (!usa) return "video export needs a US (NTSC-U) disc";
    Job job = {0};
    job.game = replay->game;
    job.replay = replay;
    job.dolphin = dolphin;
    job.iso = iso_path;
    job.save = gci;
    memset(gci, 0, sizeof gci);
    err = replay->game == GAME_SMB1 ? make_smb1_save(&job, gci) : make_smb2_save(&job, gci);
    if (err) return err;
    if (!video_temp_dir(work)) return "cannot create a temporary work directory";
    job.work = work;
    err = record(&job, inputs, count, ready_frames, wide, out_path);
    video_remove_dir(work);
    return err;
}

const char *video_encode(int width, int height, int frames, VideoDraw draw, void *data, const char *out_path)
{
    char ffmpeg_q[QUOTED_SIZE], out_q[QUOTED_SIZE], command[3 * QUOTED_SIZE];
    if (frames < 1) return "no frames to encode";
    ffmpeg_program(ffmpeg_q);
    if (!quote(out_q, out_path)) return "the output path contains characters that can't be passed to ffmpeg";
    if (snprintf(command, sizeof command,
                 "%s -loglevel error -y -f rawvideo -pix_fmt rgba -s %dx%d -r 60 -i - "
                 "-c:v libx264 -crf 18 -pix_fmt yuv420p %s",
                 ffmpeg_q, width, height, out_q) >= (int)sizeof command)
        return "ffmpeg command is too long";
    size_t size = (size_t)width * height;
    uint8_t *pixels = calloc(size, 4);
    if (!pixels) return "out of memory";
    FILE *ffmpeg = open_command(command, "w");
    if (!ffmpeg) {
        free(pixels);
        return "cannot run ffmpeg";
    }
    const char *err = NULL;
    int ok = 1;
    for (int i = 0; i < frames && ok && !err; i++) {
        err = draw(data, i, pixels);
        if (!err) ok = fwrite(pixels, 4, size, ffmpeg) == size;
    }
    free(pixels);
    int status = close_command(ffmpeg);
    if (err) return err;
    if (status != 0 || !ok) return "ffmpeg failed; is it installed?";
    return NULL;
}

typedef struct {
    Overlay overlay;
    const Replay *replay;
    const RecoveredFrame *inputs;
    int count;
} InputsVideo;

static const char *draw_inputs(void *data, int frame, uint8_t *pixels)
{
    const InputsVideo *v = data;
    overlay_draw(&v->overlay, pixels, v->inputs, v->count, frame, v->replay->label);
    return NULL;
}

const char *video_inputs(const Replay *replay, const RecoveredFrame *inputs, int count, int wide, const char *out_path)
{
    InputsVideo v = {.replay = replay, .inputs = inputs, .count = count};
    const char *err = overlay_init(&v.overlay, wide, inputs, count);
    if (!err) err = video_encode(v.overlay.width, v.overlay.height, count, draw_inputs, &v, out_path);
    overlay_free(&v.overlay);
    return err;
}
