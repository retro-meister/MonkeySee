#ifndef MONKEYSEE_VIDEO_H
#define MONKEYSEE_VIDEO_H

#include "recover.h"
#include "replay.h"

const char *video_record(const char *iso_path, const Replay *replay, const RecoveredFrame *inputs, int count,
                         int ready_frames, int wide, const char *out_path);
#define VIDEO_NAME_SIZE 64
#define VIDEO_COMBINED_NAME "combined.mp4"

int video_make_dir(const char *path);
const char *video_combine(const char *dir, const char (*names)[VIDEO_NAME_SIZE], int count, const char *out_name);

#endif
