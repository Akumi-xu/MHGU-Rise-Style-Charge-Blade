/* Sunbreak ChargeAxe FSM commands 7310–7315. Energy Blade is the GU art carrier. */
enum {
    ADVANCE_AXE_SLOT = 237, ADVANCE_SWORD_SLOT = 236,
    ADVANCE_DISCHARGE_SLOT = 228, ADVANCE_MORPH_SLOT = 229, ADVANCE_DOUBLE_SLOT = 230,
    ADVANCE_TARGET_HEADING = 0x14a0,
    ADVANCE_ARMOR_TIME = 30,
};

enum AdvanceFollow { ADVANCE_SWAP, ADVANCE_EVADE, ADVANCE_DISCHARGE, ADVANCE_WEAPON, ADVANCE_X, ADVANCE_A };
struct AdvanceWindow {
    unsigned cmd, node, motion, length, group, action;
};

static const struct AdvanceWindow advance_windows[] = {
    [ADVANCE_SWAP]      = {198,138,  0,                      0,  0, 0},
    [ADVANCE_EVADE]     = {24, 3993, 0,                      0,  1, 6},
    [ADVANCE_DISCHARGE] = {16, 4296, ADVANCE_DISCHARGE_SLOT, 41, 16, 40},
    [ADVANCE_WEAPON]    = {8,  4297, ADVANCE_MORPH_SLOT,     17, 16, 37},
    [ADVANCE_X]         = {2,  4297, ADVANCE_MORPH_SLOT,     17, 16, 37},
    [ADVANCE_A]         = {1,  4298, ADVANCE_DOUBLE_SLOT,    31, 16, 7},
};

static const struct CbFsmEdge *cb_advance_edge(unsigned i)
{
    const struct AdvanceWindow *window = &advance_windows[i];
    const struct CbFsmEdge *edge = cb_command(4299,window->cmd);
    if (i == ADVANCE_WEAPON && edge && edge->to == 4300)
        edge = cb_edge(4300,CB_FSM_AUTO,-1);
    return edge && edge->to == window->node ? edge : 0;
}

static Word advance_actor;
static const struct AdvanceWindow *advance_follow;
static unsigned advance_buffer, advance_start_slot;
static struct CommandChord advance_chord;
static bool advance_recovery;
static bool advance_cancel_to_aed;
static uint16_t advance_evade_heading, advance_discharge_heading;
static float advance_armor_left;
static struct BladeEntryTurn advance_turn;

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

/* MOT332 and 331 ease into the same target at different angular speeds.
 * Their last increment belongs to the first pose of MOT108 or 129.
 * Carry the unfinished angle, never a second read of the stick. */
static struct BladeEntryTurn cb_advance_aim(Word actor, float elapsed)
{
    cb_step_turn_rate(actor,&advance_turn,elapsed,cb_route_rate(advance_follow->node));
    uint16_t facing = FIELD(uint16_t,actor,HEADING);
    int16_t left = advance_turn.delta ? (int16_t)(advance_turn.from + advance_turn.delta - facing) : 0;
    return (struct BladeEntryTurn){facing,left};
}

static void finish_advance(Word actor, unsigned group, unsigned action, unsigned attack, float carry)
{
    set_main_motion_rate(actor, 1.f);
    advance_actor = 0;
    const struct CbFsmEdge *next = advance_follow ? cb_end(advance_follow->node) : cb_end(4299);
    if (group == 16 && action == MORPH_TO_SWORD) {
        struct BladeEntryTurn aim = cb_advance_aim(actor,advance_follow->length - 1.f);
        set_blade_form(actor, 1);
        next_sword_at_blended(actor, SWORD_ROUND, next->entry + carry, cb_blend(next));
        if (sword_active(actor) && sword_move == SWORD_ROUND) {
            cb_transform(actor,true);
            cb_attack_origin = next->entry;
            cb_attack_turn = aim;
            cb_step_route_turn(actor,&cb_attack_turn,carry);
        }
        if (is_action(actor, 16, ENERGY_BLADE_ACTION)) request_native_morph(actor, action);
    } else if (group == 16 && action == axe_motions[AXE_ELEMENT_TWO].action) {
        struct BladeEntryTurn aim = cb_advance_aim(actor,advance_follow->length - 1.f);
        next_axe_at_blended(actor, AXE_ELEMENT_TWO, next->entry + carry, cb_blend(next));
        if (axe_active(actor) && axe_move == AXE_ELEMENT_TWO) {
            cb_axe_turn_first = next->entry;
            cb_axe_route_turn = true;
            axe_turn = aim;
            cb_step_route_turn(actor,&axe_turn,carry);
        }
    } else if (group == 16 && action == GROUND_RELEASE_ACTION && begin_wound_release(actor)) {
        release_advance_locked = true;
        if (advance_cancel_to_aed) release_cancel |= RELEASE_CANCEL_TO_AED;
        face_heading(actor, advance_discharge_heading);
        release_aim = release_facing = advance_discharge_heading;
        return;
    } else if (group == 1 && !action && !advance_buffer &&
               cb_finish_form(actor,cb_ready_node(next),attack)) {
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
        /* The sword return clip is only 17 frames long on the GU rig.
         * Never wait beyond the bound clip, even when the source cut is later. */
        const struct CbFsmEdge *exit = cb_end(advance_follow->node);
        unsigned length = advance_follow->length;
        if (exit && exit->cut && exit->cut < length) length = exit->cut;
        if (blade_exit_due(actor,frame,length))
            finish_advance(actor,advance_follow->group,advance_follow->action,0,cb_splice_carry(actor,frame,length));
        else if (advance_turn.delta) cb_advance_aim(actor,cb_next_pose(actor,frame) - 1.f);
        return true;
    }

    set_main_motion_rate(actor, advance_recovery ? 1.f : 1.3f);
    if (advance_armor_left > 0.f) advance_armor_left -= FIELD(float, actor, 0x1c);
    if (advance_start_slot == ADVANCE_SWORD_SLOT && frame >= 50.f && FIELD(Word, actor, CB_FORM))
        set_blade_form(actor, 0);
    /* The pull and recovery bind MOT 158 separately. MOT 159 hands off
     * from sword F86 to axe F88. The axe start continues at F86. */
    const struct CbFsmEdge *pull = cb_end(4295);
    if (!advance_recovery && in_input_window(frame, pull->cut, 0, 0)) {
        bool sword_start = advance_start_slot == ADVANCE_SWORD_SLOT;
        if (!sword_start || play_blade_motion_blended(actor, ADVANCE_AXE_SLOT, pull->entry, 1.f, pull->blend)) {
            advance_recovery = true;
            if (sword_start) frame = pull->entry;
            set_main_motion_rate(actor, 1.f);
            forge_log(1, "[rise-cb] Morphing Advance recovery from %.0f at 1x", (double)frame);
        }
    }

    unsigned pressed = cb_ground_press(actor);
    unsigned inputs = 0;
    if (scroll_chord(actor, true)) inputs |= 1u << ADVANCE_SWAP;
    if (!weapon_commands_suppressed(actor)) {
        if (pressed & BUTTON_B) inputs |= 1u << ADVANCE_EVADE;
        if (pressed & weapon_button()) inputs |= 1u << ADVANCE_WEAPON;
        if (cb_open(cb_advance_edge(ADVANCE_DISCHARGE),frame)) {
            /* As on the ground, release of the first tap does not cancel
             * its partner. Repeating one button cannot renew its deadline. */
            if (cb_pair_edges(actor,&advance_chord,pressed)) {
                inputs |= 1u << ADVANCE_DISCHARGE;
                advance_buffer &= ~((1u << ADVANCE_X) | (1u << ADVANCE_A));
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
        const struct CbFsmEdge *command = cb_command(4299,window->cmd);
        if (!cb_open(command,frame)) continue;
        const struct CbFsmEdge *edge = cb_advance_edge(i);
        if (!edge) continue;
        if (inputs & (1u << i)) {
            if (i == ADVANCE_DISCHARGE && !(advance_buffer & (1u << i)))
                advance_discharge_heading = input_heading(actor);
            advance_buffer |= 1u << i;
            if (i == ADVANCE_EVADE) advance_evade_heading = action_input_heading(actor);
        }
        if (!(advance_buffer & (1u << i)) || !cb_due(command,frame)) continue;
        /* A single already accepted at the closing frame must still fire there. */
        if ((i == ADVANCE_X || i == ADVANCE_A) && waiting_for_chord(actor, &advance_chord) &&
            cb_due(command,frame + FIELD(float,actor,0x1c))) continue;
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
        if (window->motion && !play_blade_motion_blended(actor, window->motion, edge->entry + 1.f, 1.f,
                edge->blend)) break;
        if (window->motion) {
            advance_follow = window;
            advance_turn = i == ADVANCE_DISCHARGE ? (struct BladeEntryTurn){0} : cb_route_turn(actor,edge);
            if (i == ADVANCE_DISCHARGE)
                face_heading(actor, advance_discharge_heading);
            set_main_motion_rate(actor, 1.f);
            if (window->motion == ADVANCE_MORPH_SLOT) cb_transform(actor, false);
        } else {
            set_main_motion_rate(actor, 1.f);
            advance_actor = 0;
            cb_evade(actor,command,advance_evade_heading);
        }
        forge_log(1, "[rise-cb] Morphing Advance dispatched %u at %.1f", i, (double)frame);
        return true;
    }

    unsigned end = advance_recovery || advance_start_slot == ADVANCE_AXE_SLOT ? 215 : 209;
    unsigned attack = cb_exit_attack(actor,4299,frame,end,advance_recovery && !advance_buffer);
    if (frame >= end) finish_advance(actor,1,0,attack,0.f);
    return true;
}
