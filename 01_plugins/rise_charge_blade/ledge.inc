/* Drawn terrain jumps and drops, ChargeAxe.motfsm2.43 nodes 523–567 and 4089–4117. */
enum LedgePhase { LEDGE_START, LEDGE_LOOP, LEDGE_LAND, LEDGE_STOP };
enum { LEDGE_NATIVE_JUMP = 0, LEDGE_NATIVE_DROP = 1, LEDGE_NATIVE_ROLL_JUMP = 14 };
struct LedgeMotion { unsigned slot, length, follow, pre; };
enum LedgeClip { LEDGE_DROP, LEDGE_ROLL_JUMP, LEDGE_FALL_LOOP, LEDGE_SMALL, LEDGE_SMALL_RUN,
    LEDGE_BIG, LEDGE_BIG_RUN, LEDGE_SETTLE, LEDGE_BIG_SETTLE };

static const struct LedgeMotion ledge_motions[2][9] = {
    {
        {277, 56, 0, 0}, {278, 100, 0, 0}, {60, 52, 0, 0},
        {239, 59, 8, 8}, {239, 59, 8, 8}, {59, 40, 32, 20}, {58, 40, 32, 20},
        {238, 46, 0, 0}, {238, 46, 0, 0},
    }, {
        {270, 56, 0, 0}, {271, 104, 0, 0}, {272, 52, 0, 0},
        {273, 30, 14, 14}, {273, 30, 8, 8}, {274, 46, 18, 18}, {275, 46, 30, 20},
        {276, 49, 0, 0}, {276, 49, 10, 10},
    },
};

static Call original_ledge;
static enum LedgePhase ledge_phase;
static const struct LedgeMotion *ledge_motion;
static unsigned ledge_slot, ledge_carrier, ledge_area;
static bool ledge_sword, ledge_big, ledge_moving_landing;
static float ledge_air_time;
static enum LedgeFollowOrder ledge_order;

#ifndef RISE_LS_ITEMS
static bool keep_attack_on_small_drop(Word actor)
{
    if (!combat_active(actor)) return false;
    float floor = FIELD(float, actor, FLOOR_Y);
    float drop = FIELD(float, actor, POSITION_Y) - floor;
    /* GU already probes the floor at the new X/Z. Extend its 30-unit
       snap for bound ground attacks, using the existing GU port limit. */
    if (!(drop > 30.f && drop <= 120.f)) return false;
    bool advancing = actor == advance_actor && is_action(actor, 16, ENERGY_BLADE_ACTION) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 +
            (advance_follow ? advance_follow->motion : advance_recovery ? ADVANCE_AXE_SLOT : advance_start_slot);
    if (!sword_active(actor) && !axe_active(actor) && !morph_active(actor) &&
        !release_active(actor) && !roll_draw_bound(actor) && !advancing) return false;
    FIELD(float, actor, POSITION_Y) = floor;
    FIELD(float, actor, VELOCITY + 4) = 0.f;
    FIELD(uint8_t, actor, PHYSICS_MODE) = 0;
    forge_log(1, "[rise-cb] ground attack kept across %.1f-unit step, slot %u",
        (double)drop, FIELD(uint16_t, actor, MAIN_MOTION) - 0x500u);
    return true;
}
#endif

static bool ledge_bound(Word actor)
{
    return actor && actor == ledge_actor && is_action(actor, 4, ledge_carrier) &&
        FIELD(uint8_t, actor, ROLL_AREA) == ledge_area && FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + ledge_slot;
}

static bool ledge_in_flight(Word actor)
{
    return ledge_bound(actor) && ledge_phase < LEDGE_LAND;
}

static bool stage_ledge(Word actor, enum LedgePhase phase, enum LedgeClip clip)
{
    const struct LedgeMotion *motion = &ledge_motions[ledge_sword][clip];
    unsigned slot = private_motion_slot(actor, motion->slot);
    /* Keep the weapon close to the outgoing walking or rolling pose. */
    unsigned blend = phase == LEDGE_START ? 8 : 6;
    if (!play_blade_motion_blended(actor, slot, 0.f, 1.f, blend)) return false;
    ledge_slot = slot;
    ledge_motion = motion;
    ledge_phase = phase;
    return true;
}

static bool ledge_attack(Word actor, bool sword, bool drawn, unsigned carrier)
{
    if (weapon_commands_suppressed(actor)) return false;
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    bool weapon = weapon_pressed(actor);
    unsigned action;
    if (drawn && weapon) action = sword ? AXE_SLASH : AIR_SWORD_SLASH;
    else if (drawn && (pressed & BUTTON_X)) action = sword ? AIR_SWORD_SLASH : AXE_SLASH;
    else if (!drawn && (carrier == LEDGE_NATIVE_DROP || FIELD(float, actor, MAIN_FRAME) >= 6.f)) {
        Word pad = gameplay_pad();
        action = pad ? sheathed_jump_attack(FIELD(Word, pad, PAD_PRESSED)) : 0;
        if (!action) return false;
    }
    else return false;
    if (!start_air_follow(actor, action, drawn && !sword)) return false;
    ledge_actor = 0;
    return true;
}

static Word ledge_update(Word actor, Word b, Word c, Word d)
{
    unsigned carrier = FIELD(uint16_t, actor, ACTION_NO);
    if (!counter_ready || !hopper_ready || !combat_active(actor) ||
        (carrier != LEDGE_NATIVE_DROP && carrier != LEDGE_NATIVE_ROLL_JUMP && carrier != LEDGE_NATIVE_JUMP))
        return original_ledge(actor, b, c, d);
    if (!ledge_bound(actor)) {
        if (FIELD(uint8_t, actor, PHYSICS_MODE) != 2) return original_ledge(actor, b, c, d);
        bool drawn = FIELD(uint8_t, actor, DRAWN) & 1;
        bool sword = FIELD(Word, actor, CB_FORM) != 0;
        if (!drawn) {
            if (ledge_attack(actor, sword, false, carrier)) return 0;
            return original_ledge(actor, b, c, d);
        }
        static const unsigned slots[] = {270, 271, 272, 273, 274, 275, 276, 277, 278, 60, 239, 59, 58, 238};
        if (!contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots)))
            return original_ledge(actor, b, c, d);
        bool jump = carrier != LEDGE_NATIVE_DROP;
        ledge_sword = sword;
        ledge_carrier = carrier;
        ledge_area = FIELD(uint8_t, actor, ROLL_AREA);
        ledge_air_time = 0.f;
        if (!stage_ledge(actor, LEDGE_START, jump ? LEDGE_ROLL_JUMP : LEDGE_DROP))
            return original_ledge(actor, b, c, d);
        ledge_actor = actor;
        air_commands = 0;
        air_chord = (struct CommandChord){0};
        air_art = NO_ART_SLOT;
        /* PlayerFsm2AccelSet values in Rise metres, converted to GU units. */
        hopper_impulse(actor, jump ? 10.52f : -10.22f, jump ? 5.f : 4.f, jump ? -.578f : -.227f);
        ledge_attack(actor, sword, true, carrier);
        return 0;
    }

    const bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    float frame = FIELD(float, actor, MAIN_FRAME);
    if (ledge_phase < LEDGE_LAND) {
        /* Source CountJumpTimer starts on the departure node and continues
           through the falling loop, with the Large threshold at 60 frames. */
        ledge_air_time += FIELD(float, actor, 0x1c);
        if (ledge_attack(actor, ledge_sword, true, carrier)) return 0;
        if (!hopper_grounded(actor)) {
            if (frame < ledge_motion->length ||
                stage_ledge(actor, LEDGE_LOOP, LEDGE_FALL_LOOP)) return 0;
        } else {
            ledge_big = ledge_air_time >= 59.999f;
            ledge_moving_landing = moving;
            ledge_order = moving ? (ledge_big ? LEDGE_BIG_MOVING : LEDGE_MOVING) :
                (ledge_big ? LEDGE_STILL : LEDGE_SMALL_STILL);
            /* Node 559 tests X before A. Node 4106 alone gives directional X priority over X+A. */
            if (ledge_sword && !ledge_big && !moving && carrier != LEDGE_NATIVE_DROP)
                ledge_order = LEDGE_SWORD_SMALL_JUMP;
            if (!ledge_sword && ledge_big && moving && carrier == LEDGE_NATIVE_DROP)
                ledge_order = LEDGE_AXE_BIG_MOVING_DROP;
            stop_air_motion(actor);
            enum LedgeClip clip = ledge_big ? (moving ? LEDGE_BIG_RUN : LEDGE_BIG) :
                (moving ? LEDGE_SMALL_RUN : LEDGE_SMALL);
            if (stage_ledge(actor, LEDGE_LAND, clip)) {
                forge_log(1, "[rise-cb] ledge landed at %.2f: %s %s",
                    (double)ledge_air_time, ledge_big ? "large" : "small", ledge_sword ? "sword" : "axe");
                return 0;
            }
        }
    } else {
        /* The moving lands and the small axe land use the run turning speed. */
        if (ledge_phase == LEDGE_LAND && (ledge_moving_landing || (!ledge_sword && !ledge_big)))
            steer_silkbind_heading(actor, false);
        enum AirLanding landing = ledge_sword ? LEDGE_SWORD_LAND : LEDGE_AXE_LAND;
        if (air_ground_follow(actor, frame, ledge_motion->follow, ledge_motion->pre, landing, ledge_order,
            ledge_motion->length) ||
            (frame < ledge_motion->length &&
                !(ledge_phase == LEDGE_STOP && !ledge_big && moving && frame >= 10.f))) return 0;
        if (ledge_phase == LEDGE_LAND) {
            if (ledge_moving_landing) {
                ledge_actor = 0;
                request_drawn_walk_loop(actor);
                return 0;
            }
            if (stage_ledge(actor, LEDGE_STOP, ledge_big ? LEDGE_BIG_SETTLE : LEDGE_SETTLE)) {
                if (ledge_sword) {
                    /* The sword short-jump stop (560) gives load and rush their own windows. */
                    ledge_order = !ledge_big && carrier != LEDGE_NATIVE_DROP ?
                        LEDGE_SWORD_JUMP_STOP : LEDGE_MOVING;
                } else {
                    /* The axe stop nodes all test advancing discharge before the directional strike. */
                    ledge_order = LEDGE_SMALL_STILL;
                }
                return 0;
            }
        }
    }
    ledge_actor = 0;
    request_action(actor, moving ? 2 : 1, 0);
    return 0;
}
