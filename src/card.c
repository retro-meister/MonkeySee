#include "card.h"

#include <stdlib.h>
#include <string.h>

#include "bytes.h"

#define DIR_ENTRIES 127
#define ENTRY_SIZE 0x40
#define FIRST_DATA_BLOCK 5

static int checksum_ok(const uint8_t *p, size_t words, const uint8_t *stored)
{
    uint16_t sum = 0, inv = 0;
    for (size_t i = 0; i < words; i++) {
        uint16_t w = be16(p + 2 * i);
        sum = (uint16_t)(sum + w);
        inv = (uint16_t)(inv + (w ^ 0xFFFF));
    }
    if (sum == 0xFFFF) sum = 0;
    if (inv == 0xFFFF) inv = 0;
    return sum == be16(stored) && inv == be16(stored + 2);
}

static const uint8_t *pick_copy(const uint8_t *a, int a_ok, uint16_t a_count,
                                const uint8_t *b, int b_ok, uint16_t b_count)
{
    if (a_ok && b_ok) return (int16_t)(uint16_t)(a_count - b_count) >= 0 ? a : b;
    if (a_ok) return a;
    if (b_ok) return b;
    return NULL;
}

static void copy_text(char *dst, const uint8_t *src, size_t n)
{
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void read_entry(CardFile *f, const uint8_t *e)
{
    copy_text(f->game, e, 4);
    copy_text(f->maker, e + 4, 2);
    copy_text(f->name, e + 8, 32);
    f->data = NULL;
    f->size = 0;
}

static int is_gci(const uint8_t *buf, size_t size)
{
    if (size < ENTRY_SIZE + CARD_BLOCK_SIZE) return 0;
    return size - ENTRY_SIZE == (size_t)be16(buf + 0x38) * CARD_BLOCK_SIZE;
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
    size_t total_blocks = size / CARD_BLOCK_SIZE;

    const uint8_t *dir1 = buf + 1 * CARD_BLOCK_SIZE, *dir2 = buf + 2 * CARD_BLOCK_SIZE;
    const uint8_t *dir = pick_copy(dir1, checksum_ok(dir1, 0xFFE, dir1 + 0x1FFC), be16(dir1 + 0x1FFA),
                                   dir2, checksum_ok(dir2, 0xFFE, dir2 + 0x1FFC), be16(dir2 + 0x1FFA));
    if (!dir) return "both directory copies are corrupt";

    const uint8_t *bat1 = buf + 3 * CARD_BLOCK_SIZE, *bat2 = buf + 4 * CARD_BLOCK_SIZE;
    const uint8_t *bat = pick_copy(bat1, checksum_ok(bat1 + 4, 0xFFE, bat1), be16(bat1 + 4),
                                   bat2, checksum_ok(bat2 + 4, 0xFFE, bat2), be16(bat2 + 4));
    if (!bat) return "both block allocation table copies are corrupt";

    card->files = calloc(DIR_ENTRIES, sizeof *card->files);
    card->count = 0;
    if (!card->files) return "out of memory";

    for (int i = 0; i < DIR_ENTRIES; i++) {
        const uint8_t *e = dir + i * ENTRY_SIZE;
        if (be32(e) == 0xFFFFFFFF) continue;
        CardFile *f = &card->files[card->count];
        read_entry(f, e);
        size_t nblocks = be16(e + 0x38);
        f->size = nblocks * CARD_BLOCK_SIZE;
        f->data = malloc(f->size ? f->size : 1);
        if (!f->data) {
            card_free(card);
            return "out of memory";
        }
        card->count++;

        size_t block = be16(e + 0x36);
        for (size_t k = 0; k < nblocks; k++) {
            if (block < FIRST_DATA_BLOCK || block >= total_blocks ||
                0xA + (block - FIRST_DATA_BLOCK) * 2 + 2 > CARD_BLOCK_SIZE) {
                card_free(card);
                return "a file's block chain points outside the card";
            }
            memcpy(f->data + k * CARD_BLOCK_SIZE, buf + block * CARD_BLOCK_SIZE, CARD_BLOCK_SIZE);
            block = be16(bat + 0xA + (block - FIRST_DATA_BLOCK) * 2);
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
