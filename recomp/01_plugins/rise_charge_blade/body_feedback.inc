/* Scroll/Redirection use common EPV. Weapon cues use the CB player
   directly; the presence of a sound bank never selects a visual. */
enum BodyFeedbackKind { BODY_SWAP_RED, BODY_SWAP_BLUE, BODY_EVADE, BODY_REDIRECTION };
static bool blade_floor_is_wet(Word actor)
{
    /* The native movement effect and wake sound check the floor's contact flags. */
    return (FIELD(uint8_t, actor, 0x1068) & 6) != 0;
}

static void body_centre(Word actor, float point[3])
{
    Word cog = pin_joint_matrix(actor, 0);
    for (unsigned i = 0; i < 3; ++i)
        point[i] = FIELD(float, actor, 0x40 + 4*i) + (i == 1 ? 96.f : 0.f);
    if (cog && FIELD(float, cog, 52) > point[1] - 86.f && FIELD(float, cog, 52) < point[1] + 95.f)
        for (unsigned i = 0; i < 3; ++i) point[i] = FIELD(float, cog, 48 + 4*i);
}
#include "ls_scroll.inc"
static Word emit_body_feedback_fx(Word actor, enum BodyFeedbackKind kind, bool sheathed_origin)
{
    (void)sheathed_origin;
    /* The LS layer has its own release clock, independent of audio requests. */
    if (actor && kind <= BODY_REDIRECTION && shared_handle &&
        shared_manager == FIELD(Word, base, 0x18509e8))
        return shared_handle;
    return 0;
}

static bool emit_sword_charge_flash(Word actor)
{
    cb_at_cog(actor,CB_CUE_CHARGE,42.f);
    return true; // consume the cue exactly once even without a renderer
}

static void emit_blade_steam_fx(Word actor, bool counter_timeout)
{
    (void)counter_timeout;
    cb_from_mount(actor,CB_SCENE_STEAM,0);
}
