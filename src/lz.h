#ifndef MONKEYSEE_LZ_H
#define MONKEYSEE_LZ_H

#include <stddef.h>
#include <stdint.h>

const char *lz_decompress(const uint8_t *src, size_t src_size, uint8_t **out, size_t *out_size);

#endif
