/* Resolve competing commands at the current ChargeAxe ground node. Only
 * the idle/walk command reader may enter here. GU still authorizes the
 * carrier, ground contact, equipment state and any forced transition. */
static const struct CbFsmEdge *cb_ground_pick(unsigned source, unsigned held, unsigned fresh,
                                               unsigned weapon, bool moving, bool roll)
{
    unsigned count;
    const struct CbFsmEdge *e = cb_fsm_find(source,&count);
    bool pair = (held & (BUTTON_X|BUTTON_A)) == (BUTTON_X|BUTTON_A);
    for (unsigned i = 0; i < count; ++i, ++e) {
        if (e->kind != CB_FSM_CMD || !cb_due(e,0.f)) continue;
        switch (e->cmd) {
        case 24: if (roll && (fresh & BUTTON_B)) return e; break;
        case 6:
            if ((held & weapon) && (held & BUTTON_X) && (fresh & (weapon|BUTTON_X))) return e;
            break;
        case 31:
            if (!(held & weapon)) break;
            /* Guard -> start -> load. Do not wait for a second press on
             * a frame in which both buttons are already present. */
            if ((held & BUTTON_A) && (fresh & (weapon|BUTTON_A)) &&
                cb_route(e->to,CB_FSM_START,-1,231)) return cb_command(231,5);
            if (fresh & (weapon|BUTTON_A|BUTTON_X)) return e;
            break;
        case 8: if ((held & weapon) && (fresh & (weapon|BUTTON_X|BUTTON_A))) return e; break;
        case 4: if (pair && (fresh & (BUTTON_X|BUTTON_A))) return e; break;
        case 139: if (moving && (fresh & BUTTON_X)) return e; break;
        case 2: if (fresh & BUTTON_X) return e; break;
        case 1: if (fresh & BUTTON_A) return e; break;
        case 23: if (fresh & BUTTON_Y) return e; break;
        }
    }
    return 0;
}

/* Only observed neutral exits (e.g. MOT101 F77..81, 126 F170..174,
 * 432 F11..15, 161 F220..224) pass fresh attacks to idle. A consumed
 * branch, an old hold or a gap must never do so.
 * Measure the short interval on the source motion, not render ticks. */
static struct {
    Word actor;
    unsigned node, serial, keys;
    uint8_t area;
    float frame;
    struct CommandChord group;
    unsigned idle;
} cb_last_attack;

static unsigned cb_exit_attack(Word actor,unsigned node,float frame,unsigned length,bool clean)
{
#ifdef CB_TRACE_FSM
    /* A host sample can see the next pose with the previous pad edge.
     * Log the exact frame evaluated by the source action. */
    if (cb_ground_sample_valid(actor) && (cb_sample.pressed & (BUTTON_X | BUTTON_A)))
        obs_line(actor,'t',node,cb_sample.pressed,frame);
#endif
    if (!clean || cb_sample.blocked || frame + 5.f + .001f < length || !cb_ground_sample_valid(actor) ||
        (cb_sample.physical & (PAD_L | PAD_ZL | PAD_Y)) || weapon_commands_suppressed(actor)) {
        cb_last_attack.actor = 0;
        return 0;
    }
    unsigned keys = cb_sample.pressed & FIELD(uint16_t,actor,HUNTER_PRESSED) & (BUTTON_X | BUTTON_A);
    struct CommandChord group = {0};
    if (cb_last_attack.actor == actor && cb_last_attack.node == node && cb_last_attack.area == cb_sample.area &&
        cb_last_attack.serial + 1 == cb_sample.serial && frame + .001f >= cb_last_attack.frame) {
        keys |= cb_last_attack.keys;
        group = cb_last_attack.group;
        group.left -= command_input_step(actor);
    }
    if (!group.first) remember_chord_press(&group,keys);
    cb_last_attack = (__typeof__(cb_last_attack)){
        actor,node,cb_sample.serial,keys,cb_sample.area,frame,group,0};
    return keys;
}

/* MOT101 F79 + the first idle sample is still one input group. Give
 * the remaining interval to idle instead of starting X on F81. This
 * applies to the ordinary grounded exits only. Keep silkbind recovery
 * and its existing accelerated handoff independent. */
static bool cb_wait_at_idle(Word actor, unsigned dest, unsigned keys)
{
    if (cb_last_attack.actor != actor || cb_last_attack.serial != cb_sample.serial ||
        !keys || keys != cb_last_attack.group.first || !waiting_for_chord(actor,&cb_last_attack.group))
        return false;
    /* All stocked, empty and advancing routes of the same clip share
     * its tail. Keep the exact node above for continuity checks. */
    const struct CbFsmNode *source = cb_fsm_node(cb_last_attack.node);
    if (!source) return false;
    switch (source->motion) {
    case 432: case 101: case 102: case 103: case 106: case 108:
    case 126: case 128: case 129: case 157:
        cb_last_attack.idle = dest;
        return true;
    default: return false;
    }
}

/* Run on consecutive mapped samples only. An interrupt, a modifier
 * or a form change gives ownership back to the ordinary input path. */
static unsigned cb_take_idle_attack(Word actor, bool allowed)
{
    if (!cb_last_attack.idle || cb_last_attack.actor != actor) return 0;
    unsigned keys = 0;
    if (allowed && cb_ground_sample_valid(actor) && !cb_sample.blocked && !cb_sample.used &&
        cb_last_attack.serial + 1 == cb_sample.serial && cb_sample.area == cb_last_attack.area) {
        cb_last_attack.serial = cb_sample.serial;
        cb_last_attack.group.left -= command_input_step(actor);
        keys = cb_last_attack.keys | (cb_sample.pressed & (BUTTON_X | BUTTON_A));
        if (keys == cb_last_attack.keys && waiting_for_chord(actor,&cb_last_attack.group)) return 0;
    }
    cb_last_attack = (__typeof__(cb_last_attack)){0};
    return keys;
}

/* GU can still deliver a buffered command after the handoff to a
 * Raise or idle. Only filter a request owned by this exact transition. */
static bool cb_idle_duplicate(Word actor, unsigned action)
{
    /* The GU Raise can replay a buffered X from damage on its first
     * few poses (w14 guild table 49). Discard only that old request.
     * Ordinary guards, a new X and every other successor keep their input. */
    if (ordinary_guard.stale_hit_x && (action == 28 || action == MORPH_TO_AXE) &&
        ordinary_guard.phase == GUARD_RAISE && ordinary_guard_bound(actor) &&
        FIELD(uint16_t,actor,PREVIOUS_ACTION_GROUP) == 64 && cb_ground_sample_valid(actor) &&
        !(cb_sample.new_physical & PAD_X) && !(FIELD(uint16_t,actor,HUNTER_PRESSED) & BUTTON_X)) {
#ifdef CB_TRACE_FSM
        obs_line(actor,'q',action,FIELD(uint16_t,actor,HUNTER_PRESSED),FIELD(float,actor,MAIN_FRAME));
#endif
        return true;
    }
    /* A last-pose tap can be offered again on idle F0. */
    if (!cb_last_attack.idle || cb_last_attack.actor != actor ||
        cb_last_attack.serial != cb_sample.serial || !is_action(actor,1,0)) return false;
    bool x = cb_last_attack.keys == BUTTON_X;
    if (cb_last_attack.idle == 241) return action == (x ? 4 : SWORD_CHARGE_ACTION);
    return x ? action == 8 || action == 48 : action == 20 || action == 39;
}

static unsigned cb_drawn_source(Word actor, bool sword)
{
    if (!is_action(actor,2,0)) return sword ? 241 : 3987;
    bool walk = has_drawn_walk(actor);
    if (walk && drawn_walk.gait == DRAWN_WALK_STOP) return sword ? 258 : 3991;
    if (sword) return 257;
    return walk && drawn_walk.gait == DRAWN_WALK_LOOP ? 3990 : 3989;
}

/* Store only the source class during the four-frame X+A grace period.
 * A wire action cannot become a different art on a weapon/air hand-off. */
static unsigned cb_idle_node(Word actor)
{
    if (FIELD(uint8_t,actor,DRAWN) & 1)
        return cb_drawn_source(actor,FIELD(Word,actor,CB_FORM) != 0);
    if (!field_gait_bound(actor)) return 1;
    unsigned source = field_gait.source, family = field_start_family(source);
    if (family < 4) return family < 2 ? 68 : 67;
    if (source == FIELD_RUN_STOP) return 73;
    if (source == FIELD_DASH_STOP_LEFT || source == FIELD_DASH_STOP_RIGHT) return 74;
    if (source == FIELD_WALK_STOP_LEFT || source == FIELD_WALK_STOP_RIGHT) return 72;
    if (source == FIELD_WALK_LOOP || field_braking(source)) return 69;
    if (field_dash_loop(source) || is_action(actor,2,FIELD_DASH_ACTION)) return 71;
    return 70;
}

static bool cb_idle_swap(Word actor)
{
    if (!scroll_idle(actor) || !scroll_chord(actor,true)) return false;
    unsigned node = cb_idle_node(actor);
    const struct CbFsmEdge *swap = cb_command(node,196), *evade = cb_command(node,24);
    if (!cb_due(swap,0.f)) return false;
    Word pad = gameplay_pad();
    if (evade && evade < swap && pad && (FIELD(Word,pad,PAD_PRESSED) & PAD_B) &&
        can_rise_roll(actor) && FIELD(float,actor,ROLL_STAMINA) >= 150.f) {
        scroll_pair_actor = 0;
        scroll_idle_art = NO_ART_SLOT;
        prepare_rise_roll(actor,input_heading(actor),false);
        request_action(actor,1,6);
        return true;
    }
    return start_scroll(actor);
}

static bool cb_idle_art(Word actor, unsigned slot)
{
    if (slot > 1 || !(FIELD(uint8_t,actor,DRAWN) & 1) || !scroll_idle(actor) ||
        FIELD(uint8_t,actor,PHYSICS_MODE) || !combat_active(actor)) return false;
    const struct CbFsmEdge *e = cb_silk_edge(cb_idle_node(actor),slot,current_skill(slot));
    if (!cb_due(e,0.f)) return false;
    struct HunterArtAction art = {.node=cb_idle_node(actor)};
    if (!prepare_hunter_art(actor,&slot,&art)) return false;
#ifdef CB_TRACE_FSM
    obs_line(actor,'a',cb_idle_node(actor),e->cmd,FIELD(float,actor,MAIN_FRAME));
#endif
    perform_hunter_art(actor,&art);
    return true;
}

/* A clean end resolves to the destination idle, sometimes through
 * the weapon container. Invalid or forced exits never select a form. */
static unsigned cb_ready_node(const struct CbFsmEdge *end)
{
    if (!end) return 0;
    unsigned to = end->to;
    if (to == 11 || to == 135) {
        const struct CbFsmEdge *start = cb_edge(to,CB_FSM_START,-1);
        if (!start) return 0;
        to = start->to;
    }
    return to == 241 || to == 3987 ? to : 0;
}

static bool cb_ready_action(Word actor,unsigned source,const struct CbFsmEdge *e)
{
    if (!e) return false;
    bool sword = source == 241 || source == 257 || source == 258;
    if (e->cmd == 24) {
        if (FIELD(float,actor,ROLL_STAMINA) < 150.f || !can_rise_roll(actor)) return false;
        prepare_rise_roll(actor,action_input_heading(actor),false);
        request_action(actor,1,6);
    } else if (e->cmd == 31) cb_enter_guard(actor,e);
    else if (e->cmd == 23) request_action(actor,1,blade_sheathe_action(actor));
    else if (e->cmd == 5) request_action(actor,16,sword_load_action(actor));
    else if (e->cmd == 6 || e->cmd == 8) cb_combo_morph(actor,sword ? MORPH_TO_AXE : MORPH_TO_SWORD,0,e);
    else if (sword) return cb_follow_sword(actor,e,0.f);
    else {
        enum AxeMove move = cb_axe_target(e->to);
        if (move == AXE_MOVE_COUNT) return false;
        if (move == AXE_RELEASE) return start_ground_release(actor,RELEASE_AXE_CUE);
        if ((move == AXE_ELEMENT_ONE || move == AXE_RUSH_CUE) &&
            expansion_move(actor,0,0.f,expansion_direction(actor))) return true;
        if (move == AXE_RUSH_CUE && !book_slide_enabled(actor)) move = AXE_ELEMENT_ONE;
        cb_axe_entry(actor,e,move,false);
        if (axe_active(actor) && axe_move == move)
            cb_axe_travel = move == AXE_RUSH || move == AXE_RUSH_CUE;
    }
    return true;
}

static bool cb_finish_form(Word actor,unsigned node,unsigned attack)
{
    if (!node || cb_sample.blocked || !cb_ground_sample_valid(actor) || FIELD(uint8_t,actor,PHYSICS_MODE) ||
        !(FIELD(uint8_t,actor,DRAWN) & 1) || (FIELD(Word,actor,CB_FORM)!=0) != (node==241) ||
        FIELD(uint8_t,actor,0x31e0) || (FIELD(Word,actor,0x2514)&0x400) ||
        weapon_commands_suppressed(actor) || scroll_menu_open() || forge_graphics_isMenuOpen()) return false;
    unsigned press = (cb_sample.pressed & FIELD(uint16_t,actor,HUNTER_PRESSED)) | attack;
    bool moving = cb_can_walk(actor);
    const struct CbFsmEdge *edge = cb_ground_pick(node,cb_sample.held | attack,press,weapon_button(),moving,
                                                  FIELD(float,actor,ROLL_STAMINA)>=150.f);
    if (edge && (edge->cmd == 1 || edge->cmd == 2 || edge->cmd == 139) &&
        cb_wait_at_idle(actor,node,attack)) return false;
    if (edge && cb_ready_action(actor,node,edge)) {
#ifdef CB_TRACE_FSM
        obs_line(actor,'h',node,edge->cmd,FIELD(float,actor,MAIN_FRAME));
#endif
        cb_sample.used = true;
        return true;
    }
    const struct CbFsmEdge *walk = cb_walk(node);
    if (!moving || !walk) return false;
    cb_request_walk(actor,walk);
    return true;
}

static bool cb_finish_ready(Word actor,const struct CbFsmEdge *end)
{
    return cb_finish_form(actor,cb_ready_node(end),0);
}

static bool cb_ground_carrier(bool sword, Word group, Word action)
{
    if (group == 1) return roll_action(action) || blade_sheathe_request(action);
    if (group == 32) return sword && action == 0;
    if (group != 16) return false;
    if (sword) return action == 1 || action == 4 || action == SWORD_CHARGE_ACTION ||
        action == NATIVE_SPECIAL_MORPH || action == NATIVE_MOVING_MORPH || action == MORPH_TO_AXE ||
        action == 3 || action == 35 || action == 36;
    return action == 8 || action == 48 || action == 20 || action == 39 ||
        action == GROUND_RELEASE_ACTION || action == MORPH_TO_SWORD;
}

static void cb_choose_ground(Word actor, Word *group, Word *action, Word *param,
                             struct BladeEntryTurn *raise)
{
    bool sword = FIELD(Word,actor,CB_FORM) != 0;
    if (!cb_ground_carrier(sword,*group,*action) ||
        !(is_action(actor,1,0) || is_action(actor,2,0)) || !(FIELD(uint8_t,actor,DRAWN)&1) ||
        FIELD(uint8_t,actor,PHYSICS_MODE) || (FIELD(Word,actor,0x2514) & 0x400) ||
        weapon_commands_suppressed(actor) || scroll_menu_open() || forge_graphics_isMenuOpen()) return;
    bool moving = FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50;
    bool roll = can_rise_roll(actor) && FIELD(float,actor,ROLL_STAMINA) >= 150.f;
    unsigned source = cb_drawn_source(actor,sword);
    /* Direction and A can enter on the first simulation step of the walk. */
    if (!sword && moving && (source == 3987 || source == 3991) &&
        (*action == 39 || (cb_ground_sample_valid(actor) && (cb_sample.pressed & BUTTON_A)))) source = 3989;
    unsigned fresh = cb_ground_sample_valid(actor) && !cb_sample.used ?
        cb_sample.pressed & FIELD(uint16_t,actor,HUNTER_PRESSED) : 0;
    const struct CbFsmEdge *e = cb_ground_pick(source,cb_sample.held,fresh,weapon_button(),moving,roll);
    /* GU requests 16:27 on a moving weapon + X. Keep any unrelated or
     * buffered request intact. A fresh morph uses the same book as 241. */
    if (*group == 16 && *action == NATIVE_MOVING_MORPH && (!e || (e->cmd != 6 && e->cmd != 24))) return;
    /* A native buffer can mature with no new edge. Preserve this request
     * and use only its matching attack entry and blend. */
    if (!e && *group == 16) {
        int cmd = sword ? (*action == 1 ? 4 : *action == 4 ? 2 : *action == SWORD_CHARGE_ACTION ? 1 : -1) :
            (*action == 8 ? 2 : *action == 48 ? 139 : *action == 20 || *action == 39 ? 1 : -1);
        if (cmd > 0) e = cb_command(source,cmd);
    }
    if (!e) return;
    Word g = 16, a;
    if (e->cmd == 24) {
        g = 1;
        a = *group == 1 && roll_action(*action) ? *action : 6;
    } else if (e->cmd == 31) {
        g = 32;
        a = 0;
        *raise = cb_route_turn(actor,e);
    }
    else if (e->cmd == 23) { g = 1; a = blade_sheathe_action(actor); }
    else if (e->cmd == 5) a = sword_load_action(actor);
    else if (e->cmd == 6 || e->cmd == 8) {
        if (!contains_morph_motions(actor)) return;
        a = sword ? MORPH_TO_AXE : MORPH_TO_SWORD;
    } else {
        bool steer;
        if (sword) {
            enum SwordMove target = cb_sword_target(e->to);
            if (target == SWORD_MOVE_COUNT) return;
            a = sword_motions[target].action;
            steer = e->turn == 1 && (target == SWORD_CHARGE_CUE ||
                (source != 241 && has_drawn_walk(actor) && (target == SWORD_VERTICAL || target == SWORD_RUSH)));
        } else {
            enum AxeMove target = cb_axe_target(e->to);
            if (target == AXE_MOVE_COUNT) return;
            a = axe_motions[target].action;
            steer = target == AXE_RUSH || target == AXE_RUSH_CUE || e->turn == 1;
        }
        cb_ground_entry.actor = actor;
        cb_ground_entry.edge = e;
        cb_ground_entry.area = FIELD(uint8_t,actor,ROLL_AREA);
        cb_ground_entry.steer = steer && moving;
        if (cb_ground_entry.steer) cb_ground_entry.heading = input_heading(actor);
    }
#ifdef CB_TRACE_FSM
    obs_line(actor,fresh ? 'g' : 'b',source,e->cmd,FIELD(float,actor,MAIN_FRAME));
#endif
    if (fresh) cb_sample.used = true;
    if (g != *group || a != *action) {
        *group = g;
        *action = a;
        *param = 0;
    }
}
