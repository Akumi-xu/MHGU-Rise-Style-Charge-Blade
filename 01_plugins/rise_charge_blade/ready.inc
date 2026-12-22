/* Ready Stance uses the native action carrier and Rise shield phases. */
enum {
    READY_ART_ACTION = 102, READY_AXE_START_SLOT = 77,
    READY_AXE_END_SLOT = 76, READY_ED2_SLOT = 74, READY_ED1_SLOT = 73,
};
enum ReadyPhase {
    READY_INIT, READY_AXE_START, READY_SWORD_HOLD, READY_AXE_HOLD, READY_HIT,
    READY_SUCCESS, READY_SUCCESS_AXE, READY_SUCCESS_SWORD, READY_SWORD_END, READY_AXE_END,
    READY_ED1, READY_ED2,
};
enum ReadyFollow {
    READY_ROLL, READY_ELEMENT_ONE, READY_ELEMENT_TWO, READY_RUSH, READY_X, READY_MORPH, READY_GUARD, READY_CHARGE, READY_SWAP,
};

struct ReadyWindow { uint8_t start, end, pre; };
struct ReadyMotion {
    uint8_t slot, length, guard_end;
    struct ReadyWindow evade, element, slash, morph, guard, swap;
};
static const struct ReadyMotion ready_motions[] = {
    [READY_AXE_START]     = {READY_AXE_START_SLOT,  14,  14},
    [READY_SWORD_HOLD]    = {READY_GUARD_SLOT,      88, 130, {30, 0, 20}, {15, 120, 10}, {30, 0, 20}, {30, 0, 20}, .swap = {120, 0, 20}},
    [READY_AXE_HOLD]      = {READY_GUARD_SLOT,      88, 130, {30, 0, 20}, {15, 120, 10}, {30, 0, 20}, {30, 0, 20}, .swap = {120, 0, 20}},
    [READY_SUCCESS]       = {READY_SUCCESS_SLOT,   26, 100, {24, 0, 20}, {20,   0, 15}, {24, 0, 20}, {24, 0, 20}, .swap = {24, 0, 20}},
    [READY_SUCCESS_AXE]   = {READY_GUARD_SLOT,     125, 130, { 0, 0, 20}, { 0, 125, 20}, { 0, 0, 20}, { 0, 120, 10}},
    [READY_SUCCESS_SWORD] = {READY_GUARD_SLOT,     158, 130, { 0, 0, 20}, {  },          { 0, 0, 20}, {130, 158, 5}, {130, 158, 5}, .swap = {0, 0, 20}},
    [READY_SWORD_END]     = {READY_GUARD_SLOT,     158, 130, {120, 0, 20}, {}, {}, {}, {135, 0, 20}, .swap = {120, 0, 20}},
    [READY_AXE_END]       = {READY_AXE_END_SLOT,    70,  32, {45, 0, 20}, .swap = {20, 0, 20}},
    [READY_ED1]           = {READY_ED1_SLOT,        39},
    [READY_ED2]           = {READY_ED2_SLOT,        34},
};

static Word ready_actor;
static enum ReadyPhase ready_phase;
static bool ready_started_sword;
static unsigned ready_buffer;
static struct CommandChord ready_morph_chord;
static struct {
    struct CommandChord chord;
    unsigned keys;
    uint16_t aim;
    bool direction, transform;
} ready_ex;
static uint16_t ready_roll_heading, ready_element_heading, ready_rush_heading;

static bool contains_ready_motions(Word actor)
{
    static const unsigned slots[] = {
        READY_GUARD_SLOT, READY_AXE_START_SLOT, READY_AXE_END_SLOT, READY_SUCCESS_SLOT, READY_ED2_SLOT, READY_ED1_SLOT,
    };
    return contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots));
}

static bool ready_bound(Word actor)
{
    unsigned slot = ready_motions[ready_phase].slot;
    return actor && actor == ready_actor && slot && FIELD(uint16_t, actor, ACTION_GROUP) == 32 &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + slot;
}

static bool ready_weapon_joined(Word actor)
{
    return ready_bound(actor) && (ready_phase == READY_AXE_START || ready_phase == READY_AXE_END ||
        ready_phase == READY_ED1 || ready_phase == READY_ED2);
}

static unsigned ready_weapon_motion(Word actor)
{
    if (!ready_bound(actor) || ready_phase == READY_AXE_START) return 0;
    return ready_motions[ready_phase].slot;
}

static bool ready_guard_window(Word actor)
{
    return ready_bound(actor) && FIELD(float, actor, MAIN_FRAME) < ready_motions[ready_phase].guard_end;
}

static bool ready_stage(Word actor, enum ReadyPhase phase)
{
    float start = phase == READY_AXE_HOLD ? 14.f : phase == READY_SUCCESS_AXE ? 88.f :
        phase == READY_ED2 || phase == READY_SUCCESS ? 1.f : 0.f;
    /* A hit can cut from the shield lift to the success pose before the arms are in place. */
    unsigned blend = phase == READY_SUCCESS_AXE ? 10 :
        phase == READY_AXE_START || phase == READY_SWORD_HOLD || phase == READY_SUCCESS ? 6 : 0;
    /* Nodes 4616/4621/4622/4628 share the same bridge blend. MOT344
       advances for 33 ticks, then joins the first live ED II hit at F47. */
    if (phase == READY_ED1 || phase == READY_ED2) blend = 10;
    if (!play_blade_motion_blended(actor, ready_motions[phase].slot, start, 1.f, blend)) {
        ready_actor = 0;
        return false;
    }
    ready_phase = phase;
    ready_ex=(__typeof__(ready_ex)){0};
    ready_buffer = 0;
    ready_morph_chord = (struct CommandChord){0};
    return true;
}

static bool begin_ready_stance(Word actor)
{
    if (!(FIELD(uint8_t, actor, DRAWN) & 1) || FIELD(uint8_t, actor, PHYSICS_MODE) != 0 ||
        !contains_ready_motions(actor)) return false;
    bool sword = FIELD(Word, actor, CB_FORM) != 0;
    request_action(actor, 32, 0);
    if (!is_action(actor, 32, 0)) return false;
    ready_actor = actor;
    ready_phase = READY_INIT;
    ready_started_sword = sword;
    forge_log(1, "[rise-cb] Ready Stance started in %s form", sword ? "sword" : "axe");
    return true;
}

static void finish_ready(Word actor, unsigned group, unsigned action)
{
    ready_actor = 0;
    request_action(actor, group, action);
}

static bool ready_before(const struct ReadyWindow *window, float frame)
{
    return (window->start || window->pre) && in_input_window(frame, window->start, window->end, window->pre);
}

static void buffer_ready(Word actor, const struct ReadyMotion *motion, float frame)
{
    if (ready_before(&motion->swap, frame) && scroll_chord(actor, true))
        ready_buffer |= 1u << READY_SWAP;
    if (weapon_commands_suppressed(actor)) {
        ready_morph_chord = (struct CommandChord){0};
        return;
    }
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned weapon = weapon_button();
    bool directional = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    if ((pressed & BUTTON_B) && ready_before(&motion->evade, frame)) {
        ready_buffer |= 1u << READY_ROLL;
        ready_roll_heading = action_input_heading(actor);
    }
    if ((pressed & BUTTON_A) && ready_before(&motion->element, frame)) {
        bool moving = directional && book_slide_enabled(actor);
        ready_buffer |= 1u << (moving ? READY_ELEMENT_ONE : READY_ELEMENT_TWO);
        if (moving) ready_element_heading = action_input_heading(actor);
    }
    if ((pressed & BUTTON_X) && !((held & weapon) && ready_phase == READY_SUCCESS_SWORD) &&
        ready_before(&motion->slash, frame)) {
        ready_buffer |= 1u << (directional ? READY_RUSH : READY_X);
        if (directional) ready_rush_heading = action_input_heading(actor);
    }
    if (ready_before(&motion->morph, frame)) {
        if (ready_phase == READY_SUCCESS_SWORD) {
            unsigned chord = weapon | BUTTON_X;
            unsigned fresh = pressed & held & chord;
            unsigned recent = recent_chord_press(actor, &ready_morph_chord, held);
            if (fresh && (held & (fresh | recent | weapon)) == chord) {
                ready_buffer |= 1u << READY_MORPH;
                ready_morph_chord = (struct CommandChord){0};
            } else {
                remember_chord_press(&ready_morph_chord, fresh);
            }
        } else if (pressed & weapon) {
            ready_buffer |= 1u << READY_MORPH;
        }
    } else {
        ready_morph_chord = (struct CommandChord){0};
    }
    if ((held & weapon) && !(held & BUTTON_X) && ready_before(&motion->guard, frame))
        ready_buffer |= 1u << READY_GUARD;
    if ((pressed & BUTTON_A) && ready_phase == READY_SUCCESS_SWORD && frame >= 125.f)
        ready_buffer |= 1u << READY_CHARGE;
}

static void ready_face(Word actor, int limit)
{
    uint16_t facing = FIELD(uint16_t, actor, HEADING);
    int turn = (int16_t)(ready_element_heading - facing);
    if (turn > limit) turn = limit;
    if (turn < -limit) turn = -limit;
    face_heading(actor, facing + turn);
}

static bool commit_ready_roll(Word actor, const struct ReadyMotion *motion, float frame)
{
    if (frame < motion->evade.start || !(ready_buffer & (1u << READY_ROLL))) return false;
    ready_buffer &= ~(1u << READY_ROLL);
    if (FIELD(float, actor, ROLL_STAMINA) < 150.f) return false;
    ready_actor = 0;
    request_rise_roll(actor, ready_roll_heading);
    return true;
}

static bool commit_ready_swap(Word actor, const struct ReadyMotion *motion, float frame)
{
    if (frame < motion->swap.start || !(ready_buffer & (1u << READY_SWAP))) return false;
    ready_buffer &= ~(1u << READY_SWAP);
    if (!start_scroll(actor)) return false;
    ready_actor = 0;
    forge_log(1, "[rise-cb] Ready Stance dispatched Swap at %.1f", (double)frame);
    return true;
}

static bool commit_ready_transition(Word actor, const struct ReadyMotion *motion, float frame)
{
    if (frame >= motion->morph.start && (ready_buffer & (1u << READY_MORPH))) {
        ready_actor = 0;
        start_ready_morph(actor, !FIELD(Word, actor, CB_FORM));
        return true;
    }
    if (frame >= motion->guard.start && (ready_buffer & (1u << READY_GUARD))) {
        if (ready_morph_chord.first == weapon_button() && waiting_for_chord(actor, &ready_morph_chord) &&
            frame + FIELD(float, actor, 0x1c) < motion->length) return true;
        finish_ready(actor, 32, 0);
        return true;
    }
    if (frame >= 130.f && (ready_buffer & (1u << READY_CHARGE))) {
        ready_actor = 0;
        next_sword(actor, SWORD_CHARGE_START);
        return true;
    }
    return false;
}

/* CAXE 183 (the hit) and 170 (its follow-through). Neutral A/X and
   direction+A/X are distinct. Let a second face button complete X+A. */
static bool ready_success_input(Word actor,float frame)
{
    bool hit=ready_phase==READY_SUCCESS;
    if ((!hit && ready_phase!=READY_SUCCESS_AXE && ready_phase!=READY_SUCCESS_SWORD) ||
        !expansion_enabled(actor) || weapon_commands_suppressed(actor)) return false;
    unsigned xa=BUTTON_X|BUTTON_A;
    unsigned held=FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned fresh=FIELD(uint16_t,actor,HUNTER_PRESSED)&xa;
    unsigned recent=recent_chord_press(actor,&ready_ex.chord,held);
    if (fresh && !(held & weapon_button())) {
        bool both=(held&(fresh|recent))==xa;
        bool dir=FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50 &&
            (fresh!=BUTTON_A || both || book_slide_enabled(actor));
        float start=fresh==BUTTON_A ? (dir ? 10.f : 5.f) : (dir ? 5.f : 10.f);
        if (both || !hit || frame>=start) {
            ready_ex.keys=both ? xa : fresh;
            ready_ex.aim=action_input_heading(actor);
            ready_ex.direction=dir;
        }
        remember_chord_press(&ready_ex.chord,fresh);
    }
    if (!ready_ex.keys) return false;
    if (ready_ex.keys==xa) {
        if (hit && frame<5.f) return true;
        face_heading(actor,ready_ex.aim);
        ready_actor=0;
        follow_ground_release(actor,RELEASE_AXE_CUE,0);
        return true;
    }
    if (waiting_for_chord(actor,&ready_ex.chord) &&
        frame+command_input_step(actor)<ready_motions[ready_phase].length) return true;
    if (ready_ex.direction) face_heading(actor,ready_ex.aim);
    if (ready_ex.keys==BUTTON_A) {
        if (ready_ex.direction && expansion_move(actor,0,frame,1)) {
            cb_transform(actor,true);
            return true;
        }
        set_blade_form(actor,0);
        if (!ready_stage(actor,READY_ED2)) return false;
        cb_transform(actor,false);
        ready_ex.transform=true;
        return true;
    }
    set_blade_form(actor,1);
    ready_actor=0;
    next_sword(actor,ready_ex.direction ? SWORD_RUSH : SWORD_UP);
    return true;
}

static bool commit_ready(Word actor, const struct ReadyMotion *motion, float frame)
{
    bool axe_hold = ready_phase == READY_AXE_HOLD;
    bool sword_recovery = ready_phase == READY_SUCCESS_SWORD;
    /* Source nodes 4628 and 4629 evaluate evasion after their attack routes. */
    if (!axe_hold && !sword_recovery && commit_ready_roll(actor, motion, frame)) return true;
    if (!axe_hold && commit_ready_swap(actor, motion, frame)) return true;

    unsigned buffer = ready_buffer;
    unsigned elements = (1u << READY_ELEMENT_ONE) | (1u << READY_ELEMENT_TWO);
    if (ready_success_input(actor,frame)) return true;
    if (frame >= motion->element.start && (buffer & elements)) {
        bool first = (buffer & (1u << READY_ELEMENT_ONE)) != 0;
        if (first && expansion_move(actor,0,frame,ex_direction_from(actor,ready_element_heading))) return true;
        if (first) ready_face(actor, 8192); /* The source caps this turn at 45 degrees. */
        set_blade_form(actor, 0);
        return ready_stage(actor, first ? READY_ED1 : READY_ED2);
    }
    if (sword_recovery && commit_ready_transition(actor, motion, frame)) return true;
    unsigned slashes = (1u << READY_RUSH) | (1u << READY_X);
    if (frame >= motion->slash.start && (buffer & slashes)) {
        if (sword_recovery && ((buffer & (1u << READY_MORPH)) ||
            (waiting_for_chord(actor, &ready_morph_chord) && frame + FIELD(float, actor, 0x1c) < motion->length)))
            return true;
        bool rush = (buffer & (1u << READY_RUSH)) != 0;
        if (rush) face_heading(actor, ready_rush_heading);
        set_blade_form(actor, 1);
        ready_actor = 0;
        next_sword(actor, rush ? SWORD_RUSH : SWORD_UP);
        return true;
    }
    if (axe_hold && commit_ready_swap(actor, motion, frame)) return true;
    if (!sword_recovery && commit_ready_transition(actor, motion, frame)) return true;
    return (axe_hold || sword_recovery) && commit_ready_roll(actor, motion, frame);
}

static Word update_ready_guard(Word actor, Word b, Word c, Word d)
{
    if (ready_phase == READY_INIT || ready_phase == READY_HIT) {
        bool hit = ready_phase == READY_HIT;
        if (hit) request_action(actor, 32, 2);
        Word result = original_guard(actor, b, c, d);
        if (FIELD(uint16_t, actor, ACTION_GROUP) == 32) {
            enum ReadyPhase next = hit ? READY_SUCCESS : ready_started_sword ? READY_SWORD_HOLD : READY_AXE_START;
            set_blade_form(actor, !hit && ready_started_sword);
            if (ready_stage(actor, next)) {
                if (hit) play_blade_rumble(actor, rumble_guard_saw);
                return result;
            }
        }
        ready_actor = 0;
        return result;
    }
    if (!ready_bound(actor)) {
        ready_actor = 0;
        return original_guard(actor, b, c, d);
    }

    float frame = FIELD(float, actor, MAIN_FRAME);
    const struct ReadyMotion *motion = &ready_motions[ready_phase];
    /* Source node 4628 takes its F88 motion exit before command branches. */
    if (ready_phase == READY_AXE_HOLD && frame >= motion->length) {
        ready_stage(actor, READY_AXE_END);
        return 0;
    }
    buffer_ready(actor, motion, frame);
    if (commit_ready(actor, motion, frame)) return 0;
    if ((ready_phase == READY_ED2 || ready_phase == READY_SUCCESS) ?
        !blade_exit_due(actor, frame, motion->length) : frame < motion->length) return 0;

    switch (ready_phase) {
    case READY_SWORD_HOLD:
        ready_phase = READY_SWORD_END;
        ready_buffer &= (1u << READY_ROLL) | (1u << READY_GUARD);
        break;
    case READY_AXE_START:
        ready_stage(actor, READY_AXE_HOLD);
        break;
    case READY_SUCCESS:
        ready_stage(actor, READY_SUCCESS_AXE);
        break;
    case READY_SUCCESS_AXE:
        set_blade_form(actor, 1);
        /* Both 4622 and 4629 use MOT170. Its playhead continues at F125. */
        ready_phase = READY_SUCCESS_SWORD;
        ready_buffer = 0;
        ready_morph_chord = (struct CommandChord){0};
        break;
    case READY_ED1:
    case READY_ED2:
        ready_actor = 0;
        if (ready_phase == READY_ED1) next_axe_at(actor, AXE_ELEMENT_ONE, 36.f);
        else if (ready_ex.transform) next_transform_axe(actor, AXE_ELEMENT_TWO, 47.f);
        else next_axe_at(actor, AXE_ELEMENT_TWO, 47.f);
        break;
    default:
        finish_ready(actor, 1, 0);
        break;
    }
    return 0;
}
