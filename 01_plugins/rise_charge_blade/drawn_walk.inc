/* Ground movement keeps the native Charge Blade command table and collision. */
enum DrawnGait {
    DRAWN_STEP_FORWARD, DRAWN_STEP_LEFT, DRAWN_STEP_RIGHT, DRAWN_TURN_LEFT, DRAWN_TURN_RIGHT,
    DRAWN_WALK_LOOP, DRAWN_WALK_STOP,
};
enum { WALK_MOTION_RATE_SCALE = 0x273c, NATIVE_DRAWN_LEDGE_CLIMB = 138 };
struct DrawnWalkMotion { uint16_t slot; uint8_t length, resume, loop_frame, loop_blend; };
static const struct DrawnWalkMotion drawn_walk_motions[2][7] = {
    {
        [DRAWN_STEP_FORWARD] = {356, 28, 28,  0,  0},
        [DRAWN_STEP_LEFT]    = {354, 38, 12, 34, 10},
        [DRAWN_STEP_RIGHT]   = {352, 38, 12, 68, 16},
        [DRAWN_TURN_LEFT]    = {355, 42, 16,  0, 10},
        [DRAWN_TURN_RIGHT]   = {353, 42, 16, 60, 16},
        [DRAWN_WALK_LOOP]    = {357, 68,  0,  0,  0},
        [DRAWN_WALK_STOP]    = {238, 46,  0,  0,  0},
    }, {
        [DRAWN_STEP_FORWARD] = {348, 65, 65,  0,  0},
        [DRAWN_STEP_LEFT]    = {349, 70, 70, 26,  0},
        [DRAWN_STEP_RIGHT]   = {350, 70, 70,  0,  0},
        [DRAWN_WALK_LOOP]    = {347, 52,  0,  0,  0},
        [DRAWN_WALK_STOP]    = {276, 49,  0,  0,  0},
    },
};

static struct {
    Word actor, forward_entry;
    enum DrawnGait gait;
    const struct RootTurnTrack *turn;
    uint16_t origin;
    unsigned slot;
    float step_delta[3];
    bool carry_step;
    bool sword;
} drawn_walk;

static bool has_drawn_walk(Word actor)
{
    return actor == drawn_walk.actor && is_action(actor, 2, 0) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + drawn_walk.slot &&
        (drawn_walk.slot >= 11 ||
            extended_source[drawn_walk.slot] == drawn_walk_motions[drawn_walk.sword][drawn_walk.gait].slot);
}

static void request_drawn_walk(Word actor, bool forward)
{
    request_action(actor, 2, 0);
    drawn_walk.forward_entry = forward && is_action(actor, 2, 0) ? actor : 0;
}

static bool drawn_motion_ended(Word actor)
{
    /* GU f_b50bcc reads this bit of the main motion channel. */
    return (FIELD(uint8_t, actor, MAIN_MOTION + 2) & 4u) != 0;
}

static enum DrawnGait drawn_walk_direction(bool sword, uint16_t origin, uint16_t target, bool ended)
{
    uint16_t angle = (uint16_t)(target - origin);
    if (sword) {
        /* Node 1885 evaluates the inclusive front sector before left. */
        const unsigned front = 65536u * 40u / 360u;
        if (angle <= front || angle >= 65536u - front) return DRAWN_STEP_FORWARD;
        return angle <= 32768u ? DRAWN_STEP_LEFT : DRAWN_STEP_RIGHT;
    }
    /* Node 4076 tests front, left, then right. Only the open interval
       (135, 225) reaches 4079, where MotionEnd takes priority. */
    if (angle <= 8192u || angle >= 57344u) return DRAWN_STEP_FORWARD;
    if (angle <= 24576u) return DRAWN_STEP_LEFT;
    if (angle >= 40960u) return DRAWN_STEP_RIGHT;
    return ended ? DRAWN_TURN_LEFT : DRAWN_TURN_RIGHT;
}

static void set_drawn_walk_rate(Word actor)
{
    /* The player update multiplies the animation rate by the GU group-2 scale. */
    FIELD(float, actor, WALK_MOTION_RATE_SCALE) = 1.f;
    set_main_motion_rate(actor, 1.f);
}

static bool capture_drawn_step(Word actor, enum DrawnGait next_gait, float start);

static bool bind_drawn_walk(Word actor, enum DrawnGait gait, float start, unsigned blend, uint16_t origin)
{
    unsigned source = drawn_walk_motions[drawn_walk.sword][gait].slot;
    if (!contains_motion_set(actor, &source, 1)) return false;
    bool carry = has_drawn_walk(actor) && capture_drawn_step(actor, gait, start);
    unsigned slot = private_motion_slot(actor, source);
    if (!play_blade_motion_blended(actor, slot, start, 1.f, blend)) return false;
    drawn_walk.carry_step = carry;
    drawn_walk.actor = actor;
    drawn_walk.gait = gait;
    drawn_walk.turn = find_root_turn(source);
    drawn_walk.origin = origin;
    drawn_walk.slot = slot;
    set_drawn_walk_rate(actor);
    apply_root_turn(actor, drawn_walk.turn, origin, start);
    return true;
}

static Word update_drawn_walk(Word actor, Word b, Word c, Word d)
{
    if (!is_action(actor, 2, 0) || !combat_active(actor) ||
        !(FIELD(uint8_t, actor, DRAWN) & 1) || FIELD(uint8_t, actor, PHYSICS_MODE))
        return original_movement(actor, b, c, d);

    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    if (!has_drawn_walk(actor)) {
        bool forward = drawn_walk.forward_entry == actor;
        drawn_walk.forward_entry = 0;
        drawn_walk.actor = 0;
        bool sword = FIELD(Word, actor, CB_FORM) != 0;
        enum DrawnGait gait = forward ? DRAWN_STEP_FORWARD :
            drawn_walk_direction(sword, heading, input_heading(actor), drawn_motion_ended(actor));
        Word result = original_movement(actor, b, c, d);
        if (!is_action(actor, 2, 0) || FIELD(uint16_t, actor, MAIN_MOTION) != (sword ? 0x504 : 0x518))
            return result;
        drawn_walk.sword = sword;
        bind_drawn_walk(actor, gait, 0, forward ? 20 : 10, heading);
        return result;
    }

    bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    enum DrawnGait gait = drawn_walk.gait;
    const struct DrawnWalkMotion *motion = &drawn_walk_motions[drawn_walk.sword][gait];
    float frame = FIELD(float, actor, MAIN_FRAME);
    bool ended = frame >= motion->length || drawn_motion_ended(actor);
    /* GU normally returns straight to idle on neutral. The donor first plays
       the rest of its pivot or the transition to the stop animation. */
    if (moving && gait != DRAWN_WALK_STOP) {
        Word result = original_movement(actor, b, c, d);
        if (!has_drawn_walk(actor)) return result;
    }
    set_drawn_walk_rate(actor);
    if (drawn_walk.turn && (!drawn_walk.sword || frame <= 16.f)) {
        apply_root_turn(actor, drawn_walk.turn, drawn_walk.origin, frame);
        heading = FIELD(uint16_t, actor, HEADING);
    }
    bool axe_pivot = !drawn_walk.sword && gait >= DRAWN_STEP_LEFT && gait <= DRAWN_TURN_RIGHT;
    if (gait == DRAWN_WALK_STOP) {
        if (moving && frame >= 10.f) {
            enum DrawnGait next = drawn_walk_direction(drawn_walk.sword, heading, input_heading(actor), ended);
            bind_drawn_walk(actor, next, 0, 10, heading);
        } else if (ended) {
            drawn_walk.actor = 0;
            request_action(actor, 1, 0);
        }
    } else if (axe_pivot && ended) {
        drawn_walk.actor = 0;
        request_action(actor, 1, 0);
    } else if (gait != DRAWN_WALK_LOOP && ((drawn_walk.sword && ended) ||
               (moving && (frame >= motion->resume || ended)))) {
        float first = motion->loop_frame;
        if (drawn_walk.sword && gait == DRAWN_STEP_FORWARD) {
            /* MOT5 F64 already has the pose of MOT4 F0. Advance from that
               shared sample by the elapsed simulation time. */
            float elapsed = frame + FIELD(float, actor, 0x1c) - 64.f;
            if (elapsed > 0.f) first += elapsed;
        }
        bind_drawn_walk(actor, DRAWN_WALK_LOOP, first, motion->loop_blend, heading);
    } else if (!moving && !axe_pivot && (gait == DRAWN_WALK_LOOP || frame >= 20.f)) {
        bind_drawn_walk(actor, DRAWN_WALK_STOP, 0, 10, heading);
    }
    return 0;
}
