/* GU 1.4.0: only Charge Blade's gauge slot, not the common weapon
   routine. 0x1721a0 and 0x1722a4 are the native attack gain calls.
   The guard and art paths use the same slot from other locations. */
static Call native_pressure_gain;
static CounterPatch pressure_gain_patch;

static void pressure_gain(Word actor,Word caller,unsigned before,unsigned after)
{
    if (actor && actor==recovery.actor && recovery.enhanced && sword_buff_active(actor) && after>before &&
        (caller==0x1721a4 || caller==0x1722a8) && FIELD(Word,actor,CB_FORM))
        ex_gauge(actor,(after-before)*.1f);
}

static Word pressure_gauge_change(Word actor, Word amount, Word kind, Word fourth)
{
    Word caller=(Word)(uintptr_t)__builtin_return_address(0)-base;
    unsigned before=FIELD(Word,actor,SWORD_GAUGE);
    Word result=native_pressure_gain(actor,amount,kind,fourth);
    unsigned after=FIELD(Word,actor,SWORD_GAUGE);
    pressure_gain(actor,caller,before,after);
#ifdef RISE_CB_TRACE_FEEDBACK
    if (actor==recovery.actor && after>before)
        forge_log(1,"[rise-cb] gauge caller=%x form=%u gain=%u->%u bonus=%u time=%.1f",
            caller,FIELD(Word,actor,CB_FORM),before,after,FIELD(Word,actor,SWORD_GAUGE)-after,(double)recovery.time);
#endif
    return result;
}

static void install_pressure_gain(void)
{
    Word slot=base+CHARGE_BLADE_VTABLE+0x474;
    static const Call detour=pressure_gauge_change;
    if (FIELD(Word,slot,0)==base+0x2a309c) {
        native_pressure_gain=(Call)(uintptr_t)FIELD(Word,slot,0);
        pressure_gain_patch=forge_patch_create((void *)(uintptr_t)slot,&detour,4,0);
        if (pressure_gain_patch.address) {
            forge_patch_enable(&pressure_gain_patch);
            if (FIELD(Word,slot,0)==(Word)(uintptr_t)detour) return;
            forge_patch_disable(&pressure_gain_patch);
            forge_patch_destroy(&pressure_gain_patch);
        }
    }
    forge_log(2,"[rise-cb] Gauge slot unavailable, sword hit bonus disabled");
}
