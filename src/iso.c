#include "iso.h"

#include <stdlib.h>
#include <string.h>

#include "bytes.h"
#include "game.h"

#define HEADER_SIZE 0x440
#define HEADER_GAME_ID 0x000
#define HEADER_DOL_OFFSET 0x420
#define HEADER_FST_OFFSET 0x424
#define HEADER_FST_SIZE 0x428

#define FST_ENTRY_SIZE 12
#define FST_ENTRY_COUNT 0x8
#define ENTRY_IS_DIRECTORY 0x0
#define ENTRY_NAME_OFFSET 0x0
#define ENTRY_FILE_OFFSET 0x4
#define ENTRY_FILE_SIZE 0x8
#define ENTRY_DIRECTORY_END 0x8

#define LZ_WINDOW_SIZE 4096
#define LZ_WINDOW_START 4078
#define LZ_MAX_OUTPUT (64u << 20)

#define DOL_HEADER_SIZE 0x100
#define DOL_SECTION_COUNT 18
#define DOL_SECTION_OFFSETS 0x00
#define DOL_SECTION_ADDRESSES 0x48
#define DOL_SECTION_SIZES 0x90

static int read_at(Iso *iso, uint32_t offset, void *buf, size_t len)
{
    if ((long)offset > iso->size || len > (size_t)(iso->size - (long)offset)) return 0;
    if (fseek(iso->fp, (long)offset, SEEK_SET) != 0) return 0;
    return fread(buf, 1, len, iso->fp) == len;
}

const char *iso_open(const char *path, Iso *iso)
{
    const char *err;
    memset(iso, 0, sizeof *iso);
    iso->fp = fopen(path, "rb");
    if (!iso->fp) return "cannot open disc image";

    err = "not a GameCube disc image";
    if (fseek(iso->fp, 0, SEEK_END) != 0) goto fail;
    iso->size = ftell(iso->fp);
    uint8_t header[HEADER_SIZE];
    if (iso->size < HEADER_SIZE || !read_at(iso, 0, header, sizeof header)) goto fail;
    memcpy(iso->game_id, header + HEADER_GAME_ID, 6);
    iso->game_id[6] = '\0';

    err = "disc file table is missing";
    iso->fst_size = be32(header + HEADER_FST_SIZE);
    if (iso->fst_size < FST_ENTRY_SIZE) goto fail;
    err = "out of memory";
    iso->fst = malloc(iso->fst_size);
    if (!iso->fst) goto fail;
    err = "cannot read disc file table";
    if (!read_at(iso, be32(header + HEADER_FST_OFFSET), iso->fst, iso->fst_size)) goto fail;

    err = "disc file table is corrupt";
    iso->entry_count = be32(iso->fst + FST_ENTRY_COUNT);
    if (iso->entry_count == 0 || iso->entry_count > iso->fst_size / FST_ENTRY_SIZE) goto fail;
    return NULL;

fail:
    iso_close(iso);
    return err;
}

void iso_close(Iso *iso)
{
    if (iso->fp) fclose(iso->fp);
    free(iso->fst);
    memset(iso, 0, sizeof *iso);
}

static const uint8_t *entry_at(const Iso *iso, uint32_t index)
{
    return iso->fst + index * FST_ENTRY_SIZE;
}

static int name_matches(const Iso *iso, uint32_t index, const char *name, size_t len)
{
    uint32_t names = iso->entry_count * FST_ENTRY_SIZE;
    uint32_t offset = names + (be32(entry_at(iso, index) + ENTRY_NAME_OFFSET) & 0xFFFFFF);
    if (offset >= iso->fst_size || len > iso->fst_size - offset) return 0;
    const uint8_t *s = iso->fst + offset;
    for (size_t i = 0; i < len; i++) {
        uint8_t a = s[i], b = (uint8_t)name[i];
        if (a >= 'A' && a <= 'Z') a = (uint8_t)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (uint8_t)(b + 32);
        if (a != b) return 0;
    }
    return len == iso->fst_size - offset || s[len] == '\0';
}

static int find_file(const Iso *iso, const char *path, uint32_t *found)
{
    uint32_t directory_end = iso->entry_count;
    uint32_t i = 1;
    while (*path == '/') path++;
    while (*path) {
        size_t len = strcspn(path, "/");
        int last_component = path[len] == '\0';
        for (;;) {
            if (i >= directory_end) return 0;
            const uint8_t *entry = entry_at(iso, i);
            int is_directory = entry[ENTRY_IS_DIRECTORY] != 0;
            uint32_t next = is_directory ? be32(entry + ENTRY_DIRECTORY_END) : i + 1;
            if (next <= i || next > directory_end) return 0;
            if (name_matches(iso, i, path, len)) {
                if (last_component) {
                    if (is_directory) return 0;
                    *found = i;
                    return 1;
                }
                if (!is_directory) return 0;
                directory_end = next;
                i++;
                break;
            }
            i = next;
        }
        path += len;
        while (*path == '/') path++;
    }
    return 0;
}

const char *iso_read_file(Iso *iso, const char *path, uint8_t **data, size_t *size)
{
    uint32_t index;
    if (!find_file(iso, path, &index)) return "file not found on disc";
    const uint8_t *entry = entry_at(iso, index);
    uint32_t offset = be32(entry + ENTRY_FILE_OFFSET), len = be32(entry + ENTRY_FILE_SIZE);
    uint8_t *buf = malloc(len ? len : 1);
    if (!buf) return "out of memory";
    if (!read_at(iso, offset, buf, len)) {
        free(buf);
        return "cannot read file from disc";
    }
    *data = buf;
    *size = len;
    return NULL;
}

const char *iso_read_dol(Iso *iso, uint8_t **data, size_t *size)
{
    uint8_t header[4], dol_header[DOL_HEADER_SIZE];
    if (!read_at(iso, HEADER_DOL_OFFSET, header, sizeof header)) return "cannot read disc header";
    uint32_t offset = be32(header);
    if (!read_at(iso, offset, dol_header, sizeof dol_header)) return "cannot read main.dol";
    uint64_t len = DOL_HEADER_SIZE;
    for (int i = 0; i < DOL_SECTION_COUNT; i++) {
        uint64_t end = (uint64_t)be32(dol_header + DOL_SECTION_OFFSETS + 4 * i) +
                       be32(dol_header + DOL_SECTION_SIZES + 4 * i);
        if (end > len) len = end;
    }
    if (len > (uint64_t)iso->size) return "main.dol is corrupt";
    uint8_t *buf = malloc((size_t)len);
    if (!buf) return "out of memory";
    if (!read_at(iso, offset, buf, (size_t)len)) {
        free(buf);
        return "cannot read main.dol";
    }
    *data = buf;
    *size = (size_t)len;
    return NULL;
}

int iso_game(const Iso *iso)
{
    if (memcmp(iso->game_id, "GMB", 3) == 0) return GAME_SMB1;
    if (memcmp(iso->game_id, "GM2", 3) == 0) return GAME_SMB2;
    return 0;
}

const uint8_t *dol_address(const uint8_t *dol, size_t size, uint32_t address, uint32_t len)
{
    for (int i = 0; i < DOL_SECTION_COUNT; i++) {
        uint32_t offset = be32(dol + DOL_SECTION_OFFSETS + 4 * i);
        uint32_t start = be32(dol + DOL_SECTION_ADDRESSES + 4 * i);
        uint32_t section_size = be32(dol + DOL_SECTION_SIZES + 4 * i);
        if (address < start || address - start >= section_size) continue;
        if (len > section_size - (address - start)) return NULL;
        if ((uint64_t)offset + (address - start) + len > size) return NULL;
        return dol + offset + (address - start);
    }
    return NULL;
}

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
    if (size > LZ_MAX_OUTPUT) return "compressed data too large";

    uint8_t *dst = malloc(size ? size : 1);
    if (!dst) return "out of memory";
    uint8_t window[LZ_WINDOW_SIZE] = {0};
    uint32_t w = LZ_WINDOW_START, n = 0, flags = 0;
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
            w = (w + 1) % LZ_WINDOW_SIZE;
        } else {
            if (p + 2 > end) break;
            uint32_t lo = src[p], hi = src[p + 1];
            p += 2;
            uint32_t offset = lo | (hi & 0xF0) << 4;
            uint32_t len = (hi & 0x0F) + 3;
            for (uint32_t k = 0; k < len && n < size; k++) {
                uint8_t c = window[(offset + k) % LZ_WINDOW_SIZE];
                dst[n++] = c;
                window[w] = c;
                w = (w + 1) % LZ_WINDOW_SIZE;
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
