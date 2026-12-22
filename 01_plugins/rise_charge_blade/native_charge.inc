/* Private group 2 entries in build_native_charge.py. Never edit shared PELs. */
enum {
    GU_CB_EMBER=0x7100, GU_CB_CLASH, GU_CB_GRIND, GU_CB_DUST, GU_CB_CHIP,
    GU_CB_SAND, GU_CB_REFILL, GU_CB_GUARD, GU_CB_LOCK, GU_CB_ARC,
    GU_CB_PULSE, GU_CB_HEAT, GU_CB_RIM, GU_CB_HIT, GU_CB_VENT, GU_CB_MIST
};

/* Keep proof ownership for the entire burst. A stale child pointer alone can
   refer to a later hit using the same resource. */
static struct CbBurst {
    Word proof, actor, manager;
    unsigned area, kind;
    float left;
} cb_bursts[24];

static const unsigned char cb_lifetime[]={9,10,9,15,16,16,10,12,8,8,10,12,8,9,15,14};
_Static_assert(sizeof cb_lifetime==GU_CB_MIST-GU_CB_EMBER+1 &&
    sizeof cb_lifetime==sizeof cb_paths/sizeof *cb_paths &&
    sizeof cb_lifetime==sizeof cb_resources/sizeof *cb_resources,"CB effect table mismatch");

static void cb_burst(Word actor,const float at[3],unsigned uid)
{
    unsigned k=uid-GU_CB_EMBER;
    if (k>=sizeof cb_lifetime || !cb_resources[k] || !actor || !wire_handle ||
        wire_manager!=FIELD(Word,base,0x18509e8)) return;
    for (unsigned j=0;j<sizeof cb_bursts/sizeof *cb_bursts;++j) {
        struct CbBurst *b=&cb_bursts[j];
        if (b->proof) continue;
        Word proof=emit_group2_fx(actor,wire_handle,at,uid);
        if (proof) *b=(struct CbBurst){proof,actor,wire_manager,FIELD(uint8_t,actor,ROLL_AREA),k,cb_lifetime[k]};
        return;
    }
}

static void cb_tick_bursts(Word actor,bool drawn,bool full,bool discharge)
{
    float step=drawn ? cb_passive_step(actor) : 0.f;
    for (unsigned j=0;j<sizeof cb_bursts/sizeof *cb_bursts;++j) {
        struct CbBurst *b=&cb_bursts[j];
        if (!b->proof) continue;
        if (wire_manager==b->manager && wire_manager==FIELD(Word,base,0x18509e8) &&
            (!actor || b->area==FIELD(uint8_t,actor,ROLL_AREA))) {
            unsigned uid=GU_CB_EMBER+b->kind;
            b->left-=step;
            if (drawn && actor==b->actor && b->left>0.f &&
                (uid!=GU_CB_ARC || discharge) &&
                ((uid!=GU_CB_CHIP && uid!=GU_CB_SAND) || full)) continue;
            Word res=cb_resources[b->kind];
            finish_wirebug_child(wirebug_child(b->proof,res),res);
        }
        b->proof=0;
    }
}

static void cb_floor_accent(Word actor, bool full)
{
    uint16_t face=FIELD(uint16_t,actor,HEADING);
    float x=hopper_sine(face), z=hopper_sine(face+16384u);
    float point[3]={FIELD(float,actor,0x40)+215.f*x,FIELD(float,actor,FLOOR_Y)+8.f,
                    FIELD(float,actor,0x48)+215.f*z};
    if (full) {
        point[0]=ex.impact[0];
        point[2]=ex.impact[2];
        for (int side=-1;side<=1;side+=2) {
            float edge[3]={point[0]+side*68.f*z,point[1],point[2]-side*68.f*x};
            cb_burst(actor,edge,GU_CB_CHIP);
        }
    }
    cb_burst(actor,point,full ? GU_CB_SAND : GU_CB_DUST);
    cb_burst(actor,point,GU_CB_MIST);
}

static bool cb_full_pressure_cue(bool expanded)
{
    /* A fifth debit and release can occur in the same update. */
    return expanded && ex.spent==5 && (ex.mot==641 || ex.mot==642 ||
        (ex.mot==643 && ex.jet_left>0.f));
}

static void cb_weapon_accents(Word actor,bool enabled[],bool drawn,bool same_view,bool same_hunter,
                              bool compress,bool latch,bool resonance,float frame)
{
    static struct ChargeGlow grind;
    static unsigned previous,stock;
    static uint16_t parent;
    bool active=drawn && cb_grind_resource;
    bool teeth=active && saw_attack_actor==actor && !airdash_bound(actor) &&
        saw_motion==FIELD(uint16_t,actor,MAIN_MOTION) && !FIELD(uint8_t,actor,PHYSICS_MODE);
    static bool biting;
    bool new_bite=teeth && (!biting || !same_hunter || parent!=saw_parent_hit);
    biting=teeth;
    if (grind.proof || grind.effect) {
        if (!same_view) grind=(struct ChargeGlow){0};
        else {
            Word effect=charge_glow_child(&grind,cb_grind_resource);
            grind.age+=drawn ? cb_passive_step(actor) : 0.f;
            if (!same_hunter || !teeth || new_bite || grind.age>=9.f) {
                finish_wirebug_child(effect,cb_grind_resource);
                grind=(struct ChargeGlow){0};
            }
        }
    }
    parent=teeth ? saw_parent_hit : 0;
    if (!same_hunter || !active) previous=stock=0;
    float pt[3];
    if (new_bite && charge_light_point(actor,SAW_POWER,pt))
        grind.proof=emit_group2_fx(actor,wire_handle,pt,GU_CB_GRIND);
    bool expanded=active && expansion_bound(actor);
    bool full=expanded && (ex.mot==657 || ex.mot==658);
    bool discharge=active && axe_active(actor) && axe_loaded && axe_hit_live;
    cb_tick_bursts(actor,drawn,full,discharge);
    if (!active) return;
    bool loaded=compress && (expanded ? ex.refilled!=0 : load_committed) && expansion_count(actor)>stock;
    stock=expansion_count(actor);
    bool saed=release_active(actor) && release_stage==RELEASE_SAED && frame>=108.f;
    bool charged=cb_full_pressure_cue(expanded);
    /* Rising edges only. Never replay accents on each tick of hitstop. */
    const struct { bool on; unsigned mount, uid; } cue[]={
        {enabled[EX_JET],EX_JET,GU_CB_EMBER},
        {enabled[EX_CLASH],EX_CLASH,GU_CB_CLASH},
        {saed,0,GU_CB_DUST},
        {enabled[EX_RING],0,GU_CB_SAND},
        {loaded || (full && enabled[EX_PULSE] && ex.refilled),EX_PULSE,GU_CB_REFILL},
        {expanded && ex.mot==630,SHIELD_POWER,GU_CB_GUARD},
        {latch,MORPH_LOCK,GU_CB_LOCK},
        {charged,EX_CHARGE,GU_CB_PULSE},
        {enabled[SWORD_IGNITE] || resonance,resonance ? SHIELD_POWER : SWORD_POWER,GU_CB_HEAT},
        {discharge,SAW_POWER,GU_CB_ARC},
        {enabled[EX_SWITCH],EX_SWITCH,GU_CB_RIM}
    };
    unsigned next=0;
    for (unsigned k=0;k<sizeof cue/sizeof *cue;k++) {
        if (!cue[k].on) continue;
        next|=1u<<k;
        if (previous&(1u<<k)) continue;
        if (cue[k].uid==GU_CB_DUST || cue[k].uid==GU_CB_SAND)
            cb_floor_accent(actor,cue[k].uid==GU_CB_SAND);
        else if (charge_light_point(actor,cue[k].mount,pt))
            cb_burst(actor,pt,cue[k].uid);
    }
    previous=next;
    enabled[EX_JET]=false;
    enabled[EX_SWITCH]=false;
    if (enabled[EX_RING]) enabled[EX_WAVE]=false;
}
