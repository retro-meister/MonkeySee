#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "card.h"

enum { EXIT_OK = 0, EXIT_ERROR = 1, EXIT_USAGE = 2 };

static void usage(FILE *out)
{
    fprintf(out,
            "usage: monkeysee <command> [args]\n"
            "\n"
            "commands:\n"
            "  list <card>    list the saves on a memory card image (.raw) or .gci\n");
}

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "monkeysee: cannot open %s\n", path);
        return NULL;
    }
    unsigned char *buf = NULL;
    size_t len = 0, cap = 0;
    for (;;) {
        if (len == cap) {
            cap = cap ? cap * 2 : 1 << 20;
            unsigned char *grown = realloc(buf, cap);
            if (!grown) {
                fprintf(stderr, "monkeysee: out of memory reading %s\n", path);
                free(buf);
                fclose(f);
                return NULL;
            }
            buf = grown;
        }
        size_t got = fread(buf + len, 1, cap - len, f);
        len += got;
        if (got == 0) break;
    }
    int failed = ferror(f);
    fclose(f);
    if (failed) {
        fprintf(stderr, "monkeysee: error reading %s\n", path);
        free(buf);
        return NULL;
    }
    *size = len;
    return buf;
}

static int cmd_list(const char *path)
{
    size_t size;
    unsigned char *buf = read_file(path, &size);
    if (!buf) return EXIT_ERROR;

    Card card;
    const char *err = card_parse(buf, size, &card);
    free(buf);
    if (err) {
        fprintf(stderr, "monkeysee: %s: %s\n", path, err);
        return EXIT_ERROR;
    }

    printf("  #  game  maker  blocks  name\n");
    for (int i = 0; i < card.count; i++) {
        const CardFile *f = &card.files[i];
        printf("%3d  %-4s  %-5s  %6zu  %s\n", i, f->game, f->maker, f->size / CARD_BLOCK_SIZE, f->name);
    }
    card_free(&card);
    return EXIT_OK;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage(stderr);
        return EXIT_USAGE;
    }
    if (strcmp(argv[1], "list") == 0 && argc == 3) return cmd_list(argv[2]);

    usage(stderr);
    return EXIT_USAGE;
}
