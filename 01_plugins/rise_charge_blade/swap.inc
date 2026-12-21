/* Switch Skill Swap and Swap Evade. The active scroll selects both groups of Silkbinds. */
enum ScrollPose { SCROLL_SHEATHED, SCROLL_DASH, SCROLL_SWORD, SCROLL_AXE, SCROLL_EVADE_SWORD, SCROLL_EVADE_AXE };
enum ScrollCommand { SCROLL_B, SCROLL_X, SCROLL_A, SCROLL_XA, SCROLL_MORPH, SCROLL_LOAD, SCROLL_GUARD, SCROLL_Y };
enum { SCROLL_ACTION = SWORD_CHARGE_ACTION, SCROLL_CHORD = PAD_ZL | PAD_X | PAD_A, PAD_B = 0x4000 };

struct ScrollMotion { uint8_t slot, length, evade, attack, art, guard, walk; };
static const struct ScrollMotion scroll_motions[] = {
    [SCROLL_SHEATHED]     = {27, 128, 70, 70,  0,  0, 70},
    [SCROLL_DASH]         = {28,  32,  0,  0,  0,  0,  0},
    [SCROLL_SWORD]        = {38,  93, 45, 50, 60, 50, 65},
    [SCROLL_AXE]          = {37,  97, 56, 70, 80,  0, 80},
    [SCROLL_EVADE_SWORD]  = {36, 127, 66, 66, 66, 85, 66},
    [SCROLL_EVADE_AXE]    = {30, 138, 70, 70, 70,  0, 80},
};
static const uint8_t scroll_evade_slots[2][4] = {{30, 26, 29, 25}, {36, 34, 35, 31}};
static const uint8_t scroll_evade_lengths[2][4] = {{138, 138, 138, 133}, {127, 117, 117, 123}};
static const struct AxeTransition scroll_axe_up = {AXE_UP, 23, 28, 42, 0, 0};
static const struct AxeTransition scroll_axe_element = {AXE_ELEMENT_ONE, 22, 19, 37, 0, 0};
static const struct AxeTransition scroll_axe_rush_element = {AXE_ELEMENT_ONE, 21, 30, 37, 0, 0};
static const struct AxeTransition scroll_axe_rush_strike = {AXE_RUSH, 19, 30, 12, 0, 0};

static Word scroll_actor, scroll_book_actor;
static enum ScrollPose scroll_pose;
static bool scroll_blue, scroll_directional;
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

static bool read_scroll_chord(Word actor, bool pressed)
{
    Word pad = gameplay_pad();
    if (!pad || (FIELD(Word, pad, PAD_HELD) & SCROLL_CHORD) != SCROLL_CHORD || !combat_active(actor) ||
        scroll_menu_open() || radial_owns_input(actor)) return false;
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

static bool cb_wirefall_request(Word actor, Word pad)
{
    static struct RiseWireRequest request;
    static Word owner;
    static unsigned area;
    if (!actor || !pad || FIELD(uint16_t, actor, ACTION_GROUP) != 64) {
        request.remaining = 0.f;
        return false;
    }
    unsigned zone = FIELD(uint8_t, actor, ROLL_AREA);
    if (owner != actor || area != zone) request.remaining = 0.f;
    owner = actor;
    area = zone;
    unsigned edge = rise_recovery_edge(FIELD(Word, pad, PAD_HELD), FIELD(Word, pad, PAD_PRESSED), PAD_ZL | PAD_B);
    if (!rise_request_ready(&request, FIELD(uint16_t, actor, ACTION_NO), edge, FIELD(float, actor, 0x1c)) ||
        !try_wirefall(actor)) return false;
    request.remaining = 0.f;
    return true;
}

static void update_scroll_pair(Word actor)
{
    bool active = actor && !scroll_menu_open() && !radial_owns_input(actor) && !forge_graphics_isMenuOpen();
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
            if (pending < 2 && !(FIELD(uint8_t,actor,DRAWN) & 1)) {
                queue_wiredash_input(actor,pending);
            } else if (pending < NO_ART_SLOT && scroll_idle(actor)) {
                struct HunterArtAction art = {0};
                if (prepare_hunter_art(actor, &pending, &art)) perform_hunter_art(actor, &art);
            }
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
        int delta = (int16_t)(scroll_evade_heading - FIELD(uint16_t, actor, HEADING));
        direction = 0;
        if (delta >= 24576 || delta <= -24576) direction = ROLL_BACK;
        else if (delta >= 8192) direction = ROLL_LEFT;
        else if (delta <= -8192) direction = ROLL_RIGHT;
    }
    bool sheathed = scroll_pose <= SCROLL_DASH;
    bool sword = sheathed || FIELD(Word, actor, CB_FORM) != 0;
    if (!bind_scroll(actor, sword ? SCROLL_EVADE_SWORD : SCROLL_EVADE_AXE,
            scroll_evade_slots[sword][direction], scroll_evade_lengths[sword][direction], 0.f)) return false;
    scroll_auto_evade = redirection;
    scroll_turn_track = find_root_turn(scroll_slot);
    scroll_turn_origin = FIELD(uint16_t, actor, HEADING);
    if (sheathed) {
        set_blade_form(actor, 1);
        call(0x2a2560, actor, 1, 0, 0);
    }
    if (!redirection) {
        typedef void (__attribute__((pcs("aapcs-vfp"))) *Stamina)(Word, float);
        ((Stamina)(uintptr_t)(base + 0x2a5ce4))(actor, -150.f);
    }
    return true;
}

static void read_scroll_commands(Word actor, const struct ScrollMotion *motion, float frame)
{
    if (scroll_menu_open() || radial_owns_input(actor)) return;
    Word pad = gameplay_pad();
    unsigned fresh = pad ? FIELD(Word, pad, PAD_PRESSED) : 0;
    if (art_modifier_held()) {
        /* Common nodes 2933/2941 buffer Hunter Wire from F50 and commit at F70. */
        if (scroll_pose == SCROLL_SHEATHED && in_input_window(frame, 70, 0, 20) &&
            !scroll_chord(actor, false)) {
            if (fresh & SETTINGS_MORPH) scroll_wiredash = 2;
            else if (scroll_single_art_edge(0)) scroll_wiredash = 0;
            else if (scroll_single_art_edge(1)) scroll_wiredash = 1;
        }
        if (motion->art && in_input_window(frame, motion->art, 0, 20))
            buffer_hunter_art(actor, &scroll_art_slot);
        return;
    }
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned weapon = weapon_button();
    if (motion->evade && in_input_window(frame, motion->evade, 0, 20) && (fresh & PAD_B)) {
        scroll_commands |= 1u << SCROLL_B;
        scroll_evade_heading = action_input_heading(actor);
    }
    if (scroll_pose == SCROLL_SHEATHED) {
        /* 2933/2941: the weapon-button draw (22) precedes the sword draw (21).
           Both accept physical edges from F50 and execute at F70. */
        if (in_input_window(frame, motion->attack, 0, 20)) {
            if (sheathed_axe_pressed(fresh)) scroll_commands |= 1u << SCROLL_MORPH;
            if (fresh & PAD_X) scroll_commands |= 1u << SCROLL_X;
        }
        if (frame >= motion->attack && (fresh & PAD_Y) && !(FIELD(Word, pad, PAD_HELD) & PAD_L))
            scroll_commands |= 1u << SCROLL_Y;
        return;
    }
    unsigned sheathe = scroll_pose == SCROLL_EVADE_AXE ? 80 : motion->art;
    if (sheathe && in_input_window(frame, sheathe, 0, 20) && sheathe_requested(actor))
        scroll_commands |= 1u << SCROLL_Y;
    if (motion->guard && in_input_window(frame,
            scroll_slot == 31 ? 80 : motion->guard, 0, 20) && (held & weapon) && !(held & (BUTTON_X | BUTTON_A)))
        scroll_commands |= 1u << SCROLL_GUARD;
    if (!motion->attack || !in_input_window(frame, motion->attack, 0, 20)) return;
    enum ScrollCommand command;
    if ((held & (BUTTON_X | BUTTON_A)) == (BUTTON_X | BUTTON_A) && (fresh & (PAD_X | PAD_A))) command = SCROLL_XA;
    else if ((held & weapon) && (fresh & PAD_X)) command = SCROLL_MORPH;
    else if ((held & weapon) && (fresh & PAD_A)) command = SCROLL_LOAD;
    else if ((scroll_pose == SCROLL_AXE || scroll_pose == SCROLL_EVADE_AXE) && (pressed & weapon)) command = SCROLL_MORPH;
    else if (fresh & PAD_X) command = SCROLL_X;
    else if (fresh & PAD_A) command = SCROLL_A;
    else return;
    scroll_commands |= 1u << command;
    scroll_directional = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    scroll_attack_heading = action_input_heading(actor);
}

static void begin_scroll_axe_transition(Word actor, const struct AxeTransition *link)
{
    unsigned slot = link->slot;
    unsigned action = axe_motions[link->target].action;
    request_action(actor, 16, action);
    if (!is_action(actor, 16, action) || !contains_motion_set(actor, &slot, 1) ||
        !play_blade_motion_blended(actor, slot, 0.f, 1.f, 8)) return;
    axe_actor = actor;
    axe_move = link->target;
    axe_slot = slot;
    axe_transition = link;
    axe_commands = 0;
    axe_hit_live = axe_phial_pending = false;
}

static bool scroll_follow(Word actor, const struct ScrollMotion *motion, float frame)
{
    unsigned commands = scroll_commands;
    if (frame < motion->attack || !(commands & ((1u << SCROLL_GUARD) - (1u << SCROLL_X)))) return false;
    bool axe = scroll_pose == SCROLL_AXE || scroll_pose == SCROLL_EVADE_AXE;
    if (scroll_pose == SCROLL_SHEATHED) {
        bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
        enum RollDraw draw = commands & (1u << SCROLL_MORPH) ? ROLL_DRAW_AXE :
            moving ? ROLL_DRAW_SWORD : ROLL_DRAW_READY;
        if (!begin_ground_draw(actor, draw, input_heading(actor))) return false;
        scroll_actor = 0;
    } else if (commands & (1u << SCROLL_XA)) {
        scroll_actor = 0;
        if (!axe) next_sword(actor, SWORD_RUSH);
        else start_ground_release(actor, scroll_pose == SCROLL_EVADE_AXE && frame <= 90.f ?
            RELEASE_SCROLL_BRIDGE : RELEASE_AXE_CUE);
    } else if (commands & (1u << SCROLL_MORPH)) {
        scroll_actor = 0;
        request_action(actor, 16, axe ? MORPH_TO_SWORD : MORPH_TO_AXE);
    } else if (!axe) {
        scroll_actor = 0;
        if (commands & (1u << SCROLL_LOAD)) request_action(actor, 16, sword_load_action(actor));
        else if (commands & (1u << SCROLL_X)) next_sword(actor, scroll_pose == SCROLL_SWORD ? SWORD_VERTICAL : SWORD_UP);
        else next_sword(actor, SWORD_CHARGE_START);
    } else {
        if (!(commands & ((1u << SCROLL_X) | (1u << SCROLL_A)))) return false;
        scroll_actor = 0;
        bool x = commands & (1u << SCROLL_X);
        if (!x && !book_slide_enabled(actor)) scroll_directional=false;
        if (!x && scroll_directional &&
            expansion_move(actor,0,frame,ex_direction_from(actor,scroll_attack_heading))) return true;
        if (scroll_directional) face_heading(actor, scroll_attack_heading);
        if (scroll_pose == SCROLL_EVADE_AXE && frame <= 76.f && (scroll_directional || !x)) {
            begin_scroll_axe_transition(actor, scroll_directional ?
                (x ? &scroll_axe_rush_strike : &scroll_axe_rush_element) : &scroll_axe_element);
        } else if (commands & (1u << SCROLL_X)) {
            if (scroll_pose == SCROLL_AXE && !scroll_directional) begin_scroll_axe_transition(actor, &scroll_axe_up);
            else next_axe(actor, scroll_directional ? AXE_RUSH : AXE_UP);
        } else {
            next_axe(actor, scroll_directional ? AXE_RUSH_CUE : AXE_ELEMENT_ONE);
        }
    }
    return true;
}

static void update_scroll(Word actor)
{
    float frame = FIELD(float, actor, MAIN_FRAME);
    apply_root_turn(actor, scroll_turn_track, scroll_turn_origin, frame);
    const struct ScrollMotion *motion = &scroll_motions[scroll_pose];
    read_scroll_commands(actor, motion, frame);
    if ((scroll_commands & (1u << SCROLL_B)) && frame >= motion->evade) {
        scroll_commands &= ~(1u << SCROLL_B);
        if (scroll_pose < SCROLL_EVADE_SWORD) {
            if (begin_scroll_evade(actor, false)) return;
        } else if (FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
            scroll_actor = 0;
            request_rise_roll(actor, scroll_evade_heading);
            return;
        }
    }
    if (scroll_pose == SCROLL_SHEATHED && frame >= 70.f && scroll_wiredash < SCROLL_NO_DASH &&
        !scroll_waits_for_face(actor, scroll_wiredash)) {
        unsigned kind = scroll_wiredash;
        scroll_wiredash = SCROLL_NO_DASH;
        if (start_wiredash(actor, kind)) return;
    }
    if (motion->art && frame >= motion->art) {
        /* There is no direct route from one swap to another in these poses. */
        if (scroll_art_slot == SCROLL_ART_SLOT) scroll_art_slot = NO_ART_SLOT;
        struct HunterArtAction art = {0};
        if (prepare_hunter_art(actor, &scroll_art_slot, &art)) {
            scroll_actor = 0;
            perform_hunter_art(actor, &art);
            return;
        }
    }
    if (scroll_follow(actor, motion, frame)) return;
    if ((scroll_commands & (1u << SCROLL_GUARD)) && frame >= (scroll_slot == 31 ? 80 : motion->guard)) {
        scroll_actor = 0;
        request_action(actor, 32, 0);
        return;
    } else if ((scroll_commands & (1u << SCROLL_Y)) && frame >= (scroll_pose == SCROLL_EVADE_AXE ? 80 : motion->art)) {
        scroll_commands &= ~(1u << SCROLL_Y);
        if (scroll_pose == SCROLL_SHEATHED) {
#ifdef RISE_LS_ITEMS
            if (begin_selected_item(actor)) {
                scroll_actor = 0;
                return;
            }
#endif
        } else {
            scroll_actor = 0;
            request_action(actor, 1, blade_sheathe_action(actor));
            return;
        }
    }
    if (motion->walk && frame >= motion->walk && FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50 &&
        (scroll_pose != SCROLL_EVADE_SWORD || frame < scroll_length)) {
        scroll_actor = 0;
        if (scroll_pose == SCROLL_SHEATHED) request_scroll_field_gait(actor);
        else request_drawn_walk(actor, scroll_pose >= SCROLL_EVADE_SWORD);
    } else if (frame >= scroll_length && scroll_pose == SCROLL_DASH &&
        bind_scroll(actor, SCROLL_SHEATHED, scroll_motions[SCROLL_SHEATHED].slot,
            scroll_motions[SCROLL_SHEATHED].length, 41.f)) {
        return;
    } else if (frame >= scroll_length) {
        scroll_actor = 0;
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
    if (counter_ready && actor && scroll_idle(actor) && scroll_chord(actor, true)) start_scroll(actor);
    update_scroll_pair(actor);
}
