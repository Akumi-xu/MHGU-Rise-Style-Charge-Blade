/* CommonTree 50:1–7. GU still reads commands, steers and settles stamina
 * and collision. Its motion-bind inputs select the equivalent Rise clips. */
enum {
    FIELD_WALK_ACTION, FIELD_RUN_ACTION, FIELD_DASH_ACTION, FIELD_STOP_ACTION,
    FIELD_BACKWARD_ACTION = 4, FIELD_LIGHT_WALK_ACTION = 9, FIELD_TIRED_ACTION = 11, FIELD_GU_ESCAPE_ACTION = 13,
    FIELD_STICK_MIN = 50, FIELD_STICK_RUN = 110,
    FIELD_RUN_START = 362, FIELD_RUN_START_RIGHT, FIELD_RUN_LOOP, FIELD_DASH_LOOP, FIELD_WALK_LOOP,
    FIELD_RUN_STOP, FIELD_DASH_STOP_RIGHT, FIELD_DASH_STOP_LEFT, FIELD_WALK_STOP_LEFT, FIELD_WALK_STOP_RIGHT,
    FIELD_WALK_START, FIELD_WALK_START_RIGHT, FIELD_BRAKE_RIGHT, FIELD_BRAKE_LEFT,
    FIELD_DIRECTION_START, FIELD_DIRECTION_END = FIELD_DIRECTION_START + 16,
    FIELD_TIRED_LOOP = 394, FIELD_ESCAPE_LOOP = 395, RISE_RUN_STAMINA_LIMIT = 150,
    FIELD_ROLL_DASH = 473, FIELD_ROLL_RUN, FIELD_ROLL_REVERSE, FIELD_ROLL_REVERSE_DASH,
    FIELD_RUN_PIVOT, FIELD_DASH_PIVOT,
};

static struct {
    Word actor, entering;
    unsigned source, alias, entry_action, entry_blend;
#ifndef RISE_LS_ITEMS
    unsigned entry_join, join_area, join_wire;
    float repeat_start;
    bool join_repeat;
    const struct CbFsmEdge *join_draw;
#endif
    const struct RootTurnTrack *turn;
    uint16_t origin;
    float entry_frame, stride_frame, turn_remainder;
    int start_angle;
    bool continuous_start;
    float start_root_frame;
    Word carry_step_actor;
    float carry_step[2];
    uint16_t carry_heading;
} field_gait;
static bool field_escape_ready;

static const unsigned field_forward_starts[] = {
    FIELD_RUN_START, FIELD_RUN_START_RIGHT, FIELD_WALK_START, FIELD_WALK_START_RIGHT,
};
static bool field_start_blend_ready(Word actor, unsigned family);
static bool capture_field_gait_step(Word actor, float end, float rate);

static bool field_walking_action(unsigned action)
{
    return action == FIELD_WALK_ACTION || action == FIELD_LIGHT_WALK_ACTION;
}

static void request_scroll_field_gait(Word actor,unsigned node,float frame)
{
#ifndef RISE_LS_ITEMS
    if (cb_field_resume(actor,node,frame)) return;
#else
    (void)node; (void)frame;
#endif
    unsigned stick = FIELD(uint16_t, actor, STICK_MAGNITUDE);
    unsigned action = stick >= FIELD_STICK_RUN ? FIELD_RUN_ACTION : FIELD_WALK_ACTION;
    request_action(actor, 2, action);
}

static bool field_clip_matches(Word actor)
{
    return actor && actor == field_gait.actor &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + field_gait.alias &&
        extended_source[field_gait.alias] == field_gait.source;
}

static bool field_gait_bound(Word actor)
{
    if (!field_clip_matches(actor) || FIELD(uint16_t, actor, ACTION_GROUP) != 2) return false;
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    return action <= FIELD_STOP_ACTION || action == FIELD_LIGHT_WALK_ACTION || action == FIELD_TIRED_ACTION;
}

static bool field_tired_bound(Word actor)
{
    return field_gait_bound(actor) && field_gait.source == FIELD_TIRED_LOOP;
}

static bool field_dash_loop(unsigned source)
{
    return source == FIELD_DASH_LOOP || source == FIELD_ESCAPE_LOOP;
}

static bool field_has_escape_motion(Word actor)
{
    const unsigned source = FIELD_ESCAPE_LOOP;
    return field_escape_ready && contains_motion_set(actor, &source, 1);
}

static unsigned field_start_family(unsigned source)
{
    if (source >= FIELD_DIRECTION_START && source < FIELD_DIRECTION_END)
        return (source - FIELD_DIRECTION_START) / 4;
    for (unsigned i = 0; i < sizeof(field_forward_starts) / sizeof(*field_forward_starts); ++i)
        if (field_forward_starts[i] == source) return i;
    return 4;
}

static unsigned field_input_family(uint16_t angle, bool walking)
{
    /* The source checks walk-right first, and tests run-left before
       run-right and backward. The bounds of each check are inclusive. */
    if (walking) return angle == 0 || angle >= 32768 ? 3 : 2;
    return angle > 32768 && angle <= 57344 ? 1 : 0;
}

static int field_leaf_angle(uint16_t angle, unsigned family)
{
    if (family & 1) return angle ? (int)angle - 65536 : 0;
    return angle <= 32768 ? angle : 0;
}

static unsigned field_direction_start(Word actor, bool walking)
{
    int angle = (int16_t)(input_heading(actor) - FIELD(uint16_t, actor, HEADING));
    unsigned distance = angle < 0 ? -angle : angle;
    unsigned family = field_input_family((uint16_t)angle, walking);
    if (field_start_blend_ready(actor, family)) return field_forward_starts[family];
    unsigned direction = (distance + 4096) / 8192;
    family = (walking ? 2u : 0u) + (angle < 0 && (walking || direction));
    return direction ? FIELD_DIRECTION_START + 4 * family + direction - 1 : field_forward_starts[family];
}

static bool field_braking(unsigned source)
{
    return source == FIELD_BRAKE_LEFT || source == FIELD_BRAKE_RIGHT;
}

static bool field_gait_loop(unsigned source)
{
    return source == FIELD_RUN_LOOP || field_dash_loop(source) || source == FIELD_WALK_LOOP;
}

static bool field_run_loop_bound(Word actor)
{
    return field_gait_bound(actor) && (is_action(actor, 2, FIELD_RUN_ACTION) || is_action(actor, 2, FIELD_DASH_ACTION)) &&
        (field_gait.source == FIELD_RUN_LOOP || field_dash_loop(field_gait.source));
}

static bool field_allow_light_walk(Word actor)
{
    if (!field_run_loop_bound(actor) || FIELD(uint8_t, actor, PHYSICS_MODE) || !combat_active(actor))
        return true;
    unsigned stick = FIELD(uint16_t, actor, STICK_MAGNITUDE);
    if (stick < FIELD_STICK_MIN || stick >= FIELD_STICK_RUN) return false;
#ifndef RISE_LS_ITEMS
    return true;
#else
    float frame = FIELD(float, actor, MAIN_FRAME), previous = field_gait.stride_frame;
    return frame == 0.f || frame < previous || (previous < 26.f && frame >= 26.f);
#endif
}

static void enter_field_gait(Word actor, unsigned action, float first, unsigned blend)
{
    field_gait.carry_step_actor = 0;
    request_action(actor, 2, action);
    if (is_action(actor, 2, action)) {
        field_gait.entering = actor;
        field_gait.entry_action = action;
#ifndef RISE_LS_ITEMS
        field_gait.entry_join = 0;
#endif
        field_gait.entry_blend = blend;
        field_gait.entry_frame = first;
    }
}

#ifndef RISE_LS_ITEMS
static const uint16_t cb_field_starts[] = {1840,1841,1836,1837};

/* The neutral and each planted-foot stop have their own stick exits.
 * Ground travel has a different source after a light push or a brake. */
static unsigned cb_field_stop_node(unsigned source)
{
    switch (source) {
    case FIELD_RUN_STOP: return 1870;
    case FIELD_DASH_STOP_RIGHT: return 1871;
    case FIELD_DASH_STOP_LEFT: return 1872;
    case FIELD_WALK_STOP_RIGHT: return 1868;
    case FIELD_WALK_STOP_LEFT: return 1869;
    default: return 0;
    }
}

static const struct CbFsmEdge *cb_field_start(unsigned node,unsigned stick,float frame)
{
    if (stick < FIELD_STICK_MIN) return 0;
    bool run = stick >= FIELD_STICK_RUN;
    int cmd = run ? 2 : (node == 2933 || node == 2941 ? 3 : 47);
    const struct CbFsmEdge *e = cb_edge(node,CB_FSM_STICK,cmd);
    return cb_due(e,frame) && e->to == (run ? 68 : 67) ? e : 0;
}

static const struct CbFsmEdge *cb_field_foot(unsigned node,unsigned family)
{
    if (family >= 4 || node != (family < 2 ? 68u : 67u)) return 0;
    if (family & 1) return cb_route(node,CB_FSM_OTHER,node == 68 ? 15 : 26,cb_field_starts[family]);
    return cb_route(node,CB_FSM_START,-1,cb_field_starts[family]);
}

static unsigned cb_field_pace_node(unsigned source)
{
    switch (source) {
    case FIELD_WALK_LOOP: return 1855;
    case FIELD_RUN_LOOP: return 1856;
    case FIELD_DASH_LOOP: return 1859;
    case FIELD_BRAKE_RIGHT: return 1857;
    case FIELD_BRAKE_LEFT: return 1858;
    default: return 0;
    }
}

static const struct CbFsmEdge *cb_field_pace(unsigned node,unsigned stick,bool dash,float frame)
{
    bool run = node == 1856, sprint = node == 1859;
    if (stick < FIELD_STICK_MIN) return cb_edge(node,CB_FSM_STICK,run || sprint ? 49 : 4);
    if (dash) return sprint ? 0 : cb_edge(node,CB_FSM_STICK,1);
    if (stick >= FIELD_STICK_RUN) return run ? 0 : cb_edge(node,CB_FSM_STICK,sprint ? 7 : 2);
    if (!run && !sprint) return 0;
    /* F26 starts the opposite support foot. A fractional tick may cross
     * that single-frame marker without ever reporting exactly 26. */
    unsigned brake = (sprint ? 1860 : 1857) + (frame < 26.f);
    return cb_route(node,CB_FSM_STICK,48,brake);
}

static bool cb_field_stop_due(unsigned family,float frame)
{
    if (family >= 2) return true;
    const struct CbFsmEdge *e = cb_edge(cb_field_starts[family],CB_FSM_STICK,4);
    return !e || cb_due(e,frame);
}

static unsigned cb_roll_run_node(unsigned source)
{
    static const uint16_t nodes[] = {1843,1842,33,34,1852,1844};
    return source >= FIELD_ROLL_DASH && source <= FIELD_DASH_PIVOT ? nodes[source-FIELD_ROLL_DASH] : 0;
}

static const struct CbFsmEdge *cb_field_start_exit(unsigned family, bool dash)
{
    if (family >= 4) return 0;
    return dash ? cb_edge(cb_field_starts[family],CB_FSM_STICK,1) : cb_end(cb_field_starts[family]);
}

/* GU reports 16:33 even when a run has already stopped. Use the actual
 * Field source. Start nodes own X as Cmd 2, the loop/stop parents as 21. */
static const struct CbFsmEdge *cb_field_draw_edge(unsigned source, bool axe)
{
    unsigned family = field_start_family(source), node;
    unsigned join = cb_roll_run_node(source);
    if (join) node = join;
    else if (family < 4) node = cb_field_starts[family];
    else if (source == FIELD_WALK_LOOP || source == FIELD_BRAKE_LEFT || source == FIELD_BRAKE_RIGHT) node = 1855;
    else if (source == FIELD_RUN_LOOP) node = 70;
    else if (field_dash_loop(source)) node = 71;
    else if (source == FIELD_RUN_STOP) node = 73;
    else if (source == FIELD_DASH_STOP_RIGHT || source == FIELD_DASH_STOP_LEFT) node = 74;
    else if (source == FIELD_WALK_STOP_RIGHT || source == FIELD_WALK_STOP_LEFT) node = 72;
    else return 0;
    bool cmd2 = (join && node != 33 && node != 34) || family < 4 || node == 1855;
    return cb_command(node,axe ? 22 : cmd2 ? 2 : 21);
}

static unsigned cb_field_draw_target(const struct CbFsmEdge *e, bool moving)
{
    if (!e) return 0;
    if (e->to == 111) e = moving ? cb_edge(111,CB_FSM_AUTO,-1) : cb_edge(111,CB_FSM_STICK,4);
    else if (e->to == 112) e = cb_edge(25,CB_FSM_AUTO,-1);
    else if (e->to == 1845 && !moving) e = cb_edge(e->to,CB_FSM_STICK,4);
    else if (e->to == 1845 || e->to == 1846 || e->to == 1838 || e->to == 1839 || e->to == 25)
        e = cb_edge(e->to,CB_FSM_AUTO,-1);
    return e ? e->to : 0;
}

static struct {
    Word actor;
    const struct CbFsmEdge *edge;
    unsigned area;
    float frame, rate;
    bool carry;
} cb_field_pending;

static bool cb_field_reverse(Word actor);

static bool cb_field_roll_exit(Word actor, float frame)
{
    if (FIELD(uint8_t,actor,PHYSICS_MODE) || (FIELD(uint8_t,actor,DRAWN)&1) ||
        (FIELD(Word,actor,0x2514)&0x400) || radial_owns_input(actor) || art_modifier_held()) return false;
    bool dash = field_sprint_held() && FIELD(float,actor,ROLL_STAMINA) > RISE_RUN_STAMINA_LIMIT;
    bool walk = FIELD(uint16_t,actor,STICK_MAGNITUDE) < FIELD_STICK_RUN;
    const struct CbFsmEdge *pivot = cb_edge(5,CB_FSM_STICK,15);
    bool reverse = cb_due(pivot,frame) && cb_field_reverse(actor);
    const struct CbFsmEdge *step = reverse ?
        (dash ? cb_edge(pivot->to,CB_FSM_STICK,1) : cb_edge(pivot->to,CB_FSM_AUTO,-1)) :
        cb_edge(5,CB_FSM_STICK,dash ? 1 : walk ? 6 : 2);
    if (!cb_due(step,frame)) return false;
    if (step->to == 67) {
        roll_actor = 0;
        request_action(actor,2,FIELD_LIGHT_WALK_ACTION);
    } else {
        const struct CbFsmEdge *end = cb_end(step->to);
        if (!end || end->to != (dash ? 1859 : 1856)) return false;
        unsigned slot = reverse ? (dash ? FIELD_ROLL_REVERSE_DASH : FIELD_ROLL_REVERSE) :
            dash ? FIELD_ROLL_DASH : FIELD_ROLL_RUN;
        if (reverse && !find_root_turn(slot)) return false;
        bool join = cb_roll_run_node(slot) == step->to && contains_motion_set(actor,&slot,1);
        if (!join && frame < 52.f) return false;
        bool carry = join && capture_field_gait_step(actor,74.f,1.f);
        roll_actor = 0;
        enter_field_gait(actor,dash ? FIELD_DASH_ACTION : FIELD_RUN_ACTION,
                         join ? step->entry : end->entry,step->blend);
        if (join && field_gait.entering == actor) {
            field_gait.entry_join = slot;
            field_gait.join_wire = 0;
            field_gait.join_area = FIELD(uint8_t,actor,ROLL_AREA);
            field_gait.repeat_start = frame < 52.f ? 52.f - frame : 0.f;
            field_gait.join_repeat = false;
            field_gait.join_draw = 0;
            if (carry) field_gait.carry_step_actor = actor;
        }
    }
    return true;
}
#endif

static void bind_field_gait(Word actor, Word *motion, Word *flags, float *blend, float *start, float *rate)
{
    unsigned group = FIELD(uint16_t, actor, ACTION_GROUP), action = FIELD(uint16_t, actor, ACTION_NO);
    if (field_gait.entering == actor && (group != 2 || action != field_gait.entry_action)) {
        field_gait.entering = 0;
        field_gait.carry_step_actor = 0;
    }
    if (group != 2 || (action > FIELD_STOP_ACTION && action != FIELD_LIGHT_WALK_ACTION &&
            action != FIELD_TIRED_ACTION) ||
        FIELD(uint8_t, actor, PHYSICS_MODE) ||
        (FIELD(uint8_t, actor, DRAWN) & 1) || !combat_active(actor))
        return;

    unsigned previous = field_clip_matches(actor) ? field_gait.source : 0;
    unsigned previous_family = field_start_family(previous);
    unsigned source = 0, mix = 10;
    float first = 0.f, frame = FIELD(float, actor, MAIN_FRAME);
    bool skip_start = false;
    if (action == FIELD_TIRED_ACTION && *motion == 39 &&
        (field_dash_loop(previous) || field_start_family(previous) < 2)) {
        source = FIELD_TIRED_LOOP;
        first = field_dash_loop(previous) ? 2.f * frame : 0.f;
        mix = 10;
    } else if ((action == FIELD_WALK_ACTION && *motion == 3002) ||
        (action == FIELD_LIGHT_WALK_ACTION && *motion == 49)) {
        if (field_gait.entering == actor && field_gait.entry_action == action) {
            field_gait.entering = 0;
            source = FIELD_WALK_LOOP;
            first = field_gait.entry_frame;
            mix = field_gait.entry_blend;
        } else if (previous == FIELD_RUN_LOOP || field_dash_loop(previous)) {
#ifndef RISE_LS_ITEMS
            unsigned node = previous == FIELD_RUN_LOOP ? 1856 : 1859;
            const struct CbFsmEdge *brake = cb_field_pace(node,FIELD_STICK_MIN,false,frame);
            if (!brake) return;
            source = brake->to == 1857 || brake->to == 1860 ? FIELD_BRAKE_RIGHT : FIELD_BRAKE_LEFT;
            first = brake->entry;
            mix = brake->blend;
#else
            source = frame >= 26.f ? FIELD_BRAKE_RIGHT : FIELD_BRAKE_LEFT;
            mix = 20;
#endif
        } else if (previous == FIELD_WALK_LOOP) {
            source = FIELD_WALK_LOOP;
            first = frame;
        } else source = field_direction_start(actor, true);
    } else if ((action == FIELD_RUN_ACTION || action == FIELD_DASH_ACTION) && (*motion == 3 || *motion == 4)) {
        source = action == FIELD_DASH_ACTION ? FIELD_DASH_LOOP : FIELD_RUN_LOOP;
        if (field_gait.entering == actor && field_gait.entry_action == action) {
            field_gait.entering = 0;
            first = field_gait.entry_frame;
            mix = field_gait.entry_blend;
            skip_start = true;
#ifndef RISE_LS_ITEMS
            if (field_gait.entry_join && field_gait.join_area == FIELD(uint8_t,actor,ROLL_AREA))
                source = field_gait.entry_join;
            field_gait.entry_join = 0;
#endif
        } else if (field_gait_loop(previous) || field_braking(previous)) {
            first = field_braking(previous) ? 0.f : previous == FIELD_WALK_LOOP ? frame * (51.f / 71.f) : frame;
#ifndef RISE_LS_ITEMS
            /* The native request may run before the movement update. Use
             * the same node on both paths, including the re-push on 82/83. */
            unsigned node = cb_field_pace_node(previous);
            const struct CbFsmEdge *pace = node ? cb_field_pace(node,FIELD(uint16_t,actor,STICK_MAGNITUDE),
                action == FIELD_DASH_ACTION,frame) : 0;
            if (pace && pace->to == (action == FIELD_DASH_ACTION ? 1859 : 1856)) {
                if (node != 1856 && node != 1859) first = pace->entry;
                mix = pace->blend;
#ifdef CB_TRACE_FSM
                obs_line(actor,'f',node,pace->cmd,frame);
#endif
            }
#endif
            skip_start = true;
        } else if (*motion == 4) {
#ifndef RISE_LS_ITEMS
            const struct CbFsmEdge *loop = cb_field_start_exit(previous_family,action == FIELD_DASH_ACTION);
            if (loop && loop->to == (action == FIELD_DASH_ACTION ? 1859 : 1856)) {
                first = loop->entry;
                mix = loop->blend;
            } else
#endif
            {
                bool right_start = previous_family < 4 && (previous_family & 1);
                bool walk_to_dash = previous_family >= 2 && action == FIELD_DASH_ACTION;
                first = right_start && !walk_to_dash ? 0.f : 26.f;
                mix = 20;
            }
        } else {
            bool light_dash_start = action == FIELD_DASH_ACTION &&
                FIELD(uint16_t, actor, STICK_MAGNITUDE) < FIELD_STICK_RUN;
            source = field_direction_start(actor, light_dash_start);
            if (previous_family < 4) {
                source = previous;
                first = frame;
                mix = 0;
            }
        }
    } else if (action == FIELD_STOP_ACTION && *motion == 30) {
        if (field_gait.entering == actor && field_gait.entry_action == action) {
            field_gait.entering = 0;
            source = FIELD_RUN_STOP;
            first = field_gait.entry_frame;
            mix = field_gait.entry_blend;
        } else if (field_dash_loop(previous)) source = frame >= 26.f ? FIELD_DASH_STOP_RIGHT : FIELD_DASH_STOP_LEFT;
        else if (previous == FIELD_TIRED_LOOP) source = FIELD_RUN_STOP;
        else if (previous == FIELD_WALK_LOOP || (previous_family >= 2 && previous_family < 4))
            source = frame >= 36.f ? FIELD_WALK_STOP_RIGHT : FIELD_WALK_STOP_LEFT;
        else if (field_braking(previous))
            source = previous == FIELD_BRAKE_RIGHT ? FIELD_WALK_STOP_RIGHT : FIELD_WALK_STOP_LEFT;
        else if (previous) source = FIELD_RUN_STOP;
    }
    if (!source || !contains_motion_set(actor, &source, 1)) return;
#ifndef RISE_LS_ITEMS
    /* Keep the directional start. Skip the nearly stationary lead-in, never
       the stride carried from a landing, sheathe, or a run/dash change. */
    if (field_start_family(source) < 4 && previous_family >= 4 && first == 0.f) {
        first = 5.f;
        mix = 8;
    }
#endif
    unsigned alias = private_motion_slot(actor, source);
#ifndef RISE_LS_ITEMS
    /* A short push or reversal can bind GU's stop before the original F20.
     * Keep only that run's outstanding X across its stop and immediate
     * re-push. Never borrow the stop's new frame zero or a later run. */
    if (cb_field_pending.actor == actor) {
        bool stop = source >= FIELD_RUN_STOP && source <= FIELD_WALK_STOP_RIGHT;
        bool restart = previous >= FIELD_RUN_STOP && previous <= FIELD_WALK_STOP_RIGHT &&
                       field_start_family(source) < 4;
        if ((stop && previous_family < 2) || (cb_field_pending.carry && restart))
            cb_field_pending.carry = true;
        else cb_field_pending.actor = 0;
    }
#endif
    field_gait.actor = actor;
    field_gait.source = source;
    field_gait.alias = alias;
    field_gait.turn = find_root_turn(source);
    if (source != previous) {
        uint16_t origin = FIELD(uint16_t, actor, HEADING);
        field_gait.origin = origin;
        field_gait.start_angle = (int16_t)(input_heading(actor) - origin);
        unsigned family = field_start_family(source);
        field_gait.continuous_start = false;
        if (family < 4 && source == field_forward_starts[family] && field_start_blend_ready(actor, family)) {
            field_gait.start_angle = field_leaf_angle((uint16_t)field_gait.start_angle, family);
            field_gait.continuous_start = field_gait.start_angle != 0;
            field_gait.start_root_frame = first;
        }
        if (field_gait.turn)
            field_gait.turn_remainder = field_gait.start_angle -
                root_turn_at(field_gait.turn, field_gait.turn->last);
    }
    field_gait.stride_frame = first;
    if (skip_start) FIELD(uint8_t, actor, 5) = 2;
    *motion = 5000 + alias;
    *flags = (*flags & ~0x81u) | (mix ? 0x81u : 0u);
    *blend = mix ? (float)(mix - 2) : 0.f;
    *start = first;
    *rate = 1.f;
}

static void play_field_walk_loop(Word actor, float first, unsigned blend)
{
    unsigned source = FIELD_WALK_LOOP;
    if (!contains_motion_set(actor, &source, 1)) return;
    unsigned alias = private_motion_slot(actor, source);
    if (play_blade_motion_blended(actor, alias, first, 1.f, blend)) {
        field_gait.alias = alias;
        field_gait.source = source;
        field_gait.turn = 0;
        field_gait.continuous_start = false;
        field_gait.stride_frame = first;
    }
}

static float field_loop_rate(Word actor);
static bool field_can_escape_dash(Word actor);

static void select_field_dash_clip(Word actor)
{
    if (!is_action(actor, 2, FIELD_DASH_ACTION) || !field_dash_loop(field_gait.source) ||
        !field_has_escape_motion(actor)) return;
    if (field_gait.source == FIELD_DASH_LOOP && !field_sprint_held()) return;
    unsigned source = field_can_escape_dash(actor) ? FIELD_ESCAPE_LOOP : FIELD_DASH_LOOP;
    if (source == field_gait.source) return;
    float frame = FIELD(float, actor, MAIN_FRAME);
    bool carry = capture_field_gait_step(actor, 51.f, FIELD(float, actor, 0x14b4));
    unsigned alias = private_motion_slot(actor, source);
    if (play_blade_motion_blended(actor, alias, frame, 1.f, 10)) {
        field_gait.alias = alias;
        field_gait.source = source;
        field_gait.continuous_start = false;
        if (carry) field_gait.carry_step_actor = actor;
    }
}

static void set_field_gait_rate(Word actor)
{
    float speed = field_loop_rate(actor);
#ifndef RISE_LS_ITEMS
    if (field_start_family(field_gait.source) < 4) speed *= 1.25f;
#endif
    set_main_motion_rate(actor, speed);
    FIELD(float, actor, 0x14b4) = speed;
}

static struct { Word actor,bank; unsigned area,source; float age; } field_neutral;

static bool field_safe_ground(Word actor)
{
    return !(FIELD(uint8_t,actor,DRAWN)&1) && !FIELD(uint8_t,actor,PHYSICS_MODE) &&
        !(FIELD(Word,actor,0x2514)&0x400) && FIELD(Word,base,PAD_SINGLETON) &&
        !scroll_menu_open() && !forge_graphics_isMenuOpen() && !weapon_commands_suppressed(actor);
}

#ifndef RISE_LS_ITEMS
/* GU authorizes ground movement, weapon state, stamina and collision.
 * Select the actual start only once, after higher-priority commands. */
static bool cb_field_begin(Word actor,unsigned node,float frame,bool dash,Call submit,Word param,Word *result)
{
    unsigned stick = FIELD(uint16_t,actor,STICK_MAGNITUDE);
    const struct CbFsmEdge *e = cb_field_start(node,stick,frame);
    if (!e || !field_safe_ground(actor) || FIELD(uint8_t,actor,0x31e0) || !combat_active(actor)) return false;
    int16_t yaw = (int16_t)(input_heading(actor) - FIELD(uint16_t,actor,HEADING));
    unsigned family = field_input_family((uint16_t)yaw,e->to == 67);
    if (!cb_field_foot(e->to,family)) return false;
    unsigned target = dash ? FIELD_DASH_ACTION : e->to == 68 ? FIELD_RUN_ACTION : FIELD_LIGHT_WALK_ACTION;
    if (submit) *result = submit(actor,2,target,param);
    else request_action(actor,2,target);
    bool started = is_action(actor,2,target);
#ifdef CB_TRACE_FSM
    if (started) obs_line(actor,'f',node,e->cmd,frame);
#endif
    return submit || started;
}

static bool cb_field_fresh(Word actor)
{
    return !cb_field_pending.actor && !(FIELD(uint16_t,actor,HUNTER_PRESSED) &
        (BUTTON_X | BUTTON_A | BUTTON_B | BUTTON_Y)) &&
        !(cb_ground_sample_valid(actor) && (cb_sample.physical & (PAD_L | PAD_ZL)));
}

static bool cb_start_can_stop(Word actor,unsigned family)
{
    float next = FIELD(float,actor,MAIN_FRAME) +
                 FIELD(float,actor,MAIN_MOTION_RATE)*cb_passive_step(actor);
    return cb_field_stop_due(family,next);
}

static bool cb_field_natural_request(Word actor,unsigned group,unsigned action,Word param,Call submit,Word *result)
{
    if (group != 2 || (action > FIELD_BACKWARD_ACTION && action != FIELD_LIGHT_WALK_ACTION)) return false;
    if (action == FIELD_STOP_ACTION) {
        /* A brief push still plays the chosen start up to S4, and can
         * still be cancelled by B, X or a forced action before then. */
        return field_gait_bound(actor) && field_safe_ground(actor) &&
               FIELD(uint16_t,actor,STICK_MAGNITUDE) < FIELD_STICK_MIN &&
               !cb_start_can_stop(actor,field_start_family(field_gait.source));
    }
    if (!is_action(actor,1,0) || !cb_field_fresh(actor)) return false;
    bool dash = action == FIELD_DASH_ACTION || (action == FIELD_BACKWARD_ACTION &&
        field_sprint_held() && FIELD(float,actor,ROLL_STAMINA) > RISE_RUN_STAMINA_LIMIT);
    return cb_field_begin(actor,1,0.f,dash,submit,param,result);
}

static bool cb_field_resume(Word actor,unsigned node,float frame)
{
    bool dash = field_sprint_held() && FIELD(float,actor,ROLL_STAMINA) > RISE_RUN_STAMINA_LIMIT;
    return cb_field_begin(actor,node,frame,dash,0,0,0);
}

static void cb_change_pace(Word actor,unsigned source,unsigned stick)
{
    unsigned node = cb_field_pace_node(source);
    if (!node || !cb_field_fresh(actor)) return;
    float frame = FIELD(float,actor,MAIN_FRAME);
    bool dash = field_sprint_held() && (node == 1859 || FIELD(float,actor,ROLL_STAMINA) > RISE_RUN_STAMINA_LIMIT);
    const struct CbFsmEdge *e = cb_field_pace(node,stick,dash,frame);
    if (!e) return;
    unsigned target;
    if (e->to == 1856 || e->to == 1859) {
        target = e->to == 1859 ? FIELD_DASH_ACTION : FIELD_RUN_ACTION;
        /* Keep the stride across run/dash. A walk or brake has an
         * explicit F0 join and must not reuse its slower stride clock. */
        if (node == 1856 || node == 1859) request_action(actor,2,target);
        else enter_field_gait(actor,target,e->entry,e->blend);
    } else {
        target = e->to >= 72 && e->to <= 74 ? FIELD_STOP_ACTION : FIELD_LIGHT_WALK_ACTION;
        if (target != FIELD_STOP_ACTION && FIELD(float,actor,0x24e4) > 0.f) return;
        request_action(actor,2,target);
    }
#ifdef CB_TRACE_FSM
    if (is_action(actor,2,target)) obs_line(actor,'f',node,e->cmd,frame);
#endif
}

static bool cb_draw_in_gait(Word actor, const struct CbFsmEdge *edge)
{
    bool moving = FIELD(uint16_t,actor,STICK_MAGNITUDE) >= FIELD_STICK_MIN;
    unsigned to = cb_field_draw_target(edge,moving);
    enum RollDraw draw = to == 22 ? ROLL_DRAW_AXE : to == 4 ? ROLL_DRAW_SWORD :
        to == 2 ? ROLL_DRAW_READY : ROLL_DRAW_NONE;
    return draw != ROLL_DRAW_NONE && begin_draw_transition(actor,draw,
        moving ? input_heading(actor) : FIELD(uint16_t,actor,HEADING),edge);
}

/* Buffer only an actual run-start draw accepted by the native input reader.
 * A roll, interaction, weapon draw or interruption supersedes it. */
static bool cb_finish_run_draw(Word actor)
{
    if (!cb_field_pending.actor) return false;
    const struct CbFsmEdge *edge = cb_field_pending.edge;
    if (cb_field_pending.actor != actor || !field_gait_bound(actor) ||
        cb_field_pending.area != FIELD(uint8_t,actor,ROLL_AREA) ||
        !cb_ground_sample_valid(actor) || !field_safe_ground(actor) ||
        (cb_sample.physical & (PAD_L|PAD_ZL)) ||
        (cb_sample.new_physical & (PAD_B|PAD_Y|PAD_A)) ||
        sheathed_axe_pressed(cb_sample.new_physical)) {
        cb_field_pending.actor = 0;
        return false;
    }
    if (cb_field_pending.carry)
        cb_field_pending.frame += cb_field_pending.rate * cb_passive_step(actor);
    else cb_field_pending.frame = FIELD(float,actor,MAIN_FRAME);
    if (!cb_due(edge,cb_field_pending.frame)) return false;
    cb_field_pending.actor = 0;
    return cb_draw_in_gait(actor,edge);
}

/* RunStart uses a real ground carrier. Keep GU collision and damage ownership. */
/* Field's S15 feeds both pivots from the loop and the short, earlier
 * pivot after an evasion. The input must still be in the rear sector. */
static bool cb_field_reverse(Word actor)
{
    int yaw = (int16_t)(input_heading(actor)-FIELD(uint16_t,actor,HEADING));
    return FIELD(uint16_t,actor,STICK_MAGNITUDE) >= FIELD_STICK_MIN &&
        (yaw >= 24576 || yaw <= -24576);
}

static unsigned cb_pivot_length(unsigned node)
{
    return node == 1842 ? 29 : node == 1843 ? 47 : node == 1844 ? 54 :
        node == 1852 ? 44 : node == 33 ? 60 : 61;
}

static bool cb_roll_run_bound(Word actor)
{
    if (!field_gait_bound(actor)) return false;
    unsigned node = cb_roll_run_node(field_gait.source);
    return node && is_action(actor,2,(node == 1843 || node == 34 || node == 1844) ?
        FIELD_DASH_ACTION : FIELD_RUN_ACTION);
}

static bool cb_begin_run_pivot(Word actor)
{
    if (!field_run_loop_bound(actor) || field_gait.source == FIELD_ESCAPE_LOOP ||
        !cb_field_reverse(actor) || !field_safe_ground(actor) || cb_field_pending.actor == actor ||
        (FIELD(uint16_t,actor,HUNTER_PRESSED) & (BUTTON_B|BUTTON_X|BUTTON_A|BUTTON_Y))) return false;
    bool dash = field_gait.source == FIELD_DASH_LOOP;
    const struct CbFsmEdge *e = cb_edge(dash ? 1859 : 1856,CB_FSM_STICK,15);
    unsigned source = dash ? FIELD_DASH_PIVOT : FIELD_RUN_PIVOT;
    const struct RootTurnTrack *track = find_root_turn(source);
    if (!track || !e || e->to != cb_roll_run_node(source) || !contains_motion_set(actor,&source,1))
        return false;
    bool carry = capture_field_gait_step(actor,51.f,FIELD(float,actor,MAIN_MOTION_RATE));
    unsigned alias = private_motion_slot(actor,source);
    if (!play_blade_motion_blended(actor,alias,e->entry,1.f,e->blend)) return false;
    field_gait.source = source;
    field_gait.alias = alias;
    field_gait.turn = track;
    field_gait.continuous_start = false;
    field_gait.origin = FIELD(uint16_t,actor,HEADING);
    field_gait.start_angle = (int16_t)(input_heading(actor)-field_gait.origin);
    field_gait.join_area = FIELD(uint8_t,actor,ROLL_AREA);
    field_gait.join_draw = 0;
    field_gait.join_repeat = false;
    field_gait.repeat_start = -1.f;
    field_gait.join_wire = 0;
    if (carry) field_gait.carry_step_actor = actor;
    return true;
}

/* All turn clips carry the actual sampled root rotation. Apply only the
 * extra turn toward a diagonal stick, using the cut rather than the file end. */
static void cb_field_heading(Word actor, float frame, unsigned length)
{
    const struct RootTurnTrack *track = field_gait.turn;
    if (track) {
        float yaw = root_turn_at(track,frame);
        float end = root_turn_at(track,(float)length);
        float weight = end ? yaw/end : 0.f;
        int16_t delta = (int16_t)(field_gait.start_angle - (int)end);
        yaw += weight * delta;
        face_heading(actor,field_gait.origin+(int)(yaw < 0 ? yaw-.5f : yaw+.5f));
    } else if (FIELD(uint16_t,actor,STICK_MAGNITUDE) >= FIELD_STICK_MIN) {
        int turn = (int16_t)(input_heading(actor) - FIELD(uint16_t,actor,HEADING));
        int max = (int)(938.734f * cb_passive_step(actor) + .5f);
        face_heading(actor,FIELD(uint16_t,actor,HEADING) + limit_blade_turn(turn,max));
    }
}

static bool cb_update_roll_run(Word actor)
{
    if (!cb_roll_run_bound(actor)) return false;
    if (!cb_wire_input_open(actor)) cb_drop_wire_inputs(actor);
    unsigned node = cb_roll_run_node(field_gait.source);
    const struct CbFsmEdge *end = cb_end(node), *roll = cb_command(node,24);
    float frame = FIELD(float,actor,MAIN_FRAME);
    if (!end || field_gait.join_area != FIELD(uint8_t,actor,ROLL_AREA) ||
        (FIELD(Word,actor,0x2514) & 0x400)) return false;
    unsigned length = end->cut ? end->cut : cb_pivot_length(node);
    if (field_gait.join_wire) {
        const struct CbFsmEdge *wire = cb_command(node,36+field_gait.join_wire);
        if (!wire || radial_owns_input(actor) || scroll_menu_open() || forge_graphics_isMenuOpen())
            field_gait.join_wire = 0;
        else if (cb_due(wire,frame)) {
            unsigned kind = field_gait.join_wire-1;
            field_gait.join_wire = 0;
            if (start_wiredash(actor,kind)) return true;
        }
    }
    bool safe = field_safe_ground(actor) && cb_wire_input_open(actor);
    if (safe || field_gait.turn) cb_field_heading(actor,frame,length);
    if (!safe) {
        field_gait.join_draw = 0;
        field_gait.join_repeat = false;
    } else {

        unsigned pressed = cb_ground_press(actor);
        bool axe = sheathed_axe_pressed(cb_sample.new_physical);
        bool radiant = field_gait.repeat_start >= 0.f;
        if ((pressed & BUTTON_B) && (cb_open(roll,frame) || radiant)) field_gait.join_repeat = true;
        if (axe || (pressed & BUTTON_X)) {
            const struct CbFsmEdge *draw = cb_field_draw_edge(field_gait.source,axe);
            if (cb_open(draw,frame)) field_gait.join_draw = draw;
        }
        /* Radiant permits a new B at F52 on the original roll timeline. */
        if (field_gait.join_repeat && (cb_due(roll,frame) || (radiant && frame >= field_gait.repeat_start))) {
            field_gait.join_repeat = false;
            if (FIELD(float,actor,ROLL_STAMINA) >= 150.f && can_rise_roll(actor)) {
                prepare_rise_roll(actor,action_input_heading(actor),false);
                roll_pending_repeat = radiant;
                request_action(actor,1,6);
                return true;
            }
        }
        if (cb_due(field_gait.join_draw,frame) && cb_draw_in_gait(actor,field_gait.join_draw))
            return true;
    }
    bool moving = FIELD(uint16_t,actor,STICK_MAGNITUDE) >= FIELD_STICK_MIN;
    const struct CbFsmEdge *stop = cb_edge(node,CB_FSM_STICK,49);
    const struct CbFsmEdge *dash = cb_edge(node,CB_FSM_STICK,1);
    if (safe && moving && dash && field_sprint_held() && FIELD(float,actor,ROLL_STAMINA) > RISE_RUN_STAMINA_LIMIT &&
        cb_due(dash,frame) && frame + cb_passive_step(actor) >= dash->cut) {
        enter_field_gait(actor,FIELD_DASH_ACTION,dash->entry,dash->blend);
        return true;
    }
    if (!moving && (cb_due(stop,frame) || blade_exit_due(actor,frame,length))) {
        request_action(actor,2,FIELD_STOP_ACTION);
        return true;
    }
    if (!blade_exit_due(actor,frame,length)) return true;
    unsigned loop = end->to == 1859 ? FIELD_DASH_LOOP : FIELD_RUN_LOOP;
    if (!contains_motion_set(actor,&loop,1)) return false;
    bool carry = capture_field_gait_step(actor,(float)length,1.f);
    unsigned alias = private_motion_slot(actor,loop);
    if (!play_blade_motion_blended(actor,alias,end->entry,1.f,end->blend)) return false;
    field_gait.alias = alias;
    field_gait.source = loop;
    field_gait.turn = 0;
    field_gait.stride_frame = end->entry;
    if (carry) field_gait.carry_step_actor = actor;
    set_field_gait_rate(actor);
    return true;
}
#endif

static void field_recover(Word actor,const char *reason,unsigned source)
{
    unsigned action=FIELD(uint16_t,actor,ACTION_NO),phase=FIELD(uint8_t,actor,5);
    unsigned stick=FIELD(uint16_t,actor,STICK_MAGNITUDE);
    float hold=FIELD(float,actor,0x2798),delay=FIELD(float,actor,0x24e4);
    field_neutral.age=0.f;
    request_action(actor,1,0);
    forge_log(2,"[rise-cb] gait %s area=%u act=2:%u phase=%u source=%u stick=%u hold=%.2f delay=%.2f result=%u:%u",
        reason,FIELD(uint8_t,actor,ROLL_AREA),action,phase,source,stick,(double)hold,(double)delay,
        FIELD(uint16_t,actor,ACTION_GROUP),FIELD(uint16_t,actor,ACTION_NO));
}

/* Independent of the movement callback and its cached alias. Count only
   consecutive neutral simulation frames in the same ground loop. */
static void field_neutral_tick(Word actor)
{
    if (!actor || FIELD(uint16_t,actor,ACTION_GROUP)!=2 ||
        FIELD(uint16_t,actor,STICK_MAGNITUDE)>=FIELD_STICK_MIN || !field_safe_ground(actor))
        goto reset;
    unsigned action=FIELD(uint16_t,actor,ACTION_NO);
    if (action>FIELD_STOP_ACTION && action!=FIELD_LIGHT_WALK_ACTION) goto reset;
    unsigned source=current_blade_slot(actor);
    if (source!=315 && !field_gait_loop(source)) goto reset;
    unsigned area=FIELD(uint8_t,actor,ROLL_AREA);
    Word bank=FIELD(Word,actor,0xf18);
    if (field_neutral.actor!=actor || field_neutral.area!=area ||
        field_neutral.bank!=bank || field_neutral.source!=source)
        field_neutral=(__typeof__(field_neutral)){actor,bank,area,source,0.f};
    float dt=cb_passive_step(actor);
    if (dt>0.f && dt<=6.f) field_neutral.age+=dt;
    if (field_neutral.age>=30.f) field_recover(actor,"neutral-timeout",source);
    return;
reset:
    field_neutral.age=0.f;
}

static Word update_ground_movement(Word actor, Word b, Word c, Word d)
{
    if (FIELD(uint8_t, actor, DRAWN) & 1) return update_drawn_walk(actor, b, c, d);
    if (FIELD(uint8_t, actor, PHYSICS_MODE) || !combat_active(actor))
        return original_movement(actor, b, c, d);

#ifndef RISE_LS_ITEMS
    if (cb_update_roll_run(actor) || cb_finish_run_draw(actor) || cb_begin_run_pivot(actor)) return 0;
    /* Native 2:3 only waits for MotionEnd. A new stick command during
       this 40-55 frame stop used to be lost. Only restart our own clips,
       through GU's normal action entry, with the current stick and stamina. */
    /* GU initializes its dash command delay to 30. Keep that delay for
       attacks and walk changes, but never use it to ignore a neutral stick
       on a bound dash or a new direction during its stop. */
    if (field_gait_bound(actor) && FIELD(uint8_t, actor, 5) && field_safe_ground(actor) &&
        (FIELD(float, actor, 0x24e4) <= 0.f || is_action(actor, 2, FIELD_DASH_ACTION) ||
         is_action(actor, 2, FIELD_STOP_ACTION))) {
        unsigned stick = FIELD(uint16_t, actor, STICK_MAGNITUDE);
        unsigned source = field_gait.source;
        float frame = FIELD(float,actor,MAIN_FRAME);
        unsigned stop = cb_field_stop_node(source);
        if (is_action(actor,2,FIELD_STOP_ACTION) && stop && stick >= FIELD_STICK_MIN) {
            cb_field_resume(actor,stop,frame);
        } else if (stick < FIELD_STICK_MIN && (source == FIELD_ESCAPE_LOOP ||
                   (field_start_family(source) < 4 && cb_start_can_stop(actor,field_start_family(source))))) {
            request_action(actor,2,FIELD_STOP_ACTION);
        } else if (field_gait_loop(source) || field_braking(source)) {
            if (field_gait_loop(source) && stick >= FIELD_STICK_MIN) assist_ground_turn(actor);
            cb_change_pace(actor,source,stick);
        }
    }
#endif
    if (field_tired_bound(actor)) {
        if (FIELD(uint16_t, actor, STICK_MAGNITUDE) < FIELD_STICK_MIN)
            request_action(actor, 2, FIELD_STOP_ACTION);
        else if (!field_sprint_held() || FIELD(float, actor, ROLL_STAMINA) > RISE_RUN_STAMINA_LIMIT)
            enter_field_gait(actor, FIELD_RUN_ACTION, FIELD(float, actor, MAIN_FRAME) * .5f, 10);
    }

    if (field_gait_bound(actor) && field_walking_action(FIELD(uint16_t, actor, ACTION_NO)) &&
        (field_gait.source == FIELD_WALK_LOOP || field_braking(field_gait.source)) &&
        FIELD(uint16_t, actor, STICK_MAGNITUDE) < FIELD_STICK_MIN)
        request_action(actor, 2, FIELD_STOP_ACTION);

    /* The native full-speed walk updater only has a neutral exit. */
    if (field_run_loop_bound(actor) && FIELD(float, actor, 0x24e4) <= 0.f && field_allow_light_walk(actor)) {
        if (!field_sprint_held())
            request_action(actor, 2, FIELD_LIGHT_WALK_ACTION);
    }

    Word result = original_movement(actor, b, c, d);
    if (!field_gait_bound(actor) || !FIELD(uint8_t,actor,5) ||
        (FIELD(uint8_t,actor,DRAWN)&1) || FIELD(uint8_t,actor,PHYSICS_MODE)) return result;
    if (is_action(actor,2,FIELD_STOP_ACTION)) {
        if (field_gait_loop(field_gait.source) && field_safe_ground(actor))
            field_recover(actor,"stop-loop",field_gait.source);
        return result;
    }
    if (field_run_loop_bound(actor) && FIELD(uint16_t,actor,STICK_MAGNITUDE)<FIELD_STICK_MIN &&
        FIELD(float,actor,0x2798)<=0.f && FIELD(float,actor,0x24e4)<=0.f && field_safe_ground(actor)) {
        request_action(actor,2,FIELD_STOP_ACTION);
        return result;
    }
    select_field_dash_clip(actor);
    unsigned source = field_gait.source;
    unsigned family = field_start_family(source);
    float frame = FIELD(float, actor, MAIN_FRAME);
    field_gait.stride_frame = frame;
    bool walking = field_walking_action(FIELD(uint16_t, actor, ACTION_NO));
    if ((field_gait.continuous_start || field_gait.turn) && frame >= 0.f) {
        float duration = family >= 2 ? 34.f : 26.f;
        float weight = frame < duration ? frame / duration : 1.f;
#ifndef RISE_LS_ITEMS
        /* The entry sample was advanced, not the hunter's facing. */
        if (field_gait.continuous_start) {
            if (frame < duration) weight = frame > 5.f ? (frame - 5.f) / (duration - 5.f) : 0.f;
            /* The directional root is authored in entry space. Rotate its
               basis with a changed stick instead of finishing the old arc. */
            if (FIELD(uint16_t, actor, STICK_MAGNITUDE) >= FIELD_STICK_MIN && field_safe_ground(actor)) {
                int change = (int16_t)(input_heading(actor) - field_gait.origin - field_gait.start_angle);
                int limit = (int)(1456.f * cb_passive_step(actor));
                field_gait.origin += change > limit ? limit : change < -limit ? -limit : change;
            }
        }
#endif
        float angle = field_gait.continuous_start ? field_gait.start_angle * weight :
            root_turn_at(field_gait.turn, frame) + field_gait.turn_remainder * weight;
        face_heading(actor, field_gait.origin + (int)(angle < 0.f ? angle - .5f : angle + .5f));
    }
    unsigned cut = walking ? 40 : 30, phase = family & 1 ? 0 : 36, mix = 20;
#ifndef RISE_LS_ITEMS
    if (family >= 2 && family < 4) {
        const struct CbFsmEdge *loop = cb_field_start_exit(family,!walking);
        if (loop && loop->cut) {
            cut = loop->cut;
            phase = loop->entry;
            mix = loop->blend;
        }
    }
#endif
    if (walking && field_braking(source) && frame >= 93.f) {
#ifndef RISE_LS_ITEMS
        const struct CbFsmEdge *walk = cb_end(source == FIELD_BRAKE_RIGHT ? 1857 : 1858);
        if (walk && walk->to == 1855) play_field_walk_loop(actor,walk->entry,walk->blend);
#else
        play_field_walk_loop(actor, source == FIELD_BRAKE_RIGHT ? 0.f : 36.f, 10);
#endif
    } else if (family >= 2 && family < 4 && frame >= cut) {
        if (walking) {
            play_field_walk_loop(actor, phase, mix);
        } else {
            PlayMotion play = (PlayMotion)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0xc4);
            play(actor, 0, 4, 0, 0.f, 0.f, 1.f);
            FIELD(uint8_t, actor, 5) = 2;
        }
    }
    set_field_gait_rate(actor);
    return result;
}
