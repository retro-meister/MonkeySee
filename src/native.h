#ifndef MONKEYSEE_NATIVE_H
#define MONKEYSEE_NATIVE_H

#include "library.h"

#define NATIVE_UNSUPPORTED (-1)
#define NATIVE_MAX_FILES 1024

enum { NATIVE_CARDS, NATIVE_DISCS };

typedef void (*NativeOpened)(void *data, char (*paths)[LIBRARY_PATH_SIZE], int count);
typedef void (*NativeSaved)(void *data, const char *path);

int native_open(int kind, NativeOpened done, void *data);
int native_save(const char *name, NativeSaved done, void *data);
void native_maximize(void);
#ifdef __EMSCRIPTEN__
enum { NATIVE_RECORD_FAILED = -1, NATIVE_RECORD_IDLE, NATIVE_RECORD_ACTIVE, NATIVE_RECORD_READY };
void native_on_drop(NativeOpened done, void *data);
int native_skipped(void);
void native_release(const Library *library);
int native_web_record_available(void);
int native_web_record_start(const char *name);
int native_web_record_status(void);
void native_web_record_frame(void);
void native_web_record_progress(int frame, int total);
void native_web_record_stop(int save);
#endif

#endif
