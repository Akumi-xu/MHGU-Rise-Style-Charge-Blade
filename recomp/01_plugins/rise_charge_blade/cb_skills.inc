/* Sunbreak EquipSkillParameter 030, 036, 106. Times are 60 Hz game
 * ticks. These skills have no GU SP equivalent. Never add armor points. */
enum { CB_JUST_WINDOW = 21, CB_GUARD_DURATION = 12 * 60 };
static const float cb_fast_rate[] = {1.f, 1.1f, 1.2f, 1.3f};
static const float cb_fast_power[] = {1.f, 1.f, 1.1f, 1.2f};
static const float cb_guard_power[] = {1.f, 1.05f, 1.10f, 1.15f};
static const unsigned cb_duration_pct[] = {100, 110, 120, 140};

/* The setting reuses the RCB3 recovery-GP bit. These are motion frames.
   A collision query can precede the player update that retires a live
   hit or commits the SAED. Never allow recoil to cancel either event. */
enum CbDischargePhase { CB_DG_NONE, CB_DG_START, CB_DG_ARMOR, CB_DG_END };
enum { CB_RELEASE_COMMIT = 29, CB_AED_HIT_END = 71, CB_SAED_HIT_END = 111 };

/* Only the final downswing through the last active hit. No damage reduction. */
static bool cb_slam_armor(float frame, bool full)
{
    return frame >= 65.f && frame < (full ? 107.f : CB_SAED_HIT_END);
}

static enum CbDischargePhase cb_discharge_strike(float frame, unsigned end, bool pending)
{
    if (frame < CB_RELEASE_COMMIT) return CB_DG_START;
    return frame < end || pending ? CB_DG_ARMOR : CB_DG_END;
}

#include "../rise_shared_wire/wire_rules.h"

/* Rampage skill 235 I/II. The difference is applied through GU's native
   positive sharpness helper so that the colour cache follows the new value.
   Already restored points (including other mods) do not count twice. */
static unsigned cb_grinder_delta(unsigned level, unsigned before, unsigned after, unsigned limit)
{
    if (!level || level > 2 || !limit || limit > 1024 || before > limit || after > limit) return 0;
    unsigned goal = before + (level == 2 && before < limit);
    return goal > after ? goal - after : 0;
}

static float cb_power_time(unsigned ticks)
{
    return (float)(ticks * cb_duration_pct[cb_skill_level(CB_POWER_PROLONGER)] / 100);
}

static void cb_extend_shield(Word actor, float addition)
{
    /* A reduced bottle limit cannot shorten time already granted. */
    unsigned cap=FIELD(uint8_t,actor,PHIAL_CAPACITY);
    if (cap<5 || cap>10) cap=5;
    float limit=cb_power_time(cap*2400);
    float old = FIELD(float, actor, SHIELD_TIME);
    if (old>=limit) return;
    float next = (old > 0.f ? old : 0.f) + addition;
    FIELD(float, actor, SHIELD_TIME) = next < limit ? next : limit;
}

static struct {
    Word actor;
    unsigned motion, level;
    bool damaging, armed;
    uint16_t id;
} cb_fast;

/* A Start event in ChargeAxe.motfsm2 selects a route, not a motion ID.
 * Arm once on a successful bind, never each frame (saw slowdowns, hitstop).
 * The shared player must discard the token on the very next clip. */
static void cb_transform(Word actor, bool damaging)
{
    unsigned level = cb_skill_level(CB_RAPID_MORPH);
    if (!level) return;
    cb_fast.actor = actor;
    cb_fast.motion = FIELD(uint16_t, actor, MAIN_MOTION);
    cb_fast.level = level;
    cb_fast.damaging = damaging;
    cb_fast.armed = false;
    FIELD(float, actor, MAIN_MOTION_RATE) = cb_fast_rate[level];
    FIELD(float, actor, PLAYER_MOTION_RATE) = cb_fast_rate[level];
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] fast slot %u lv %u damaging %u", cb_fast.motion - 0x500, level, damaging);
#endif
}

static bool cb_transform_active(Word actor)
{
    return actor && cb_fast.actor == actor && cb_fast.motion == FIELD(uint16_t, actor, MAIN_MOTION);
}

static unsigned cb_transform_power_level(Word actor)
{
    return cb_transform_active(actor) && cb_fast.damaging ? cb_fast.level : 0;
}

static float cb_segment_step(Word actor)
{
    return cb_transform_active(actor) ? FIELD(float, actor, MAIN_MOTION_RATE) : 1.f;
}

static void cb_arm_transform_hit(Word actor, uint16_t id)
{
    if (!cb_transform_active(actor) || !cb_fast.damaging) return;
    cb_fast.id = id;
    cb_fast.armed = true;
}

struct CbGuardClock {
    Word actor;
    float age, left;
    unsigned level;
    bool guarding, spent;
    bool flash_pending, sound_pending;
};
static struct CbGuardClock cb_guard;

/* Re-entering guard via a walk, hold loop or transition straight to a
 * guard point does not open another just-guard window. */
static void cb_guard_tick(Word actor, bool guarding, float step)
{
    if (!actor || actor != cb_guard.actor) cb_guard = (struct CbGuardClock){.actor = actor};
    if (!actor) return;
    if (!guarding || !cb_guard.guarding) {
        cb_guard.age = 0.f;
        cb_guard.spent = false;
    }
    cb_guard.guarding = guarding;
    if (!(step > 0.f)) return;
    if (guarding && cb_guard.age < CB_JUST_WINDOW) cb_guard.age += step;
    if (cb_guard.left > 0.f) {
        cb_guard.left -= step;
        if (cb_guard.left < CB_GUARD_DURATION - 6.f)
            cb_guard.flash_pending = cb_guard.sound_pending = false;
        if (cb_guard.left <= 0.f) {
            cb_guard.left = 0.f;
            cb_guard.level = 0;
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] Offensive Guard expired");
#endif
        }
    }
}

static void cb_just_guard(Word actor)
{
    if (cb_guard.actor != actor) cb_guard_tick(actor, false, 0.f);
    unsigned level = cb_skill_level(CB_OFFENSIVE_GUARD);
    if (!level || cb_guard.spent || cb_guard.age >= CB_JUST_WINDOW) {
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] guard skipped lv %u age %.2f spent %u", level, (double)cb_guard.age, cb_guard.spent);
#endif
        return;
    }
    cb_guard.spent = cb_guard.guarding = true;
    cb_guard.level = level;
    cb_guard.left = CB_GUARD_DURATION;
    /* Latch the successful contact before GP recoil / CPP takes over.
       Each channel consumes its edge independently on the game update. */
    cb_guard.flash_pending = cb_guard.sound_pending = true;
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] Offensive Guard lv %u age %.2f left %u", level, (double)cb_guard.age, CB_GUARD_DURATION);
#endif
}
