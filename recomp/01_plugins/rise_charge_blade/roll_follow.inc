/* ChargeAxe.motfsm2.43, sword 243–245/248, 276–278 and axe 3992/3994–3996. */
enum RollFollow { ROLL_LOAD, ROLL_GUARD, ROLL_COMBO, ROLL_SLIDE, ROLL_A, ROLL_MORPH, ROLL_X, ROLL_SHEATHE };
struct RollWindow { uint8_t start, pre; };
struct RollFollowWindows {
    struct RollWindow attack, charge, guard, combo, late_art, swap, sheathe, load, morph;
    uint16_t node;
};
static struct RollWindow cb_roll_window(unsigned node, int cmd)
{
    const struct CbFsmEdge *e = cb_command(node, cmd);
    return e ? (struct RollWindow){e->begin,e->pre} : (struct RollWindow){0};
}

/* Resolve all four directions separately, even when left/right currently
 * share timing. The source node also selects the attack and its turn. */
static const struct RollFollowWindows *cb_roll_windows(bool sword, unsigned direction)
{
    static const uint16_t nodes[2][6] = {{3994,3996,3995,3992},{245,243,244,248,276,277}};
    static struct RollFollowWindows tables[2][6];
    struct RollFollowWindows *w = &tables[sword][direction];
    if (!w->node) {
        unsigned id = nodes[sword][direction];
        *w = (struct RollFollowWindows){cb_roll_window(id,2),cb_roll_window(id,1),
            cb_roll_window(id,31),cb_roll_window(id,4),cb_roll_window(id,38),
            cb_roll_window(id,196),cb_roll_window(id,23),cb_roll_window(id,5),
            cb_roll_window(id,sword ? 6 : 8),id};
    }
    return w;
}

enum { CB_ROLL_STEP = 469, CB_ROLL_REVERSE = 470 };
static bool cb_roll_bridge(unsigned node) { return node == 276 || node == 277; }

/* At F36 the original tests the lever exactly once. Crossing the one-frame
 * window also counts when a simulation step advances past the boundary. */
static unsigned cb_roll_path(float previous, float frame, int delta)
{
    const struct CbFsmEdge *fork = cb_route(245,CB_FSM_STICK,3,278);
    if (!fork || previous < 0.f || previous + .015625f >= fork->begin ||
        frame + .015625f < fork->begin || frame <= previous) return 0;
    /* The recorded side input (90 degrees) uses MOT14, the back diagonal
     * (~133 degrees) uses MOT15. Use the back sector between them. */
    bool back = delta >= 21845 || delta <= -21845;
    const struct CbFsmEdge *path = back ? cb_edge(fork->to,CB_FSM_STICK,22) :
        cb_edge(fork->to,CB_FSM_AUTO,-1);
    return path && cb_roll_bridge(path->to) ? path->to : 0;
}

static unsigned roll_commands, roll_art;
static struct InputLink roll_link;
static int16_t roll_release_turn;
static enum SwordMove roll_slide;
static bool roll_rush;
static uint16_t roll_attack_heading;
static unsigned roll_ed_direction;
static enum RollDraw roll_draw_input;

static const struct RollFollowWindows *roll_follow_windows(Word actor)
{
    if (!counter_ready || !rise_roll_bound(actor) || roll_slot == ROLL_COMMON_SLOT || !can_rise_roll(actor)) return 0;
    bool sword = FIELD(Word, actor, CB_FORM) != 0;
    if (sword && roll_slot < 11) {
        unsigned slot = current_blade_slot(actor);
        if (slot == CB_ROLL_STEP || slot == CB_ROLL_REVERSE)
            return cb_roll_windows(true,slot == CB_ROLL_STEP ? 4 : 5);
    }
    const unsigned *slots = roll_slots[sword];
    for (unsigned i = 0; i < 4; ++i)
        if (slots[i] == roll_slot) return cb_roll_windows(sword,i);
    return 0;
}

static bool roll_input_open(float frame, struct RollWindow window)
{
    return window.start && frame >= window.start - window.pre;
}

static struct RollWindow roll_art_window(Word actor, const struct RollFollowWindows *windows, unsigned slot)
{
    if (slot == SCROLL_ART_SLOT) return windows->swap;
    (void)actor;
    return slot == 1 || cb_roll_bridge(windows->node) ? windows->late_art : windows->attack;
}


/* Cmd 61 (forward + X) and Cmd 2 (X) are chosen at the button edge.
 * On execution both read the current stick again. Cmd 61 has a turn cap,
 * Cmd 2 can turn all the way round. A released stick means no correction. */
static int16_t cb_roll_axe_delta(Word actor, const struct CbFsmEdge *edge)
{
    if (!edge) return 0;
    if (edge->cmd == 1) return cb_route_turn(actor,edge).delta;
    if (edge->cmd != 2 && edge->cmd != 61) return 0;
    int delta = (int16_t)(action_input_heading(actor) - FIELD(uint16_t,actor,HEADING));
    return edge->turn == 18 ? limit_blade_turn(delta,edge->limit) : delta;
}

static void read_roll_commands(Word actor, const struct RollFollowWindows *windows, float frame, bool sword)
{
    if (!cb_ground_sample_valid(actor)) {
        roll_commands = 0;
        roll_link = (struct InputLink){0};
        roll_art = NO_ART_SLOT;
        return;
    }
    if (roll_input_open(frame, windows->attack) || roll_input_open(frame, windows->late_art) ||
        roll_input_open(frame, windows->swap)) {
        unsigned art = NO_ART_SLOT;
        if (scroll_chord(actor, true)) {
            art = SCROLL_ART_SLOT;
        } else if (!scroll_chord(actor, false)) {
            buffer_hunter_art(actor, &art);
        }
        if (art != NO_ART_SLOT && roll_input_open(frame, roll_art_window(actor, windows, art))) roll_art = art;
    }
    if (weapon_commands_suppressed(actor)) {
        consume_link(&roll_link, &roll_commands);
        return;
    }

    unsigned held = cb_sample.held;
    unsigned pressed = cb_ground_press(actor);
    unsigned weapon = weapon_button();
    unsigned combo = BUTTON_X | BUTTON_A;
    bool directional = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    bool sword_side = sword && cb_command(windows->node,80);
    /* A single physical X/A is still being resolved as a possible chord.
     * On MOT15 a tap on F2 can therefore reach the F6 pre-input window.
     * Only look ahead for these singles. Execution, B and actual chords
     * still test the authored frame without any offset. */
    float single = windows->node == 277 ? frame + 60.f * .090f : frame;
    bool attack_open = roll_input_open(single, windows->attack);
    bool combo_open = roll_input_open(frame, windows->combo);
    bool charge_open = roll_input_open(single, windows->charge);
    bool guard_open = roll_input_open(frame, windows->guard);
    unsigned fresh = pressed & (combo | (sword ? weapon : 0));
    unsigned paired = link_keys(actor, &roll_link, fresh, sword ? held & weapon : 0);
    /* A new X can arrive on the first F0 of the turn. It is still a
     * single under consideration when the next sample reaches the F6
     * pre-input window. A released tap or a hold from MOT10 cannot enter. */
    if (windows->node == 277 && attack_open && frame < 6.f && !fresh &&
        !roll_commands && roll_link.chord.first == BUTTON_X && (held & (combo|weapon)) == BUTTON_X)
        pressed |= BUTTON_X;
    unsigned load = weapon | BUTTON_A;
    unsigned morph = weapon | BUTTON_X;
    bool load_pair = sword && roll_input_open(frame,windows->load) &&
        (fresh & load) && (paired & load) == load;
    bool morph_pair = sword && roll_input_open(frame,windows->morph) &&
        (fresh & morph) && (paired & morph) == morph;
    bool attack_pair = combo_open && (fresh & combo) && (paired & combo) == combo;
    if (sheathe_requested(actor) && cb_open(cb_command(windows->node,23),frame))
        roll_commands |= 1u << ROLL_SHEATHE;
    unsigned before = roll_commands;
    if (load_pair || morph_pair) {
        consume_link(&roll_link, &roll_commands);
        roll_commands &= ~(1u << ROLL_GUARD);
        roll_commands |= 1u << (load_pair ? ROLL_LOAD : ROLL_MORPH);
    } else if (sword ? (held & weapon) : (pressed & weapon)) {
        if (sword && !(held & combo) && guard_open &&
            ((pressed & weapon) || !(roll_commands & ((1u << ROLL_MORPH) | (1u << ROLL_LOAD)))))
            roll_commands |= 1u << ROLL_GUARD;
        if (!sword && roll_input_open(frame,windows->morph)) roll_commands |= 1u << ROLL_MORPH;
    } else if (attack_pair) {
        consume_link(&roll_link, &roll_commands);
        roll_commands |= 1u << ROLL_COMBO;
        if (sword) roll_attack_heading = action_input_heading(actor);
        if (!sword) roll_release_turn = release_input_turn(actor);
    } else if ((pressed & BUTTON_A) || (sword_side && (roll_commands & (1u << ROLL_A)) &&
               !(roll_commands & (1u << ROLL_SLIDE)) && (held & BUTTON_A) && !(held & BUTTON_X))) {
        if (sword_side && directional && attack_open && book_slide_enabled(actor)) {
            roll_slide = sword_slide_move(actor);
            roll_commands |= 1u << ROLL_SLIDE;
        } else if (charge_open) {
            if (!sword) roll_ed_direction = expansion_direction(actor);
            roll_commands |= 1u << ROLL_A;
        }
    } else if ((pressed & BUTTON_X) && attack_open) {
        roll_attack_heading = action_input_heading(actor);
        roll_rush = !sword && cb_open(cb_command(windows->node,61),frame) &&
            forward_attack_heading(actor,roll_attack_heading);
        roll_commands |= 1u << ROLL_X;
    }
    bool first_x = windows->node == 277 && fresh == BUTTON_X && !(held & (BUTTON_A|weapon));
    if (!load_pair && !morph_pair && !attack_pair &&
        (first_x || attack_open || combo_open || charge_open || guard_open))
        link_single(&roll_link, fresh, roll_commands & ~before);
}

static void roll_follow_sword(Word actor, const struct CbFsmEdge *edge)
{
    if (!edge) return;
    enum SwordMove move = cb_sword_target(edge->to);
    if (move == SWORD_MOVE_COUNT) return;
    roll_attack_blend.actor = actor;
    roll_attack_blend.slot = sword_motions[move].slot;
    roll_attack_blend.frames = edge->blend;
    uint16_t from = FIELD(uint16_t, actor, HEADING);
    cb_follow_sword(actor, edge, 0.f);
    roll_attack_blend.actor = 0;
    if (sword_actor == actor && sword_move == move && (edge->cmd == 2 || edge->cmd == 4)) {
        /* Direction is the successful attack's stick, not the roll's old
         * heading. Complete the turn before MOT102's first hit at F8. */
        int delta = (int16_t)(roll_attack_heading - from);
        if (edge->turn == 2) delta = limit_blade_turn(delta, edge->limit);
        if (edge->turn == 1 || edge->turn == 2) {
            cb_attack_turn = (struct BladeEntryTurn){from,delta};
            cb_attack_origin = -1.f; /* The full turn must finish before F8. */
        }
    }
}

static void roll_follow_axe(Word actor, const struct CbFsmEdge *edge, enum AxeMove move)
{
    if (!edge) return;
    roll_attack_blend.actor = actor;
    roll_attack_blend.slot = axe_motions[move].slot;
    roll_attack_blend.frames = edge->blend;
    uint16_t from = FIELD(uint16_t,actor,HEADING);
    /* A reserved with a direction has already selected Radiant's moving
     * discharge. Only the standard rush cue can take a later correction. */
    int16_t delta = move == AXE_ELEMENT_ONE ? 0 : cb_roll_axe_delta(actor,edge);
    next_axe_at_blended(actor,move,edge->entry,edge->blend);
    if (delta && axe_active(actor) && axe_move == move) {
        cb_axe_route_turn = true;
        cb_axe_travel = move == AXE_RUSH_CUE;
        axe_turn = (struct BladeEntryTurn){from,delta};
        face_heading(actor,from);
    }
    roll_attack_blend.actor = 0;
}

static bool commit_roll_follow(Word actor, const struct RollFollowWindows *windows, float frame, bool sword)
{
    struct HunterArtAction art = {.node=windows->node};
    if (roll_art != NO_ART_SLOT && frame >= roll_art_window(actor, windows, roll_art).start &&
        prepare_hunter_art(actor, &roll_art, &art)) {
        roll_actor = 0;
        forge_log(1, "[rise-cb] roll %u art %u at %.1f", roll_slot, art.action, (double)frame);
        perform_hunter_art(actor, &art);
        return true;
    }
    const struct RollWindow command_windows[] = {
        [ROLL_LOAD] = windows->load, [ROLL_GUARD] = windows->guard, [ROLL_COMBO] = windows->combo,
        [ROLL_SLIDE] = windows->attack, [ROLL_A] = windows->charge, [ROLL_MORPH] = windows->morph,
        [ROLL_X] = windows->attack, [ROLL_SHEATHE] = windows->sheathe,
    };
    /* The axe evade states check weapon morph (CmdType 8) before release
     * (CmdType 4). The sword states check their X+A branch before morph. */
    static const enum RollFollow axe_order[] = {ROLL_MORPH, ROLL_COMBO, ROLL_A, ROLL_X, ROLL_SHEATHE};
    static const enum RollFollow sword_order[] = {
        ROLL_LOAD, ROLL_GUARD, ROLL_COMBO, ROLL_SLIDE, ROLL_A, ROLL_MORPH, ROLL_X, ROLL_SHEATHE,
    };
    const enum RollFollow *order = sword ? sword_order : axe_order;
    unsigned count = sword ? sizeof(sword_order) / sizeof(*sword_order) : sizeof(axe_order) / sizeof(*axe_order);
    for (unsigned i = 0; i < count; ++i) {
        enum RollFollow command = order[i];
        if (!(roll_commands & (1u << command)) || frame < command_windows[command].start) continue;
        if (link_waiting(actor, &roll_link, 1u << command) &&
            (command == ROLL_GUARD || command == ROLL_SLIDE || command == ROLL_A || command == ROLL_X))
            return true;
        roll_actor = 0;
        switch (command) {
        case ROLL_LOAD: cb_combo_load(actor,cb_command(windows->node,5)); break;
        case ROLL_GUARD: cb_enter_guard(actor,cb_command(windows->node,31)); break;
        case ROLL_COMBO:
            if (sword) roll_follow_sword(actor, cb_command(windows->node,4));
            else follow_ground_release(actor, RELEASE_AXE_CUE, roll_release_turn);
            break;
        case ROLL_SLIDE:
            roll_follow_sword(actor, cb_command(windows->node,book_slide_enabled(actor) ? cb_slide_cmd(roll_slide) : 1));
            break;
        case ROLL_A:
            if (sword) roll_follow_sword(actor, cb_command(windows->node,1));
            else if (!expansion_move(actor, 0, frame, roll_ed_direction))
                roll_follow_axe(actor, cb_command(windows->node,1),
                    book_slide_enabled(actor) ? AXE_RUSH_CUE : AXE_ELEMENT_ONE);
            break;
        case ROLL_MORPH:
            cb_combo_morph(actor,sword ? MORPH_TO_AXE : MORPH_TO_SWORD,0,
                           cb_command(windows->node,sword ? 6 : 8));
            break;
        case ROLL_X:
            if (sword) {
                roll_follow_sword(actor, cb_command(windows->node,2));
            } else {
                roll_follow_axe(actor, cb_command(windows->node,roll_rush ? 61 : 2),
                    roll_rush ? AXE_RUSH : AXE_UP);
            }
            break;
        case ROLL_SHEATHE: request_action(actor, 1, blade_sheathe_action(actor)); break;
        }
        forge_log(1, "[rise-cb] roll %u follow %u at %.1f", roll_slot, command, (double)frame);
        return true;
    }
    return false;
}

static void update_sheathed_roll(Word actor, float frame)
{
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    const struct CbFsmEdge *axe = cb_command(5,22), *sword = cb_command(5,21);
    if (cb_open(axe,frame) || cb_open(sword,frame)) {
        if (weapon_commands_suppressed(actor)) {
            roll_draw_input = ROLL_DRAW_NONE;
            return;
        }
        Word pad = gameplay_pad();
        if (pad && cb_open(axe,frame) && sheathed_axe_pressed(FIELD(Word, pad, PAD_PRESSED))) roll_draw_input = ROLL_DRAW_AXE;
        else if (cb_open(sword,frame) && (pressed & BUTTON_X)) roll_draw_input = ROLL_DRAW_READY;
    }
    if (roll_draw_input != ROLL_DRAW_NONE && cb_due(roll_draw_input == ROLL_DRAW_AXE ? axe : sword,frame)) {
        enum RollDraw draw = roll_draw_input == ROLL_DRAW_READY && moving ? ROLL_DRAW_SWORD : roll_draw_input;
        uint16_t heading = input_heading(actor);
        roll_actor = 0;
        if (!begin_ground_draw(actor, draw, heading)) request_action(actor, 1, 0);
        else forge_log(1, "[rise-cb] sheathed roll draw %u at %.1f", draw, (double)frame);
    } else if (cb_due(cb_command(5,32),frame) && !moving && !weapon_commands_suppressed(actor) && (pressed & BUTTON_B)) {
        roll_actor = 0;
        request_action(actor, 1, 23);
    }
}

#include "cb_roll.inc"

/* One new B edge during the recovery, after native actions have run.
 * Only ordinary front rolls have this extra link. Sword side hops and
 * directional cancels retain their own move-specific windows. */
static bool front_roll_link(Word actor, float frame, bool sheathed)
{
    static bool pending;
    static unsigned area;
    if (roll_follow_frame < 0.f || frame < roll_follow_frame) {
        pending = false;
        area = FIELD(uint8_t, actor, ROLL_AREA);
    }
    if (!sheathed && roll_slot != roll_slots[FIELD(Word,actor,CB_FORM)!=0][0]) return false;
    unsigned pressed = FIELD(uint16_t,actor,HUNTER_PRESSED);
    unsigned held = FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned other = BUTTON_X | BUTTON_A | BUTTON_Y;
    if (!sheathed || !field_sprint_held()) other |= weapon_button();
    if (area != FIELD(uint8_t, actor, ROLL_AREA) || weapon_commands_suppressed(actor) ||
        scroll_menu_open() || forge_graphics_isMenuOpen() ||
        roll_art != NO_ART_SLOT || roll_commands || roll_draw_input != ROLL_DRAW_NONE ||
        ((pressed | held) & other) || (!sheathed && sheathe_requested(actor)) ||
        (sheathed && FIELD(uint16_t,actor,STICK_MAGNITUDE)<50)) {
        pending=false;
        return false;
    }
    if (frame>=40.f && (pressed & BUTTON_B)) pending=true;
    if (frame<52.f && (!sheathed || pending)) return false;
    if (!pending) {
        /* A held direction can leave the recovery without first settling in
           idle. Keep the weapon's authored pivot for lateral/reverse input. */
        if ((!sheathed && (held & BUTTON_B)) || FIELD(uint16_t,actor,STICK_MAGNITUDE)<50 ||
            !rise_roll_bound(actor) || roll_pending_actor==actor) return false;
        if (sheathed) return cb_field_roll_exit(actor,frame);
        /* MOT10 did not branch at F36. Use its actual late step.
         * Keep the existing axe and neutral B shortcuts separate. */
        bool sword = FIELD(Word,actor,CB_FORM) != 0;
        const struct CbFsmEdge *walk = sword ?
            cb_route(245,CB_FSM_STICK,3,257) : cb_walk(3994);
        if (sword && !cb_due(walk,frame)) return false;
        roll_actor=0;
        if (walk) cb_request_walk(actor, walk);
        else request_drawn_walk(actor, false);
        return true;
    }
    pending=false;
    if (FIELD(float,actor,ROLL_STAMINA)<150.f || roll_pending_actor==actor ||
        !rise_roll_bound(actor) || !can_rise_roll(actor)) return false;
    /* The direction at commitment takes precedence over the first roll.
       Never retain the held button across the next native action bind. */
    uint16_t heading = input_heading(actor);
    roll_actor=0;
    prepare_rise_roll(actor, heading, false);
    roll_pending_repeat = true;
    request_action(actor,1,6);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] repeat roll %u F%.2f heading %u",roll_slot,(double)frame,heading);
#endif
    return true;
}

static void update_roll_follow(Word actor)
{
    const struct RollFollowWindows *windows = roll_follow_windows(actor);
    bool sheathed = counter_ready && roll_slot == ROLL_COMMON_SLOT && rise_roll_bound(actor) && can_rise_roll(actor);
    if (!windows && !sheathed) return;
    if (roll_follow_frame < 0.f) {
        roll_commands = 0;
        roll_link = (struct InputLink){0};
        roll_art = NO_ART_SLOT;
        roll_draw_input = ROLL_DRAW_NONE;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    if (windows && cb_roll_bridge(windows->node)) {
        cb_update_roll_step(actor,windows,frame);
        return;
    }
    if (windows && windows->node == 245 && cb_begin_roll_step(actor,frame)) return;
    if (front_roll_link(actor, frame, sheathed)) return;
    if (sheathed) {
        if (frame == roll_follow_frame) return;
        roll_follow_frame = frame;
        update_sheathed_roll(actor, frame);
        return;
    }
    roll_follow_frame = frame;
    bool sword = FIELD(Word, actor, CB_FORM) != 0;
    read_roll_commands(actor, windows, frame, sword);
    if (commit_roll_follow(actor, windows, frame, sword) || windows->node == (sword ? 245 : 3994) ||
        roll_commands || roll_art != NO_ART_SLOT || !cb_can_walk(actor)) return;
    const struct CbFsmEdge *exit = cb_walk(windows->node);
    if (!cb_due(exit,frame)) return;
    if (exit->to == 303) exit = cb_edge(303,CB_FSM_AUTO,-1);
    if (!exit || exit->to != (sword ? 257 : 4076)) return;
    roll_actor = 0;
    cb_request_walk(actor,exit);
}
