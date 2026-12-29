/* ChargeAxe transitions. Only named commands and explicit, understood
 * exits are executable. In particular, OTHER is never an implicit default. */
#include "cb_fsm_data.h"

/* Accept the button during pre-input, but sample the lever at transition.
 * In Sunbreak a neutral stick at the cut cancels a reserved turn. A bridge
 * owns its turn; the next motion must not read the same lever again. */
static struct BladeEntryTurn cb_route_turn(Word actor, const struct CbFsmEdge *edge)
{
    uint16_t from = FIELD(uint16_t,actor,HEADING);
    if (!edge || (edge->turn != 1 && edge->turn != 2 && edge->turn != 18) ||
        FIELD(uint16_t,actor,STICK_MAGNITUDE) < 50)
        return (struct BladeEntryTurn){from,0};
    int delta = (int16_t)(action_input_heading(actor) - from);
    if (edge->turn != 1) delta = limit_blade_turn(delta,edge->limit);
    return (struct BladeEntryTurn){from,(int16_t)delta};
}

/* MOT308, 106, 315, 318, 325, 326 and the axe roll exits all turn
 * at 0.2 rad per motion frame. Keep the first pose, even on a splice.
 * Absolute motion time prevents drift at 30 Hz or during hit stop. */
static void cb_step_turn_rate(Word actor, struct BladeEntryTurn *turn, float elapsed, float rate)
{
    if (!turn->delta) return;
    int reach = elapsed * rate >= 32768.f ? 32768 : elapsed > 0.f ? (int)(elapsed * rate + .5f) : 0;
    int delta = limit_blade_turn(turn->delta,reach);
    face_heading(actor,(uint16_t)(turn->from + delta));
    if (delta == turn->delta) turn->delta = 0;
}

static void cb_step_route_turn(Word actor, struct BladeEntryTurn *turn, float elapsed)
{
    cb_step_turn_rate(actor,turn,elapsed,2086.0757f);
}

/* AngleSpeed._Type measured in the motion layer. Turns cannot use
 * entry blend duration as a speed: 337 and 335 turn until F22, 334
 * uses the default. Only these authored routes opt into this table. */
static float cb_route_rate(unsigned id)
{
    const struct CbFsmNode *node = cb_fsm_node(id);
    switch (node ? node->speed : -1) {
    case 0: return 938.7347f;  /* 0.09 rad/frame */
    case 4: return 521.5189f;  /* 0.05 */
    case 5: return 260.7595f;  /* 0.025 */
    default: return 2086.0757f;
    }
}

static const struct CbFsmEdge *cb_edge(unsigned node, unsigned kind, int cmd)
{
    unsigned count;
    const struct CbFsmEdge *e = cb_fsm_find(node, &count);
    for (unsigned i = 0; i < count; ++i)
        if (e[i].kind == kind && e[i].cmd == cmd) return e + i;
    return 0;
}

static const struct CbFsmEdge *cb_command(unsigned node, int cmd)
{
    return cb_edge(node, CB_FSM_CMD, cmd);
}

/* Ambiguous commands (e.g. both X exits of ED II) retain source order.
 * A nonzero target selects one specific route, never a different sibling. */
static const struct CbFsmEdge *cb_route(unsigned node, unsigned kind, int cmd, unsigned to)
{
    unsigned count;
    const struct CbFsmEdge *e = cb_fsm_find(node, &count);
    for (unsigned i = 0; i < count; ++i)
        if (e[i].kind == kind && e[i].cmd == cmd && e[i].to == to) return e + i;
    return 0;
}

static const struct CbFsmEdge *cb_end(unsigned node)
{
    return cb_edge(node, CB_FSM_END, -1);
}

static const struct CbFsmEdge *cb_walk(unsigned node)
{
    return cb_edge(node, CB_FSM_STICK, 3);
}

static bool in_input_window(float frame, unsigned start, unsigned end, unsigned pre);

static bool cb_open(const struct CbFsmEdge *e, float frame)
{
    return e && in_input_window(frame, e->begin, e->end, e->pre);
}

static bool cb_due(const struct CbFsmEdge *e, float frame)
{
    return e && in_input_window(frame, e->begin, e->end, 0);
}

/* MOT177 and 178 use the source sample on which a single settles.
 * X/A follow the 90 ms group, the weapon key resolves on the next
 * update. A 30 Hz step covers two source frames. */
static float cb_single_sample(Word actor,float frame,bool weapon)
{
    float step = command_input_step(actor);
    if (step < .01f) return frame;
    return frame + step * (weapon ? 1 : 1 + (int)(5.4f / step));
}

/* Input and execution both scan sibling edges. An early bridge can end
 * while the same command still has a later direct route. */
static bool cb_command_open(unsigned node, int cmd, float frame)
{
    unsigned count;
    const struct CbFsmEdge *e = cb_fsm_find(node,&count);
    for (unsigned i = 0; i < count; ++i)
        if (e[i].kind == CB_FSM_CMD && e[i].cmd == cmd && cb_open(e+i,frame)) return true;
    return false;
}

/* Pick the first executable route in the authored order. Useful when an
 * early bridge and a late direct attack share a command and a boundary. */
static const struct CbFsmEdge *cb_command_at(unsigned node, int cmd, float frame)
{
    unsigned count;
    const struct CbFsmEdge *e = cb_fsm_find(node,&count);
    for (unsigned i = 0; i < count; ++i)
        if (e[i].kind == CB_FSM_CMD && e[i].cmd == cmd && cb_due(e+i,frame)) return e+i;
    return 0;
}

/* A pending command stays with its original node until that node yields. */
static bool cb_queued_due(const struct CbFsmEdge *e, float f)
{
    return e && in_input_window(f,e->begin,0,0);
}
