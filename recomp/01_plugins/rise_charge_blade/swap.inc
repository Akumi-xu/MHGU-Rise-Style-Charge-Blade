/* Switch Skill Swap and Swap Evade. The active scroll selects both groups of Silkbinds. */
enum ScrollPose { SCROLL_SHEATHED, SCROLL_DASH, SCROLL_SWORD, SCROLL_AXE, SCROLL_EVADE_SWORD, SCROLL_EVADE_AXE };
enum ScrollCommand { SCROLL_B, SCROLL_X, SCROLL_A, SCROLL_XA, SCROLL_MORPH, SCROLL_LOAD,
                     SCROLL_GUARD, SCROLL_Y, SCROLL_RUSH, SCROLL_MOVE_A };
enum { SCROLL_ACTION = SWORD_CHARGE_ACTION, SCROLL_CHORD = PAD_ZL | PAD_X | PAD_A, PAD_B = 0x4000 };

struct ScrollMotion { uint8_t slot, length; };
static const struct ScrollMotion scroll_motions[] = {
    [SCROLL_SHEATHED]     = {27, 128},
    [SCROLL_DASH]         = {28,  32},
    [SCROLL_SWORD]        = {38,  93},
    [SCROLL_AXE]          = {37,  97},
    [SCROLL_EVADE_SWORD]  = {36, 127},
    [SCROLL_EVADE_AXE]    = {30, 138},
};
static uint16_t cb_scroll_node;
static struct AxeTransition cb_scroll_bridge;
static const uint16_t cb_scroll_evades[2][4] = {{4665,4667,4666,4668},{2935,2938,2936,2937}};
static const uint16_t cb_scroll_starts[4][2] = {{2933,2941},{2939,2940},{2944,2945},{4663,4664}};
static const uint8_t scroll_evade_slots[2][4] = {{30, 26, 29, 25}, {36, 34, 35, 31}};
static const uint8_t scroll_evade_lengths[2][4] = {{138, 138, 138, 133}, {127, 117, 117, 123}};
static Word scroll_actor, scroll_book_actor;
static enum ScrollPose scroll_pose;
static bool scroll_blue;
static struct InputLink scroll_link;
static float scroll_hud_age = 11.f;
static bool scroll_hud_first_frame;
static unsigned scroll_slot, scroll_length, scroll_commands, scroll_art_slot;
static unsigned scroll_wiredash;
enum { SCROLL_NO_DASH = 3 };
static uint16_t scroll_evade_heading, scroll_attack_heading;
static const struct RootTurnTrack *scroll_turn_track;
static uint16_t scroll_turn_origin;
static Word scroll_pair_actor;
static float scroll_pair_left;
static unsigned scroll_pair_slot, scroll_idle_art = NO_ART_SLOT, scroll_pair_area;
static uint8_t scroll_redirection_area;
static bool scroll_auto_evade;
#ifndef RISE_LS_ITEMS
static unsigned scroll_feedback_serial;
static bool scroll_feedback_from_sheathe;
#endif
static bool scroll_idle(Word actor);

static bool scroll_menu_open(void)
{
    Word ref = FIELD(Word, base, 0x1838bd8);
    Word manager = ref ? FIELD(Word, ref, 0) : 0;
    Word menu = manager ? FIELD(Word, manager, 0x154) : 0;
    return menu && FIELD(Word, menu, 0) == base + 0x177aeb8 && FIELD(Word, menu, 0x48) != (Word)-1;
}

#ifndef RISE_LS_ITEMS
/* The damage carrier and ZL both block ordinary weapon commands, but
 * still own valid wire inputs. L belongs to the item bar even without
 * the legacy external wheel. */
static bool cb_wire_input_open(Word actor)
{
    Word pad = gameplay_pad();
    return actor && pad && cb_ground_sample_valid(actor) &&
        !(FIELD(Word,pad,PAD_HELD) & PAD_L) && !scroll_menu_open() &&
        !forge_graphics_isMenuOpen() && !radial_owns_input(actor);
}
#endif

static bool read_scroll_chord(Word actor, bool pressed)
{
    Word pad = gameplay_pad();
    if (!pad || (FIELD(Word, pad, PAD_HELD) & SCROLL_CHORD) != SCROLL_CHORD || !combat_active(actor)) return false;
#ifdef RISE_LS_ITEMS
    if (scroll_menu_open() || radial_owns_input(actor)) return false;
#else
    if (!cb_wire_input_open(actor)) return false;
#endif
    if (!pressed) return true;
    unsigned fresh = FIELD(Word, pad, PAD_PRESSED) & SCROLL_CHORD;
    return (fresh & PAD_ZL) || fresh == (PAD_X | PAD_A) ||
        (fresh && scroll_pair_actor == actor && scroll_pair_area == FIELD(uint8_t, actor, ROLL_AREA));
}

static bool scroll_chord_edge(Word actor)
{
    return read_scroll_chord(actor, true);
}

static bool scroll_chord(Word actor, bool pressed)
{
    return actor && FIELD(uint8_t, actor, PHYSICS_MODE) == 0 && read_scroll_chord(actor, pressed);
}

/* Shared code accepts the actual GU damage clip, phase and time.
 * The direction selector leads to the airborne or grounded cast. */
static unsigned cb_wirefall_route(unsigned action,unsigned physics,bool drawn)
{
    if (action == 25) return physics == 2 ? 77 : 80; /* travelling GU tumble */
    if (action == 4 || action == 5) {
        bool front = action == 4, air = physics == 2;
        if (!air && physics != 4) return 0;
        unsigned node = front ? (air ? 380 : 375) : (air ? 388 : 384);
        const struct CbFsmEdge *e = cb_route(node,CB_FSM_OTHER,-1,front ? (air ? 77 : 80) : (air ? 76 : 79));
        return e ? e->to : 0;
    }
    unsigned node;
    switch (action) {
    case 2: node = drawn ? 581 : 578; break;
    case 3: node = drawn ? 586 : 583; break;
    case 119: node = drawn ? 378 : 377; break;
    case 120: node = drawn ? 387 : 386; break;
    default: return 0;
    }
    const struct CbFsmEdge *e = cb_command(node,41);
    return cb_due(e,0.f) ? e->to : 0;
}

static unsigned cb_wirefall_cast(unsigned node,bool neutral,bool *opposite)
{
    if (node != 76 && node != 77 && node != 79 && node != 80) return 0;
    const struct CbFsmEdge *step = neutral ? cb_edge(node,CB_FSM_STICK,4) : cb_edge(node,CB_FSM_AUTO,-1);
    if (!step) return 0;
    *opposite = step->turn == 17;
    if (neutral) {
        if (!*opposite && step->turn != 16) return 0;
        step = cb_edge(step->to,CB_FSM_AUTO,-1);
    } else if (step->turn != 3) return 0;
    if (!step || (step->to != 49 && step->to != 50)) return 0;
    const struct CbFsmEdge *cast = cb_edge(step->to,CB_FSM_START,-1);
    return cast ? cast->to : 0;
}

static struct RiseWireRequest cb_wire_request;
static bool cb_wirefall_request(Word actor, Word pad)
{
    static Word owner;
    static unsigned area;
    if (!actor || !pad || FIELD(uint16_t,actor,ACTION_GROUP) != 64 ||
        scroll_menu_open() || forge_graphics_isMenuOpen() || radial_owns_input(actor)) {
        cb_wire_request.remaining = 0.f;
        return false;
    }
    unsigned zone = FIELD(uint8_t, actor, ROLL_AREA);
    if (owner != actor || area != zone) cb_wire_request.remaining = 0.f;
    owner = actor;
    area = zone;
    unsigned edge = rise_recovery_edge(FIELD(Word, pad, PAD_HELD), FIELD(Word, pad, PAD_PRESSED), PAD_ZL | PAD_B);
    unsigned action = FIELD(uint16_t,actor,ACTION_NO);
    if (!rise_request_ready(&cb_wire_request,action,edge,FIELD(float,actor,0x1c)) ||
        !try_wirefall(actor)) return false;
    cb_wire_request.remaining = 0.f;
    return true;
}

static bool cb_idle_swap(Word actor);
static bool cb_idle_art(Word actor,unsigned slot);

static unsigned cb_pair_origin(Word actor)
{
    if (scroll_idle(actor))
        return !(FIELD(uint8_t,actor,DRAWN) & 1) ? 1 : FIELD(Word,actor,CB_FORM) ? 2 : 3;
    if (wiredash_chain_window(actor)) return 4;
    if (wire_landing_wire_window(actor)) return 5;
    return FIELD(uint16_t,actor,ACTION_GROUP) == 4 ? 6 : 0;
}

static void update_scroll_pair(Word actor)
{
    static unsigned origin;
#ifdef RISE_LS_ITEMS
    bool active = actor && !scroll_menu_open() && !radial_owns_input(actor) && !forge_graphics_isMenuOpen();
#else
    bool active = cb_wire_input_open(actor);
    if (actor && !active) cb_drop_wire_inputs(actor);
#endif
    Word pad = active ? gameplay_pad() : 0;
    bool recovered = cb_wirefall_request(actor, pad);
    if (active) {
        if (recovered) {
            scroll_pair_actor = 0;
            scroll_idle_art = NO_ART_SLOT;
            return;
        }
        if (pad && (FIELD(Word,pad,PAD_HELD) & PAD_ZL) &&
            (FIELD(Word,pad,PAD_PRESSED) & SETTINGS_MORPH) && queue_wiredash_input(actor,2)) {
            scroll_pair_actor = 0;
            scroll_idle_art = NO_ART_SLOT;
            return;
        }
        unsigned held = pad ? FIELD(Word, pad, PAD_HELD) & SCROLL_CHORD : 0;
        unsigned fresh = pad ? FIELD(Word, pad, PAD_PRESSED) & (PAD_X | PAD_A) : 0;
        if (fresh && (held == (PAD_ZL | PAD_X) || held == (PAD_ZL | PAD_A))) {
            scroll_pair_actor = actor;
            scroll_pair_slot = held & PAD_A ? 1 : 0;
            origin = cb_pair_origin(actor);
            scroll_idle_art = (scroll_idle(actor) || wiredash_chain_window(actor) || wire_landing_wire_window(actor) ||
#ifdef RISE_LS_ITEMS
                medicine_wire_window(actor, 10.f) ||
#endif
                (!(FIELD(uint8_t,actor,DRAWN) & 1) && FIELD(uint16_t,actor,ACTION_GROUP)==4))
                ? scroll_pair_slot : NO_ART_SLOT;
            scroll_pair_left = 4.f;
            scroll_pair_area = FIELD(uint8_t, actor, ROLL_AREA);
            return;
        }
        if (scroll_pair_actor == actor && scroll_pair_area == FIELD(uint8_t, actor, ROLL_AREA)) {
            scroll_pair_left -= FIELD(float, actor, 0x1c);
            if (scroll_pair_left >= 0.f) return;
            scroll_pair_actor = 0;
            unsigned pending = scroll_idle_art;
            scroll_idle_art = NO_ART_SLOT;
            if (pending >= 2 || origin != cb_pair_origin(actor)) return;
            if (!(FIELD(uint8_t,actor,DRAWN) & 1)) queue_wiredash_input(actor,pending);
            else cb_idle_art(actor,pending);
            return;
        }
    }
    scroll_pair_actor = 0;
    scroll_idle_art = NO_ART_SLOT;
}

static bool scroll_single_art_edge(unsigned slot)
{
    Word pad = gameplay_pad();
    unsigned face = slot == 0 ? PAD_X : PAD_A;
    return slot < 2 && pad && (FIELD(Word, pad, PAD_HELD) & SCROLL_CHORD) == (PAD_ZL | face) &&
        (FIELD(Word, pad, PAD_PRESSED) & face);
}

static bool scroll_waits_for_face(Word actor, unsigned slot)
{
    return scroll_single_art_edge(slot) || (scroll_pair_actor == actor && scroll_pair_slot == slot);
}

static bool scroll_selects_saw(Word actor)
{
    return rise_tag_selects_saw(current_tag(), actor == scroll_book_actor && scroll_blue);
}

static bool scroll_selects_normal_morph(Word actor)
{
    return current_tag() & (actor == scroll_book_actor && scroll_blue ? RISE_MORPH_BLUE : RISE_MORPH_RED);
}

static bool scroll_bound(Word actor)
{
    return actor && actor == scroll_actor && is_action(actor, 16, SCROLL_ACTION) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + scroll_slot;
}

#ifndef RISE_LS_ITEMS
static bool cb_scroll_roll(Word actor)
{
    return scroll_bound(actor) && scroll_pose>=SCROLL_EVADE_SWORD;
}
#endif

static bool scroll_sheathed(Word actor)
{
    return scroll_bound(actor) && scroll_pose <= SCROLL_DASH;
}

static bool scroll_keeps_back_mount(Word actor)
{
    return actor && (scroll_sheathed(actor) ||
        (actor == scroll_book_actor && FIELD(uint16_t, actor, ACTION_GROUP) == 2 &&
         FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + scroll_motions[SCROLL_SHEATHED].slot));
}

static bool scroll_evade_wrist_handoff(Word actor, const struct DrawMountClip *outgoing)
{
    if (!scroll_bound(actor) || scroll_auto_evade) return false;
    return (scroll_pose == SCROLL_EVADE_AXE && outgoing == &mount_clips[scroll_motions[SCROLL_AXE].slot]) ||
        (scroll_pose == SCROLL_EVADE_SWORD &&
         (!outgoing || outgoing == &mount_clips[scroll_motions[SCROLL_SWORD].slot]));
}

static bool scroll_evade_invulnerable(Word actor)
{
    return scroll_bound(actor) && scroll_pose >= SCROLL_EVADE_SWORD && FIELD(float, actor, MAIN_FRAME) < 28.f;
}

static bool scroll_idle(Word actor)
{
    unsigned group = FIELD(uint16_t, actor, ACTION_GROUP);
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    return (group == 1 && action <= 5 && !blade_sheathe_request(action)) ||
        (group == 2 && (action <= 2 || field_gait_bound(actor)));
}

static bool bind_scroll(Word actor, enum ScrollPose pose, unsigned slot, unsigned length, float start)
{
    if (!contains_motion_set(actor, &slot, 1) || !play_blade_motion(actor, slot, start, 1.f)) return false;
    scroll_actor = actor;
    scroll_pose = pose;
    scroll_slot = slot;
    scroll_length = length;
    scroll_commands = 0;
    scroll_link = (struct InputLink){0};
    scroll_art_slot = NO_ART_SLOT;
    scroll_wiredash = SCROLL_NO_DASH;
    scroll_turn_track = 0;
    scroll_redirection_area = FIELD(uint8_t, actor, ROLL_AREA);
    scroll_auto_evade = false;
    return true;
}

static bool start_scroll(Word actor)
{
    bool drawn = FIELD(uint8_t, actor, DRAWN) & 1;
    enum ScrollPose pose = drawn ? (FIELD(Word, actor, CB_FORM) ? SCROLL_SWORD : SCROLL_AXE) : SCROLL_SHEATHED;
    if (!drawn && is_action(actor, 2, 2)) pose = SCROLL_DASH;
    const struct ScrollMotion *motion = &scroll_motions[pose];
    unsigned slot = motion->slot;
    if (!combat_active(actor) || scroll_menu_open() || !contains_motion_set(actor, &slot, 1)) return false;
    if (!is_action(actor, 16, SCROLL_ACTION)) request_action(actor, 16, SCROLL_ACTION);
    if (!is_action(actor, 16, SCROLL_ACTION) || !bind_scroll(actor, pose, slot, motion->length, 0.f)) return false;
#ifndef RISE_LS_ITEMS
    ++scroll_feedback_serial;
    scroll_feedback_from_sheathe = !drawn;
#endif
    scroll_idle_art = NO_ART_SLOT;
    scroll_pair_actor = 0;
    cb_scroll_node = cb_scroll_starts[pose][scroll_book_actor == actor && scroll_blue];
    scroll_blue = !(scroll_book_actor == actor && scroll_blue);
    scroll_hud_age = 0.f;
    scroll_hud_first_frame = true;
    scroll_book_actor = actor;
    switch_book_arts(actor, scroll_blue);
    if (saw_buff_actor == actor) {
        close_saw_attack(actor);
        saw_buff_actor = 0;
        saw_parent_hit = 0;
    }
    forge_log(1, "[rise-cb] Switch Skill Swap: %s scroll, %s", scroll_blue ? "blue" : "red",
        drawn ? (pose == SCROLL_SWORD ? "sword" : "axe") : "sheathed");
    return true;
}

static bool begin_scroll_evade(Word actor, bool redirection)
{
    unsigned direction = ROLL_BACK;
    if (!redirection) {
        if (FIELD(float, actor, ROLL_STAMINA) < 150.f) return false;
        uint16_t heading = cb_evade_heading(actor,cb_command(cb_scroll_node,24),scroll_evade_heading);
        int delta = (int16_t)(heading - FIELD(uint16_t, actor, HEADING));
        direction = 0;
        if (delta >= 24576 || delta <= -24576) direction = ROLL_BACK;
        else if (delta >= 8192) direction = ROLL_LEFT;
        else if (delta <= -8192) direction = ROLL_RIGHT;
    }
    bool sheathed = scroll_pose <= SCROLL_DASH;
    bool sword = sheathed || FIELD(Word, actor, CB_FORM) != 0;
    if (!bind_scroll(actor, sword ? SCROLL_EVADE_SWORD : SCROLL_EVADE_AXE,
            scroll_evade_slots[sword][direction], scroll_evade_lengths[sword][direction], 0.f)) return false;
    cb_scroll_node = cb_scroll_evades[sword][direction];
    scroll_auto_evade = redirection;
    scroll_turn_track = find_root_turn(scroll_slot);
    scroll_turn_origin = FIELD(uint16_t, actor, HEADING);
    if (sheathed) {
        set_blade_form(actor, 1);
        call(0x2a2560, actor, 1, 0, 0);
    }
#ifndef RISE_LS_ITEMS
    /* The eight Swap Evades (2935..2938, 4665..4668) are Roll at F0. */
    cb_reduce_debuff(actor,0);
#endif
    if (!redirection) {
        /* Same fixed-action cost and Constitution tiers as the axe step. */
        typedef void (__attribute__((pcs("aapcs-vfp"))) *StepCost)(Word, Word, float);
        ((StepCost)(uintptr_t)(base + 0x2a5ebc))(actor, 0, -150.f);
    }
    return true;
}

/* Sword and axe check different commands first. Remember which route
 * the press selected. A single weapon key is still a modifier for X/A.
 * Keep command 61 separate from the four-way moving discharge. */
static void cb_scroll_input(Word actor, unsigned node, float frame, bool axe,
                            unsigned press, unsigned held, unsigned weapon)
{
    const unsigned pair = BUTTON_X | BUTTON_A;
    unsigned fresh = press & (pair | (axe ? 0 : weapon));
    unsigned keys = link_keys(actor,&scroll_link,fresh,axe ? 0 : held & weapon);
    unsigned before = scroll_commands;
    bool xa = (fresh & pair) && (keys & pair) == pair;
    bool rx = !axe && (fresh & (weapon|BUTTON_X)) && (keys & (weapon|BUTTON_X)) == (weapon|BUTTON_X);
    bool ra = !axe && (fresh & (weapon|BUTTON_A)) && (keys & (weapon|BUTTON_A)) == (weapon|BUTTON_A);
    if (axe && (press & weapon) && cb_command_open(node,8,frame))
        scroll_commands |= 1u << SCROLL_MORPH;
    if (!fresh && (axe || !(held & weapon))) return;
    xa = xa && cb_command_open(node,4,frame);
    rx = rx && cb_command_open(node,6,frame);
    ra = ra && cb_command_open(node,5,frame);
    if (xa || rx || ra) {
        consume_link(&scroll_link,&scroll_commands);
        if (xa) scroll_commands |= 1u << SCROLL_XA;
        if (rx) scroll_commands |= 1u << SCROLL_MORPH;
        if (ra) scroll_commands |= 1u << SCROLL_LOAD;
        if (rx || ra) scroll_commands &= ~(1u << SCROLL_GUARD);
        return;
    }
    if (!axe && (held & weapon) && !(held & pair) && cb_command_open(node,31,frame))
        scroll_commands |= 1u << SCROLL_GUARD;
    if (fresh & BUTTON_X) {
        bool rush = axe && cb_in_front(actor,action_input_heading(actor),8192) && cb_command_open(node,61,frame);
        if (rush || cb_command_open(node,2,frame))
            scroll_commands |= 1u << (rush ? SCROLL_RUSH : SCROLL_X);
    } else if (fresh & BUTTON_A) {
        bool advance = axe && FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50 &&
                       book_slide_enabled(actor) && cb_command_open(node,80,frame);
        if (advance || cb_command_open(node,1,frame))
            scroll_commands |= 1u << (advance ? SCROLL_MOVE_A : SCROLL_A);
        if (advance) scroll_attack_heading = action_input_heading(actor);
    }
    if (fresh && cb_command_open(node,4,frame)) link_single(&scroll_link,fresh,scroll_commands & ~before);
}

static unsigned cb_scroll_bit(int cmd)
{
    switch (cmd) {
    case 4: return 1u << SCROLL_XA;
    case 6: case 8: return 1u << SCROLL_MORPH;
    case 5: return 1u << SCROLL_LOAD;
    case 31: return 1u << SCROLL_GUARD;
    case 61: return 1u << SCROLL_RUSH;
    case 80: return 1u << SCROLL_MOVE_A;
    case 2: return 1u << SCROLL_X;
    case 1: return 1u << SCROLL_A;
    case 23: return 1u << SCROLL_Y;
    default: return 0;
    }
}

static const struct CbFsmEdge *cb_scroll_pick(unsigned node, unsigned commands, float frame)
{
    unsigned count;
    const struct CbFsmEdge *edges = cb_fsm_find(node,&count);
    for (unsigned i=0; i<count; ++i) {
        const struct CbFsmEdge *e = edges+i;
        if (e->kind == CB_FSM_CMD && (commands & cb_scroll_bit(e->cmd)) && cb_due(e,frame)) return e;
    }
    return 0;
}

static void read_scroll_commands(Word actor, float frame)
{
    if (scroll_pose == SCROLL_DASH) return;
#ifdef RISE_LS_ITEMS
    if (scroll_menu_open() || radial_owns_input(actor) || forge_graphics_isMenuOpen() ||
        !cb_ground_sample_valid(actor)) {
#else
    if (!cb_wire_input_open(actor)) {
#endif
        scroll_commands = 0;
        scroll_link = (struct InputLink){0};
        scroll_art_slot = NO_ART_SLOT;
        scroll_wiredash = SCROLL_NO_DASH;
        return;
    }
    Word pad = gameplay_pad();
    unsigned fresh = pad ? FIELD(Word, pad, PAD_PRESSED) : 0;
    if (art_modifier_held()) {
        consume_link(&scroll_link,&scroll_commands);
        /* Common nodes 2933/2941 buffer Hunter Wire from F50 and commit at F70. */
        if (scroll_pose == SCROLL_SHEATHED && cb_open(cb_command(cb_scroll_node,39),frame) &&
            !scroll_chord(actor, false)) {
            if (fresh & SETTINGS_MORPH) scroll_wiredash = 2;
            else if (scroll_single_art_edge(0)) scroll_wiredash = 0;
            else if (scroll_single_art_edge(1)) scroll_wiredash = 1;
        }
        if (scroll_pose != SCROLL_SHEATHED && cb_open(cb_command(cb_scroll_node,37),frame))
            buffer_hunter_art(actor, &scroll_art_slot);
        return;
    }
    if (cb_sample.blocked) {
        consume_link(&scroll_link,&scroll_commands);
        return;
    }
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned weapon = weapon_button();
    if (cb_open(cb_command(cb_scroll_node,24),frame) && (fresh & PAD_B)) {
        scroll_commands |= 1u << SCROLL_B;
        scroll_evade_heading = action_input_heading(actor);
    }
    if (scroll_pose == SCROLL_SHEATHED) {
        /* 2933/2941: the weapon-button draw (22) precedes the sword draw (21).
           Both accept physical edges from F50 and execute at F70. */
        if (cb_open(cb_command(cb_scroll_node,22),frame) && sheathed_axe_pressed(fresh))
            scroll_commands |= 1u << SCROLL_MORPH;
        if (cb_open(cb_command(cb_scroll_node,21),frame) && (fresh & PAD_X)) scroll_commands |= 1u << SCROLL_X;
        if (cb_due(cb_command(cb_scroll_node,21),frame) && (fresh & PAD_Y) && !(FIELD(Word, pad, PAD_HELD) & PAD_L))
            scroll_commands |= 1u << SCROLL_Y;
        return;
    }
    if (cb_open(cb_command(cb_scroll_node,23),frame) && sheathe_requested(actor))
        scroll_commands |= 1u << SCROLL_Y;
    unsigned buttons = (fresh & PAD_X ? BUTTON_X : 0) | (fresh & PAD_A ? BUTTON_A : 0) |
                       (pressed & weapon);
    cb_scroll_input(actor,cb_scroll_node,frame,scroll_pose == SCROLL_AXE || scroll_pose == SCROLL_EVADE_AXE,
                    buttons,held,weapon);
}

static bool begin_scroll_axe_transition(Word actor, const struct AxeTransition *link)
{
    unsigned slot = link->slot;
    unsigned action = axe_motions[link->target].action;
    request_action(actor, 16, action);
    if (!is_action(actor, 16, action) || !contains_motion_set(actor, &slot, 1) ||
        !play_blade_motion_blended(actor, slot, 0.f, 1.f, link->enter_blend)) return false;
    axe_actor = actor;
    axe_move = link->target;
    axe_turn.delta = 0;
    cb_axe_travel = cb_axe_route_turn = false;
    axe_slot = slot;
    axe_transition = link;
    axe_commands = 0;
    axe_link = (struct InputLink){0};
    axe_art_slot = NO_ART_SLOT;
    axe_hit_live = axe_phial_pending = false;
    return true;
}

static bool scroll_follow(Word actor, float frame)
{
    if (scroll_pose == SCROLL_SHEATHED) {
        bool axe = (scroll_commands & (1u << SCROLL_MORPH)) != 0;
        if ((!axe && !(scroll_commands & (1u << SCROLL_X))) ||
            !cb_due(cb_command(cb_scroll_node,axe ? 22 : 21),frame)) return false;
        bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
        enum RollDraw draw = axe ? ROLL_DRAW_AXE : moving ? ROLL_DRAW_SWORD : ROLL_DRAW_READY;
        if (!begin_ground_draw(actor,draw,input_heading(actor))) return false;
        scroll_actor = 0;
        return true;
    }
    const struct CbFsmEdge *e = cb_scroll_pick(cb_scroll_node,scroll_commands,frame);
    if (!e) return false;
    if ((e->cmd == 1 || e->cmd == 2 || e->cmd == 61 || e->cmd == 80 || e->cmd == 31) &&
        link_waiting(actor,&scroll_link,cb_scroll_bit(e->cmd)) && !blade_exit_due(actor,frame,scroll_length))
        return true;
    bool axe = scroll_pose == SCROLL_AXE || scroll_pose == SCROLL_EVADE_AXE;
    scroll_actor = 0;
    if (e->cmd == 6 || e->cmd == 8) {
        cb_combo_morph(actor,axe ? MORPH_TO_SWORD : MORPH_TO_AXE,0,e);
    } else if (e->cmd == 5) {
        cb_combo_load(actor,e);
    } else if (e->cmd == 31) {
        cb_enter_guard(actor,e);
    } else if (e->cmd == 23) {
        request_action(actor,1,blade_sheathe_action(actor));
    } else if (!axe) {
        if (!cb_follow_sword(actor,e,0.f)) { scroll_actor = actor; return false; }
    } else if (e->cmd == 4) {
        if (!start_ground_release_at(actor,e->to == 4262 ? RELEASE_SCROLL_BRIDGE : RELEASE_AXE_CUE,e->entry)) {
            scroll_actor = actor;
            return false;
        }
    } else {
        if (e->cmd == 80 && expansion_move(actor,0,frame,ex_direction_from(actor,scroll_attack_heading)))
            return true;
        bool bridge = e->to == 4130 || e->to == 4241 || e->to == 4292 || e->to == 4138;
        enum AxeMove target;
        if (bridge) {
            const struct CbFsmEdge *end = cb_end(e->to);
            if (end && (end->to == 4242 || end->to == 4293)) end = cb_edge(end->to,CB_FSM_AUTO,-1);
            if (!end) { scroll_actor=actor; return false; }
            target = e->to == 4130 ? AXE_UP : e->to == 4138 ? AXE_RUSH : AXE_ELEMENT_ONE;
            cb_scroll_bridge = (struct AxeTransition){
                target,e->to == 4130 ? 23 : e->to == 4241 ? 22 : e->to == 4292 ? 21 : 19,
                e->to == 4130 ? 28 : e->to == 4241 ? 19 : 30,
                end->entry,e->blend,end->blend,e->to == 4292};
            if (!begin_scroll_axe_transition(actor,&cb_scroll_bridge)) {
                scroll_actor = actor;
                if (scroll_bound(actor)) return false;
                scroll_actor = 0;
                return true; /* GU selected another carrier. */
            }
        } else {
            target = e->to == 4135 ? AXE_RUSH : cb_axe_target(e->to);
            if (target == AXE_MOVE_COUNT) { scroll_actor = actor; return false; }
        }
        cb_axe_entry(actor,e,target,bridge);
    }
    return true;
}

static void update_scroll(Word actor)
{
    float frame = FIELD(float, actor, MAIN_FRAME);
    apply_root_turn(actor, scroll_turn_track, scroll_turn_origin, frame);
    read_scroll_commands(actor, frame);
    if ((scroll_commands & (1u << SCROLL_B)) && cb_due(cb_command(cb_scroll_node,24),frame)) {
        scroll_commands &= ~(1u << SCROLL_B);
        if (scroll_pose < SCROLL_EVADE_SWORD) {
            if (begin_scroll_evade(actor, false)) return;
        } else if (FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
            scroll_actor = 0;
            cb_evade(actor,cb_command(cb_scroll_node,24),scroll_evade_heading);
            return;
        }
    }
    if (scroll_pose == SCROLL_SHEATHED && cb_due(cb_command(cb_scroll_node,39),frame) && scroll_wiredash < SCROLL_NO_DASH &&
        !scroll_waits_for_face(actor, scroll_wiredash)) {
        unsigned kind = scroll_wiredash;
        scroll_wiredash = SCROLL_NO_DASH;
        if (start_wiredash(actor, kind)) return;
    }
    if (scroll_pose >= SCROLL_SWORD && cb_due(cb_command(cb_scroll_node,37),frame)) {
        /* There is no direct route from one swap to another in these poses. */
        if (scroll_art_slot == SCROLL_ART_SLOT) scroll_art_slot = NO_ART_SLOT;
        struct HunterArtAction art = {.node=cb_scroll_node};
        if (prepare_hunter_art(actor, &scroll_art_slot, &art)) {
            scroll_actor = 0;
            perform_hunter_art(actor, &art);
            return;
        }
    }
    if (scroll_follow(actor, frame)) return;
    if (scroll_pose == SCROLL_SHEATHED && (scroll_commands & (1u << SCROLL_Y))) {
        scroll_commands &= ~(1u << SCROLL_Y);
#ifdef RISE_LS_ITEMS
        if (begin_selected_item(actor)) {
            scroll_actor = 0;
            return;
        }
#endif
    }
    const struct CbFsmEdge *walk = cb_walk(cb_scroll_node);
    const struct CbFsmEdge *end = cb_end(cb_scroll_node);
    if (cb_due(walk,frame) && !scroll_menu_open() && !radial_owns_input(actor) &&
        (scroll_pose == SCROLL_SHEATHED ? FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50 : cb_can_walk(actor)) &&
        (scroll_pose != SCROLL_EVADE_SWORD || frame < scroll_length)) {
        scroll_actor = 0;
        if (scroll_pose == SCROLL_SHEATHED) request_scroll_field_gait(actor,cb_scroll_node,frame);
        else cb_request_walk(actor,walk);
    } else if (frame >= scroll_length && scroll_pose == SCROLL_DASH && end &&
        bind_scroll(actor, SCROLL_SHEATHED, scroll_motions[SCROLL_SHEATHED].slot,
            scroll_motions[SCROLL_SHEATHED].length, end->entry)) {
        cb_scroll_node = end->to;
        return;
    } else if (frame >= scroll_length) {
        scroll_actor = 0;
        if (scroll_pose >= SCROLL_SWORD && !scroll_commands && scroll_art_slot == NO_ART_SLOT &&
            cb_finish_ready(actor,end)) return;
        request_action(actor, 1, 0);
    }
}

static void update_scroll_owner(Word actor)
{
    if (!actor || (scroll_actor && !scroll_bound(actor))) scroll_actor = 0;
    if (scroll_book_actor != actor || !actor) {
        scroll_book_actor = 0;
        scroll_blue = false;
        scroll_hud_age = 11.f;
        scroll_hud_first_frame = false;
    }
    if (counter_ready && actor) cb_idle_swap(actor);
    update_scroll_pair(actor);
}
