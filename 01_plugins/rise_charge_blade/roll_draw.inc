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

static bool begin_ground_draw(Word actor, enum RollDraw draw, uint16_t facing)
{
    const struct RollDrawMotion *motion = &roll_draw_motions[draw];
    if (!contains_motion_set(actor, &motion->slot, 1)) return false;
    request_action(actor, 16, motion->action);
    if (!is_action(actor, 16, motion->action) || !play_private_motion(actor, motion->slot, &roll_draw_slot)) return false;
    roll_draw = draw;
    roll_draw_actor = actor;
    roll_draw_follow_actor = 0;
    face_heading(actor, facing);
    set_blade_form(actor, draw != ROLL_DRAW_AXE);
    call(0x2a2560, actor, 1, 0, 0);
    return true;
}

static void update_roll_draw(Word actor)
{
    if (FIELD(float, actor, MAIN_FRAME) < roll_draw_motions[roll_draw].length) return;
    roll_draw_actor = 0;
    /* FSM transition records 1726/1727 enter the existing attack on its
     * own timeline, with zero interpolation. The carrier action is shared. */
    if (roll_draw == ROLL_DRAW_AXE && bind_axe(actor, AXE_SMASH, 66.f)) {
        roll_draw_follow_actor = actor;
        update_axe_hit(actor, &axe_motions[AXE_SMASH], 66.f);
    } else if (roll_draw == ROLL_DRAW_SWORD && bind_sword(actor, SWORD_RUSH, 30.f)) {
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
