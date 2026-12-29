/* The native guard entries initialize damage, weapon and collision state. */
enum OrdinaryGuardPhase { GUARD_RAISE, GUARD_HOLD, GUARD_RELEASE, GUARD_WALK };
static const unsigned ordinary_guard_slots[] = {343, 344, 345, 346};
static const uint16_t cb_guard_nodes[] = {231,232,236,239};

static struct {
    Word actor;
    enum OrdinaryGuardPhase phase;
    unsigned action, slot, art;
    uint16_t heading_goal;
    float turn_fraction, walk_timer;
    struct BladeEntryTurn entry;
    bool stale_hit_x;
} ordinary_guard;

static void cb_aim_raise(Word actor,struct BladeEntryTurn turn)
{
    ordinary_guard.entry = turn;
    if (turn.delta) {
        face_heading(actor,turn.from);
        ordinary_guard.heading_goal = turn.from;
    }
}

static void update_ordinary_guard_turn(Word actor, float step)
{
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    uint16_t goal = ordinary_guard.heading_goal;
    int distance = (int16_t)(goal - heading);
    /* AngleCtrl wraps the unsigned angular distance at pi before choosing the sign. */
    if (distance == -32768 && (int16_t)goal < (int16_t)heading) distance = 32768;
    if (!distance || !(step > 0.f)) return;
    /* MOT433 selects AngleSpeed.Run: 0.09 radians per logic frame. */
    const float turn_per_frame = .09f * (65536.f / 6.28318530718f);
    float budget = step * turn_per_frame + ordinary_guard.turn_fraction;
    unsigned remaining = distance < 0 ? -distance : distance;
    if (budget >= remaining) {
        face_heading(actor, goal);
        ordinary_guard.turn_fraction = 0.f;
    } else {
        int turn = (int)budget;
        face_heading(actor, (uint16_t)(heading + (distance < 0 ? -turn : turn)));
        ordinary_guard.turn_fraction = budget - turn;
    }
}

static bool ordinary_guard_bound(Word actor)
{
    return actor && ordinary_guard.actor == actor && is_action(actor, 32, ordinary_guard.action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + ordinary_guard.slot &&
        extended_source[ordinary_guard.slot] == ordinary_guard_slots[ordinary_guard.phase];
}

static bool bind_ordinary_guard(Word actor, unsigned action, enum OrdinaryGuardPhase phase, unsigned blend)
{
    unsigned slot = private_motion_slot(actor, ordinary_guard_slots[phase]);
    float first = phase == GUARD_RELEASE ? 1.f : 0.f;
    if (!play_blade_motion_blended(actor, slot, first, 1.f, blend)) {
        ordinary_guard.actor = 0;
        return false;
    }
    ordinary_guard.actor = actor;
    ordinary_guard.phase = phase;
    ordinary_guard.action = action;
    ordinary_guard.slot = slot;
    ordinary_guard.stale_hit_x = false;
    return true;
}

static void prepare_ordinary_guard_roll(Word actor)
{
    /* All four guard leaves use esc_front. Only the standing leaf preserves facing. */
    const struct CbFsmEdge *roll = cb_command(cb_guard_nodes[ordinary_guard.phase],24);
    uint16_t heading = roll && !roll->turn ?
        FIELD(uint16_t, actor, HEADING) : action_input_heading(actor);
    prepare_rise_roll(actor, heading, false);
    roll_pending_guard = true;
}

/* Only a direct transition into standing/walking guard opens this link.
   The source action has already relinquished its carrier. */
static struct {
    Word actor;
    float left;
    bool perfect;
    struct CommandChord chord;
    unsigned attack;
    int16_t turn;
} guard_link;

static void arm_guard_link(Word actor, bool perfect)
{
    if (is_action(actor,32,0) && expansion_enabled(actor))
        guard_link = (__typeof__(guard_link)){.actor=actor,.left=30.f,.perfect=perfect};
}

static bool guard_link_active(Word actor)
{
    return actor && guard_link.actor==actor && guard_link.left>0.f &&
        (is_action(actor,32,0) || is_action(actor,32,1)) &&
        (FIELD(uint8_t,actor,DRAWN)&1) && FIELD(Word,actor,CB_FORM) &&
        !FIELD(uint8_t,actor,PHYSICS_MODE) && weapon_action_sample(false);
}

static bool guard_link_input(Word actor)
{
    if (!guard_link_active(actor) || weapon_commands_suppressed(actor)) return false;
    unsigned keys = FIELD(uint16_t,actor,HUNTER_HELD);
    if (guard_link.perfect)
        return guard_link.attack || ((keys & weapon_button()) &&
               ((keys & BUTTON_X) || (FIELD(uint16_t,actor,HUNTER_PRESSED) & BUTTON_A)));
    unsigned chord = weapon_button() | BUTTON_X;
    if ((keys & chord)!=chord) return false;
    return (keys & BUTTON_A) && expansion_count(actor);
}

static bool boost_axe_branch(Word actor, float frame)
{
    /* The Boost chord may carry X, A or both into EX40. Ordinary
       guard-load and suppressed input still require releasing A first. */
    unsigned held=FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned keys;
#ifdef CB_RELINK_PILOT
    keys=cb_native(CB_AXE,actor,held,weapon_button() | ((unsigned)morph_boost_started<<16) |
        ((unsigned)axe_follow.blocked<<17) | ((unsigned)axe_follow.released<<18));
    if (keys==CB_UNHANDLED)
#endif
    {
        bool carry_a=morph_boost_started && !axe_follow.blocked && !(held & weapon_button());
        keys=held & (BUTTON_X | ((axe_follow.released || carry_a) ? BUTTON_A : 0));
    }
    if (!axe_follow.keys) {
        if (!keys) return false;
        axe_follow.first=frame;
    }
    /* Recomp's step varies slightly around 1.0. Round elapsed frames once,
       so 3.999 and 4.001 both admit the second key on the fourth frame. */
    unsigned elapsed=(unsigned)(frame-axe_follow.first+0.5f);
    if (elapsed<=4) axe_follow.keys|=keys;
    keys=axe_follow.keys;
    if (keys!=(BUTTON_X|BUTTON_A) && elapsed<4 && frame<63.f) return false;
    if ((keys==BUTTON_A && !expansion_count(actor)) ||
        (keys==BUTTON_X && !contains_load_motions(actor))) return false;
    close_morph_hit(actor);
    morph_actor=0;
    if (keys==BUTTON_A) {
        if (!start_ground_release(actor,RELEASE_SHIELD_CUE)) request_action(actor,1,0);
    } else if (keys==BUTTON_X) {
        set_blade_form(actor,1);
        unsigned action=sword_load_action(actor);
        request_action(actor,16,action);
        if (is_action(actor,16,action)) {
            load_action=action;
            load_committed=true;
            if (!load_x_follow(actor,true)) request_action(actor,1,0);
        }
    } else follow_ground_release(actor,RELEASE_AXE_CUE,release_input_turn(actor));
    return true;
}

static bool perfect_charge(Word actor)
{
    /* Use the load carrier only. Bypass its F40 debit and keep the selected
       scroll's sword/saw routing, including the ordinary hold thresholds. */
    unsigned action = sword_load_action(actor);
    request_action(actor,16,action);
    if (!is_action(actor,16,action)) return false;
    load_action = action;
    load_committed = true;
    if (!load_x_follow(actor,true)) request_action(actor,1,0);
    return true;
}

/* Re-raising early must not shorten the perfect counter input window.
 * The first face button may already be up when its partner arrives. */
static bool follow_guard_link(Word actor)
{
    if (!guard_link.perfect) {
        guard_link.actor = 0;
        return start_ground_release(actor,RELEASE_SHIELD_CUE);
    }
    const unsigned pair = BUTTON_X | BUTTON_A;
    unsigned held = FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned press = FIELD(uint16_t,actor,HUNTER_PRESSED);
    unsigned attack = discharge_buttons(actor,&guard_link.chord,press,held);
    if (attack && guard_link.attack != pair) {
        guard_link.attack = attack;
        guard_link.turn = release_input_turn(actor);
    } else if (!guard_link.attack && (held & pair)==BUTTON_X)
        guard_link.attack = BUTTON_X;
    if (!guard_link.attack || (guard_link.left > cb_passive_step(actor) &&
        (guard_boost_waiting(actor) || waiting_for_chord(actor,&guard_link.chord)))) return false;
    guard_link.actor = 0;
    if (guard_link.attack == pair) {
        guard_discharge(actor,guard_link.turn,true,false);
    } else if (guard_link.attack==BUTTON_X && contains_load_motions(actor)) {
        return perfect_charge(actor);
    } else request_action(actor,16,guard_link.attack==BUTTON_A ? sword_load_action(actor) : MORPH_TO_AXE);
    return true;
}

static bool ordinary_guard_follow(Word actor)
{
    enum OrdinaryGuardPhase phase = ordinary_guard.phase;
    bool loop = phase == GUARD_HOLD || phase == GUARD_WALK;
    unsigned node = cb_guard_nodes[phase];
    if (!cb_ground_sample_valid(actor)) return false;
    unsigned pressed = cb_ground_press(actor);
    if (pressed & BUTTON_X) ordinary_guard.stale_hit_x = false;
    if (cb_command(node,24) && !weapon_commands_suppressed(actor) && (pressed & BUTTON_B) &&
        FIELD(float, actor, ROLL_STAMINA) >= 150.f && can_rise_roll(actor)) {
        prepare_ordinary_guard_roll(actor);
        original_action(actor, 1, 6, 0);
        return true;
    }
    if (phase == GUARD_RELEASE) return false;
    if (loop && cb_command(node,196) && !radial_owns_input(actor)) {
        struct HunterArtAction art = {.node=node};
        buffer_hunter_art(actor, &ordinary_guard.art);
        if (prepare_hunter_art(actor, &ordinary_guard.art, &art)) {
            perform_hunter_art(actor, &art);
            return true;
        }
    }
    if (weapon_commands_suppressed(actor)) {
        if (guard_link.actor==actor && guard_link.perfect) {
            guard_link.attack=0;
            guard_link.chord=(struct CommandChord){0};
        }
        return false;
    }
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    if (guard_link_input(actor)) return follow_guard_link(actor);
    unsigned weapon = weapon_button();
    unsigned morph = weapon | BUTTON_X;
    unsigned load = weapon | BUTTON_A;
    if (cb_command(node,6) && (held & morph) == morph && (pressed & morph)) request_action(actor, 16, MORPH_TO_AXE);
    else if (cb_command(node,5) && (held & load) == load && (pressed & load)) request_action(actor, 16, sword_load_action(actor));
    else return false;
    return true;
}

static Word update_ordinary_guard(Word actor, Word b, Word c, Word d)
{
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    if (action > 2 || !(FIELD(uint8_t, actor, DRAWN) & 1) || !FIELD(Word, actor, CB_FORM))
        return original_guard(actor, b, c, d);
    if (!ordinary_guard_bound(actor)) {
        bool finishing = action == 2 && ordinary_guard.actor == actor;
        unsigned previous_slot = current_blade_slot(actor);
        bool from_landing = previous_slot == air_motions[AIR_SWORD].land ||
            (previous_slot >= 273 && previous_slot <= 276);
        Word result = original_guard(actor, b, c, d);
        if (!is_action(actor, 32, action) ||
            !contains_motion_set(actor, ordinary_guard_slots, sizeof(ordinary_guard_slots) / sizeof(*ordinary_guard_slots)))
            return result;
        enum OrdinaryGuardPhase phase = action == 0 ? GUARD_RAISE : action == 1 ? GUARD_HOLD : GUARD_RELEASE;
        ordinary_guard.art = NO_ART_SLOT;
        if (!finishing) {
            ordinary_guard.heading_goal = FIELD(uint16_t, actor, HEADING);
            ordinary_guard.turn_fraction = 0.f;
            ordinary_guard.walk_timer = 0.f;
        }
        if (!bind_ordinary_guard(actor, action, phase, from_landing ? 8 : 0)) return result;
        cb_aim_raise(actor,cb_take_guard_turn(actor,phase == GUARD_RAISE));
    }
    if (!scroll_menu_open() && ordinary_guard_follow(actor)) {
        ordinary_guard.actor = 0;
        return 0;
    }
    if (guard_link.actor==actor && !scroll_menu_open()) {
        if (!guard_link_active(actor) || (guard_link.left-=cb_passive_step(actor))<=0.f)
            guard_link.actor=0;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    float step = FIELD(float, actor, 0x1c);
    enum OrdinaryGuardPhase phase = ordinary_guard.phase;
    if (phase == GUARD_WALK && ordinary_guard.walk_timer > 0.f)
        ordinary_guard.walk_timer -= step;
    unsigned node = cb_guard_nodes[phase];
    if (ordinary_guard.phase == GUARD_RAISE) {
        /* MOT430 has the default angle speed. Do not reuse MOT433's
         * walking rate or follow a second stick change during the raise. */
        if (ordinary_guard.entry.delta && !scroll_menu_open()) {
            cb_step_route_turn(actor,&ordinary_guard.entry,frame);
            ordinary_guard.heading_goal = FIELD(uint16_t,actor,HEADING);
        }
        const struct CbFsmEdge *end = cb_end(node);
        if (frame >= 16.f && end && end->to == 232) bind_ordinary_guard(actor,action,GUARD_HOLD,end->blend);
    } else if (ordinary_guard.phase == GUARD_RELEASE) {
        unsigned attack = cb_exit_attack(actor,node,frame,16,!scroll_menu_open());
        if (blade_exit_due(actor,frame,16)) {
            ordinary_guard.actor = 0;
            const struct CbFsmEdge *end = cb_end(node);
            if (cb_finish_form(actor,cb_ready_node(end),attack)) return 0;
            request_action(actor, 1, 0);
            unsigned idle = 293;
            if (is_action(actor, 1, 0) && contains_motion_set(actor, &idle, 1))
                play_blade_motion_blended(actor, private_motion_slot(actor, idle), 0.f, 1.f, 10);
        }
    } else if (!scroll_menu_open()) {
        if (cb_edge(node,CB_FSM_STICK,9) && !weapon_action_sample(false) && ordinary_guard.art >= NO_ART_SLOT) {
            request_action(actor, 32, 2);
        } else {
            bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
            const struct CbFsmEdge *step = cb_edge(node,CB_FSM_STICK,moving ? 3 : 5);
            if (moving && phase == GUARD_HOLD && step && step->to == 239) {
                if (bind_ordinary_guard(actor, action, GUARD_WALK, step->blend))
                    ordinary_guard.walk_timer = 20.f;
            } else if (!moving && phase == GUARD_WALK && step && step->to == 232 && ordinary_guard.walk_timer <= 0.f) {
                bind_ordinary_guard(actor, action, GUARD_HOLD, step->blend);
            }
            if (moving && ordinary_guard.phase == GUARD_WALK)
                ordinary_guard.heading_goal = input_heading(actor);
        }
    }
    if (ordinary_guard_bound(actor) && !scroll_menu_open()) update_ordinary_guard_turn(actor, step);
    return 0;
}
