/* Sword side steps are ChargeAxe FSM 243/244 (Step at F18). Use GU's
 * own lateral action and delay just its debuff call, not its stamina,
 * invulnerability, motion or Bubble Dance processing. */
static Call cb_next_escape;
static struct CbSideStep {
    Word actor;
    unsigned slot, area;
    bool owed;
} cb_side;

static bool cb_escape_entry(void)
{
    return FIELD(Word,base,0x2a645c)==0xe92d4830u &&
           FIELD(Word,base,0x2a6460)==0xed2d8b02u;
}

static void cb_reduce_debuff(Word actor, unsigned kind)
{
    if (combat_active(actor) && cb_escape_entry())
        call(0x2a645c,actor,kind,0,0);
}

static unsigned cb_roll_carrier(Word actor, unsigned action)
{
    if (roll_pending_actor!=actor || !actor || !cb_next_escape ||
        FIELD(uint8_t,actor,ROLL_AREA)!=roll_pending_area ||
        !(FIELD(uint8_t,actor,DRAWN)&1) || !FIELD(Word,actor,CB_FORM) ||
        !combat_active(actor)) return action;
    unsigned slot=roll_pending_slot;
    if ((slot!=223 && slot!=220) || !contains_motion_set(actor,&slot,1)) return action;
    cb_side=(struct CbSideStep){actor,slot,roll_pending_area,false};
    return slot==223 ? 13 : 14;
}

static bool cb_side_owned(Word actor)
{
    return actor && actor==cb_side.actor && FIELD(uint8_t,actor,ROLL_AREA)==cb_side.area &&
        is_action(actor,1,cb_side.slot==223 ? 13 : 14) && combat_active(actor);
}

static Word cb_debuff_event(Word actor, Word kind, Word c, Word d)
{
#ifdef CB_TRACE_SCENE
    if (actor && actor==cb_side.actor) forge_log(1,"[rise-cb] CB Step received");
#endif
    if (kind<=1 && cb_side_owned(actor) &&
        ((roll_pending_actor==actor && roll_pending_slot==cb_side.slot) ||
         (roll_slot==cb_side.slot && rise_roll_bound(actor)))) {
#ifdef CB_TRACE_SCENE
        forge_log(1,"[rise-cb] CB Step reserved");
#endif
        cb_side.owed=true;
        return 0;
    }
    return cb_next_escape(actor,kind,c,d);
}

static void cb_step_update(Word actor)
{
    if (!cb_side.actor) return;
    /* GU can publish the new action a tick before calling the motion
       binding and debuff helper. Wait for that one pending transition. */
    if (cb_side_owned(actor) && roll_pending_actor==actor && roll_pending_slot==cb_side.slot) return;
    if (!cb_side_owned(actor) || !rise_roll_bound(actor) || roll_slot!=cb_side.slot) {
        cb_side.actor=0;
        return;
    }
    if (!cb_side.owed || FIELD(float,actor,MAIN_FRAME)<18.f) return;
    cb_side.actor=0;
#ifdef CB_TRACE_SCENE
    forge_log(1,"[rise-cb] CB Step F18");
#endif
    cb_reduce_debuff(actor,1);
}

/* 2A49C0 tests the current terrain separately from the timed debit.
 * Non-1/6 actions reach this weapon's +5b0 via 2F5F68. Only a bound
 * ground Swap Evade is a Roll here. The swap itself and Air are not. */
static CounterPatch cb_wet_patch;
static bool cb_scroll_roll(Word actor);

static Word cb_wet_roll(Word actor, Word wet, Word c, Word d)
{
    if (wet==1 && actor && cb_scroll_roll(actor) && combat_active(actor) &&
        !FIELD(uint8_t,actor,PHYSICS_MODE) && (FIELD(Word,actor,0x1068)&0x800006u))
        return 1;
    return call(0x2697c8,actor,wet,c,d);
}

static void cb_install_wet(void)
{
    Word at=base+CHARGE_BLADE_VTABLE+0x5b0;
    if (FIELD(Word,at,0)!=base+0x2697c8) return;
    Call handler=cb_wet_roll;
    cb_wet_patch=forge_patch_create((void *)(uintptr_t)at,&handler,sizeof(handler),0);
    if (cb_wet_patch.address) forge_patch_enable(&cb_wet_patch);
}

static void cb_install_escape(void)
{
    cb_install_wet();
    if (original_roll_bind && cb_escape_entry())
        forge_hook_create((void *)(uintptr_t)(base+0x2a645c),
            (void *)cb_debuff_event,(void **)&cb_next_escape);
}
