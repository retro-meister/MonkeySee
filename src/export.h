#ifndef MONKEYSEE_EXPORT_H
#define MONKEYSEE_EXPORT_H

#include "library.h"

typedef struct {
    char work[LIBRARY_PATH_SIZE];
    char out[LIBRARY_PATH_SIZE];
    char message[LIBRARY_PATH_SIZE + 128];
    char progress[64];
    void *process;
    void *job;
    long pid;
    int running;
} Export;

#define EXPORT_MAX_ARGS 128

const char *export_start(Export *export, const char *const *args, int count, const char *out_path);
int export_finished(Export *export);
const char *export_progress(Export *export);
void export_cancel(Export *export);

#endif
