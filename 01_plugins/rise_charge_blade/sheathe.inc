/* ChargeAxe Bank 100 weapon-off clips. The GU carrier clears DRAWN
 * before binding the clip, so the committed action identifies the form. */
struct SheatheMotion { unsigned action, native, slot, follow; };
static const struct SheatheMotion sheathe_motions[] = {
    {SWORD_SHEATHE_ACTION,     5240, 358,   0},
    {SWORD_SHEATHE_ACTION + 1, 5241, 359, 110},
    {AXE_SHEATHE_ACTION,       5003, 360,   0},
    {AXE_SHEATHE_ACTION + 1,   5009, 361, 100},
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

static void update_sheathe_follow(Word actor, bool item_pending)
{
    const struct SheatheMotion *motion = active_sheathe_motion(actor);
    /* Stationary clips reach their original end and use the native exit. */
    if (!native_medicine_finish || !motion || !motion->follow ||
        FIELD(float, actor, MAIN_FRAME) < motion->follow)
        return;
    unsigned alias = FIELD(uint16_t, actor, MAIN_MOTION) - 0x500u;
    if (alias >= sizeof(extended_source) / sizeof(*extended_source) ||
        extended_source[alias] != motion->slot)
        return;

    /* f_4cdb38 uses the common finish with argument 4 for moving Charge
     * Blade sheathe. Preserve its physics and command-table cleanup
     * before handing off at the source's early movement/item window. */
    native_medicine_finish(actor, 0, 4, 0, 0);
    if (!item_pending && is_action(actor, 1, 0) && FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50) {
        Word pad = gameplay_pad();
        bool sprint = pad && (FIELD(Word, pad, PAD_HELD) & PAD_R) && FIELD(float, actor, ROLL_STAMINA) > 0.f;
        unsigned action = sprint ? FIELD_DASH_ACTION : FIELD_RUN_ACTION;
        float start = sprint ? 26.f : motion->action == SWORD_SHEATHE_ACTION + 1 ? 6.f : 18.f;
        enter_field_gait(actor, action, start, sprint ? 20 : 16);
    }
}
