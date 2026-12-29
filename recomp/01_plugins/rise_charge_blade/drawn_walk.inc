/* GU owns ground collision. Both forms’ starts, foot phase and exits follow ChargeAxe. */
enum DrawnGait {
    DRAWN_STEP_FORWARD, DRAWN_STEP_LEFT, DRAWN_STEP_RIGHT,
#ifdef RISE_LS_ITEMS
    DRAWN_EVADE_FORWARD, DRAWN_EVADE_BACK,
#endif
    DRAWN_TURN_LEFT, DRAWN_TURN_RIGHT,
    DRAWN_WALK_LOOP, DRAWN_WALK_STOP, DRAWN_GAIT_COUNT,
};
enum { SWORD_STOP_ENTRY = 12, WALK_MOTION_RATE_SCALE = 0x273c, NATIVE_DRAWN_LEDGE_CLIMB = 138 };
struct DrawnWalkMotion { uint16_t slot; uint8_t length, resume, loop_frame, loop_blend; };
#ifdef RISE_LS_ITEMS
#include "rise_evade_gait.h"
enum { LS_DRAWN_RUN_FORWARD=256,LS_DRAWN_RUN_LEFT,LS_DRAWN_RUN_RIGHT,LS_DRAWN_RUN_STOP,
       LS_DRAWN_RUN_ATTACK,LS_DRAWN_RUN_SPIRIT,LS_DRAWN_RUN_LOOP=RISE_DRAWN_RUN_LOOP_SLOT };
static const struct DrawnWalkMotion drawn_walk_motions[2][DRAWN_GAIT_COUNT] = {
    [1]={
        [DRAWN_STEP_FORWARD] = {LS_DRAWN_RUN_FORWARD,60,60,26,0},
        [DRAWN_STEP_LEFT]    = {LS_DRAWN_RUN_LEFT,   70,20,40,20},
        [DRAWN_STEP_RIGHT]   = {LS_DRAWN_RUN_RIGHT,  70,20,18,20},
        [DRAWN_EVADE_FORWARD] = {RISE_EVADE_WALK_FORWARD_SLOT,63,63,26,0},
        [DRAWN_EVADE_BACK]    = {RISE_EVADE_WALK_BACK_SLOT,   57,57,26,0},
        [DRAWN_WALK_LOOP]    = {LS_DRAWN_RUN_LOOP,   50, 0, 0,0},
        [DRAWN_WALK_STOP]    = {LS_DRAWN_RUN_STOP,   57, 0, 0,0},
    }
};
#else
static const struct DrawnWalkMotion drawn_walk_motions[2][DRAWN_GAIT_COUNT] = {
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
#endif

static struct {
    Word actor, entry_actor;
    enum DrawnGait gait, entry_gait;
    const struct RootTurnTrack *turn;
    uint16_t origin;
#ifdef RISE_LS_ITEMS
    int16_t entry_yaw;
#else
    const struct CbFsmEdge *walk_entry;
    uint16_t node;
    uint8_t area;
#endif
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
#ifndef RISE_LS_ITEMS
    drawn_walk.walk_entry = 0;
#endif
    request_action(actor, 2, 0);
    drawn_walk.entry_actor = forward && is_action(actor, 2, 0) ? actor : 0;
    drawn_walk.entry_gait = DRAWN_STEP_FORWARD;
}

#ifndef RISE_LS_ITEMS
static void cb_request_walk(Word actor, const struct CbFsmEdge *edge)
{
    request_drawn_walk(actor, false);
    if (is_action(actor, 2, 0)) {
        drawn_walk.walk_entry = edge;
        drawn_walk.entry_actor = actor;
        drawn_walk.area = FIELD(uint8_t,actor,ROLL_AREA);
    }
}

static bool cb_can_walk(Word actor)
{
    return (FIELD(uint8_t, actor, DRAWN) & 1) && !FIELD(uint8_t, actor, PHYSICS_MODE) &&
        FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50 && !weapon_commands_suppressed(actor) &&
        !scroll_menu_open() && !forge_graphics_isMenuOpen() && !(FIELD(Word, actor, 0x2514) & 0x400);
}

static unsigned cb_gait_node(bool sword, enum DrawnGait gait)
{
    if (gait == DRAWN_WALK_STOP) return sword ? 1881 : 4085;
    if (gait == DRAWN_WALK_LOOP) return sword ? 799 : 4084;
    const struct CbFsmEdge *next;
    if (sword) next = gait == DRAWN_STEP_RIGHT ? cb_edge(1885,CB_FSM_AUTO,-1) :
        cb_edge(1885,CB_FSM_STICK,gait == DRAWN_STEP_FORWARD ? 18 : 17);
    else if (gait <= DRAWN_STEP_RIGHT) next = cb_edge(4076,CB_FSM_STICK,13 - (int)gait);
    else next = gait == DRAWN_TURN_LEFT ? cb_end(4079) : cb_edge(4079,CB_FSM_AUTO,-1);
    return next ? next->to : 0;
}

#endif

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
#ifndef RISE_LS_ITEMS
    if (!drawn_walk.sword && drawn_walk.gait >= DRAWN_STEP_LEFT && drawn_walk.gait <= DRAWN_TURN_RIGHT) {
        set_main_motion_rate(actor, 1.5f);
        return;
    }
#endif
    set_main_motion_rate(actor, 1.f);
}

#ifdef RISE_LS_ITEMS
static uint16_t ls_drawn_start_heading(Word actor,enum DrawnGait gait)
{
    uint16_t aim=input_heading(actor);
    return aim+(gait==DRAWN_STEP_LEFT?-16384:gait==DRAWN_STEP_RIGHT?16384:0);
}

static void ls_apply_drawn_turn(Word actor,float frame)
{
    /* The left and right run starts assume a quarter turn. Fade the
       residual for a rearward input instead of snapping to their basis. */
    float progress=frame<16.f?frame/16.f:1.f;
    float remaining=1.f-progress*progress*(3.f-2.f*progress);
    uint16_t origin=drawn_walk.origin+(int)(drawn_walk.entry_yaw*remaining);
    apply_root_turn(actor,drawn_walk.turn,origin,frame);
}
#endif

static bool capture_drawn_step(Word actor, enum DrawnGait next_gait, float start);

static bool bind_drawn_walk(Word actor, enum DrawnGait gait, float start, unsigned blend, uint16_t origin)
{
    unsigned source = drawn_walk_motions[drawn_walk.sword][gait].slot;
    if (!contains_motion_set(actor, &source, 1)) return false;
#ifdef RISE_LS_ITEMS
    uint16_t previous=FIELD(uint16_t,actor,HEADING);
#endif
#ifndef RISE_LS_ITEMS
    if (!drawn_walk.sword && gait >= DRAWN_STEP_LEFT && gait <= DRAWN_TURN_RIGHT && start == 0.f)
        start = 2.f;
#endif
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
#ifdef RISE_LS_ITEMS
    drawn_walk.entry_yaw=(gait==DRAWN_STEP_LEFT||gait==DRAWN_STEP_RIGHT)?
        (int16_t)(previous-origin):0;
    ls_apply_drawn_turn(actor,start);
#else
    drawn_walk.node = cb_gait_node(drawn_walk.sword,gait);
    apply_root_turn(actor, drawn_walk.turn, origin, start);
#endif
    return true;
}

#ifndef RISE_LS_ITEMS
/* GU continues steering after this update. Add a bounded turn only when
   far outside its normal correction range, scaled by simulation time. */
static void assist_ground_turn(Word actor)
{
    uint16_t facing = FIELD(uint16_t, actor, HEADING);
    int error = (int16_t)(input_heading(actor) - facing);
    int limit = (int)(1456.f * cb_passive_step(actor));
    if (error > 1820 || error < -1820)
        face_heading(actor, facing + (error > limit ? limit : error < -limit ? -limit : error));
}
#endif

static Word update_drawn_walk(Word actor, Word b, Word c, Word d)
{
    if (!is_action(actor, 2, 0) || !combat_active(actor) ||
        !(FIELD(uint8_t, actor, DRAWN) & 1) || FIELD(uint8_t, actor, PHYSICS_MODE))
        return original_movement(actor, b, c, d);

    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    if (!has_drawn_walk(actor)) {
        bool forced_entry = drawn_walk.entry_actor == actor;
        drawn_walk.entry_actor = 0;
        drawn_walk.actor = 0;
        bool sword =
#ifdef RISE_LS_ITEMS
            true;
#else
            FIELD(Word, actor, CB_FORM) != 0;
#endif
#ifndef RISE_LS_ITEMS
        const struct CbFsmEdge *entry = 0;
        if (drawn_walk.walk_entry) {
            if (forced_entry && drawn_walk.area == FIELD(uint8_t,actor,ROLL_AREA)) {
                unsigned to = drawn_walk.walk_entry->to;
                if (sword ? (to == 257 || to == 1885 || to == 1889 || to == 799) :
                            (to == 3989 || to == 4076 || to == 4083 || to == 4084 || to == 4085)) entry = drawn_walk.walk_entry;
            }
            drawn_walk.walk_entry = 0;
            forced_entry = entry && entry->to == (sword ? 1889 : 4083);
            if (entry && entry->to == 4085) {
                forced_entry = true;
                drawn_walk.entry_gait = DRAWN_WALK_STOP;
            } else if (entry && entry->to == (sword ? 799 : 4084)) {
                forced_entry = true;
                drawn_walk.entry_gait = DRAWN_WALK_LOOP;
            } else if (forced_entry) {
                /* Swap evade hands off to a straight step regardless of yaw. */
                entry = cb_edge(entry->to,CB_FSM_AUTO,-1);
                drawn_walk.entry_gait = DRAWN_STEP_FORWARD;
            }
        } else if (!forced_entry) entry = cb_walk(sword ? 241 : 3987);
#endif
        enum DrawnGait gait = forced_entry ? drawn_walk.entry_gait :
            drawn_walk_direction(sword, heading, input_heading(actor), drawn_motion_ended(actor));
        /* Initialize the native movement carrier before replacing its motion.
           Otherwise it can overwrite the custom motion on the first re-push. */
        Word result = original_movement(actor, b, c, d);
#ifdef RISE_LS_ITEMS
        /* Native movement can bind the queued evade exit in this update.
           Its source loop frame already won the transition. */
        if (has_drawn_walk(actor)) return result;
        if (!is_action(actor,2,0) || FIELD(uint16_t,actor,MAIN_MOTION)!=0x500+LS_DRAWN_RUN_LOOP)
#else
        if (!is_action(actor, 2, 0) || FIELD(uint16_t, actor, MAIN_MOTION) != (sword ? 0x504 : 0x518))
#endif
            return result;
        drawn_walk.sword = sword;
#ifdef RISE_LS_ITEMS
        if(gait==DRAWN_STEP_LEFT||gait==DRAWN_STEP_RIGHT)face_heading(actor,heading);
        bind_drawn_walk(actor,gait,0,gait==DRAWN_STEP_FORWARD?16:10,ls_drawn_start_heading(actor,gait));
#else
        if (entry)
            bind_drawn_walk(actor, gait, entry->entry, entry->blend, heading);
        else bind_drawn_walk(actor, gait, 0, forced_entry && gait == DRAWN_STEP_FORWARD ? 20 : 10, heading);
#endif
        return result;
    }

    bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    enum DrawnGait gait = drawn_walk.gait;
    const struct DrawnWalkMotion *motion = &drawn_walk_motions[drawn_walk.sword][gait];
    float frame = FIELD(float, actor, MAIN_FRAME);
    bool ended = frame >= motion->length || drawn_motion_ended(actor);
    /* GU normally returns straight to idle on neutral. The donor first plays
       the rest of its pivot or the transition to the stop animation. */
#ifndef RISE_LS_ITEMS
    bool steer = !weapon_commands_suppressed(actor) && !scroll_menu_open() &&
        !forge_graphics_isMenuOpen() && !(FIELD(Word, actor, 0x2514) & 0x400);
    if (moving && steer && (gait == DRAWN_WALK_LOOP || (gait != DRAWN_WALK_STOP && drawn_walk.sword && frame > 16.f)))
        assist_ground_turn(actor);
#endif
    if (moving && gait != DRAWN_WALK_STOP) {
        Word result = original_movement(actor, b, c, d);
        if (!has_drawn_walk(actor)) return result;
    }
    set_drawn_walk_rate(actor);
    if (drawn_walk.turn && (!drawn_walk.sword || frame <= 16.f
#ifdef RISE_LS_ITEMS
        || gait==DRAWN_STEP_LEFT || gait==DRAWN_STEP_RIGHT || gait==DRAWN_EVADE_BACK
#endif
        )) {
#ifdef RISE_LS_ITEMS
        ls_apply_drawn_turn(actor,frame);
#else
        apply_root_turn(actor, drawn_walk.turn, drawn_walk.origin, frame);
#endif
        heading = FIELD(uint16_t, actor, HEADING);
    }
    bool axe_pivot = !drawn_walk.sword && gait >= DRAWN_STEP_LEFT && gait <= DRAWN_TURN_RIGHT;
    if (gait == DRAWN_WALK_STOP) {
#ifdef RISE_LS_ITEMS
        if (moving && frame >= 10.f) {
#else
        const struct CbFsmEdge *restart = cb_walk(drawn_walk.node);
        if (moving && steer && cb_due(restart,frame)) {
#endif
            enum DrawnGait next = drawn_walk_direction(drawn_walk.sword, heading, input_heading(actor), ended);
#ifdef RISE_LS_ITEMS
            bind_drawn_walk(actor,next,0,next==DRAWN_STEP_FORWARD?16:10,ls_drawn_start_heading(actor,next));
#else
            bind_drawn_walk(actor, next, restart->entry, restart->blend, heading);
#endif
        } else if (ended) {
            drawn_walk.actor = 0;
            request_action(actor, 1, 0);
        }
    }
#ifdef RISE_LS_ITEMS
    else if(!moving&&(gait==DRAWN_WALK_LOOP||frame>=16.f)){
        bind_drawn_walk(actor,DRAWN_WALK_STOP,0,10,heading);
    }else if(moving&&gait!=DRAWN_WALK_LOOP&&(frame>=motion->resume||ended)){
        bind_drawn_walk(actor,DRAWN_WALK_LOOP,motion->loop_frame,motion->loop_blend,input_heading(actor));
    }
#else
    else if (!moving && steer && (gait == DRAWN_WALK_LOOP || frame >= 4.f)) {
        /* The sword stop carries a long forward stride. Enter on the planted
           foot so a brief tap doesn't continue to move the hunter. */
        bind_drawn_walk(actor, DRAWN_WALK_STOP, drawn_walk.sword ? SWORD_STOP_ENTRY : 4.f, 8, heading);
    } else if (gait != DRAWN_WALK_LOOP && (moving || drawn_walk.sword || (axe_pivot && ended))) {
        const struct CbFsmEdge *end = axe_pivot ? cb_walk(drawn_walk.node) : cb_end(drawn_walk.node);
        if (axe_pivot && ended && !moving) {
            drawn_walk.actor = 0;
            request_action(actor, 1, 0);
            return 0;
        }
        if (!(ended || (axe_pivot && moving && cb_due(end,frame)))) return 0;
        if (!end || end->to != (drawn_walk.sword ? 799 : 4084)) return 0;
        float first = end->entry;
        if (drawn_walk.sword && gait == DRAWN_STEP_FORWARD) {
            /* MOT5 F64 already has the pose of MOT4 F0. Advance from that
               shared sample by the elapsed simulation time. */
            float elapsed = frame + FIELD(float, actor, 0x1c) - 64.f;
            if (elapsed > 0.f) first += elapsed;
        }
        bind_drawn_walk(actor, DRAWN_WALK_LOOP, first, end->blend, heading);
    } else if (!moving && !axe_pivot && (gait == DRAWN_WALK_LOOP || frame >= 20.f)) {
        bind_drawn_walk(actor, DRAWN_WALK_STOP, 0, 10, heading);
    }
#endif
    return 0;
}
