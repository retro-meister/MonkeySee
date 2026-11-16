#include "iso.h"

#include <stdlib.h>
#include <string.h>

#include "bytes.h"

#define HEADER_SIZE 0x440
#define FST_ENTRY_SIZE 12

static int read_at(Iso *iso, uint32_t offset, void *buf, size_t len)
{
    if ((long)offset > iso->size || len > (size_t)(iso->size - (long)offset)) return 0;
    if (fseek(iso->fp, (long)offset, SEEK_SET) != 0) return 0;
    return fread(buf, 1, len, iso->fp) == len;
}

const char *iso_open(const char *path, Iso *iso)
{
    memset(iso, 0, sizeof *iso);
    iso->fp = fopen(path, "rb");
    if (!iso->fp) return "cannot open disc image";
    if (fseek(iso->fp, 0, SEEK_END) != 0 || (iso->size = ftell(iso->fp)) < HEADER_SIZE) {
        iso_close(iso);
        return "not a GameCube disc image";
    }

    uint8_t header[HEADER_SIZE];
    if (!read_at(iso, 0, header, sizeof header)) {
        iso_close(iso);
        return "cannot read disc header";
    }
    memcpy(iso->game_id, header, 6);
    iso->game_id[6] = '\0';

    uint32_t fst_offset = be32(header + 0x424);
    iso->fst_size = be32(header + 0x428);
    if (iso->fst_size < FST_ENTRY_SIZE) {
        iso_close(iso);
        return "disc file table is missing";
    }
    iso->fst = malloc(iso->fst_size);
    if (!iso->fst) {
        iso_close(iso);
        return "out of memory";
    }
    if (!read_at(iso, fst_offset, iso->fst, iso->fst_size)) {
        iso_close(iso);
        return "cannot read disc file table";
    }
    iso->entry_count = be32(iso->fst + 8);
    if (iso->entry_count == 0 || iso->entry_count > iso->fst_size / FST_ENTRY_SIZE) {
        iso_close(iso);
        return "disc file table is corrupt";
    }
    return NULL;
}

void iso_close(Iso *iso)
{
    if (iso->fp) fclose(iso->fp);
    free(iso->fst);
    memset(iso, 0, sizeof *iso);
}

static int name_matches(const Iso *iso, uint32_t entry, const char *name, size_t len)
{
    uint32_t strings = iso->entry_count * FST_ENTRY_SIZE;
    uint32_t offset = strings + (be32(iso->fst + entry * FST_ENTRY_SIZE) & 0xFFFFFF);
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

static int64_t find_entry(const Iso *iso, const char *path)
{
    uint32_t dir_end = iso->entry_count;
    uint32_t i = 1;
    while (*path == '/') path++;
    while (*path) {
        size_t len = strcspn(path, "/");
        int last = path[len] == '\0';
        int found = 0;
        while (i < dir_end) {
            const uint8_t *e = iso->fst + i * FST_ENTRY_SIZE;
            int is_dir = e[0] != 0;
            uint32_t next = is_dir ? be32(e + 8) : i + 1;
            if (next <= i || next > dir_end) return -1;
            if (name_matches(iso, i, path, len)) {
                if (last) return is_dir ? -1 : (int64_t)i;
                if (!is_dir) return -1;
                dir_end = next;
                i++;
                found = 1;
                break;
            }
            i = next;
        }
        if (!found) return -1;
        path += len;
        while (*path == '/') path++;
    }
    return -1;
}

const char *iso_read_file(Iso *iso, const char *path, uint8_t **data, size_t *size)
{
    int64_t entry = find_entry(iso, path);
    if (entry < 0) return "file not found on disc";
    const uint8_t *e = iso->fst + entry * FST_ENTRY_SIZE;
    uint32_t offset = be32(e + 4), len = be32(e + 8);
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
