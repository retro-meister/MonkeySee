#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include "settings.h"

static int settings_dir(char *out, size_t size)
{
#if defined(__EMSCRIPTEN__)
    (void)out;
    (void)size;
    return 0;
#elif defined(_WIN32)
    const char *base = getenv("APPDATA");
    return base && snprintf(out, size, "%s\\MonkeySee", base) < (int)size;
#elif defined(__APPLE__)
    const char *home = getenv("HOME");
    return home && snprintf(out, size, "%s/Library/Application Support/MonkeySee", home) < (int)size;
#else
    const char *base = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (base && base[0]) return snprintf(out, size, "%s/monkeysee", base) < (int)size;
    return home && snprintf(out, size, "%s/.config/monkeysee", home) < (int)size;
#endif
}

static int settings_path(char *out, size_t size, int create)
{
    char dir[LIBRARY_PATH_SIZE];
    if (!settings_dir(dir, sizeof dir)) return 0;
    if (create) {
        for (char *c = dir + 1; ; c++) {
            if (*c != '/' && *c != '\\' && *c != '\0') continue;
            char end = *c;
            *c = '\0';
#ifdef _WIN32
            _mkdir(dir);
#else
            mkdir(dir, 0755);
#endif
            *c = end;
            if (!end) break;
        }
    }
    return snprintf(out, size, "%s/settings.txt", dir) < (int)size;
}

void settings_load(Library *library, int cards)
{
    char path[LIBRARY_PATH_SIZE + 16], line[LIBRARY_PATH_SIZE + 16];
    if (!settings_path(path, sizeof path, 0)) return;
    FILE *f = fopen(path, "r");
    if (!f) return;
    Discs found = {0};
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (strncmp(line, "disc ", 5) == 0) discs_add(&found, line + 5);
        else if (cards && strncmp(line, "card ", 5) == 0) library_add(library, line + 5, LIBRARY_CARDS);
    }
    fclose(f);
    for (int game = GAME_SMB1; game <= GAME_SMB2; game++) {
        if (library->discs.score[game] || !found.score[game]) continue;
        library->discs.score[game] = found.score[game];
        memcpy(library->discs.path[game], found.path[game], sizeof found.path[game]);
    }
}

void settings_save(const Library *library)
{
    char path[LIBRARY_PATH_SIZE + 16];
    if (!settings_path(path, sizeof path, 1)) return;
    FILE *f = fopen(path, "w");
    if (!f) return;
    for (int game = GAME_SMB1; game <= GAME_SMB2; game++)
        if (library->discs.score[game]) fprintf(f, "disc %s\n", library->discs.path[game]);
    for (int i = 0; i < library->source_count; i++) fprintf(f, "card %s\n", library->sources[i]);
    fclose(f);
}
