/* Ground axe attacks from ChargeAxe.motfsm2.43. */
enum AxeMove {
    AXE_UP, AXE_DOWN, AXE_RUSH, AXE_SMASH, AXE_ELEMENT_ONE, AXE_RUSH_CUE, AXE_ELEMENT_TWO,
    AXE_RELEASE, AXE_SAW_CUT, AXE_MOVE_COUNT,
};
enum AxeCommand { AXE_EVADE, AXE_MORPH, AXE_X, AXE_RUSH_X, AXE_A, AXE_AED, AXE_LATE_X, AXE_SHEATHE };
enum { AXE_JUMP_RECOVERY_START = 128 };

struct AxeTransition { enum AxeMove target; uint8_t slot, length, start; };
struct AxeMotion {
    uint8_t action, slot, length, follow_start, follow_end, pre;
    struct AxeTransition x, a;
    struct WeaponHit hits[2];
};

/* Up and down share a GU action carrier. The bound motion selects the Rise
 * state. The advancing discharge has its own 34-frame start before MOT 128. */
static const struct AxeMotion axe_motions[AXE_MOVE_COUNT] = {
    [AXE_UP]          = { 8, 129, 175,  84, 140, 10, {AXE_DOWN},    {AXE_ELEMENT_TWO, 98, 54, 42}, {{45, 73, 35,  5}}},
    [AXE_DOWN]        = { 8, 124, 142,  50, 102, 10, {AXE_UP, 100, 40, 20}, {AXE_ELEMENT_ONE},    {{30, 41, 37, 15}}},
    [AXE_RUSH]        = {48, 123, 185,  90,   0, 10, {AXE_UP},      {AXE_ELEMENT_TWO},        {{67, 79, 45,  4}}},
    [AXE_SMASH]       = {48, 117, 174,  90,   0, 10, {AXE_UP},      {AXE_ELEMENT_TWO},        {{66, 84, 37,  4}}},
    [AXE_ELEMENT_ONE] = {20, 114, 132,  66,  92, 10, {AXE_UP, 99, 41, 46},  {AXE_ELEMENT_TWO, 97, 40, 42}, {{40, 49, 21, 18}}},
    [AXE_RUSH_CUE]    = {39, 102,  34},
    [AXE_ELEMENT_TWO] = { 7, 101, 206, 106, 132, 20, {AXE_UP, 94, 60, 48},  {AXE_RELEASE, 88, 62},
                        {{42, 60, 30, 19}, {78, 97, 46, 20}}},
    [AXE_RELEASE]     = {40},
    [AXE_SAW_CUT]     = {48, 40, 204, 100, 140, 30, {AXE_UP, 39, 50, 48}, {AXE_ELEMENT_TWO, 39, 50, 36}, {{43, 74, 30, 12}}},
};
static const struct AxeTransition axe_late_smash = {AXE_SMASH, 93, 46, 66};
static const struct AxeTransition axe_release = {AXE_RELEASE, 89, 62, 0};
static Word axe_actor;
static enum AxeMove axe_move;
static struct CommandChord axe_chord;
static const struct AxeTransition *axe_transition;
static unsigned axe_slot, axe_commands, axe_art_slot, axe_next_hit;
static uint16_t axe_hit_id, axe_evade_heading, axe_rush_heading;
static struct BladeEntryTurn axe_turn;
static bool axe_hit_live, axe_loaded, axe_phial_pending, axe_jump_recovery;

static bool contains_saw_motions(Word actor)
{
    static const unsigned slots[] = {39, 40, 41, 42, SAW_PREP_SLOT};
    return contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots));
}

static bool axe_active(Word actor)
{
    return actor && axe_actor == actor && is_action(actor, 16, axe_motions[axe_move].action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + axe_slot;
}

static void close_axe_primary_hit(Word actor)
{
    if (axe_hit_live && FIELD(uint16_t, actor, HIT_ID) == axe_hit_id)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    axe_hit_live = axe_phial_pending = false;
}

static void close_axe_hit(Word actor)
{
    close_saw_attack(actor);
    close_axe_primary_hit(actor);
}

static void finish_axe(Word actor, unsigned group, unsigned action)
{
    close_axe_hit(actor);
    axe_actor = 0;
    request_action(actor, group, action);
}

static bool bind_axe_blended(Word actor, enum AxeMove move, float start, unsigned blend)
{
    unsigned slot = axe_motions[move].slot;
    if (!slot || !contains_motion_set(actor, &slot, 1)) return false;
    unsigned previous = current_blade_slot(actor);
    if (!blend && ((previous == 294 && move == AXE_UP) ||
        (previous == axe_motions[AXE_UP].slot && move == AXE_DOWN))) blend = 10;
    if (!play_blade_motion_blended(actor, slot, start, 1.f, blend)) return false;
    axe_actor = actor;
    axe_turn.delta = 0;
    axe_move = move;
    axe_slot = slot;
    axe_transition = 0;
    axe_commands = axe_next_hit = 0;
    axe_chord = (struct CommandChord){0};
    axe_art_slot = NO_ART_SLOT;
    axe_hit_live = axe_phial_pending = false;
    axe_jump_recovery = move == AXE_SMASH && start == AXE_JUMP_RECOVERY_START;
    axe_loaded = (move == AXE_ELEMENT_ONE || move == AXE_ELEMENT_TWO) &&
        FIELD(uint8_t, actor, 0x2b82) != 0;
    if (axe_loaded) call(0x2ad4f4, actor, (Word)-1, 0, 0);
    if (axe_move == AXE_SAW_CUT) {
        if (FIELD(Word, actor, CB_FORM)) set_blade_form(actor, 0);
        set_saw_buff(actor);
        emit_blade_steam_fx(actor, false);
    }
    return true;
}

static bool bind_axe(Word actor, enum AxeMove move, float start)
{
    return bind_axe_blended(actor, move, start, 0);
}

static void update_axe_hit(Word actor, const struct AxeMotion *motion, float frame);


static void next_axe_at_blended(Word actor, enum AxeMove move, float start, unsigned blend)
{
    unsigned action = axe_motions[move].action;
    if (move == AXE_RELEASE) {
        finish_axe(actor, 16, action);
        return;
    }
    /* Both bridges rejoin the double swing at F42. Its new hit work
       still begins there even as the presentation blends out the bridge. */
    if (!blend && axe_move == AXE_DOWN && !axe_transition && move == AXE_ELEMENT_ONE) blend = 8;
    if (!blend && axe_transition && (axe_slot == 97 || axe_slot == 98) && move == AXE_ELEMENT_TWO) blend = 6;
    if (!is_action(actor, 16, action)) finish_axe(actor, 16, action);
    else close_axe_hit(actor);
    if (is_action(actor, 16, action)) {
        if (!bind_axe_blended(actor, move, start, blend)) axe_actor = 0;
        else if (start > 0.f) update_axe_hit(actor, &axe_motions[move], start);
    }
}

static void next_axe_turning(Word actor, enum AxeMove move, uint16_t target)
{
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    next_axe_at_blended(actor, move, 0.f, BLADE_ENTRY_TURN_FRAMES);
    if (axe_active(actor) && axe_move == move) {
        /* Turn to the reserved lever direction over the source's blend. */
        axe_turn = (struct BladeEntryTurn){heading, (int16_t)(target - heading)};
        face_heading(actor, heading);
    }
}

static void next_axe_at(Word actor, enum AxeMove move, float start)
{
    next_axe_at_blended(actor, move, start, 0);
}

static void next_axe(Word actor, enum AxeMove move)
{
    next_axe_at(actor, move, 0.f);
}

static void follow_axe(Word actor, const struct AxeTransition *link)
{
    if (link->target == AXE_RELEASE) {
        close_axe_hit(actor);
        axe_actor = 0;
        if (!start_ground_release(actor, axe_move == AXE_ELEMENT_TWO ? RELEASE_ED2_CUE : RELEASE_AXE_CUE))
            request_action(actor, 16, GROUND_RELEASE_ACTION);
        return;
    }
    unsigned slot = link->slot;
    unsigned blend = slot == 98 ? 8 : (slot == 94 || slot == 99) ? 6 : 0;
    if (slot && contains_motion_set(actor, &slot, 1) &&
            play_blade_motion_blended(actor, slot, 0.f, 1.f, blend)) {
        close_axe_hit(actor);
        axe_slot = slot;
        axe_transition = link;
        return;
    }
    next_axe_at(actor, link->target, link->start);
}

static void update_axe_hit(Word actor, const struct AxeMotion *motion, float frame)
{
    /* The native spawner waits for a real contact in the active hit work.
     * It returns zero when this hit's phial has been handled. */
    if (axe_phial_pending && FIELD(uint16_t, actor, HIT_ID) == axe_hit_id &&
        FIELD(uint8_t, actor, HIT_ENABLE) && resolve_axe_phial(actor))
        axe_phial_pending = false;

    if (axe_next_hit) {
        const struct WeaponHit *previous = &motion->hits[axe_next_hit - 1];
        unsigned button = axe_move == AXE_ELEMENT_ONE || axe_move == AXE_ELEMENT_TWO ? BUTTON_A : BUTTON_X;
        update_saw_hit(actor, axe_hit_id, axe_hit_live, previous->row, button, false);
        if (axe_hit_live && frame >= previous->end) close_axe_primary_hit(actor);
    }
    if (axe_next_hit >= 2) return;
    const struct WeaponHit *hit = &motion->hits[axe_next_hit];
    if (!hit->end || frame < hit->start) return;
    ++axe_next_hit;
    if (frame >= hit->end) return;
    close_saw_attack(actor);
    axe_hit_id = start_weapon_hit(actor, hit, 3, frame);
    axe_hit_live = true;
    axe_phial_pending = axe_loaded;
}

static bool forward_attack_heading(Word actor, uint16_t heading)
{
    int turn = (int16_t)(heading - FIELD(uint16_t, actor, HEADING));
    return FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50 && turn > -8192 && turn < 8192;
}

static void read_axe_commands(Word actor, const struct AxeMotion *motion, float frame)
{
    unsigned recovery_start = axe_move == AXE_SAW_CUT ? 70 : motion->follow_start;
    unsigned recovery_pre = axe_move == AXE_SAW_CUT ? 10 : motion->pre;
    if (in_input_window(frame, recovery_start, 0, recovery_pre))
        buffer_hunter_art(actor, &axe_art_slot);
    if (axe_jump_recovery && axe_art_slot == 1 && !radial_owns_input(actor)) {
        if (weapon_action_sample(true))
            axe_commands |= 1u << AXE_MORPH;
    }
    if (weapon_commands_suppressed(actor)) {
        axe_chord = (struct CommandChord){0};
        return;
    }
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned chord = BUTTON_X | BUTTON_A;

    if (in_input_window(frame, recovery_start, 0, recovery_pre)) {
        if (pressed & BUTTON_B) {
            axe_commands |= 1u << AXE_EVADE;
            axe_evade_heading = action_input_heading(actor);
        }
        if (sheathe_requested(actor)) axe_commands |= 1u << AXE_SHEATHE;
    }
    if (weapon_pressed(actor) && in_input_window(frame, recovery_start, motion->follow_end, recovery_pre))
        axe_commands |= 1u << AXE_MORPH;
    if (axe_move == AXE_ELEMENT_TWO) {
        if ((pressed & BUTTON_A) && in_input_window(frame, 120, 130, 36))
            axe_commands |= 1u << AXE_A;
        /* The source graph tries the delayed smash before the upswing.
         * A fresh X in their overlapping input windows belongs to the smash. */
        if ((pressed & BUTTON_X) && in_input_window(frame, 178, 198, 60)) {
            axe_commands |= 1u << AXE_LATE_X;
            return;
        }
    } else {
        unsigned end = axe_move == AXE_UP ? 0 : motion->follow_end;
        if (in_input_window(frame, motion->follow_start, end, motion->pre)) {
            unsigned recent = recent_chord_press(actor, &axe_chord, held);
            unsigned fresh = pressed & held & chord;
            if (fresh && (held & (recent | fresh)) == chord) {
                axe_commands |= 1u << AXE_AED;
                axe_chord = (struct CommandChord){0};
                return;
            }
            remember_chord_press(&axe_chord, fresh);
        } else {
            axe_chord = (struct CommandChord){0};
        }
    }
    if (!in_input_window(frame, motion->follow_start, motion->follow_end, motion->pre)) return;
    if (axe_move == AXE_ELEMENT_TWO && (held & chord) == chord) return;
    if (pressed & BUTTON_X) {
        uint16_t heading = action_input_heading(actor);
        if ((axe_move == AXE_DOWN || axe_move == AXE_SMASH) && forward_attack_heading(actor, heading)) {
            axe_commands |= 1u << AXE_RUSH_X;
            axe_rush_heading = heading;
        } else {
            axe_commands |= 1u << AXE_X;
        }
    }
    if ((pressed & BUTTON_A) && axe_move != AXE_ELEMENT_TWO)
        axe_commands |= 1u << AXE_A;
}

static bool commit_axe_command(Word actor, const struct AxeMotion *motion, float frame)
{
    if (frame < (axe_move == AXE_SAW_CUT ? 70 : motion->follow_start)) return false;
    unsigned commands = axe_commands;
    if (commands & (1u << AXE_EVADE)) {
        axe_commands &= ~(1u << AXE_EVADE);
        if (FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
            close_axe_hit(actor);
            axe_actor = 0;
            request_rise_roll(actor, axe_evade_heading);
            return true;
        }
    }
    struct HunterArtAction art = {0};
    /* After an axe jump, morph precedes the two original ZL+A skills.
       Ready Stance has the earlier command in this Motion 119 node. */
    bool competing_morph = axe_jump_recovery && (commands & (1u << AXE_MORPH)) && axe_art_slot == 1;
    bool morph_before_art = competing_morph && current_skill(1) != SILK_READY;
    if (competing_morph && !morph_before_art && scroll_waits_for_face(actor, axe_art_slot))
        return true;
    if (!morph_before_art && prepare_hunter_art(actor, &axe_art_slot, &art)) {
        close_axe_hit(actor);
        axe_actor = 0;
        perform_hunter_art(actor, &art);
    } else if (commands & (1u << AXE_MORPH)) {
        bool normal = scroll_selects_normal_morph(actor);
        if (axe_move == AXE_ELEMENT_TWO || (axe_move == AXE_SAW_CUT && !normal)) {
            close_axe_hit(actor);
            axe_actor = 0;
            start_combo_morph(actor, MORPH_TO_SWORD, normal ? MORPH_ED2_NORMAL : MORPH_ED2_COUNTER);
        } else finish_axe(actor, 16, MORPH_TO_SWORD);
    } else if ((commands & (1u << AXE_SHEATHE)) && axe_move == AXE_SAW_CUT) {
        finish_axe(actor, 1, blade_sheathe_action(actor));
    } else if (frame < motion->follow_start) {
        return false;
    } else if (commands & (1u << AXE_AED)) {
        follow_axe(actor, &axe_release);
    } else if (waiting_for_chord(actor, &axe_chord) &&
               (commands & ((1u << AXE_X) | (1u << AXE_RUSH_X) | (1u << AXE_A)))) {
        return true;
    } else if ((commands & (1u << AXE_A)) && axe_move == AXE_ELEMENT_TWO && frame >= 120.f) {
        follow_axe(actor, &motion->a);
    } else if ((commands & (1u << AXE_LATE_X)) && frame >= 178.f) {
        follow_axe(actor, &axe_late_smash);
    } else if (commands & (1u << AXE_RUSH_X)) {
        next_axe_turning(actor, AXE_RUSH, axe_rush_heading);
    } else if (commands & (1u << AXE_X)) {
        follow_axe(actor, &motion->x);
    } else if ((commands & (1u << AXE_A)) && axe_move != AXE_ELEMENT_TWO) {
        follow_axe(actor, &motion->a);
    } else if (commands & (1u << AXE_SHEATHE)) {
        finish_axe(actor, 1, blade_sheathe_action(actor));
    } else {
        return false;
    }
    return true;
}

static bool update_axe(Word actor)
{
    if (!axe_active(actor)) {
        if (FIELD(Word, actor, CB_FORM) || FIELD(uint8_t, actor, PHYSICS_MODE) != 0 ||
            !(FIELD(uint8_t, actor, DRAWN) & 1)) return false;
        unsigned action = FIELD(uint16_t, actor, ACTION_NO);
        for (unsigned i = 0; i < AXE_RELEASE; ++i) {
            if (action == axe_motions[i].action) {
                if (i == AXE_RUSH || i == AXE_RUSH_CUE) face_heading(actor, input_heading(actor));
                return bind_axe(actor, (enum AxeMove)i, 0.f);
            }
        }
        return false;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    step_blade_entry_turn(actor, &axe_turn, frame);
    if (axe_transition) {
        if (frame >= axe_transition->length) {
            bool saw_discharge = axe_slot == 39 && axe_transition->target == AXE_ELEMENT_TWO;
            /* The second discharge starts six frames before its first contact. */
            next_axe_at_blended(actor, axe_transition->target, axe_transition->start,
                axe_slot == 94 || saw_discharge ? 6 : 0);
        }
        return true;
    }
    const struct AxeMotion *motion = &axe_motions[axe_move];
    if (axe_move == AXE_RUSH_CUE) {
        if (frame >= motion->length) next_axe_at(actor, AXE_ELEMENT_ONE, 36.f);
        return true;
    }
    update_axe_hit(actor, motion, frame);
    read_axe_commands(actor, motion, frame);
    if (!commit_axe_command(actor, motion, frame) && frame >= motion->length)
        finish_axe(actor, 1, 0);
    return true;
}
