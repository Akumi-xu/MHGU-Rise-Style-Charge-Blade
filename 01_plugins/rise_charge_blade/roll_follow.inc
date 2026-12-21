/* ChargeAxe.motfsm2.43, sword nodes 243–245/248 and axe nodes 3992/3994–3996. */
enum RollFollow { ROLL_LOAD, ROLL_GUARD, ROLL_COMBO, ROLL_SLIDE, ROLL_A, ROLL_MORPH, ROLL_X, ROLL_SHEATHE };
struct RollWindow { uint8_t start, pre; };
struct RollFollowWindows {
    struct RollWindow attack, charge, guard, combo, late_art, swap, sheathe;
};
static const struct RollFollowWindows roll_follows[2][3] = {
    /* Forward, side, back. An empty window has no dedicated command. */
    {{ {46,10}, {46,10}, {0,0}, {46,10}, {56,20}, {46,10}, {68,0} },
     { {50,10}, {50,18}, {0,0}, {46,10}, {56,20}, {50,14}, {0,0} },
     { {64,10}, {64,10}, {0,0}, {46,10}, {74,20}, {64,10}, {90,0} }},
    {{ {45,20}, {50,25}, {55,20}, {45,20}, {45,20}, {45,20}, {55,0} },
     { {28,10}, {28,10}, {28,10}, {28,10}, {28,10}, {28,10}, {0,0} },
     { {75,20}, {75,30}, {80,20}, {75,20}, {75,20}, {75,20}, {95,0} }},
};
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
    const unsigned *slots = roll_slots[sword];
    return &roll_follows[sword][roll_slot == slots[0] ? 0 : roll_slot == slots[ROLL_BACK] ? 2 : 1];
}

static bool roll_input_open(float frame, struct RollWindow window)
{
    return window.start && frame >= window.start - window.pre;
}

static struct RollWindow roll_art_window(Word actor, const struct RollFollowWindows *windows, unsigned slot)
{
    if (slot == SCROLL_ART_SLOT) return windows->swap;
    (void)actor;
    return slot == 1 ? windows->late_art : windows->attack;
}


static void read_roll_commands(Word actor, const struct RollFollowWindows *windows, float frame, bool sword)
{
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

    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned weapon = weapon_button();
    unsigned combo = BUTTON_X | BUTTON_A;
    bool directional = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    bool sword_side = sword && windows == &roll_follows[true][1];
    bool attack_open = roll_input_open(frame, windows->attack);
    bool combo_open = roll_input_open(frame, windows->combo);
    bool charge_open = roll_input_open(frame, windows->charge);
    bool guard_open = roll_input_open(frame, windows->guard);
    unsigned fresh = pressed & (combo | (sword ? weapon : 0));
    unsigned paired = link_keys(actor, &roll_link, fresh, sword ? held & weapon : 0);
    unsigned load = weapon | BUTTON_A;
    unsigned morph = weapon | BUTTON_X;
    bool load_pair = sword && attack_open && (fresh & load) && (paired & load) == load;
    bool morph_pair = sword && attack_open && (fresh & morph) && (paired & morph) == morph;
    bool attack_pair = combo_open && (fresh & combo) && (paired & combo) == combo;
    if (sheathe_requested(actor) && roll_input_open(frame, windows->sheathe)) roll_commands |= 1u << ROLL_SHEATHE;
    unsigned before = roll_commands;
    if (load_pair || morph_pair) {
        consume_link(&roll_link, &roll_commands);
        roll_commands &= ~(1u << ROLL_GUARD);
        roll_commands |= 1u << (load_pair ? ROLL_LOAD : ROLL_MORPH);
    } else if (sword ? (held & weapon) : (pressed & weapon)) {
        if (sword && !(held & combo) && guard_open &&
            ((pressed & weapon) || !(roll_commands & ((1u << ROLL_MORPH) | (1u << ROLL_LOAD)))))
            roll_commands |= 1u << ROLL_GUARD;
        if (!sword && attack_open) roll_commands |= 1u << ROLL_MORPH;
    } else if (attack_pair) {
        consume_link(&roll_link, &roll_commands);
        roll_commands |= 1u << ROLL_COMBO;
        if (!sword) roll_release_turn = release_input_turn(actor);
    } else if ((pressed & BUTTON_A) || (sword_side && (roll_commands & (1u << ROLL_A)) &&
               !(roll_commands & (1u << ROLL_SLIDE)) && (held & BUTTON_A) && !(held & BUTTON_X))) {
        if (sword_side && directional && attack_open && book_slide_enabled(actor)) {
            roll_slide = sword_slide_move(actor);
            roll_commands |= 1u << ROLL_SLIDE;
        } else if (roll_input_open(frame, windows->charge)) {
            if (!sword) roll_ed_direction = expansion_direction(actor);
            roll_commands |= 1u << ROLL_A;
        }
    } else if ((pressed & BUTTON_X) && attack_open) {
        roll_rush = !sword && directional;
        roll_attack_heading = action_input_heading(actor);
        roll_commands |= 1u << ROLL_X;
    }
    if (!load_pair && !morph_pair && !attack_pair && (attack_open || combo_open || charge_open || guard_open))
        link_single(&roll_link, fresh, roll_commands & ~before);
}

static void roll_follow_sword(Word actor, enum SwordMove move)
{
    roll_attack_blend.actor = actor;
    roll_attack_blend.slot = sword_motions[move].slot;
    roll_attack_blend.frames = 10;
    next_sword(actor, move);
    roll_attack_blend.actor = 0;
}

static void roll_follow_axe(Word actor, enum AxeMove move)
{
    roll_attack_blend.actor = actor;
    roll_attack_blend.slot = axe_motions[move].slot;
    /* Node 3994's stationary upward slash uses 20 frames. The advancing
       strike and the corresponding side/back transitions use 10. */
    roll_attack_blend.frames = move == AXE_UP && roll_slot == roll_slots[false][0] ? 20 : 10;
    next_axe(actor, move);
    roll_attack_blend.actor = 0;
}

static bool commit_roll_follow(Word actor, const struct RollFollowWindows *windows, float frame, bool sword)
{
    struct HunterArtAction art = {0};
    if (roll_art != NO_ART_SLOT && frame >= roll_art_window(actor, windows, roll_art).start &&
        prepare_hunter_art(actor, &roll_art, &art)) {
        roll_actor = 0;
        forge_log(1, "[rise-cb] roll %u art %u at %.1f", roll_slot, art.action, (double)frame);
        perform_hunter_art(actor, &art);
        return true;
    }
    const struct RollWindow command_windows[] = {
        [ROLL_LOAD] = windows->attack, [ROLL_GUARD] = windows->guard, [ROLL_COMBO] = windows->combo,
        [ROLL_SLIDE] = windows->attack, [ROLL_A] = windows->charge, [ROLL_MORPH] = windows->attack,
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
        case ROLL_LOAD: request_action(actor, 16, sword_load_action(actor)); break;
        case ROLL_GUARD: request_action(actor, 32, 0); break;
        case ROLL_COMBO:
            if (sword) roll_follow_sword(actor, SWORD_RUSH);
            else follow_ground_release(actor, RELEASE_AXE_CUE, roll_release_turn);
            break;
        case ROLL_SLIDE: roll_follow_sword(actor, roll_slide); break;
        case ROLL_A:
            if (sword) roll_follow_sword(actor, SWORD_CHARGE_START);
            else if (!expansion_move(actor, 0, frame, roll_ed_direction))
                roll_follow_axe(actor, book_slide_enabled(actor) ? AXE_RUSH_CUE : AXE_ELEMENT_ONE);
            break;
        case ROLL_MORPH: request_action(actor, 16, sword ? MORPH_TO_AXE : MORPH_TO_SWORD); break;
        case ROLL_X:
            if (sword) {
                enum SwordMove next = windows == &roll_follows[true][0] ? SWORD_UP :
                    windows == &roll_follows[true][1] ? SWORD_ROUND : SWORD_VERTICAL;
                roll_follow_sword(actor, next);
            } else {
                if (roll_rush) face_heading(actor, roll_attack_heading);
                roll_follow_axe(actor, roll_rush ? AXE_RUSH : AXE_UP);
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
    if (frame >= 28.f && !weapon_commands_suppressed(actor)) {
        Word pad = gameplay_pad();
        if (pad && sheathed_axe_pressed(FIELD(Word, pad, PAD_PRESSED))) roll_draw_input = ROLL_DRAW_AXE;
        else if (pressed & BUTTON_X) roll_draw_input = ROLL_DRAW_READY;
    }
    if (frame >= 38.f && roll_draw_input != ROLL_DRAW_NONE) {
        enum RollDraw draw = roll_draw_input == ROLL_DRAW_READY && moving ? ROLL_DRAW_SWORD : roll_draw_input;
        uint16_t heading = input_heading(actor);
        roll_actor = 0;
        if (!begin_ground_draw(actor, draw, heading)) request_action(actor, 1, 0);
        else forge_log(1, "[rise-cb] sheathed roll draw %u at %.1f", draw, (double)frame);
    } else if (frame >= 40.f && !moving && !weapon_commands_suppressed(actor) && (pressed & BUTTON_B)) {
        roll_actor = 0;
        request_action(actor, 1, 23);
    }
}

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
    if (frame<52.f) return false;
    if (!pending) {
        /* A held direction can leave the recovery without first settling in
           idle. Keep the weapon's authored pivot for lateral/reverse input. */
        if (sheathed || (held & BUTTON_B) || FIELD(uint16_t,actor,STICK_MAGNITUDE)<50 ||
            !rise_roll_bound(actor) || roll_pending_actor==actor) return false;
        roll_actor=0;
        request_drawn_walk(actor, false);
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
    commit_roll_follow(actor, windows, frame, sword);
}
