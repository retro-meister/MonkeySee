#include "card.h"

#include <stdlib.h>
#include <string.h>

#include "bytes.h"

#define BLOCK_DIRECTORY 1
#define BLOCK_DIRECTORY_BACKUP 2
#define BLOCK_ALLOCATION 3
#define BLOCK_ALLOCATION_BACKUP 4
#define FIRST_DATA_BLOCK 5

#define CHECKSUM_WORDS ((CARD_BLOCK_SIZE - 4) / 2)

#define DIRECTORY_ENTRIES 127
#define DIRECTORY_UPDATE_COUNTER 0x1FFA
#define DIRECTORY_CHECKSUM 0x1FFC

#define ALLOCATION_CHECKSUM 0x0
#define ALLOCATION_UPDATE_COUNTER 0x4
#define ALLOCATION_MAP 0xA
#define ALLOCATION_LAST_BLOCK (FIRST_DATA_BLOCK + (CARD_BLOCK_SIZE - ALLOCATION_MAP) / 2 - 1)

#define ENTRY_SIZE 0x40
#define ENTRY_GAME 0x00
#define ENTRY_MAKER 0x04
#define ENTRY_NAME 0x08
#define ENTRY_FIRST_BLOCK 0x36
#define ENTRY_BLOCK_COUNT 0x38
#define ENTRY_EMPTY 0xFFFFFFFF

static int checksum_ok(const uint8_t *data, const uint8_t *stored)
{
    uint16_t sum = 0, inverted = 0;
    for (size_t i = 0; i < CHECKSUM_WORDS; i++) {
        uint16_t word = be16(data + 2 * i);
        sum = (uint16_t)(sum + word);
        inverted = (uint16_t)(inverted + (word ^ 0xFFFF));
    }
    if (sum == 0xFFFF) sum = 0;
    if (inverted == 0xFFFF) inverted = 0;
    return sum == be16(stored) && inverted == be16(stored + 2);
}

static const uint8_t *newest_valid_copy(const uint8_t *card, int block, int backup_block, size_t checksum_at,
                                        size_t checked_from, size_t counter_at)
{
    const uint8_t *a = card + block * CARD_BLOCK_SIZE;
    const uint8_t *b = card + backup_block * CARD_BLOCK_SIZE;
    int a_ok = checksum_ok(a + checked_from, a + checksum_at);
    int b_ok = checksum_ok(b + checked_from, b + checksum_at);
    if (a_ok && b_ok) {
        int16_t a_newer_by = (int16_t)(uint16_t)(be16(a + counter_at) - be16(b + counter_at));
        return a_newer_by >= 0 ? a : b;
    }
    if (a_ok) return a;
    if (b_ok) return b;
    return NULL;
}

static size_t next_block(const uint8_t *allocation, size_t block)
{
    return be16(allocation + ALLOCATION_MAP + (block - FIRST_DATA_BLOCK) * 2);
}

static void copy_text(char *dst, const uint8_t *src, size_t n)
{
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void read_entry(CardFile *f, const uint8_t *entry)
{
    copy_text(f->game, entry + ENTRY_GAME, 4);
    copy_text(f->maker, entry + ENTRY_MAKER, 2);
    copy_text(f->name, entry + ENTRY_NAME, 32);
    f->data = NULL;
    f->size = 0;
}

static int is_gci(const uint8_t *buf, size_t size)
{
    if (size < ENTRY_SIZE + CARD_BLOCK_SIZE) return 0;
    return size - ENTRY_SIZE == (size_t)be16(buf + ENTRY_BLOCK_COUNT) * CARD_BLOCK_SIZE;
}

static const char *parse_gci(const uint8_t *buf, size_t size, Card *card)
{
    CardFile *f = calloc(1, sizeof *f);
    if (!f) return "out of memory";
    read_entry(f, buf);
    f->size = size - ENTRY_SIZE;
    f->data = malloc(f->size);
    if (!f->data) {
        free(f);
        return "out of memory";
    }
    memcpy(f->data, buf + ENTRY_SIZE, f->size);
    card->files = f;
    card->count = 1;
    return NULL;
}

static const char *parse_raw(const uint8_t *buf, size_t size, Card *card)
{
    if (size % CARD_BLOCK_SIZE != 0 || size < FIRST_DATA_BLOCK * CARD_BLOCK_SIZE)
        return "not a memory card image or .gci file";
    size_t last_block = size / CARD_BLOCK_SIZE - 1;
    if (last_block > ALLOCATION_LAST_BLOCK) last_block = ALLOCATION_LAST_BLOCK;

    const uint8_t *directory = newest_valid_copy(buf, BLOCK_DIRECTORY, BLOCK_DIRECTORY_BACKUP, DIRECTORY_CHECKSUM, 0,
                                                 DIRECTORY_UPDATE_COUNTER);
    if (!directory) return "both directory copies are corrupt";
    const uint8_t *allocation = newest_valid_copy(buf, BLOCK_ALLOCATION, BLOCK_ALLOCATION_BACKUP, ALLOCATION_CHECKSUM,
                                                  ALLOCATION_CHECKSUM + 4, ALLOCATION_UPDATE_COUNTER);
    if (!allocation) return "both block allocation table copies are corrupt";

    card->files = calloc(DIRECTORY_ENTRIES, sizeof *card->files);
    card->count = 0;
    if (!card->files) return "out of memory";

    for (int i = 0; i < DIRECTORY_ENTRIES; i++) {
        const uint8_t *entry = directory + i * ENTRY_SIZE;
        if (be32(entry) == ENTRY_EMPTY) continue;
        CardFile *f = &card->files[card->count];
        read_entry(f, entry);
        size_t block_count = be16(entry + ENTRY_BLOCK_COUNT);
        f->size = block_count * CARD_BLOCK_SIZE;
        f->data = malloc(f->size ? f->size : 1);
        if (!f->data) {
            card_free(card);
            return "out of memory";
        }
        card->count++;

        size_t block = be16(entry + ENTRY_FIRST_BLOCK);
        for (size_t k = 0; k < block_count; k++) {
            if (block < FIRST_DATA_BLOCK || block > last_block) {
                card_free(card);
                return "a file's block chain points outside the card";
            }
            memcpy(f->data + k * CARD_BLOCK_SIZE, buf + block * CARD_BLOCK_SIZE, CARD_BLOCK_SIZE);
            block = next_block(allocation, block);
        }
    }
    return NULL;
}

const char *card_parse(const uint8_t *buf, size_t size, Card *card)
{
    card->files = NULL;
    card->count = 0;
    if (is_gci(buf, size)) return parse_gci(buf, size, card);
    return parse_raw(buf, size, card);
}

void card_free(Card *card)
{
    for (int i = 0; i < card->count; i++) free(card->files[i].data);
    free(card->files);
    card->files = NULL;
    card->count = 0;
}
