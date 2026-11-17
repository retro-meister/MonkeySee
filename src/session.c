#include <string.h>

#include "session.h"

const char *session_load(const char *iso_path, const Replay *replay, Session *session)
{
    memset(session, 0, sizeof *session);
    Iso iso;
    const char *err = iso_open(iso_path, &iso);
    if (err) return err;
    MotionData motion = {0};
    if (iso_game(&iso) != replay->game) err = "the ISO is not the replay's game";
    if (!err) err = stage_load(&iso, replay->stage_id, &session->stage);
    if (!err && replay->game == GAME_SMB2) err = motion_load(&iso, replay->character, &motion);
    iso_close(&iso);
    if (!err) err = sim_init(&session->sim, replay->game, &session->stage,
                              replay->game == GAME_SMB2 ? &motion : NULL);
    if (err) session_free(session);
    return err;
}

void session_free(Session *session)
{
    sim_free(&session->sim);
    stage_free(&session->stage);
}
