#ifndef MONKEYSEE_VIDEO_H
#define MONKEYSEE_VIDEO_H

#include "recover.h"
#include "replay.h"

const char *video_record(const char *iso_path, const Replay *replay, const RecoveredFrame *inputs, int count,
                         int ready_frames, int wide, const char *out_path);
int video_make_dir(const char *path);

#endif
