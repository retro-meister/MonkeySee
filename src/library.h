#ifndef MONKEYSEE_LIBRARY_H
#define MONKEYSEE_LIBRARY_H

#include "replay.h"

#define LIBRARY_PATH_SIZE 4096
#define LIBRARY_DISCS 1
#define LIBRARY_CARDS 2

typedef struct {
    char path[3][LIBRARY_PATH_SIZE];
    int score[3];
} Discs;

typedef struct {
    Replay *items;
    int count;
    int capacity;
    char (*cards)[LIBRARY_PATH_SIZE];
    int card_count;
} Replays;

typedef struct {
    Discs discs;
    Replays replays;
    char (*sources)[LIBRARY_PATH_SIZE];
    int source_count;
} Library;

const char *library_load_card(const char *path, Card *card);
const char *discs_add(Discs *discs, const char *path);
const char *replays_add(Replays *replays, const char *path);
void replays_sort(Replays *replays);
void replays_free(Replays *replays);
const char *library_add(Library *library, const char *path, int kinds);
void library_clear_cards(Library *library);
void library_clear_disc(Library *library, int game);
void library_free(Library *library);

#endif
