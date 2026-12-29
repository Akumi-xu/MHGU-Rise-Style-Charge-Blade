/* ChargeAxe.motfsm2.43, nodes 2, 4073 and 4074. */
enum RollDraw { ROLL_DRAW_NONE, ROLL_DRAW_READY, ROLL_DRAW_SWORD, ROLL_DRAW_AXE };
struct RollDrawMotion { unsigned slot, length, action; };
static const struct RollDrawMotion roll_draw_motions[] = {
    [ROLL_DRAW_READY] = {282, 44, 1}, [ROLL_DRAW_SWORD] = {283, 32, 1}, [ROLL_DRAW_AXE] = {284, 44, 48},
};
static Word roll_draw_actor, roll_draw_follow_actor;
static enum RollDraw roll_draw;
static unsigned roll_draw_slot;


static bool roll_draw_bound(Word actor)
{
    return actor && actor == roll_draw_actor && is_action(actor, 16, roll_draw_motions[roll_draw].action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + roll_draw_slot;
}

static bool roll_draw_armored(Word actor)
{
    return roll_draw_bound(actor) && roll_draw == ROLL_DRAW_AXE && FIELD(float, actor, MAIN_FRAME) < 44.f;
}

static bool roll_draw_guard(Word actor)
{
    return roll_draw_armored(actor) && FIELD(float, actor, MAIN_FRAME) < 15.f;
}

static bool begin_draw_transition(Word actor, enum RollDraw draw, uint16_t facing,
                                  const struct CbFsmEdge *gait)
{
    const struct RollDrawMotion *motion = &roll_draw_motions[draw];
    if (!contains_motion_set(actor, &motion->slot, 1)) return false;
    unsigned blend = FIELD(uint16_t, actor, ACTION_GROUP) == 2 ||
        current_blade_slot(actor) == ROLL_COMMON_SLOT || wire_landing_active(actor) ? 6 : 0;
    /* Steam Field -> MOT300 commits facing on the first presented frame.
     * The ten-frame pose blend must not delay either heading or movement. */
    if (gait && draw != ROLL_DRAW_AXE) blend = gait->blend;
    request_action(actor, 16, motion->action);
    if (!is_action(actor, 16, motion->action)) return false;
    unsigned slot = private_motion_slot(actor, motion->slot);
    if (!play_blade_motion_blended(actor, slot, 0.f, 1.f, blend)) return false;
    if (draw == ROLL_DRAW_AXE) cb_transform(actor, false);
    roll_draw_slot = slot;
    roll_draw = draw;
    roll_draw_actor = actor;
    roll_draw_follow_actor = 0;
    face_heading(actor, facing);
    set_blade_form(actor, draw != ROLL_DRAW_AXE);
    call(0x2a2560, actor, 1, 0, 0);
    return true;
}

static bool begin_ground_draw(Word actor, enum RollDraw draw, uint16_t facing)
{
    return begin_draw_transition(actor,draw,facing,0);
}

static void update_roll_draw(Word actor)
{
    float frame = FIELD(float,actor,MAIN_FRAME);

    if (frame < roll_draw_motions[roll_draw].length) return;
    roll_draw_actor = 0;
    /* MOT314 and MOT119 share the cut pose. Retain six GU blend samples for
     * their different weapon mounts. The source owns the first hit sample. */
    const struct CbFsmEdge *draw = cb_end(roll_draw == ROLL_DRAW_AXE ? 4074 : 4073);
    if (roll_draw == ROLL_DRAW_AXE && draw && draw->to == 4020 &&
        bind_axe_blended(actor, AXE_SMASH, draw->entry, draw->blend ? draw->blend : 6)) {
        cb_transform(actor, true);
        roll_draw_follow_actor = actor;
        update_axe_hit(actor, &axe_motions[AXE_SMASH], draw->entry);
    } else if (roll_draw == ROLL_DRAW_SWORD && draw && draw->to == 4069 &&
               bind_sword_blended(actor, SWORD_RUSH, draw->entry, cb_blend(draw))) {
        cb_sword_node = draw->to;
        roll_draw_follow_actor = actor;
    } else {
        request_action(actor, 1, 0);
    }
}

static bool roll_draw_follow_bound(Word actor)
{
    if (!actor || actor != roll_draw_follow_actor) return false;
    return roll_draw == ROLL_DRAW_AXE ?
        axe_active(actor) && axe_move == AXE_SMASH && !axe_transition :
        sword_active(actor) && sword_move == SWORD_RUSH &&
            FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + sword_motions[SWORD_RUSH].slot;
}
