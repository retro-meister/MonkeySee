#ifndef MONKEYSEE_VIDEO_H
#define MONKEYSEE_VIDEO_H

#include "recover.h"
#include "replay.h"

const char *video_record(const char *iso_path, const Replay *replay, const RecoveredFrame *inputs, int count,
                         int ready_frames, int wide, const char *out_path);
const char *video_inputs(const Replay *replay, const RecoveredFrame *inputs, int count, int wide, const char *out_path);
#define VIDEO_PATH_SIZE 4096

int video_make_dir(const char *path);
int video_temp_dir(char *dir);
void video_remove_dir(const char *dir);
const char *video_combine(const char *const *paths, int count, const char *out_path);

#endif
