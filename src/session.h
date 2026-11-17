#ifndef MONKEYSEE_SESSION_H
#define MONKEYSEE_SESSION_H

#include "replay.h"
#include "sim.h"

typedef struct {
    Stage stage;
    Sim sim;
} Session;

const char *session_load(const char *iso_path, const Replay *replay, Session *session);
void session_free(Session *session);

#endif
