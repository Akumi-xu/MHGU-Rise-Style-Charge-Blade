/* Rise places the spinning blade in a separate hit work from the swing. */
enum {
    SAW_HIT_STRIDE = 0xb8, WEAPON_HIT_DELAY = 0x307c,
    WEAPON_CONTACT_FLAGS = 0x3020 + 0x30, CONTACT_APPLIES_HITSTOP = 0x08,
    SAW_HIT_INTERVAL = 6, SAW_HIT_TIME = 4, SAW_MAX_TICKS = 5, SAW_HITS_PER_PHIAL = 5,
};

static Word saw_buff_actor, saw_attack_actor;
static unsigned saw_ticks, saw_refill_hits;
static uint16_t saw_parent_hit, saw_extra_hit, saw_motion;
static float saw_elapsed, saw_normal_rate;
enum { SAW_LOOP = 38, SAW_COAST = 39 };
static unsigned saw_rotor_clip;
static float saw_visual_frame;
#include "saw_run_windows.h"

static bool shield_effect_window(Word actor, const struct ShieldFxWindow *windows, unsigned count)
{
    unsigned slot = discharge_feedback_slot(actor);
    float frame = FIELD(float, actor, MAIN_FRAME);
    return slot < count && frame >= windows[slot].first && frame < windows[slot].end;
}
#define SHIELD_WINDOW(actor, table) shield_effect_window((actor), (table), sizeof(table) / sizeof(*(table)))

static bool saw_extra_live, saw_extra_counted;

static void set_saw_motion_rate(Word actor, float rate)
{
    /* GU temporarily slows the animation layer on contact. Leave that
       override in place until the engine resumes the player's normal rate. */
    if (FIELD(float, actor, MAIN_MOTION_RATE) >= FIELD(float, actor, PLAYER_MOTION_RATE))
        FIELD(float, actor, MAIN_MOTION_RATE) = rate;
    FIELD(float, actor, PLAYER_MOTION_RATE) = rate;
}

static void close_saw_attack(Word actor)
{
    if (actor != saw_attack_actor) return;
    if (saw_extra_live && FIELD(uint16_t, actor, HIT_ID + SAW_HIT_STRIDE) == saw_extra_hit)
        FIELD(uint8_t, actor, HIT_ENABLE + SAW_HIT_STRIDE) = 0;
    if (FIELD(uint16_t, actor, MAIN_MOTION) == saw_motion ||
        FIELD(float, actor, PLAYER_MOTION_RATE) == saw_normal_rate * .4f)
        set_saw_motion_rate(actor, saw_normal_rate);
    saw_attack_actor = 0;
    saw_extra_live = false;
}

static void set_saw_buff(Word actor)
{
    if (actor != saw_buff_actor) {
        saw_buff_actor = actor;
        saw_refill_hits = 0;
        saw_visual_frame = 0.f;
        saw_rotor_clip = 0;
    }
}

static bool saw_buff_active(Word actor)
{
    return actor && actor == saw_buff_actor && !FIELD(Word, actor, CB_FORM) &&
        (FIELD(uint8_t, actor, DRAWN) & 1);
}

/* MOT659 turns the shield even without a spinning axe buff. Only visual
 * and sound consumers use this predicate. Tooth damage still requires the buff. */
static bool saw_driven(Word actor)
{
    return saw_buff_active(actor) || (actor && current_blade_slot(actor)==461 &&
        expansion_bound(actor) && FIELD(float,actor,MAIN_FRAME)>=68.f);
}

static bool saw_extra_rotation(unsigned slot, float frame)
{
    return (slot==86 && frame>=25.f && frame<=112.f) || (slot==117 && frame<=100.f) ||
        (slot==226 && frame<=150.f) || (slot==433 && frame>=18.f && frame<=140.f) ||
        (slot==461 && frame>=68.f);
}

/* The special sub-weapon MOTs run on game ticks. The saw hit slows the
   hunter's swing, not the teeth. The activation and silkbind equipment
   clips have their own pivot, which must not be replaced by a static pose. */
static void update_saw_rotor(Word actor)
{
    unsigned slot = actor ? current_blade_slot(actor) : 0;
    /* A release owns a dedicated weapon assembly from its first cue.
       Do not let 702 from the previous axe swing override it until F31. */
    bool extra_aed = slot == 86 && expansion_enabled(actor);
    if (!saw_driven(actor) || (release_active(actor) && !extra_aed) || slot==SAED_AIR_ATTACK_SLOT || slot==SAED_AIR_LOOP_SLOT ||
            slot==40 || slot==41 || slot==42 ||
            slot==SAW_PREP_SLOT || SHIELD_WINDOW(actor,saw_ribbon_windows)) {
        saw_rotor_clip=0;
        saw_visual_frame=0.f;
        return;
    }
    bool run=SHIELD_WINDOW(actor,saw_run_windows) || actor==saw_attack_actor;
    if (saw_extra_rotation(slot,FIELD(float,actor,MAIN_FRAME)) && expansion_enabled(actor)) run = true;
    if ((slot >= 434 && slot <= 437) || slot == 448 ||
        (slot >= 451 && slot <= 458)) {
        float frame = FIELD(float,actor,MAIN_FRAME);
        run |= frame >= 17.f && frame <= 105.f;
    }
    float dt=FIELD(float,actor,0x1c);
    if (!(dt>0.f && dt<=4.f)) return;
    if (run && saw_rotor_clip!=SAW_LOOP) {
        /* Resume on the closest angle in MOT 701, one tick forward. */
        unsigned coast=(unsigned)saw_visual_frame;
        saw_visual_frame=(saw_rotor_clip==SAW_COAST && coast<sizeof(saw_restart)) ?
            (saw_restart[coast]+1)%24 : 0.f;
        saw_rotor_clip=SAW_LOOP;
    } else if (saw_rotor_clip==SAW_LOOP) {
        /* Finish this revolution before entering 702 at the same angle. */
        unsigned rev=(unsigned)(saw_visual_frame/8.f);
        saw_visual_frame+=dt;
        if (!run && saw_visual_frame>=8.f*(rev+1)) {
            saw_visual_frame-=8.f*(rev+1);
            saw_rotor_clip=SAW_COAST;
        } else if (saw_visual_frame>=24.f) saw_visual_frame-=24.f;
    } else if (saw_rotor_clip==SAW_COAST) {
        saw_visual_frame+=dt;
        if (saw_visual_frame>=76.f) {
            saw_visual_frame=0.f;
            saw_rotor_clip=0;
        }
    }
}

static bool saw_teeth_visible(Word actor)
{
    if (SHIELD_WINDOW(actor,saw_ribbon_windows)) return true;
    if (!saw_driven(actor)) return false;
    if (current_blade_slot(actor)==40) return FIELD(float,actor,MAIN_FRAME)<98.f;
    return saw_rotor_clip==SAW_LOOP || (saw_rotor_clip==SAW_COAST && saw_visual_frame<45.f);
}

static void settle_saw_contact(Word actor)
{
    /* Settle an already landed tooth before release closes its window.
       Each secondary hit ID counts once, independently of hitstop or hit rate. */
    unsigned extra = SAW_HIT_STRIDE;
    if (saw_attack_actor == actor && saw_buff_actor == actor && saw_extra_live && !saw_extra_counted &&
        FIELD(uint16_t, actor, HIT_ID + extra) == saw_extra_hit && FIELD(Word, actor, WEAPON_HIT_TARGET + extra)) {
        saw_extra_counted = true;
        if (++saw_refill_hits == SAW_HITS_PER_PHIAL) {
            saw_refill_hits = 0;
            change_phials(actor, 1);
        }
        play_blade_rumble(actor, rumble_guard_saw);
    }
}

static void update_saw_hit(Word actor, uint16_t parent, bool live, unsigned row, unsigned buttons, bool airdash)
{
    unsigned extra = SAW_HIT_STRIDE;
    settle_saw_contact(actor);
    /* blade_input consumes the initiating ZL+X until X is released. Read
     * only the hold here, never replay a press into Air Dash follow-ups. */
    Word pad = airdash ? gameplay_pad() : 0;
    bool held = pad ? (FIELD(Word, pad, PAD_HELD) & PAD_X) && !radial_owns_input(actor) :
        (FIELD(uint16_t, actor, HUNTER_HELD) & buttons) && !weapon_commands_suppressed(actor);
    if (!saw_buff_active(actor) || !held || (saw_attack_actor == actor && saw_parent_hit != parent)) {
        close_saw_attack(actor);
        return;
    }
    if (saw_attack_actor != actor) {
        if (!live || parent == saw_parent_hit || !FIELD(Word, actor, WEAPON_HIT_TARGET)) return;
        end_clash_rate(actor);
        saw_attack_actor = actor;
        saw_parent_hit = parent;
        saw_motion = FIELD(uint16_t, actor, MAIN_MOTION);
        saw_normal_rate = FIELD(float, actor, PLAYER_MOTION_RATE);
        if (!(saw_normal_rate > 0.f)) saw_normal_rate = 1.f;
        saw_elapsed = 0.f;
        saw_ticks = 0;
    }

    if (saw_elapsed >= SAW_MAX_TICKS * SAW_HIT_INTERVAL + SAW_HIT_TIME) {
        close_saw_attack(actor);
        return;
    }
    if (saw_ticks < SAW_MAX_TICKS && saw_elapsed >= (saw_ticks + 1) * SAW_HIT_INTERVAL) {
        ++saw_ticks;
        call(0x2b7240, actor, 1, row, 3);
        if (!airdash && row == 12) cb_ground_axe_kind(actor, extra);
        /* Air Dash must leave each swing without another hitstop from its teeth. */
        if (airdash) FIELD(Word, actor, WEAPON_CONTACT_FLAGS + extra) &= ~CONTACT_APPLIES_HITSTOP;
        else if (expansion_enabled(actor)) {
            /* 36DB68 dispatches slow contact (0x400) to +7F4.
               GU doubles the HDP time. Never change the parent hit. */
            FIELD(uint8_t, actor, WEAPON_CONTACT_FLAGS + extra) |= CONTACT_APPLIES_HITSTOP;
            FIELD(uint16_t, actor, 0x3020 + extra + 0x36) |= 0x400;
            FIELD(uint8_t, actor, 0x3020 + extra + 0x6c) = 3;
        }
        arm_pin_axe_hit(actor, 1);
        FIELD(float, actor, WEAPON_HIT_DELAY + extra) = 0.f;
        FIELD(uint16_t, actor, HIT_MOTION_VALUE + extra) = 7;
        FIELD(float, actor, WEAPON_HIT_TIME_LEFT + extra) = SAW_HIT_TIME;
        FIELD(uint8_t, actor, HIT_ENABLE + extra) = 1;
        saw_extra_hit = FIELD(uint16_t, actor, HIT_ID + extra);
        saw_extra_live = true;
        saw_extra_counted = false;
    }
    if (saw_extra_live && saw_elapsed >= saw_ticks * SAW_HIT_INTERVAL + SAW_HIT_TIME) {
        if (FIELD(uint16_t, actor, HIT_ID + extra) == saw_extra_hit)
            FIELD(uint8_t, actor, HIT_ENABLE + extra) = 0;
        saw_extra_live = false;
    }
    set_saw_motion_rate(actor, saw_normal_rate * 0.4f);
    saw_elapsed += FIELD(float, actor, 0x1c);
}
