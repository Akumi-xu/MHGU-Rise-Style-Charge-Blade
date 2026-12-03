/* Rise places the spinning blade in a separate hit work from the swing. */
enum {
    SAW_HIT_STRIDE = 0xb8, WEAPON_HIT_DELAY = 0x307c,
    WEAPON_CONTACT_FLAGS = 0x3020 + 0x30, CONTACT_APPLIES_HITSTOP = 0x08,
    SAW_HIT_INTERVAL = 6, SAW_HIT_TIME = 4, SAW_MAX_TICKS = 5, SAW_REFILL_INTERVAL = 70,
};

static Word saw_buff_actor, saw_attack_actor;
static unsigned saw_ticks;
static uint16_t saw_parent_hit, saw_extra_hit, saw_motion;
static float saw_charge, saw_elapsed, saw_normal_rate;
static float saw_visual_frame;
static bool saw_extra_live, saw_extra_counted, saw_air_dash;

static void set_saw_motion_rate(Word actor, float rate)
{
    /* GU temporarily slows the animation layer on contact. Leave that
       override in place until the engine resumes the player's normal rate. */
    if (!saw_air_dash || FIELD(float, actor, MAIN_MOTION_RATE) >= FIELD(float, actor, PLAYER_MOTION_RATE))
        FIELD(float, actor, MAIN_MOTION_RATE) = rate;
    FIELD(float, actor, PLAYER_MOTION_RATE) = rate;
}

static void close_saw_attack(Word actor)
{
    if (actor != saw_attack_actor) return;
    if (saw_extra_live && FIELD(uint16_t, actor, HIT_ID + SAW_HIT_STRIDE) == saw_extra_hit)
        FIELD(uint8_t, actor, HIT_ENABLE + SAW_HIT_STRIDE) = 0;
    if (FIELD(uint16_t, actor, MAIN_MOTION) == saw_motion)
        set_saw_motion_rate(actor, saw_normal_rate);
    saw_attack_actor = 0;
    saw_extra_live = false;
}

static void set_saw_buff(Word actor)
{
    if (actor != saw_buff_actor) {
        saw_buff_actor = actor;
        saw_charge = 0.f;
        saw_visual_frame = 0.f;
    }
}

static bool saw_buff_active(Word actor)
{
    return actor && actor == saw_buff_actor && !FIELD(Word, actor, CB_FORM) &&
        (FIELD(uint8_t, actor, DRAWN) & 1);
}

static void update_saw_hit(Word actor, uint16_t parent, bool live, unsigned row, unsigned buttons, bool air_dash)
{
    bool held = (FIELD(uint16_t, actor, HUNTER_HELD) & buttons) && !weapon_commands_suppressed(actor);
    if (!saw_buff_active(actor) || !held || (saw_attack_actor == actor && saw_parent_hit != parent)) {
        close_saw_attack(actor);
        return;
    }
    if (saw_attack_actor != actor) {
        if (!live || parent == saw_parent_hit || !FIELD(Word, actor, WEAPON_HIT_TARGET)) return;
        saw_attack_actor = actor;
        saw_parent_hit = parent;
        saw_motion = FIELD(uint16_t, actor, MAIN_MOTION);
        saw_air_dash = air_dash;
        saw_normal_rate = air_dash ? FIELD(float, actor, PLAYER_MOTION_RATE) : FIELD(float, actor, MAIN_MOTION_RATE);
        saw_elapsed = 0.f;
        saw_ticks = 0;
    }

    unsigned extra = SAW_HIT_STRIDE;
    if (saw_extra_live && !saw_extra_counted && FIELD(Word, actor, WEAPON_HIT_TARGET + extra)) {
        saw_charge += SAW_HIT_INTERVAL;
        if (saw_charge >= SAW_REFILL_INTERVAL) {
            call(0x2ad4f4, actor, 1, 0, 0);
            saw_charge -= SAW_REFILL_INTERVAL;
        }
        saw_extra_counted = true;
        play_blade_rumble(actor, rumble_guard_saw);
    }
    if (saw_elapsed >= SAW_MAX_TICKS * SAW_HIT_INTERVAL + SAW_HIT_TIME) {
        close_saw_attack(actor);
        return;
    }
    if (saw_ticks < SAW_MAX_TICKS && saw_elapsed >= (saw_ticks + 1) * SAW_HIT_INTERVAL) {
        ++saw_ticks;
        call(0x2b7240, actor, 1, row, 3);
        /* A tooth reuses the swing's HDP row. In Air Dash its own contact
           must not restart the primary swing's hitstop every six frames. */
        if (air_dash) FIELD(Word, actor, WEAPON_CONTACT_FLAGS + extra) &= ~CONTACT_APPLIES_HITSTOP;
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
