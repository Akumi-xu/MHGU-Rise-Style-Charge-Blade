/* Sunbreak ChargeAxe FSM 4139, 4145, 4151-4153, 4194-4197 and 4204. */
enum LoadPhase {
    LOAD_NORMAL, LOAD_DRY_START, LOAD_DRY, LOAD_DRY_END, PRESSURE_START, PRESSURE_LOOP,
    LOAD_TO_UP, LOAD_TO_AXE, LOAD_TO_SHIELD, PRESSURE_TO_CHARGE, PRESSURE_TO_ROUND, PRESSURE_TO_LOAD,
    LOAD_SAW_START, LOAD_SAW_LOOP,
};
/* Transition 4151 -> 4152 exits MOT 110 at F30 even though the full clip is 100 frames. */
enum { LOAD_DRY_START_END = 30 };

static const struct { uint8_t slot, length; } load_motions[] = {
    [LOAD_NORMAL] = {57, 100}, [LOAD_DRY_START] = {57, LOAD_DRY_START_END},
    [LOAD_DRY] = {56, 104}, [LOAD_DRY_END] = {57, 100},
    [PRESSURE_START] = {55, 106}, [PRESSURE_LOOP] = {50, 60},
    [LOAD_TO_UP] = {48, 14}, [LOAD_TO_AXE] = {47, 38}, [LOAD_TO_SHIELD] = {LOAD_SHIELD_BRIDGE_SLOT, 16},
    [PRESSURE_TO_CHARGE] = {45, 48}, [PRESSURE_TO_ROUND] = {44, 33}, [PRESSURE_TO_LOAD] = {43, 30},
    [LOAD_SAW_START] = {42, 60}, [LOAD_SAW_LOOP] = {41, 60},
};

static Word load_actor;
static enum LoadPhase load_phase;
static unsigned load_action, load_buffer, load_art_slot;
static struct CommandChord load_chord;
static uint16_t load_heading;
static bool load_committed;

static unsigned sword_load_action(Word actor)
{
    unsigned energy = FIELD(Word, actor, SWORD_GAUGE);
    return energy >= 46 ? 35 : energy >= 30 ? 3 : 36;
}

static bool contains_load_motions(Word actor)
{
    static const unsigned slots[] = {43, 44, 45, LOAD_SHIELD_BRIDGE_SLOT, 47, 48, 49, 50, 55, 56, 57, SWORD_PREP_SLOT};
    return contains_motion_set(actor, slots, sizeof(slots) / sizeof(slots[0]));
}

static bool load_bound(Word actor)
{
    return actor && actor == load_actor && is_action(actor, 16, load_action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + load_motions[load_phase].slot;
}

static bool load_axe_clip(Word actor)
{
    return actor == load_actor &&
        (load_phase == LOAD_TO_AXE || load_phase == LOAD_SAW_START || load_phase == LOAD_SAW_LOOP);
}

static bool stage_load(Word actor, enum LoadPhase phase)
{
    unsigned blend = phase == LOAD_NORMAL || phase == LOAD_DRY_START ? 8 : 0;
    if (phase == LOAD_TO_SHIELD || phase == LOAD_TO_AXE || phase == PRESSURE_START)
        blend = 6;
    if (!play_blade_motion_blended(actor, load_motions[phase].slot, phase == LOAD_DRY_END ? 76.f : 0.f, 1.f, blend)) {
        load_actor = 0;
        return false;
    }
    load_actor = actor;
    load_phase = phase;
    load_buffer = 0;
    load_chord = (struct CommandChord){0};
    load_art_slot = NO_ART_SLOT;
    return true;
}

static void start_pressure_slash(Word actor)
{
    /* Nodes 4194/4195 -> 4196 use the lever on release and a 40 degree limit. */
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    int turn = limit_blade_turn((int16_t)(input_heading(actor) - heading), 7282);
    load_actor = 0;
    next_sword(actor, SWORD_PRESSURE);
    if (sword_actor == actor && sword_move == SWORD_PRESSURE) {
        sword_pressure_turn = (struct BladeEntryTurn){heading, (int16_t)turn};
        face_heading(actor, heading);
    }
}

static bool load_x_follow(Word actor, bool held)
{
    if (!held) return stage_load(actor, LOAD_TO_UP);
    if (!scroll_selects_saw(actor) || !contains_saw_motions(actor)) {
        if (!stage_load(actor, PRESSURE_START)) return false;
        if (!FIELD(Word, actor, CB_FORM)) set_blade_form(actor, 1);
        return true;
    }
    if (!stage_load(actor, LOAD_SAW_START)) return false;
    set_blade_form(actor, 0);
    return true;
}

static bool pressure_follow(Word actor, unsigned follow)
{
    enum LoadPhase phase = PRESSURE_TO_LOAD;
    if (follow == SWORD_X) phase = PRESSURE_TO_ROUND;
    if (follow == SWORD_A) phase = PRESSURE_TO_CHARGE;
    load_action = sword_motions[SWORD_PRESSURE].action;
    if (!stage_load(actor, phase)) return false;
    close_sword_hit(actor);
    sword_actor = 0;
    return true;
}

static bool update_loading_commands(Word actor, float frame)
{
    bool failed = load_phase == LOAD_DRY;
    bool tail = load_phase == LOAD_DRY_END;
    bool small = load_action == 3;
    unsigned start = tail ? 0 : failed ? 53 : small ? 48 : 50;
    unsigned end = failed ? 90 : 72;
    unsigned press = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned chord = BUTTON_X | BUTTON_A;
    if (in_input_window(frame, start, 0, failed ? 43 : small ? 28 : 30))
        buffer_hunter_art(actor, &load_art_slot);
    if (!weapon_commands_suppressed(actor)) {
        if ((press & BUTTON_B) && in_input_window(frame, start, 0, failed ? 20 : 10)) {
            load_buffer |= 1u << SWORD_EVADE;
            load_heading = input_heading(actor);
        }
        if (sheathe_requested(actor) && in_input_window(frame, start, 0, failed ? 20 : 10))
            load_buffer |= 1u << SWORD_SHEATHE;
        if (!failed && (held & weapon_button()) && !(held & chord) &&
            in_input_window(frame, 90, 0, small ? 20 : 18))
            load_buffer |= 1u << SWORD_GUARD;
        bool combo_open = !tail && in_input_window(frame, start, end, failed ? 43 : small ? 28 : 30);
        bool x_open = !tail && in_input_window(frame, start, failed ? 100 : end, failed ? 53 : small ? 38 : 40);
        unsigned fresh = held & press & chord;
        unsigned recent = recent_chord_press(actor, &load_chord, held);
        bool paired = fresh && (held & (failed ? chord : (fresh | recent))) == chord;
        if (!failed && x_open && !paired) remember_chord_press(&load_chord, fresh);
        if (combo_open && paired) {
            load_buffer |= 1u << SWORD_COMBO;
            load_chord = (struct CommandChord){0};
        } else if (x_open && ((failed ? held : press) & BUTTON_X)) {
            load_buffer |= 1u << SWORD_X;
        } else if (!tail && (press & BUTTON_A) && !(held & weapon_button()) &&
            in_input_window(frame, start, end, failed ? 33 : small ? 18 : 20)) {
            load_buffer |= 1u << SWORD_A;
        }
    } else {
        load_chord = (struct CommandChord){0};
    }
    if (frame < start) return false;
    if ((load_buffer & (1u << SWORD_EVADE)) && FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
        load_actor = 0;
        request_rise_roll(actor, load_heading);
    } else if (failed && (load_buffer & (1u << SWORD_X))) {
        return load_x_follow(actor, held & BUTTON_X);
    } else {
        struct HunterArtAction art = {0};
        if (prepare_hunter_art(actor, &load_art_slot, &art)) {
            load_actor = 0;
            perform_hunter_art(actor, &art);
        } else if (load_buffer & (1u << SWORD_COMBO)) {
            return stage_load(actor, LOAD_TO_SHIELD);
        } else if (!failed && (load_buffer & ((1u << SWORD_X) | (1u << SWORD_A))) &&
                   waiting_for_chord(actor, &load_chord) &&
                   in_input_window(frame + FIELD(float, actor, 0x1c), start, end, 0)) {
            return true;
        } else if (load_buffer & (1u << SWORD_X)) {
            return load_x_follow(actor, held & BUTTON_X);
        } else if (load_buffer & (1u << SWORD_A)) {
            if (!stage_load(actor, LOAD_TO_AXE)) return false;
            set_blade_form(actor, 0);
        } else if ((load_buffer & (1u << SWORD_GUARD)) && frame >= 90.f) {
            load_actor = 0;
            request_action(actor, 32, 0);
        } else if (load_buffer & (1u << SWORD_SHEATHE)) {
            load_actor = 0;
            request_action(actor, 1, blade_sheathe_action(actor));
        } else {
            return false;
        }
    }
    return true;
}

static bool update_load(Word actor)
{
    if (!load_bound(actor)) {
        unsigned action = FIELD(uint16_t, actor, ACTION_NO);
        if ((action != 3 && action != 35 && action != 36) || !FIELD(Word, actor, CB_FORM) ||
            FIELD(uint8_t, actor, PHYSICS_MODE) || !(FIELD(uint8_t, actor, DRAWN) & 1) ||
            !contains_load_motions(actor)) return false;
        load_action = action;
        load_committed = false;
        return stage_load(actor, action == 36 ? LOAD_DRY_START : LOAD_NORMAL);
    }

    float frame = FIELD(float, actor, MAIN_FRAME);
    bool x_held = FIELD(uint16_t, actor, HUNTER_HELD) & BUTTON_X;
    if (load_phase == LOAD_NORMAL && !load_committed && frame >= 40.f) {
        unsigned count = load_action == 35 ? FIELD(uint8_t, actor, PHIAL_CAPACITY) : 3;
        call(0x2ad4f4, actor, count, 0, 0);
        FIELD(Word, actor, SWORD_GAUGE) = 0;
        load_committed = true;
    }
    if (load_phase == LOAD_DRY_START) {
        if (x_held && !weapon_commands_suppressed(actor) && frame >= 10.f) load_buffer |= 1u << SWORD_X;
        if (frame >= LOAD_DRY_START_END && (load_buffer & (1u << SWORD_X)))
            return load_x_follow(actor, x_held);
    }
    if (load_phase == PRESSURE_START && !x_held) {
        if (frame >= 88.f) start_pressure_slash(actor);
        else return stage_load(actor, LOAD_TO_UP);
        return true;
    }
    if (load_phase == PRESSURE_LOOP && !x_held) {
        if (frame <= 49.f) start_pressure_slash(actor);
        else return stage_load(actor, LOAD_TO_UP);
        return true;
    }
    if (load_phase == LOAD_SAW_START && !x_held) {
        if (frame < 40.f) {
            set_blade_form(actor, 1);
            return stage_load(actor, LOAD_TO_UP);
        }
        load_actor = 0;
        next_axe(actor, AXE_SAW_CUT);
        return true;
    }
    if (load_phase == LOAD_SAW_LOOP && (!x_held && frame <= 49.f)) {
        load_actor = 0;
        next_axe(actor, AXE_SAW_CUT);
        return true;
    }
    if ((load_phase == LOAD_NORMAL || load_phase == LOAD_DRY || load_phase == LOAD_DRY_END) &&
        update_loading_commands(actor, frame)) return true;
    if (frame < load_motions[load_phase].length) return true;

    switch (load_phase) {
    case LOAD_DRY_START: return stage_load(actor, LOAD_DRY);
    case LOAD_DRY: return stage_load(actor, LOAD_DRY_END);
    case PRESSURE_START: return stage_load(actor, PRESSURE_LOOP);
    case PRESSURE_LOOP: return stage_load(actor, LOAD_TO_UP);
    case LOAD_SAW_START: return stage_load(actor, LOAD_SAW_LOOP);
    default: break;
    }
    load_actor = 0;
    switch (load_phase) {
    case LOAD_TO_UP: next_sword_at(actor, SWORD_UP_FROM_LOAD, 6.f); break;
    case LOAD_TO_AXE: next_axe_at_blended(actor, AXE_ELEMENT_ONE, 38.f, 6); break;
    case LOAD_TO_SHIELD: next_sword_at(actor, SWORD_SHIELD, 10.f); break;
    case PRESSURE_TO_CHARGE: next_sword_at(actor, SWORD_CHARGE_START, 28.f); break;
    case PRESSURE_TO_ROUND: next_sword_at(actor, SWORD_ROUND, 25.f); break;
    case PRESSURE_TO_LOAD: request_action(actor, 16, sword_load_action(actor)); break;
    case LOAD_SAW_LOOP: next_axe(actor, AXE_SAW_CUT); break;
    default: request_action(actor, 1, 0); break;
    }
    return true;
}
