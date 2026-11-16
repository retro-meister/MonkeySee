#ifndef MONKEYSEE_CARD_H
#define MONKEYSEE_CARD_H

#include <stddef.h>
#include <stdint.h>

#define CARD_BLOCK_SIZE 0x2000

typedef struct {
    char game[5];
    char maker[3];
    char name[33];
    uint8_t *data;
    size_t size;
} CardFile;

typedef struct {
    CardFile *files;
    int count;
} Card;

const char *card_parse(const uint8_t *buf, size_t size, Card *card);
void card_free(Card *card);

#endif
