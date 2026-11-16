#include "lz.h"

#include <stdlib.h>

#define WINDOW_SIZE 4096
#define WINDOW_START 4078
#define MAX_OUTPUT (64u << 20)

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

const char *lz_decompress(const uint8_t *src, size_t src_size, uint8_t **out, size_t *out_size)
{
    if (src_size < 8) return "compressed data too small";
    size_t end = le32(src);
    uint32_t size = le32(src + 4);
    if (end > src_size) end = src_size;
    if (size > MAX_OUTPUT) return "compressed data too large";

    uint8_t *dst = malloc(size ? size : 1);
    if (!dst) return "out of memory";
    uint8_t window[WINDOW_SIZE] = {0};
    uint32_t w = WINDOW_START, n = 0, flags = 0;
    size_t p = 8;
    while (n < size) {
        flags >>= 1;
        if (!(flags & 0x100)) {
            if (p >= end) break;
            flags = src[p++] | 0xFF00u;
        }
        if (flags & 1) {
            if (p >= end) break;
            uint8_t c = src[p++];
            dst[n++] = c;
            window[w] = c;
            w = (w + 1) % WINDOW_SIZE;
        } else {
            if (p + 2 > end) break;
            uint32_t lo = src[p], hi = src[p + 1];
            p += 2;
            uint32_t offset = lo | (hi & 0xF0) << 4;
            uint32_t len = (hi & 0x0F) + 3;
            for (uint32_t k = 0; k < len && n < size; k++) {
                uint8_t c = window[(offset + k) % WINDOW_SIZE];
                dst[n++] = c;
                window[w] = c;
                w = (w + 1) % WINDOW_SIZE;
            }
        }
    }
    if (n != size) {
        free(dst);
        return "compressed data is truncated";
    }
    *out = dst;
    *out_size = size;
    return NULL;
}
