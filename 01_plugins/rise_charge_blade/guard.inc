/* The native guard entries initialize damage, weapon and collision state. */
enum OrdinaryGuardPhase { GUARD_RAISE, GUARD_HOLD, GUARD_RELEASE, GUARD_WALK };
static const unsigned ordinary_guard_slots[] = {343, 344, 345, 346};

static struct {
    Word actor;
    enum OrdinaryGuardPhase phase;
    unsigned action, slot, art;
    uint16_t heading_goal;
    float turn_fraction, walk_timer;
} ordinary_guard;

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
    if (!play_blade_motion_blended(actor, slot, 0.f, 1.f, blend)) {
        ordinary_guard.actor = 0;
        return false;
    }
    ordinary_guard.actor = actor;
    ordinary_guard.phase = phase;
    ordinary_guard.action = action;
    ordinary_guard.slot = slot;
    return true;
}

static void prepare_ordinary_guard_roll(Word actor)
{
    /* All four guard leaves use esc_front. Only the standing leaf preserves facing. */
    uint16_t heading = ordinary_guard.phase == GUARD_HOLD ?
        FIELD(uint16_t, actor, HEADING) : action_input_heading(actor);
    prepare_rise_roll(actor, heading, false);
    roll_pending_guard = true;
}

/* Only a direct transition into standing/walking guard opens this link.
   The source action has already relinquished its carrier. */
static struct { Word actor; float left; bool perfect; } guard_link;

static void arm_guard_link(Word actor, bool perfect)
{
    if (is_action(actor,32,0) && expansion_enabled(actor))
        guard_link = (__typeof__(guard_link)){actor,30.f,perfect};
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
    unsigned chord = weapon_button() | BUTTON_X;
    if ((keys & chord)!=chord) return false;
    if (guard_link.perfect) return !(keys & BUTTON_A) && contains_load_motions(actor);
    return (keys & BUTTON_A) && expansion_count(actor);
}

static bool boost_axe_branch(Word actor, float frame)
{
    /* Ignore the entry A. Buffer either order of X+A within the branch window. */
    unsigned held=FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned keys=held & (BUTTON_X | (axe_follow.released ? BUTTON_A : 0));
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

static bool follow_guard_link(Word actor)
{
    bool perfect = guard_link.perfect;
    guard_link.actor = 0;
    if (!perfect) return start_ground_release(actor,RELEASE_SHIELD_CUE);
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

static bool ordinary_guard_follow(Word actor)
{
    enum OrdinaryGuardPhase phase = ordinary_guard.phase;
    bool loop = phase == GUARD_HOLD || phase == GUARD_WALK;
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    if (boost_chord(actor)) {
        request_action(actor,16,sword_load_action(actor));
        return true;
    }
    if (!weapon_commands_suppressed(actor) && (pressed & BUTTON_B) &&
        FIELD(float, actor, ROLL_STAMINA) >= 150.f && can_rise_roll(actor)) {
        prepare_ordinary_guard_roll(actor);
        original_action(actor, 1, 6, 0);
        return true;
    }
    if (phase == GUARD_RELEASE) return false;
    if (loop && !radial_owns_input(actor)) {
        struct HunterArtAction art = {0};
        buffer_hunter_art(actor, &ordinary_guard.art);
        if (prepare_hunter_art(actor, &ordinary_guard.art, &art)) {
            perform_hunter_art(actor, &art);
            return true;
        }
    }
    if (weapon_commands_suppressed(actor)) return false;
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    if (guard_link_input(actor) && follow_guard_link(actor)) return true;
    unsigned weapon = weapon_button();
    unsigned morph = weapon | BUTTON_X;
    unsigned load = weapon | BUTTON_A;
    if ((held & morph) == morph && (pressed & morph)) request_action(actor, 16, MORPH_TO_AXE);
    else if ((held & load) == load && (pressed & load)) request_action(actor, 16, sword_load_action(actor));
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
    if (ordinary_guard.phase == GUARD_RAISE) {
        if (frame >= 16.f) bind_ordinary_guard(actor, action, GUARD_HOLD, 10);
    } else if (ordinary_guard.phase == GUARD_RELEASE) {
        if (frame >= 16.f) {
            ordinary_guard.actor = 0;
            request_action(actor, 1, 0);
            unsigned idle = 293;
            if (is_action(actor, 1, 0) && contains_motion_set(actor, &idle, 1))
                play_blade_motion_blended(actor, private_motion_slot(actor, idle), 0.f, 1.f, 10);
        }
    } else if (!scroll_menu_open()) {
        if (!weapon_action_sample(false) && ordinary_guard.art >= NO_ART_SLOT) {
            request_action(actor, 32, 2);
        } else {
            bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
            if (moving && phase == GUARD_HOLD) {
                if (bind_ordinary_guard(actor, action, GUARD_WALK, 10))
                    ordinary_guard.walk_timer = 20.f;
            } else if (!moving && phase == GUARD_WALK && ordinary_guard.walk_timer <= 0.f) {
                bind_ordinary_guard(actor, action, GUARD_HOLD, 10);
            }
            if (moving && ordinary_guard.phase == GUARD_WALK)
                ordinary_guard.heading_goal = input_heading(actor);
        }
    }
    if (ordinary_guard_bound(actor) && !scroll_menu_open()) update_ordinary_guard_turn(actor, step);
    return 0;
}
