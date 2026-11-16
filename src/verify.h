#ifndef MONKEYSEE_VERIFY_H
#define MONKEYSEE_VERIFY_H

#include "replay.h"
#include "sim.h"

enum { MISMATCH_PHYSICS, MISMATCH_TILT, MISMATCH_AMBIGUOUS };

typedef struct {
    int frame;
    int kind;
    int candidates;
    int16_t sim_delta[3];
    int16_t sim_rot[3];
    int8_t sim_contact_normal[3];
    int8_t sim_hardest_speed;
    uint32_t sim_flags;
    int damaged_rotations;
} Mismatch;

int verify_frame(int game, int damaged_save, const Ball *ball, const ReplayFrame *frame, float recon[3],
                 Mismatch *mismatch);
const char *verify_replay(Sim *sim, const Replay *replay, int *verified, Mismatch *mismatch);

#endif
