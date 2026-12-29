struct RootTurnTrack { uint16_t slot, offset, last; };
#ifdef RISE_LS_ITEMS
#include "ls_drawn_root_turn_data.h"
#else
#include "root_turn_data.h"
#endif

static const struct RootTurnTrack *find_root_turn(unsigned slot)
{
    for (unsigned i = 0; i < sizeof(root_turn_tracks) / sizeof(*root_turn_tracks); ++i) {
        if (root_turn_tracks[i].slot == slot) return &root_turn_tracks[i];
    }
    return 0;
}

static float root_turn_at(const struct RootTurnTrack *track, float frame)
{
    if (!track || !(frame >= 0.f)) return 0.f;
    unsigned last = track->last;
    float t = frame < last ? frame : (float)last;
    unsigned i = (unsigned)t;
    const float *keys = root_turn_values + track->offset;
    float turn = keys[i];
    if (i < last) turn += (keys[i + 1] - turn) * (t - i);
    return turn;
}

static void apply_root_turn(Word actor, const struct RootTurnTrack *track, uint16_t origin, float frame)
{
    if (!track || !(frame >= 0.f)) return;
    float turn = root_turn_at(track, frame);
    face_heading(actor, origin + (int)(turn < 0.f ? turn - .5f : turn + .5f));
}
