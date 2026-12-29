/* Private group 2 entries in build_native_charge.py. Never edit shared PELs. */
enum {
    GU_CB_EMBER=0x7100, GU_CB_CLASH, GU_CB_GRIND, GU_CB_DUST, GU_CB_CHIP,
    GU_CB_SAND, GU_CB_REFILL, GU_CB_GUARD, GU_CB_LOCK, GU_CB_ARC,
    GU_CB_PULSE, GU_CB_HEAT, GU_CB_RIM, GU_CB_HIT, GU_CB_VENT, GU_CB_MIST, GU_CB_EDGE_HIT,
    GU_CB_FULL_WIND, GU_CB_FULL_HALO, GU_CB_FULL_SPARK,
    GU_CB_FULL_GOLD, GU_CB_FULL_FORK, GU_CB_FULL_SOIL
};

/* Keep proof ownership for the entire burst. A stale child pointer alone can
   refer to a later hit using the same resource. */
static struct CbBurst {
    Word proof, actor, manager;
    unsigned area, kind;
    float left;
} cb_bursts[24];

static const unsigned char cb_lifetime[]={9,10,9,15,16,16,10,12,8,8,10,12,8,9,15,14,6,16,14,12,11,14,18};
enum { ART_BLADE, ART_WHEEL, ART_SPIN, ART_STEAM,
       ART_GATHER, ART_CRESCENT, ART_CORONA, ART_FLARE, ART_TEMPER, ART_COUNT };
_Static_assert(sizeof cb_lifetime==GU_CB_FULL_SOIL-GU_CB_EMBER+1 &&
    sizeof cb_lifetime+ART_COUNT==sizeof cb_paths/sizeof *cb_paths &&
    sizeof cb_paths/sizeof *cb_paths==sizeof cb_resources/sizeof *cb_resources,"CB effect table mismatch");

enum { FULL_GATHER=0x7140, FULL_RING, FULL_SPIN, FULL_ARC, FULL_CORONA=0x7147, FULL_FLARE };
enum { SHIELD_READY=0x7154, BLADE_BUILD=0x7160 };
enum { BLADE_SHORT=0x7120, WHEEL_RING=0x7123, VENT_AED=0x7125, VENT_SAED, VENT_CPP,
       WHEEL_START=0x7128, WHEEL_ROLL=0x712a, WHEEL_COAST_OFFSET=0x10 };
/* Mounted PELs need the same channel stop signal as a native PSL. */
static const Word art_playing=1, art_finished=2;
static struct ArtMount {
    Word proof, actor, manager;
    unsigned area, uid;
    float age;
    bool dash, draining;
} art_mounts[ART_COUNT];

static Word art_resource(unsigned i) { return cb_resources[sizeof cb_lifetime+i]; }

static void retire_art(unsigned i,Word actor)
{
    struct ArtMount *m=&art_mounts[i];
    if (m->proof && m->manager==wire_manager && wire_manager==FIELD(Word,base,0x18509e8) &&
        (!actor || m->area==FIELD(uint8_t,actor,ROLL_AREA))) {
        Word res=art_resource(i);
        Word child=wirebug_child(m->proof,res);
        bool owned=FIELD(Word,m->proof,0)==base+0x1731578 &&
            FIELD(Word,m->proof,0x194)==(Word)(uintptr_t)&art_playing &&
            FIELD(Word,m->proof,0x1b4)==m->uid;
        if (owned) {
            FIELD(Word,m->proof,0x194)=(Word)(uintptr_t)&art_finished;
            if (!m->draining) finish_wirebug_child(child,res);
        }
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] art stop %x age %.1f owned %u child %x",m->uid,(double)m->age,owned,child);
#endif
    }
    *m=(struct ArtMount){0};
}

static bool mount_art(Word actor,unsigned i,unsigned uid)
{
    if (!actor || !art_resource(i) || !wire_handle || wire_manager!=FIELD(Word,base,0x18509e8)) return false;
    retire_art(i,actor);
    Word proof=emit_blade_pel(actor,wire_handle,0,uid);
    if (!proof || FIELD(Word,proof,0)!=base+0x1731578) return false;
    FIELD(Word,proof,0x194)=(Word)(uintptr_t)&art_playing;
    art_mounts[i]=(struct ArtMount){proof,actor,wire_manager,FIELD(uint8_t,actor,ROLL_AREA),uid,0.f,
        (i==ART_WHEEL || i==ART_SPIN) && airdash_bound(actor),false};
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] art start %x slot %u F%.1f proof %x",uid,current_blade_slot(actor),
              (double)FIELD(float,actor,MAIN_FRAME),proof);
#endif
    return true;
}

#if defined(CB_EXPANSION_MOUNTS) && !defined(RISE_LS_ITEMS)
static Word owned_art_child(Word actor,unsigned index)
{
    struct ArtMount *m=&art_mounts[index];
    Word proof=m->proof;
    if (!proof || m->actor!=actor || m->manager!=wire_manager ||
        m->area!=FIELD(uint8_t,actor,ROLL_AREA) || wire_manager!=FIELD(Word,base,0x18509e8) ||
        FIELD(Word,proof,0)!=base+0x1731578 ||
        FIELD(Word,proof,0x194)!=(Word)(uintptr_t)&art_playing ||
        FIELD(Word,proof,0x1b4)!=m->uid) return 0;
    Word child=wirebug_child(proof,art_resource(index));
    return child && FIELD(Word,child,0x30)==actor ? child : 0;
}

static void align_dash_wheel(Word actor,unsigned joint,const struct DrawMountPose *pose)
{
    /* The PEL caches wrist 8 at creation. Transform the blended shield
       from its actual wrist into that space before adding the rotor. */
    if (!art_mounts[ART_WHEEL].proof || art_mounts[ART_WHEEL].uid==FULL_RING) return;
    struct DrawMountPose relative;
    if (joint!=8) {
        Word wrist=pin_joint_matrix(actor,joint);
        if (!wrist) return;
        float basis[15];
        for (unsigned j=0;j<15;++j) basis[j]=FIELD(float,wrist,4*j);
        for (unsigned j=0;j<3;++j) basis[12+j]-=FIELD(float,actor,0x40+4*j);
        if (!move_mount_into_joint(actor,8,basis,pose,&relative)) return;
        pose=&relative;
    }
    const float *q=pose->rotation;
    float x=2.f*(q[0]*q[2]+q[1]*q[3]), y=2.f*(q[1]*q[2]-q[0]*q[3]);
    float z=1.f-2.f*(q[0]*q[0]+q[1]*q[1]);
    float axis[3]={x,y,z};
    float pitch=-57.29578f*field_atan(y/draw_mount_root(x*x+z*z+.000001f));
    float yaw=57.29578f*field_atan(x/(z==0.f ? .000001f : z))+(z<0.f ? 180.f : 0.f);
    float roll=57.29578f*field_atan(2.f*(q[0]*q[1]+q[2]*q[3])/
        (1.f-2.f*(q[0]*q[0]+q[2]*q[2])+.000001f));
    for (unsigned i=ART_WHEEL;i<=ART_SPIN;++i) {
        Word child=owned_art_child(actor,i);
        if (!child || FIELD(Word,child,0x34)!=8) continue;
        Word local=child+0x260;
        for (unsigned j=0;j<3;j++) FIELD(float,local,4*j)=pose->position[j]+180.f*axis[j];
        FIELD(float,local,16)=pitch;
        FIELD(float,local,20)=yaw;
        FIELD(float,local,24)=roll;
#ifdef RISE_CB_TRACE_FEEDBACK
        if (i==ART_WHEEL)
            forge_log(1,"[rise-cb] wheel %u F%.1f wrist %u offset %.1f %.1f %.1f",current_blade_slot(actor),
                (double)FIELD(float,actor,MAIN_FRAME),joint,(double)FIELD(float,local,0),
                (double)FIELD(float,local,4),(double)FIELD(float,local,8));
#endif
    }
}

/* GU's long blade points along effect +Y. Follow the sword's +Z axis
   in wrist space, including the actual blended release pose. */
static void align_pressure_blade(Word actor,const struct DrawMountPose *pose)
{
    Word child=owned_art_child(actor,ART_BLADE);
    if (!child || FIELD(Word,child,0x34)!=8) return;
    const float *q=pose->rotation;
    float x=2.f*(q[0]*q[2]+q[1]*q[3]), y=2.f*(q[1]*q[2]-q[0]*q[3]);
    float z=1.f-2.f*(q[0]*q[0]+q[1]*q[1]);
    if (!(z>.01f)) return;
    float axis[3]={x,y,z};
    float pitch=90.f-57.29578f*field_atan(y/draw_mount_root(x*x+z*z));
    float yaw=57.29578f*field_atan(x/z);
    /* GU reads per-instance PEL translation and Euler degrees here. */
    Word local=child+0x260;
    for (unsigned i=0;i<3;i++) FIELD(float,local,4*i)=pose->position[i]+50.f*axis[i];
    FIELD(float,local,16)=pitch;
    FIELD(float,local,20)=yaw;
    FIELD(float,local,24)=0.f;
}
#endif

static void tick_arts(Word actor,bool drawn,bool saw,float frame)
{
    bool bound=drawn && expansion_bound(actor);
    unsigned tier=bound ? pressure_blade_tier() : 0;
    bool full=bound && full_motion(ex.mot);
    if (full) frame=full_visual_frame(frame);
    unsigned edge=full ? full_axe_tier(actor) : 0;
    bool turning=edge && frame>=77.f && frame<104.f;
    if (full) saw=false;
    bool building=bound && ((ex.mot==641 && frame>=24.f) || ex.mot==642) &&
        expansion_red(actor) && expansion_count(actor) && ex.spent<=5;
    /* Keep the paid blade through MOT 643 recovery. The bound motion owns its lifetime. */
    bool cutting=tier!=0;
    unsigned wheel=WHEEL_RING;
    /* Leave the native ring its fade time before SWING F14, the first
       aerial discharge handoff. The rotor and teeth stay live. */
    bool drain=airdash_bound(actor) && (airdash_phase>=AIRDASH_SWING ||
            (airdash_phase==AIRDASH_JUMP && frame>=12.f));
    if (drain) saw=false;
    if (saw) {
        unsigned slot=current_blade_slot(actor);
        Word joint=pin_joint_matrix(actor,8), shield=FIELD(Word,actor,0x23a4);
        if (!joint || !shield || FIELD(Word,shield,0x30)!=actor) saw=false;
        else if (slot==40 || slot==41) wheel=WHEEL_START;
        else if (!airdash_bound(actor)) {
            /* Select the nearest shield plane. The wrist rolls on both
               sides of the vertical axe swing, including during hitstop. */
            float dot=0.f;
            for (unsigned j=0;j<3;++j)
                dot+=FIELD(float,joint,4*j)*FIELD(float,shield,0xc0+4*j);
            if (dot*dot>.5f) wheel=WHEEL_ROLL;
        }
    }
    bool coast=saw && (saw_rotor_clip==SAW_COAST ||
               (current_blade_slot(actor)==40 && frame>=68.f));
    unsigned ring=wheel+(coast ? WHEEL_COAST_OFFSET : 0);
    unsigned wanted[ART_COUNT]={0};
    if (building) wanted[ART_BLADE]=BLADE_BUILD+ex.spent;
    else if (cutting) wanted[ART_BLADE]=BLADE_SHORT+tier-1;
    if (turning || saw) {
        wanted[ART_WHEEL]=turning ? FULL_RING : ring;
        wanted[ART_SPIN]=turning ? FULL_SPIN : wheel+1;
    }
    if (edge && frame>=67.f && frame<82.f) wanted[ART_GATHER]=FULL_GATHER;
    if (edge && frame>=91.f && frame<104.f) wanted[ART_CRESCENT]=FULL_ARC+edge-1;
    if (edge==4 && frame>=85.f && frame<104.f) wanted[ART_CORONA]=FULL_CORONA;
    if (full && ex.fired && ex.ring && frame>=104.f && frame<109.f)
        wanted[ART_FLARE]=FULL_FLARE;
    bool sword=drawn && FIELD(Word,actor,CB_FORM) && sword_active(actor);
    if (sword && art_resource(ART_TEMPER)) {
        if (sword_move==SWORD_ELEMENT_ROUND && shield_paid && expansion_red(actor) &&
            frame>=43.f && frame<51.f
#ifdef CB_RUNTIME_ONLY
            && !cb_scene_shield
#endif
            ) wanted[ART_TEMPER]=SHIELD_READY;
    }
    for (unsigned i=0;i<ART_COUNT;i++) {
        struct ArtMount *m=&art_mounts[i];
        if (!m->proof) continue;
        if (!drawn || actor!=m->actor || m->manager!=wire_manager ||
            m->area!=FIELD(uint8_t,actor,ROLL_AREA)) {
            retire_art(i,actor);
            continue;
        }
        m->age+=cb_passive_step(actor);
        bool keep=m->uid==wanted[i];
        if (i==ART_STEAM) {
            if (m->uid==VENT_CPP)
                keep=actor==counter_actor && counter_phase==HOLD_GUARD && is_action(actor,32,2) &&
                    current_blade_slot(actor)==SWORD_GUARD_SLOT && m->age<13.f;
            else keep=release_active(actor) && (release_stage==RELEASE_WINDUP ||
                    release_stage==RELEASE_AED || release_stage==RELEASE_SAED) &&
                    m->age<(m->uid==VENT_SAED ? 19.f : 15.f);
        } else if (i==ART_WHEEL || i==ART_SPIN)
            keep=keep && m->age<(m->dash ? 80.f : 64.f) && m->dash==airdash_bound(actor);
#if defined(CB_EXPANSION_MOUNTS) && !defined(RISE_LS_ITEMS)
        /* Finish emission once, but keep updating the children on wrist 8
           while their last particles fade. Never restart on the backswing. */
        if (m->dash && drain && airdash_phase<=AIRDASH_SWING) {
            Word child=owned_art_child(actor,i);
            if (child && !m->draining) {
                finish_wirebug_child(child,art_resource(i));
                m->draining=true;
            }
            keep=child!=0;
        }
#endif
        if (!keep) retire_art(i,actor);
    }
    for (unsigned i=0;i<ART_COUNT;i++)
        if (wanted[i] && !art_mounts[i].proof) mount_art(actor,i,wanted[i]);
}

static bool cb_burst(Word actor,const float at[3],unsigned uid)
{
    unsigned k=uid-GU_CB_EMBER;
    if (k>=sizeof cb_lifetime || !cb_resources[k] || !actor || !wire_handle ||
        wire_manager!=FIELD(Word,base,0x18509e8)) return false;
    for (unsigned j=0;j<sizeof cb_bursts/sizeof *cb_bursts;++j) {
        struct CbBurst *b=&cb_bursts[j];
        if (b->proof) continue;
        Word proof=emit_group2_fx(actor,wire_handle,at,uid);
#ifdef RISE_CB_TRACE_FEEDBACK
        if (uid==GU_CB_ARC && expansion_bound(actor))
            forge_log(1,"[rise-cb] expansion arc slot %u F%.1f proof %x",current_blade_slot(actor),
                      (double)FIELD(float,actor,MAIN_FRAME),proof);
        if (uid==GU_CB_EDGE_HIT)
            forge_log(1,"[rise-cb] red edge contact slot %u F%.1f proof %x",current_blade_slot(actor),
                      (double)FIELD(float,actor,MAIN_FRAME),proof);
        if (uid==GU_CB_REFILL)
            forge_log(1,"[rise-cb] refill FX slot %u F%.1f proof %x",current_blade_slot(actor),
                      (double)FIELD(float,actor,MAIN_FRAME),proof);
#endif
        if (proof) *b=(struct CbBurst){proof,actor,wire_manager,FIELD(uint8_t,actor,ROLL_AREA),k,cb_lifetime[k]};
        return proof!=0;
    }
    return false;
}

static void red_edge_contact(Word actor)
{
    /* The pin has its own delayed marker. Never mark a miss or schedule
       another shell. This only runs after the native contact succeeded. */
    if (!firing_pin_selected(actor) && FIELD(Word,actor,WEAPON_HIT_TARGET) && FIELD(Word,actor,PIN_CONTACT_SHAPE))
        cb_burst(actor,(const float *)(uintptr_t)(actor+PIN_CONTACT_POINT),GU_CB_EDGE_HIT);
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
                              bool compress,bool boost_refill,bool latch,bool resonance,float frame)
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
    static bool flashing;
    bool flash=active && recovery.actor==actor && recovery.flash>0.f;
    if (flash && !flashing && charge_light_point(actor,SHIELD_POWER,pt))
        cb_burst(actor,pt,GU_CB_PULSE);
    flashing=flash;
    bool expanded=active && expansion_bound(actor);
    bool full=expanded && full_motion(ex.mot);
    /* Match the short GU arc on the stock ED1/ED2 hit window. Entering
       the hold or leaving the paid attack also retires its child effect. */
    bool ex_discharge=expanded && ex.loaded && ex.live &&
        (ex_move_kind(ex.mot) || ex.mot==646 || ex.mot==631);
    bool discharge=ex_discharge || (active && axe_active(actor) && axe_loaded && axe_hit_live);
    cb_tick_bursts(actor,drawn,full,discharge);
    if (!active) return;
    unsigned filled=expansion_count(actor)+over_count(actor);
    bool loaded=compress && (expanded ? ex.refilled!=0 : load_committed) && filled>stock;
    stock=filled;
    bool saed=release_active(actor) && release_stage==RELEASE_SAED && frame>=108.f;
    bool charged=cb_full_pressure_cue(expanded);
    /* Rising edges only. Never replay accents on each tick of hitstop. */
    const struct { bool on; unsigned mount, uid; } cue[]={
        {enabled[EX_JET],EX_JET,GU_CB_EMBER},
        {enabled[EX_CLASH],EX_CLASH,GU_CB_CLASH},
        {saed,0,GU_CB_DUST},
        {enabled[EX_RING],0,GU_CB_SAND},
        {loaded || boost_refill || (full && enabled[EX_PULSE] && ex.refilled),EX_PULSE,GU_CB_REFILL},
        {expanded && ex.mot==630,SHIELD_POWER,GU_CB_GUARD},
        {latch,MORPH_LOCK,GU_CB_LOCK},
        {charged,EX_CHARGE,GU_CB_PULSE},
        {resonance,SHIELD_POWER,GU_CB_HEAT},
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
    /* Outer gust and inner mist have separate masks. Both use the slam
       point and their own short windows. Muting the inner one until F118
       left only a single tick before its F119 teardown. */
}
