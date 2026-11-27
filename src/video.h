#ifndef MONKEYSEE_VIDEO_H
#define MONKEYSEE_VIDEO_H

#include <stdint.h>

#include "recover.h"
#include "replay.h"

typedef const char *(*VideoDraw)(void *data, int frame, uint8_t *pixels);

typedef struct {
    int width;
    int height;
    VideoDraw draw;
    void *data;
    int stick_size;
} VideoPanel;

const char *video_record(const char *iso_path, const Replay *replay, const RecoveredFrame *inputs, int count,
                         int ready_frames, int wide, const VideoPanel *panel, const char *out_path);
const char *video_encode(int width, int height, int frames, VideoDraw draw, void *data, const char *out_path);
#define VIDEO_PATH_SIZE 4096

int video_make_dir(const char *path);
int video_temp_dir(char *dir);
const char *video_exe_path(char *path);
void video_remove_dir(const char *dir);
const char *video_combine(const char *const *paths, int count, const char *out_path);

#endif
