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

/* Native carriers, physical guard duration and source nodes. Window
 * selection and phase transitions come from the graph, including F0. */
struct ReadyMotion { uint8_t slot, length, guard_end; uint16_t node; };
static const struct ReadyMotion ready_motions[] = {
    [READY_AXE_START]     = {READY_AXE_START_SLOT,  14,  14, 4627},
    [READY_SWORD_HOLD]    = {READY_GUARD_SLOT,      88, 130, 4616},
    [READY_AXE_HOLD]      = {READY_GUARD_SLOT,      88, 130, 4628},
    [READY_SUCCESS]       = {READY_SUCCESS_SLOT,   26, 100, 4621},
    [READY_SUCCESS_AXE]   = {READY_GUARD_SLOT,     125, 130, 4622},
    [READY_SUCCESS_SWORD] = {READY_GUARD_SLOT,     158, 130, 4629},
    [READY_SWORD_END]     = {READY_GUARD_SLOT,     158, 130, 4624},
    [READY_AXE_END]       = {READY_AXE_END_SLOT,    70,  32, 4623},
    [READY_ED1]           = {READY_ED1_SLOT,        39,   0, 4626},
    [READY_ED2]           = {READY_ED2_SLOT,        34,   0, 4625},
};
static unsigned cb_ready_press;

static unsigned cb_ready_cut(const struct ReadyMotion *m)
{
    const struct CbFsmEdge *e = cb_end(m->node);
    return e && e->cut ? e->cut : m->length;
}

static Word ready_actor;
static enum ReadyPhase ready_phase;
static bool ready_started_sword;
static unsigned ready_buffer;
static struct CommandChord ready_morph_chord;
static struct SilkFollow ready_follow;
static uint16_t ready_roll_heading;
static struct BladeEntryTurn ready_start_turn, ready_element_turn;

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

static bool ready_success_bound(Word actor)
{
    return (ready_phase == READY_SUCCESS || ready_phase == READY_SUCCESS_AXE) && ready_bound(actor);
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
    const struct CbFsmEdge *end = cb_end(ready_motions[ready_phase].node);
    float start = phase == READY_ED2 || phase == READY_SUCCESS ? 1.f : 0.f;
    /* A hit can cut from the shield lift to the success pose before the arms are in place. */
    unsigned blend = phase == READY_SUCCESS_AXE ? 10 :
        phase == READY_AXE_START || phase == READY_SWORD_HOLD || phase == READY_SUCCESS ? 6 : 0;
    /* Nodes 4616/4621/4622/4628 share the same bridge blend. MOT344
       advances for 33 ticks, then joins the first live ED II hit at F47. */
    if (end && end->to == ready_motions[phase].node) {
        start = end->entry;
        blend = end->blend;
    }
    if (phase == READY_ED1 || phase == READY_ED2) {
        const struct CbFsmEdge *attack = cb_command(ready_motions[ready_phase].node,phase == READY_ED1 ? 138 : 1);
        blend = attack ? attack->blend : 10;
    }
    if (!play_blade_motion_blended(actor, ready_motions[phase].slot, start, 1.f, blend)) {
        ready_actor = 0;
        return false;
    }
    ready_phase = phase;
    /* MOT183 -> MOT170 F88 is still the same confirmed block. A tap or
     * pending chord at the last frame of MOT183 belongs to the continuation. */
    if (phase != READY_SUCCESS_AXE) {
        ready_buffer = 0;
        ready_follow = (struct SilkFollow){0};
        ready_morph_chord = (struct CommandChord){0};
    }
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
    ready_start_turn = cb_take_silk_turn(actor,SILK_READY);
    forge_log(1, "[rise-cb] Ready Stance started in %s form", sword ? "sword" : "axe");
    return true;
}

static void finish_ready_guard(Word actor,const struct CbFsmEdge *edge)
{
    ready_actor = 0;
    cb_enter_guard(actor,edge);
}

static void buffer_ready(Word actor, const struct ReadyMotion *motion, float frame)
{
    cb_ready_press = 0;
    unsigned node = motion->node;
    if (!cb_ground_sample_valid(actor)) {
        ready_buffer = 0;
        ready_morph_chord = (struct CommandChord){0};
        ready_follow = (struct SilkFollow){0};
        return;
    }
    if (cb_open(cb_command(node,196),frame) && scroll_chord(actor, true))
        ready_buffer |= 1u << READY_SWAP;
    if (weapon_commands_suppressed(actor)) {
        ready_morph_chord = (struct CommandChord){0};
        return;
    }
    unsigned pressed = cb_ready_press = cb_ground_press(actor);
    unsigned held = cb_sample.held;
    unsigned weapon = weapon_button();
    bool directional = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    if ((pressed & BUTTON_B) && cb_open(cb_command(node,24),frame)) {
        ready_buffer |= 1u << READY_ROLL;
        ready_roll_heading = action_input_heading(actor);
    }
    if ((pressed & BUTTON_A) && ready_phase != READY_SUCCESS_SWORD && cb_open(cb_command(node,directional ? 138 : 1),frame)) {
        /* Sunbreak 4616/4621/4622/4628: direction+A is the ED I bridge,
           independent of the scroll's optional moving attacks. Reserve
           the command now. Its StateInitOption uses the stick at entry. */
        ready_buffer |= 1u << (directional ? READY_ELEMENT_ONE : READY_ELEMENT_TWO);
    }
    if ((pressed & BUTTON_X) && !((held & weapon) && ready_phase == READY_SUCCESS_SWORD) &&
        cb_open(cb_command(node,directional ? 139 : 2),frame)) {
        ready_buffer |= 1u << (directional ? READY_RUSH : READY_X);
    }
    if (cb_open(cb_command(node,ready_phase == READY_SUCCESS_SWORD ? 6 : 8),frame)) {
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
    if ((held & weapon) && !(held & BUTTON_X) && cb_open(cb_command(node,31),frame))
        ready_buffer |= 1u << READY_GUARD;
    if ((pressed & BUTTON_A) && ready_phase == READY_SUCCESS_SWORD && cb_open(cb_command(node,1),frame))
        ready_buffer |= 1u << READY_CHARGE;
}

static bool commit_ready_roll(Word actor, const struct ReadyMotion *motion, float frame)
{
    if (!(ready_buffer & (1u << READY_ROLL)) || !cb_queued_due(cb_command(motion->node,24),frame)) return false;
    ready_buffer &= ~(1u << READY_ROLL);
    if (FIELD(float, actor, ROLL_STAMINA) < 150.f) return false;
    ready_actor = 0;
    cb_evade(actor,cb_command(motion->node,24),ready_roll_heading);
    return true;
}

static bool commit_ready_swap(Word actor, const struct ReadyMotion *motion, float frame)
{
    if (!(ready_buffer & (1u << READY_SWAP)) || !cb_queued_due(cb_command(motion->node,196),frame)) return false;
    ready_buffer &= ~(1u << READY_SWAP);
    if (!start_scroll(actor)) return false;
    ready_actor = 0;
    forge_log(1, "[rise-cb] Ready Stance dispatched Swap at %.1f", (double)frame);
    return true;
}

static bool commit_ready_transition(Word actor, const struct ReadyMotion *motion, float frame)
{
    if ((ready_buffer & (1u << READY_MORPH)) &&
        cb_queued_due(cb_command(motion->node,ready_phase == READY_SUCCESS_SWORD ? 6 : 8),frame)) {
        ready_actor = 0;
        start_ready_morph(actor, !FIELD(Word, actor, CB_FORM));
        return true;
    }
    if ((ready_buffer & (1u << READY_GUARD)) && cb_queued_due(cb_command(motion->node,31),frame)) {
        if (ready_morph_chord.first == weapon_button() && waiting_for_chord(actor, &ready_morph_chord) &&
            frame + FIELD(float, actor, 0x1c) < motion->length) return true;
        finish_ready_guard(actor,cb_command(motion->node,31));
        return true;
    }
    if ((ready_buffer & (1u << READY_CHARGE)) && cb_queued_due(cb_command(motion->node,1),frame)) {
        ready_actor = 0;
        next_sword(actor, SWORD_CHARGE_START);
        return true;
    }
    return false;
}

static bool commit_ready(Word actor, const struct ReadyMotion *motion, float frame)
{
    bool axe_hold = ready_phase == READY_AXE_HOLD;
    bool sword_recovery = ready_phase == READY_SUCCESS_SWORD;
    /* Source nodes 4628 and 4629 evaluate evasion after their attack routes. */
    if (!axe_hold && !sword_recovery && commit_ready_roll(actor, motion, frame)) return true;
    if (!axe_hold && commit_ready_swap(actor, motion, frame)) return true;

    /* A light hit keeps single-button candidates while the chord and Boost
     * clocks settle. Entering a new pose must not lock an old target. */
    if (ready_success_bound(actor)) {
        if (weapon_commands_suppressed(actor)) {
            ready_follow = (struct SilkFollow){0};
            ready_buffer &= (1u << READY_ROLL) | (1u << READY_SWAP);
        } else {
            read_silk_follow(actor,&ready_follow,cb_ready_press);
            bool last = ready_phase == READY_SUCCESS_AXE &&
                        frame + FIELD(float,actor,0x1c) >= motion->length;
            if (!last && guard_boost_waiting(actor)) return false;
            if (ready_follow.attack == (BUTTON_X | BUTTON_A)) {
                ready_actor = 0;
                if (expansion_red(actor) && expansion_enabled(actor))
                    guard_discharge(actor,ready_follow.turn,true,false);
                else follow_ground_release(actor,RELEASE_AXE_CUE,ready_follow.turn);
                return true;
            }
            /* A solo weapon key still morphs. Allow X+A just behind it
             * on the late axe segment, where morph is otherwise instant. */
            unsigned weapon = weapon_button();
            recent_chord_press(actor,&ready_morph_chord,ready_morph_chord.first);
            if ((ready_buffer & (1u << READY_MORPH)) && (cb_ready_press & weapon))
                remember_chord_press(&ready_morph_chord,weapon);
            if (!last && (waiting_for_chord(actor,&ready_follow.chord) ||
                          waiting_for_chord(actor,&ready_morph_chord))) return false;
        }
    }

    unsigned buffer = ready_buffer;
    unsigned elements = (1u << READY_ELEMENT_ONE) | (1u << READY_ELEMENT_TWO);
    /* The original stance checks the element routes before sword attacks. */
    bool first = (buffer & (1u << READY_ELEMENT_ONE)) != 0;
    const struct CbFsmEdge *element = cb_command(motion->node,first ? 138 : 1);
    if ((buffer & elements) && cb_queued_due(element,frame)) {
#ifdef CB_TRACE_FSM
        obs_line(actor,'k',motion->node,element->cmd,frame);
#endif
        struct BladeEntryTurn turn = cb_route_turn(actor,element);
        set_blade_form(actor, 0);
        if (!ready_stage(actor,first ? READY_ED1 : READY_ED2)) return false;
        ready_element_turn = turn;
        if (turn.delta) face_heading(actor,turn.from);
        return true;
    }
    if (sword_recovery && commit_ready_transition(actor, motion, frame)) return true;
    unsigned slashes = (1u << READY_RUSH) | (1u << READY_X);
    const struct CbFsmEdge *slash = cb_command(motion->node,(buffer & (1u << READY_RUSH)) ? 139 : 2);
    if ((buffer & slashes) && cb_queued_due(slash,frame)) {
        if (sword_recovery && ((buffer & (1u << READY_MORPH)) ||
            (waiting_for_chord(actor, &ready_morph_chord) && frame + FIELD(float, actor, 0x1c) < motion->length)))
            return true;
        set_blade_form(actor, 1);
        ready_actor = 0;
#ifdef CB_TRACE_FSM
        obs_line(actor,'k',motion->node,slash->cmd,frame);
#endif
        return cb_follow_sword(actor,slash,0.f);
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
    /* 4627 hands the same playhead to 4628 at F14. A block or a
     * follow-up takes ownership immediately, even during a half-turn. */
    if (ready_phase == READY_SWORD_HOLD || ready_phase == READY_AXE_START || ready_phase == READY_AXE_HOLD)
        cb_step_route_turn(actor,&ready_start_turn,cb_next_pose(actor,frame));
    /* 4626 starts MOT357 at F0. The bridge owns the whole 45-degree
     * correction. Its F36 entry into ED I must not sample the stick again. */
    if (ready_phase == READY_ED1)
        cb_step_route_turn(actor,&ready_element_turn,cb_next_pose(actor,frame));
    /* Source node 4628 takes its F88 motion exit before command branches. */
    unsigned cut = cb_ready_cut(motion);
    if (ready_phase == READY_AXE_HOLD && frame >= cut) {
        ready_stage(actor, READY_AXE_END);
        return 0;
    }
    buffer_ready(actor, motion, frame);
    if (commit_ready(actor, motion, frame)) return 0;
    unsigned attack = 0;
    if (ready_phase == READY_AXE_END || ready_phase == READY_SWORD_END)
        attack = cb_exit_attack(actor,motion->node,frame,cut,!ready_buffer);
    if ((ready_phase == READY_ED2 || ready_phase == READY_SUCCESS) ?
        !blade_exit_due(actor, frame, cut) : frame < cut) return 0;
    const struct CbFsmEdge *end = cb_end(motion->node);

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
        ready_follow = (struct SilkFollow){0};
        ready_buffer = 0;
        ready_morph_chord = (struct CommandChord){0};
        break;
    case READY_ED1:
    case READY_ED2:
        ready_actor = 0;
        if (end && (end->to == 4006 || end->to == 4007))
            next_axe_at(actor,cb_axe_target(end->to),end->entry);
        else request_action(actor,1,0);
        break;
    default:
        ready_actor = 0;
        if (ready_buffer || !cb_finish_form(actor,cb_ready_node(end),attack)) request_action(actor,1,0);
        break;
    }
    return 0;
}
