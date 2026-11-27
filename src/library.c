#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

#include "iso.h"
#include "library.h"

static char error_text[LIBRARY_PATH_SIZE + 128];

static const char *fail(const char *format, const char *path)
{
    snprintf(error_text, sizeof error_text, format, path);
    return error_text;
}

static const char *read_file(const char *path, uint8_t **out, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return fail("cannot open %s", path);
    uint8_t *buf = NULL;
    long len = -1;
    if (fseek(f, 0, SEEK_END) == 0) len = ftell(f);
    if (len >= 0 && fseek(f, 0, SEEK_SET) == 0) buf = malloc(len ? (size_t)len : 1);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return fail("cannot read %s", path);
    }
    fclose(f);
    *out = buf;
    *size = (size_t)len;
    return NULL;
}

const char *library_load_card(const char *path, Card *card)
{
    uint8_t *buf;
    size_t size;
    const char *err = read_file(path, &buf, &size);
    if (err) return err;
    err = card_parse(buf, size, card);
    free(buf);
    if (!err) return NULL;
    snprintf(error_text, sizeof error_text, "%.*s: %s", LIBRARY_PATH_SIZE, path, err);
    return error_text;
}

static void absolute(char *out, const char *path);

static const char *add_card(Replays *replays, const char *path, int *matched)
{
    Card card;
    const char *err = library_load_card(path, &card);
    if (err) return err;
    int first = replays->count;
    for (int i = 0; i < card.count; i++) {
        if (!replay_game(&card.files[i])) continue;
        if (replays->count == replays->capacity) {
            int grown = replays->capacity ? replays->capacity * 2 : 64;
            Replay *more = realloc(replays->items, (size_t)grown * sizeof *more);
            if (!more) {
                err = "out of memory";
                break;
            }
            replays->items = more;
            replays->capacity = grown;
        }
        Replay *r = &replays->items[replays->count];
        err = replay_parse(&card.files[i], r);
        if (err) {
            fprintf(stderr, "monkeysee: %s: %s: %s\n", path, card.files[i].name, err);
            err = NULL;
            continue;
        }
        if (matched) *matched = 1;
        r->card = replays->card_count;
        int duplicate = 0;
        for (int k = 0; k < replays->count && !duplicate; k++) {
            const Replay *o = &replays->items[k];
            duplicate = o->game == r->game && o->save_time == r->save_time && o->frame_count == r->frame_count &&
                        strcmp(o->name, r->name) == 0;
        }
        if (duplicate) replay_free(r);
        else replays->count++;
    }
    card_free(&card);
    if (!err && replays->count > first) {
        char (*cards)[LIBRARY_PATH_SIZE] = realloc(replays->cards, (size_t)(replays->card_count + 1) * sizeof *cards);
        if (cards) {
            replays->cards = cards;
            absolute(replays->cards[replays->card_count++], path);
        } else err = "out of memory";
    }
    if (err)
        while (replays->count > first) replay_free(&replays->items[--replays->count]);
    return err;
}

static void absolute(char *out, const char *path)
{
#ifdef _WIN32
    if (!_fullpath(out, path, LIBRARY_PATH_SIZE)) snprintf(out, LIBRARY_PATH_SIZE, "%s", path);
#else
    char *full = realpath(path, NULL);
    snprintf(out, LIBRARY_PATH_SIZE, "%s", full ? full : path);
    free(full);
#endif
}

static int add_disc(Discs *discs, const char *path)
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
        absolute(discs->path[game], path);
    }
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

typedef struct {
    Discs *discs;
    Replays *replays;
    int found;
    int matched;
} Search;

static void visit(Search *search, const char *path, const char *name)
{
    if (search->discs && (has_extension(name, "iso") || has_extension(name, "gcm")))
        search->found += add_disc(search->discs, path);
    if (search->replays && (has_extension(name, "gci") || has_extension(name, "raw"))) {
        const char *err = add_card(search->replays, path, &search->matched);
        if (err) fprintf(stderr, "monkeysee: %s\n", err);
    }
}

static int walk_folder(const char *dir, Search *search)
{
    char path[LIBRARY_PATH_SIZE];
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
            if (!(found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) walk_folder(path, search);
        } else {
            visit(search, path, name);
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
        if (S_ISDIR(st.st_mode)) walk_folder(path, search);
        else if (!S_ISLNK(st.st_mode) || (stat(path, &st) == 0 && !S_ISDIR(st.st_mode))) visit(search, path, e->d_name);
    }
    closedir(d);
#endif
    return 1;
}

const char *discs_add(Discs *discs, const char *path)
{
    Search search = {.discs = discs};
    if (walk_folder(path, &search)) {
        if (search.found) return NULL;
        return fail("%s: no Super Monkey Ball 1 or 2 disc image found", path);
    }
    if (add_disc(discs, path)) return NULL;
    return fail("%s: not a Super Monkey Ball 1 or 2 disc image", path);
}

const char *replays_add(Replays *replays, const char *path)
{
    Search search = {.replays = replays};
    if (walk_folder(path, &search)) return NULL;
    return add_card(replays, path, NULL);
}

static int compare_replays(const void *a, const void *b)
{
    return replay_compare(a, b);
}

void replays_sort(Replays *replays)
{
    if (replays->count) qsort(replays->items, (size_t)replays->count, sizeof *replays->items, compare_replays);
}

void replays_free(Replays *replays)
{
    for (int i = 0; i < replays->count; i++) replay_free(&replays->items[i]);
    free(replays->items);
    free(replays->cards);
    memset(replays, 0, sizeof *replays);
}

static const char *remember(Library *library, const char *path, int first)
{
    char full[LIBRARY_PATH_SIZE];
    absolute(full, path);
    int index = 0;
    while (index < library->source_count && strcmp(library->sources[index], full) != 0) index++;
    if (index == library->source_count) {
        char (*more)[LIBRARY_PATH_SIZE] = realloc(library->sources, (size_t)(index + 1) * sizeof *more);
        if (!more) {
            while (library->replays.count > first) replay_free(&library->replays.items[--library->replays.count]);
            return "out of memory";
        }
        library->sources = more;
        memcpy(library->sources[library->source_count++], full, sizeof full);
    }
    for (int i = first; i < library->replays.count; i++) library->replays.items[i].source = index;
    return NULL;
}

const char *library_add(Library *library, const char *path, int kinds)
{
    int first = library->replays.count;
    Search search = {.discs = kinds & LIBRARY_DISCS ? &library->discs : NULL,
                     .replays = kinds & LIBRARY_CARDS ? &library->replays : NULL};
    if (walk_folder(path, &search)) {
        if (library->replays.count > first) return remember(library, path, first);
        if (search.found || search.matched) return NULL;
        if (kinds == LIBRARY_DISCS) return fail("%s: no disc images found", path);
        if (kinds == LIBRARY_CARDS) return fail("%s: no Super Monkey Ball replays found", path);
        return fail("%s: no Super Monkey Ball replays or disc images found", path);
    }
    if ((kinds & LIBRARY_DISCS) && add_disc(&library->discs, path)) return NULL;
    if (!(kinds & LIBRARY_CARDS)) return fail("%s: not a Super Monkey Ball disc image", path);
    const char *err = add_card(&library->replays, path, NULL);
    return err || library->replays.count == first ? err : remember(library, path, first);
}

void library_clear_cards(Library *library)
{
    replays_free(&library->replays);
    free(library->sources);
    library->sources = NULL;
    library->source_count = 0;
}

void library_clear_disc(Library *library, int game)
{
    library->discs.score[game] = 0;
    library->discs.path[game][0] = 0;
}

void library_free(Library *library)
{
    library_clear_cards(library);
    memset(library, 0, sizeof *library);
}
