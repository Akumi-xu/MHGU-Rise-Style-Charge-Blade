/* ChargeAxe Bank 100 weapon-off clips. The GU carrier clears DRAWN
 * before binding the clip, so the committed action identifies the form. */
struct SheatheMotion { unsigned action, native, slot, node; };
static const struct SheatheMotion sheathe_motions[] = {
    {SWORD_SHEATHE_ACTION,     5240, 358,   0},
    {SWORD_SHEATHE_ACTION + 1, 5241, 359,   7},
    {AXE_SHEATHE_ACTION,       5003, 360,   0},
    {AXE_SHEATHE_ACTION + 1,   5009, 361, 137},
};

static const struct SheatheMotion *active_sheathe_motion(Word actor)
{
    if (FIELD(uint16_t, actor, ACTION_GROUP) != 1 || FIELD(uint8_t, actor, 5) != 1 ||
        FIELD(uint8_t, actor, PHYSICS_MODE))
        return 0;
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    for (unsigned i = 0; i < sizeof(sheathe_motions) / sizeof(*sheathe_motions); ++i)
        if (sheathe_motions[i].action == action && combat_active(actor)) return &sheathe_motions[i];
    return 0;
}

static unsigned sheathe_motion(Word actor, Word native_motion)
{
    const struct SheatheMotion *motion = active_sheathe_motion(actor);
    return motion && motion->native == native_motion ? motion->slot : 0;
}

/* Node 7 can reserve a draw just as the walk exit opens. Movement must
 * start immediately. Keep only the outstanding part of this one window,
 * tied to the actual actor, area and resulting native carrier. */
static struct {
    Word actor;
    unsigned area, group, action;
    float frame;
    const struct CbFsmEdge *edge;
} cb_stow;

static bool cb_stow_owns_draw(Word actor)
{
    return cb_stow.actor == actor && cb_stow.area == FIELD(uint8_t,actor,ROLL_AREA) &&
        is_action(actor,cb_stow.group,cb_stow.action);
}

static bool cb_stow_free(Word actor, bool item_pending)
{
    return !item_pending && cb_ground_sample_valid(actor) && field_safe_ground(actor) &&
        !radial_owns_input(actor) && !(cb_sample.physical & (PAD_L|PAD_ZL)) &&
        !FIELD(uint8_t,actor,0x31e0);
}

static void cb_stow_continue(Word actor, bool item_pending)
{
    if (!cb_stow.actor) return;
    if (!cb_stow_owns_draw(actor) || !cb_stow_free(actor,item_pending) ||
        (cb_sample.new_physical & (PAD_X|PAD_A|PAD_Y|PAD_B|cb_weapon_pad()))) {
        cb_stow.actor = 0;
        return;
    }
    cb_stow.frame += cb_passive_step(actor);
    if (!cb_due(cb_stow.edge,cb_stow.frame)) return;
    cb_stow.actor = 0;
    cb_draw_in_gait(actor,cb_stow.edge);
}

static void update_sheathe_follow(Word actor, bool item_pending)
{
    const struct SheatheMotion *motion = active_sheathe_motion(actor);
    /* Stationary clips reach their original end and use the native exit. */
    if (!native_medicine_finish || !motion || !motion->node ||
        current_blade_slot(actor) != motion->slot) {
        cb_stow_continue(actor,item_pending);
        return;
    }
    cb_stow.actor = 0;
    bool sprint = field_sprint_held() && FIELD(float, actor, ROLL_STAMINA) > 0.f;
    bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= FIELD_STICK_MIN;
    float frame = FIELD(float,actor,MAIN_FRAME);
    const struct CbFsmEdge *exit = cb_edge(motion->node,CB_FSM_STICK,!moving ? 4 : sprint ? 1 : 2);
    if (!cb_due(exit,frame)) return;
    Word fresh = cb_sample.new_physical;
    bool axe = sheathed_axe_pressed(fresh);
    const struct CbFsmEdge *draw = 0;
    if ((axe || ((fresh & PAD_X) && !(fresh & PAD_A) && !(moving && sprint))) &&
        !(fresh & (PAD_B|PAD_Y)) && cb_stow_free(actor,item_pending)) {
        const struct CbFsmEdge *e = cb_command(motion->node,axe ? 22 : 21);
        if (cb_open(e,frame)) draw = e;
    }

    /* Preserve GU's physics and command cleanup before handing off. */
    native_medicine_finish(actor,0,4,0,0);
    if (!is_action(actor,1,0) || item_pending || scroll_menu_open() ||
        forge_graphics_isMenuOpen() || radial_owns_input(actor)) return;
    if (draw && cb_due(draw,frame)) {
        cb_draw_in_gait(actor,draw);
        return;
    }
    if (moving && (exit->to == 1859 || exit->to == 1856))
        enter_field_gait(actor,exit->to == 1859 ? FIELD_DASH_ACTION : FIELD_RUN_ACTION,exit->entry,exit->blend);
    if (draw && (is_action(actor,1,0) || is_action(actor,2,FIELD_RUN_ACTION) ||
                 is_action(actor,2,FIELD_DASH_ACTION))) {
        cb_stow.actor = actor;
        cb_stow.area = FIELD(uint8_t,actor,ROLL_AREA);
        cb_stow.group = FIELD(uint16_t,actor,ACTION_GROUP);
        cb_stow.action = FIELD(uint16_t,actor,ACTION_NO);
        cb_stow.edge = draw;
        cb_stow.frame = frame;
        cb_sample.used = true;
    }
}
