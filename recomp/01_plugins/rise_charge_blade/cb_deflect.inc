/* Only GU can decide whether the blade actually bounced. Keep its recoil
 * action and first contact tick, then run the ChargeAxe kan/kan_axe exits.
 * MOT409 is also used by the empowered clash. The native carrier, not the
 * animation, is what separates that mechanic from an ordinary deflection. */
enum { CB_KAN_SWORD = 471, CB_KAN_AXE = 462, CB_KAN_TO_DOWN = 472 };
static struct {
    Word actor;
    unsigned action, area, node, slot;
    const struct CbFsmEdge *pending, *evade;
    uint16_t heading;
} cb_kan;

static bool cb_kan_bound(Word actor)
{
    return actor && cb_kan.actor == actor && is_action(actor,16,cb_kan.action) &&
        FIELD(uint8_t,actor,ROLL_AREA) == cb_kan.area &&
        (FIELD(uint8_t,actor,DRAWN) & 1) && !FIELD(uint8_t,actor,PHYSICS_MODE) &&
        (FIELD(Word,actor,CB_FORM) != 0) == (cb_kan.action == NATIVE_SWORD_DEFLECT) &&
        (!cb_kan.slot || current_blade_slot(actor) == cb_kan.slot);
}

static void cb_arm_kan(Word actor, unsigned action)
{
    static const unsigned slots[] = {CB_KAN_SWORD,CB_KAN_AXE,CB_KAN_TO_DOWN};
    cb_kan.actor = 0;
    if (!contains_motion_set(actor,slots,3)) return; /* old player ARC */
    cb_kan.actor = actor;
    cb_kan.action = action;
    cb_kan.area = FIELD(uint8_t,actor,ROLL_AREA);
    cb_kan.node = action == NATIVE_SWORD_DEFLECT ? 458 : 4375;
    cb_kan.pending = cb_kan.evade = 0;
    cb_kan.slot = 0;
}

static bool cb_bind_kan(Word actor, unsigned slot, unsigned blend)
{
    if (!play_blade_motion_blended(actor,private_motion_slot(actor,slot),0.f,1.f,blend)) {
        cb_kan.actor = 0;
        return false;
    }
    cb_kan.slot = slot;
    return true;
}

static void cb_kan_input(Word actor,float frame)
{
    if (!cb_ground_sample_valid(actor) || weapon_commands_suppressed(actor)) {
        cb_kan.pending = cb_kan.evade = 0;
        return;
    }
    unsigned fresh = cb_ground_press(actor);
    unsigned weapon = weapon_button(), load = weapon | BUTTON_A;
    bool loading = (cb_sample.held & load) == load && (fresh & load);
    unsigned count;
    const struct CbFsmEdge *e = cb_fsm_find(cb_kan.node,&count);
    for (unsigned i = 0; i < count; ++i, ++e) {
        if (e->kind != CB_FSM_CMD || !cb_open(e,frame)) continue;
        if (e->cmd == 24) {
            if (!(fresh & BUTTON_B)) continue;
            cb_kan.heading = action_input_heading(actor);
            cb_kan.evade = e;
            continue;
        } else if (e->cmd == 5) {
            if (!loading) continue;
        } else if (e->cmd == 3) {
            /* CommandFsm 3 accepts either attack, including a simultaneous pair. */
            if (!(fresh & (BUTTON_X|BUTTON_A))) continue;
        } else continue;
        if (!cb_kan.pending || e < cb_kan.pending) cb_kan.pending = e;
        break;
    }
}

/* 458 tests B before load and rush, but an unaffordable B must not
 * consume those commands. Evaluate stamina on the actual release tick.
 * Do not retry a rejected dodge later when stamina has regenerated. */
static const struct CbFsmEdge *cb_take_kan(Word actor,float frame)
{
    const struct CbFsmEdge *e = cb_kan.pending;
    if (cb_due(cb_kan.evade,frame)) {
        if (can_rise_roll(actor) && FIELD(float,actor,ROLL_STAMINA) >= 150.f) e = cb_kan.evade;
        cb_kan.evade = 0;
    }
    if (!cb_due(e,frame)) return 0;
    cb_kan.pending = cb_kan.evade = 0;
    return e;
}

static Word cb_update_kan(Word actor,Word b,Word c,Word d)
{
    bool sword = cb_kan.action == NATIVE_SWORD_DEFLECT;
    if (!cb_kan.slot) {
        Word result = original_weapon(actor,b,c,d);
        if (!cb_kan_bound(actor) || !cb_bind_kan(actor,sword ? CB_KAN_SWORD : CB_KAN_AXE,10))
            return result;
    }
    float frame = FIELD(float,actor,MAIN_FRAME);
    if (cb_kan.node != 4376) cb_kan_input(actor,frame);
    const struct CbFsmEdge *e = cb_take_kan(actor,frame);
    if (e) {
        if (e->cmd == 24) {
            cb_kan.actor = 0;
            cb_evade(actor,e,cb_kan.heading);
            return 0;
        } else if (e->to == 287) {
            cb_kan.actor = 0;
            request_action(actor,16,sword_load_action(actor));
            return 0;
        } else if (e->to == 283) {
            cb_kan.actor = 0;
            next_sword_at_blended(actor,SWORD_RUSH,e->entry,cb_blend(e));
            return 0;
        } else if (e->to == 4376) {
            cb_kan.node = e->to;
            if (!cb_bind_kan(actor,CB_KAN_TO_DOWN,e->blend)) request_action(actor,1,0);
            return 0;
        }
    }
    unsigned length = sword ? 52 : cb_kan.node == 4376 ? 40 : 102;
    if (!blade_exit_due(actor,frame,length)) return 0;
    e = cb_end(cb_kan.node);
    cb_kan.actor = 0;
    if (e && e->to == 4003)
        next_axe_at_blended(actor,AXE_DOWN,e->entry,e->blend); /* opens the hit at F30 */
    else if (!cb_finish_ready(actor,e)) request_action(actor,1,0);
    return 0;
}
