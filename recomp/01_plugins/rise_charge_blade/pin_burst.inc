/* A placed Shell006 is the only trigger. Independent of damage lookup,
   other phials and the lifetime of the mark which spawned it. */
enum { CB_BURST_SLOTS=12 };
static struct PinBurst {
    Word actor, manager;
    unsigned area;
    CbSceneRequest fx;
} pin_bursts[CB_BURST_SLOTS];

static bool start_pin_burst(Word actor,const float at[3],bool elemental)
{
    if (!actor || !cb_relink_v1[8] || !wire_manager ||
        wire_manager!=FIELD(Word,base,0x18509e8)) return false;
    unsigned kind=0;
    if (elemental) {
        Call weapon_property=(Call)(uintptr_t)FIELD(Word,FIELD(Word,actor,0),0x15c);
        kind=weapon_property(actor,17,0,0);
        if (kind<1 || kind>5) return false;
    }
    static unsigned serial;
    for (unsigned i=0;i<CB_BURST_SLOTS;i++) {
        struct PinBurst *b=pin_bursts+i;
        if (b->actor) continue;
        b->fx=(CbSceneRequest){.kind=CB_SCENE_BURST,.seed=++serial,.variant=kind,.scale=100.f};
        for (unsigned j=0;j<3;j++) b->fx.center[j]=at[j];
        if (!cb_scene(actor,&b->fx)) return false;
        b->actor=actor;
        b->area=FIELD(uint8_t,actor,ROLL_AREA);
        b->manager=wire_manager;
        return true;
    }
    return false;
}

static void update_pin_bursts(Word actor)
{
    for (unsigned i=0;i<CB_BURST_SLOTS;i++) {
        struct PinBurst *b=pin_bursts+i;
        if (!b->actor) continue;
        if (b->actor!=actor || b->manager!=FIELD(Word,base,0x18509e8) ||
            b->area!=FIELD(uint8_t,actor,ROLL_AREA) ||
            (b->fx.age+=cb_passive_step(actor))>=64.f) {
            b->actor=0;
            continue;
        }
        /* A dropped later frame must never re-ignite a phial. */
        cb_scene(actor,&b->fx);
    }
}
