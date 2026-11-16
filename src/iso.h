#ifndef MONKEYSEE_ISO_H
#define MONKEYSEE_ISO_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    FILE *fp;
    long size;
    char game_id[7];
    uint8_t *fst;
    uint32_t fst_size;
    uint32_t entry_count;
} Iso;

const char *iso_open(const char *path, Iso *iso);
void iso_close(Iso *iso);
const char *iso_read_file(Iso *iso, const char *path, uint8_t **data, size_t *size);
const char *iso_read_dol(Iso *iso, uint8_t **data, size_t *size);
int iso_game(const Iso *iso);
const char *lz_decompress(const uint8_t *src, size_t src_size, uint8_t **out, size_t *out_size);
const uint8_t *dol_address(const uint8_t *dol, size_t size, uint32_t address, uint32_t len);

#endif
