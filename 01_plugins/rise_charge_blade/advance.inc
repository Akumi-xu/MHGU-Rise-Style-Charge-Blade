/* Sunbreak ChargeAxe FSM commands 7310–7315. Energy Blade is the GU art carrier. */
enum {
    ADVANCE_AXE_SLOT = 237, ADVANCE_SWORD_SLOT = 236, ADVANCE_PULL_END = 86,
    ADVANCE_DISCHARGE_SLOT = 228, ADVANCE_MORPH_SLOT = 229, ADVANCE_DOUBLE_SLOT = 230,
    ADVANCE_TARGET_HEADING = 0x14a0,
    ADVANCE_ARMOR_TIME = 30,
};

enum AdvanceFollow { ADVANCE_SWAP, ADVANCE_EVADE, ADVANCE_DISCHARGE, ADVANCE_WEAPON, ADVANCE_X, ADVANCE_A };
struct AdvanceWindow {
    unsigned start, end, pre;
    unsigned motion, length, group, action;
};

static const struct AdvanceWindow advance_windows[] = {
    [ADVANCE_SWAP]      = {100, 0,   15, 0,                      0,  0, 0},
    [ADVANCE_EVADE]     = {108, 0,   18, 0,                      0,  1, 6},
    [ADVANCE_DISCHARGE] = {100, 140, 20, ADVANCE_DISCHARGE_SLOT, 41, 16, 40},
    [ADVANCE_WEAPON]    = {100, 140, 10, ADVANCE_MORPH_SLOT,     17, 16, 37},
    [ADVANCE_X]         = {100, 140, 10, ADVANCE_MORPH_SLOT,     17, 16, 37},
    [ADVANCE_A]         = {100, 140, 10, ADVANCE_DOUBLE_SLOT,    31, 16, 7},
};

static Word advance_actor;
static const struct AdvanceWindow *advance_follow;
static unsigned advance_buffer, advance_start_slot;
static struct CommandChord advance_chord;
static bool advance_recovery;
static bool advance_cancel_to_aed;
static uint16_t advance_evade_heading, advance_discharge_heading;
static float advance_armor_left;

static bool advance_armored(Word actor)
{
    return actor && advance_actor == actor && !advance_follow && advance_armor_left > 0.f &&
        is_action(actor, 16, ENERGY_BLADE_ACTION) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + advance_start_slot;
}

static void set_main_motion_rate(Word actor, float rate)
{
    FIELD(float, actor, MAIN_MOTION_RATE) = rate;
    FIELD(float, actor, PLAYER_MOTION_RATE) = rate;
}

static bool contains_advance_motions(Word actor)
{
    static const unsigned slots[] = {
        ADVANCE_AXE_SLOT, ADVANCE_SWORD_SLOT, ADVANCE_DISCHARGE_SLOT, ADVANCE_MORPH_SLOT,
        ADVANCE_DOUBLE_SLOT,
    };
    return contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots));
}

static uint16_t input_heading(Word actor)
{
    if (FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50)
        return FIELD(uint16_t, actor, HEADING);
    Word previous = FIELD(Word, actor, ADVANCE_TARGET_HEADING);
    call(0x27f678, actor, 0, 0, 0);
    uint16_t target = FIELD(uint16_t, actor, ADVANCE_TARGET_HEADING);
    FIELD(Word, actor, ADVANCE_TARGET_HEADING) = previous;
    return target;
}

static uint16_t action_input_heading_from(Word actor, uint16_t facing)
{
    enum { DIRECTION_TYPE = 0x2540, RAW_STICK_ANGLE = 0x140c, STICK_FORWARD = 0x4000 };
    if (FIELD(Word, actor, DIRECTION_TYPE) != 1) return input_heading(actor);
    if (FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50) return facing;
    return (uint16_t)(facing + FIELD(uint16_t, actor, RAW_STICK_ANGLE) - STICK_FORWARD);
}

static uint16_t action_input_heading(Word actor)
{
    return action_input_heading_from(actor, FIELD(uint16_t, actor, HEADING));
}

static void face_heading(Word actor, uint16_t heading)
{
    FIELD(uint16_t, actor, HEADING) = heading;
    FIELD(uint16_t, actor, ADVANCE_TARGET_HEADING) = heading;
}

static void finish_advance(Word actor, unsigned group, unsigned action)
{
    set_main_motion_rate(actor, 1.f);
    advance_actor = 0;
    if (group == 16 && action == MORPH_TO_SWORD) {
        set_blade_form(actor, 1);
        next_sword_at(actor, SWORD_ROUND, 30.f);
        if (sword_active(actor) && sword_move == SWORD_ROUND) cb_transform(actor, true);
        if (is_action(actor, 16, ENERGY_BLADE_ACTION)) request_native_morph(actor, action);
    } else if (group == 16 && action == axe_motions[AXE_ELEMENT_TWO].action) {
        next_axe_at_blended(actor, AXE_ELEMENT_TWO, 42.f, 2);
    } else if (group == 16 && action == GROUND_RELEASE_ACTION && begin_wound_release(actor)) {
        release_advance_locked = true;
        if (advance_cancel_to_aed) release_cancel |= RELEASE_CANCEL_TO_AED;
        face_heading(actor, advance_discharge_heading);
        release_aim = release_facing = advance_discharge_heading;
        return;
    } else {
        request_action(actor, group, action);
    }
    if (is_action(actor, 16, ENERGY_BLADE_ACTION))
        advance_actor = actor;
}

static bool update_advance(Word actor)
{
    if (actor != advance_actor) {
        bool sword = FIELD(Word, actor, CB_FORM) != 0;
        unsigned slot = sword ? ADVANCE_SWORD_SLOT : ADVANCE_AXE_SLOT;
        face_heading(actor, input_heading(actor));
        if (!play_blade_motion_blended(actor, slot, 0.f, 1.3f, 6)) return false;
        advance_actor = actor;
        advance_follow = 0;
        advance_buffer = 0;
        advance_chord = (struct CommandChord){0};
        advance_cancel_to_aed = false;
        advance_start_slot = slot;
        advance_recovery = false;
        advance_armor_left = ADVANCE_ARMOR_TIME;
        set_main_motion_rate(actor, 1.3f);
        forge_log(1, "[rise-cb] Morphing Advance started in %s form", sword ? "sword" : "axe");
        return true;
    }

    float frame = FIELD(float, actor, MAIN_FRAME);
    if (advance_follow) {
        if (advance_follow->motion == ADVANCE_DISCHARGE_SLOT) {
            face_heading(actor, advance_discharge_heading);
            if (!weapon_commands_suppressed(actor) && rear_release_pressed(actor, advance_discharge_heading))
                advance_cancel_to_aed = true;
        }
        if (blade_exit_due(actor, frame, advance_follow->length))
            finish_advance(actor, advance_follow->group, advance_follow->action);
        return true;
    }

    set_main_motion_rate(actor, advance_recovery ? 1.f : 1.3f);
    if (advance_armor_left > 0.f) advance_armor_left -= FIELD(float, actor, 0x1c);
    if (advance_start_slot == ADVANCE_SWORD_SLOT && frame >= 50.f && FIELD(Word, actor, CB_FORM))
        set_blade_form(actor, 0);
    /* The pull and recovery bind MOT 158 separately. MOT 159 hands off
     * from sword F86 to axe F88. The axe start continues at F86. */
    if (!advance_recovery && in_input_window(frame, ADVANCE_PULL_END, 0, 0)) {
        bool sword_start = advance_start_slot == ADVANCE_SWORD_SLOT;
        if (!sword_start || play_blade_motion_blended(actor, ADVANCE_AXE_SLOT, 88.f, 1.f, 6)) {
            advance_recovery = true;
            if (sword_start) frame = 88.f;
            set_main_motion_rate(actor, 1.f);
            forge_log(1, "[rise-cb] Morphing Advance recovery from %.0f at 1x", (double)frame);
        }
    }

    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned combo = BUTTON_X | BUTTON_A;
    unsigned inputs = 0;
    if (scroll_chord(actor, true)) inputs |= 1u << ADVANCE_SWAP;
    if (!weapon_commands_suppressed(actor)) {
        if (pressed & BUTTON_B) inputs |= 1u << ADVANCE_EVADE;
        if (weapon_pressed(actor)) inputs |= 1u << ADVANCE_WEAPON;
        const struct AdvanceWindow *discharge = &advance_windows[ADVANCE_DISCHARGE];
        if (in_input_window(frame, discharge->start, discharge->end, discharge->pre)) {
            unsigned fresh = pressed & held & combo;
            unsigned recent = recent_chord_press(actor, &advance_chord, held);
            if (fresh && (held & (fresh | recent)) == combo) {
                inputs |= 1u << ADVANCE_DISCHARGE;
                advance_chord = (struct CommandChord){0};
            } else {
                remember_chord_press(&advance_chord, fresh);
            }
        } else {
            advance_chord = (struct CommandChord){0};
        }
        if (!(inputs & (1u << ADVANCE_DISCHARGE))) {
            if (pressed & BUTTON_X) inputs |= 1u << ADVANCE_X;
            else if (pressed & BUTTON_A) inputs |= 1u << ADVANCE_A;
        }
    } else {
        advance_chord = (struct CommandChord){0};
    }

    for (unsigned i = 0; i < sizeof(advance_windows) / sizeof(*advance_windows); ++i) {
        const struct AdvanceWindow *window = &advance_windows[i];
        if (!in_input_window(frame, window->start, window->end, window->pre)) continue;
        if (inputs & (1u << i)) {
            if (i == ADVANCE_DISCHARGE && !(advance_buffer & (1u << i)))
                advance_discharge_heading = input_heading(actor);
            advance_buffer |= 1u << i;
            if (i == ADVANCE_EVADE) advance_evade_heading = action_input_heading(actor);
        }
        if (!(advance_buffer & (1u << i)) || !in_input_window(frame, window->start, window->end, 0)) continue;
        /* A single already accepted at the closing frame must still fire there. */
        if ((i == ADVANCE_X || i == ADVANCE_A) && waiting_for_chord(actor, &advance_chord) &&
            in_input_window(frame + 1.f, window->start, window->end, 0)) continue;
        if (i == ADVANCE_SWAP) {
            set_main_motion_rate(actor, 1.f);
            advance_actor = 0;
            if (start_scroll(actor)) {
                forge_log(1, "[rise-cb] Morphing Advance dispatched Swap at %.1f", (double)frame);
                return true;
            }
            if (!is_action(actor, 16, ENERGY_BLADE_ACTION)) return true;
            advance_actor = actor;
            advance_buffer &= ~(1u << ADVANCE_SWAP);
            set_main_motion_rate(actor, advance_recovery ? 1.f : 1.3f);
            continue;
        }
        if (i == ADVANCE_A && expansion_direction(actor) && expansion_enabled(actor) && book_slide_enabled(actor)) {
            set_main_motion_rate(actor,1.f);
            advance_actor = 0;
            return expansion_move(actor,0,frame,expansion_direction(actor));
        }
        /* 4299 enters 332 from X with a shorter blend than the weapon
           button. MOT331 first presents F1 and exits at F31 into ED II. */
        if (window->motion && !play_blade_motion_blended(actor, window->motion, 1.f, 1.f,
                i == ADVANCE_X ? 6 : 10)) break;
        if (window->motion) {
            advance_follow = window;
            if (i == ADVANCE_DISCHARGE)
                face_heading(actor, advance_discharge_heading);
            set_main_motion_rate(actor, 1.f);
            if (window->motion == ADVANCE_MORPH_SLOT) cb_transform(actor, false);
        } else {
            set_main_motion_rate(actor, 1.f);
            advance_actor = 0;
            request_rise_roll(actor, advance_evade_heading);
        }
        forge_log(1, "[rise-cb] Morphing Advance dispatched %u at %.1f", i, (double)frame);
        return true;
    }

    if (frame >= (advance_recovery || advance_start_slot == ADVANCE_AXE_SLOT ? 215.f : 209.f))
        finish_advance(actor, 1, 0);
    return true;
}
