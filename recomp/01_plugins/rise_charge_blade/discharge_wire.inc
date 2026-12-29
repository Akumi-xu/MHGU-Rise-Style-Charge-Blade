/* Supplemental Charge Axe feedback retained for local enhancements.
   The it09-only EX requests run independently in ascendance_scene.inc. */
enum { CB_EX_POWER,CB_EX_EDGE,CB_EX_WHEEL,CB_EX_CONNECT,CB_EX_SLOTS };
static struct CbMounted cb_extra[CB_EX_SLOTS];

static void cb_extra_scene(Word actor,unsigned index,unsigned slot,float frame,CbWeaponRequest *p)
{
    struct CbMounted *m=cb_extra+index;
    if(m->actor!=actor||m->slot!=slot||m->variant!=p->scene.variant||frame+.01f<m->frame)
        *m=(struct CbMounted){actor,slot,p->scene.variant,next_effect_seed(),frame,0.f};
    else m->age+=cb_passive_step(actor);
    if(m->age>3800.f)m->age-=3600.f;
    m->frame=frame;
    p->scene.age=m->age;p->scene.seed=m->seed;
    cb_weapon_request(actor,p);
}

/* The discharge-guard option has no separate Rise motion. Reuse only
   the two 150:600 filaments, with GU's wrists and shield as endpoints.
   Do not start Ready Stance's 601 support or its gameplay clock. */
static bool cb_guard_filaments(Word actor,float points[2][9][3],float open)
{
    Word model=FIELD(Word,actor,0x23a4);
    if (!model || FIELD(Word,model,0x30)!=actor)return false;
    Word rim=shield_effect_joint(model,0);
    if (!rim)return false;
    for (unsigned side=0;side<2;side++) {
        Word wrist=pin_joint_matrix(actor,side?12:8);
        if (!wrist)return false;
        float span=0;
        for (unsigned k=0;k<3;k++) {
            float across=(side?1.f:-1.f)*FIELD(float,model,0xb0+4*k);
            float normal=FIELD(float,model,0xc0+4*k);
            float start=FIELD(float,wrist,48+4*k);
            float end=FIELD(float,rim,48+4*k)+(33.f+18.f*open)*across+
                      14.f*normal-14.f*FIELD(float,model,0xd0+4*k);
            float bow=(23.f+34.f*open)*across+(14.f+17.f*open)*normal;
            span+=(end-start)*(end-start);
            for (unsigned i=0;i<9;i++) {
                float t=i/8.f;
                points[side][i][k]=start+t*(end-start)+bow*4.f*t*(1.f-t);
            }
        }
        if (!(span>4.f && span<400.f*400.f))return false;
    }
    return true;
}

static void cb_discharge_feedback(Word actor,bool live[])
{
    enum CbDischargePhase phase=discharge_phase(actor);
    if (phase==CB_DG_NONE)return;
    static float paths[2][9][3];
    bool armor=phase==CB_DG_ARMOR;
    if (!cb_guard_filaments(actor,paths,!armor))return;
    CbWeaponRequest p=cb_at(CB_SCENE_CONNECT,(Word)(uintptr_t)paths,paths[0][8],0,0);
    p.scene.scale=armor?.5f:1.f;
    live[CB_EX_CONNECT]=true;
    cb_extra_scene(actor,CB_EX_CONNECT,0,0,&p);
}

/* The impact point in the clash callback is a world anchor. The
   independent sound latch is consumed in expansion_audio.inc. */
static void cb_clash_feedback(Word actor,float *previous)
{
    float left=clash_flash.actor==actor?clash_flash.left:0.f;
    if (left>*previous) {
        if (clash_flash.placed) {
            CbWeaponRequest p=cb_at(CB_SCENE_SPARK,1,clash_flash.point,next_effect_seed(),0);
            cb_emit_at(actor,&p,11.f);
        } else cb_from_mount(actor,CB_SCENE_SPARK,1);
    }
    *previous=left;
}

/* ChargeAxe 100/104 requests 150:500 before frame 37, then 501.
   100/105 holds the latter. Reset the clip only on a real state change.
   The local pressure move reuses the full 50:50 group, whose material
   has a one-frame hold followed by a fifteen-frame release. */
static void cb_blade_material(Word actor)
{
    static struct {
        Word actor,manager,model;
        unsigned area,track;
        float age;
    } active;
    Word model=actor?FIELD(Word,actor,0x23a0):0;
    if(!model||!wire_manager||!cb_relink_v1[8]||!(FIELD(uint8_t,actor,DRAWN)&1)||
       !FIELD(Word,actor,CB_FORM)||FIELD(Word,model,0x30)!=actor) {
        active.actor=0;
        return;
    }
    CbRimRequest p={.model=model};
    if(sword_active(actor)&&(sword_move==SWORD_CHARGE_START||sword_move==SWORD_CHARGE_HOLD)){
        unsigned area=FIELD(uint8_t,actor,ROLL_AREA);
        p.track=sword_move==SWORD_CHARGE_START&&FIELD(float,actor,MAIN_FRAME)<37.f?
            CBX_CHARGE_RED:CBX_CHARGE_ORANGE;
        if(active.actor!=actor||active.model!=model||active.area!=area||
           active.track!=p.track||active.manager!=wire_manager)
            active=(__typeof__(active)){actor,wire_manager,model,area,p.track,0.f};
        else active.age+=cb_passive_step(actor);
        p.age=active.age;
    }else{
        active.actor=0;
        const struct CbMounted *edge=cb_extra+CB_EX_EDGE;
        if(edge->actor!=actor||edge->age>=16.f)return;
        p.track=CBX_PRESSURE_RED;
        p.age=edge->age;
        p.release=p.age>1.f?p.age-1.f:0.f;
    }
    Word cameras=FIELD(Word,base,0x184d750);
    Word view=cameras?FIELD(Word,cameras,0x54):0;
    if(view&&FIELD(Word,view,0x85c)==actor)
        cb_native(CB_RIM_DRAW,actor,(Word)(uintptr_t)&p,view);
}

static void update_discharge_wire(Word actor)
{
    static Word owner,manager;
    static float clash_left;
    static unsigned area;
    if(!actor)asc_reset();
    bool drawn=actor && (FIELD(uint8_t,actor,DRAWN)&1);
    if (!drawn || owner!=actor || manager!=wire_manager || area!=FIELD(uint8_t,actor,ROLL_AREA)) {
        for(unsigned i=0;i<CB_EX_SLOTS;i++)cb_extra[i].actor=0;
        clash_left=0.f;
        owner=drawn?actor:0;
        if (!drawn) return;
        manager=wire_manager;
        area=FIELD(uint8_t,actor,ROLL_AREA);
    }
    bool live[CB_EX_SLOTS]={0};
    bool bound=expansion_bound(actor),full=bound && full_motion(ex.mot);
    unsigned slot=current_blade_slot(actor);
    float f=FIELD(float,actor,MAIN_FRAME);
    if (full) f=full_visual_frame(f);
    bool power=bound && ((ex.mot==659 && f<130.f) || (full && f>=9.f && f<104.f));
    bool charge=bound && ((ex.mot==641 && f>=24.f) || ex.mot==642) &&
        expansion_red(actor) && expansion_count(actor) && ex.spent<=5;
    bool cutting=bound && pressure_blade_tier()!=0;
    if (power && !cb_mounted[CBX_POWER_SHIELD].actor) {
        unsigned phial;
        if (cb_phial_kind(actor,&phial)) {
            CbWeaponRequest p=cb_at(CB_SCENE_POWER,CB_BAND_SHIELD*8+phial,0,0,0);
            if (weapon_basis(actor,&p,false,2)) {
                live[CB_EX_POWER]=true;
                cb_extra_scene(actor,CB_EX_POWER,full?657:slot,f,&p);
            }
        }
    }
    /* The five real reservation thresholds are also the five possible
       refreshes. Do not restart on the short 642 animation loop. */
    if (charge || cutting) {
        CbWeaponRequest p=cb_at(CB_SCENE_AUGMENT,CB_CUE_BLADE_CHARGE,0,0,0);
        if (weapon_basis(actor,&p,true,0)) {
            live[CB_EX_EDGE]=true;
            cb_extra_scene(actor,CB_EX_EDGE,charge?641+1024*ex.spent:643,charge?ex.charged:f,&p);
        }
    }
    if (full && full_axe_tier(actor) && f>=77.f && f<104.f && !cb_mounted[CBX_MOTOR].actor) {
        CbWeaponRequest p=cb_at(CB_SCENE_WHEEL,510,0,0,0);
        if (cb_wheel_pose(actor,&p)) {
            live[CB_EX_WHEEL]=true;
            cb_extra_scene(actor,CB_EX_WHEEL,657,f,&p);
        }
    }
    cb_discharge_feedback(actor,live);
    cb_clash_feedback(actor,&clash_left);
    for(unsigned i=0;i<CB_EX_SLOTS;i++) if(!live[i]) cb_extra[i].actor=0;
}
