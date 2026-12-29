/* Private guest half of the weapon scene supplement. It never touches
 * charge, timers, damage, shell ownership or audio requests. */
static unsigned cb_effect_seed;
static bool cb_shield_opened;
static void body_centre(Word actor,float point[3]);
static unsigned next_effect_seed(void){
    if(++cb_effect_seed==0)++cb_effect_seed;
    return cb_effect_seed;
}

static bool weapon_basis(Word actor,CbWeaponRequest *p,bool sword,unsigned bone){
    Word model=FIELD(Word,actor,sword?0x23a0:0x23a4);
    if(!model||FIELD(Word,model,0x30)!=actor)return false;
    Word m=!sword&&bone<=2?shield_effect_joint(model,bone):0;
    if(!m)m=model+0xb0;
    for(unsigned k=0;k<3;k++){
        p->scene.center[k]=FIELD(float,m,48+4*k);
        p->scene.attach[k]=p->scene.center[k];
        for(unsigned j=0;j<3;j++)p->axis[j][k]=FIELD(float,m,16*j+4*k);
    }
    return true;
}
static bool cb_weapon_request(Word actor,const CbWeaponRequest *p){
    return cb_scene(actor,&p->scene);
}
static bool cb_phial_kind(Word actor,unsigned *kind){
    Word equip=FIELD(Word,actor,EQUIP_RECORD);
    if(!equip)return false;
    *kind=0;
    if(FIELD(int16_t,equip,0x356)){
        Call property=(Call)(uintptr_t)FIELD(Word,FIELD(Word,actor,0),0x15c);
        *kind=property(actor,17,0,0);
        if(!*kind||*kind>5)return false;
    }
    return true;
}
static CbWeaponRequest cb_at(unsigned kind,unsigned variant,const float *point,unsigned seed,float age){
    CbWeaponRequest p={.scene={.kind=kind,.variant=variant,.seed=seed,.scale=100.f,.age=age}};
    for(unsigned k=0;k<3;k++){
        p.axis[k][k]=1.f;
        if(point)p.scene.center[k]=p.scene.attach[k]=point[k];
    }
    return p;
}
static struct CbImpulse {
    Word actor,manager;
    unsigned area,slot;
    float life;
    bool contact_pending;
    CbWeaponRequest p;
} cb_impulses[18];

static void schedule_water_lens(Word actor,const float center[3]);
static bool cb_register_impulse(Word actor,const CbWeaponRequest *p,float life,bool contact){
    if(!cb_relink_v1[8]||!wire_manager||FIELD(Word,base,0x18509e8)!=wire_manager)return false;
    for(unsigned i=0;i<sizeof cb_impulses/sizeof *cb_impulses;i++){
        struct CbImpulse *e=cb_impulses+i;
        if(e->actor)continue;
        /* GP and attached shells can detonate outside the ordinary
           weapon draw pass. Store the world impact once and let that pass
           supply its first camera. Never send it from both callbacks. */
        Word result=contact?CB_SCENE_DEFERRED:cb_scene_result(actor,&p->scene);
        if(result!=1&&result!=CB_SCENE_DEFERRED)return false;
        e->actor=actor;e->manager=wire_manager;e->area=FIELD(uint8_t,actor,ROLL_AREA);
        e->slot=current_blade_slot(actor);e->life=life;e->p=*p;
        e->contact_pending=contact;
        /* No secondary lens on a refused first sample. Never replay age 0. */
        return contact||result==1;
    }
    return false;
}
static bool cb_emit_at(Word actor,const CbWeaponRequest *p,float life){
    return cb_register_impulse(actor,p,life,false);
}
static void cb_tick_effects(Word actor){
    Word manager=FIELD(Word,base,0x18509e8);
    float step=actor?cb_passive_step(actor):0;
    for(unsigned i=0;i<sizeof cb_impulses/sizeof *cb_impulses;i++){
        struct CbImpulse *e=cb_impulses+i;
        if(!e->actor)continue;
        CbWeaponRequest *p=&e->p;
        bool steam=p->scene.kind==CB_SCENE_STEAM;
        bool cog=p->scene.kind==CB_SCENE_PROGRAM;
        bool charge=cog&&p->scene.variant==CB_CUE_CHARGE;
        bool shield=cog&&p->scene.variant==CB_CUE_SHIELD;
        bool flash=p->scene.kind==CB_SCENE_AUGMENT&&p->scene.variant==CB_CUE_SHIELD_FLASH;
        unsigned slot=actor&&steam?current_blade_slot(actor):0;
        bool follow=slot==e->slot||(e->slot==87&&(slot==86||slot==84));
        if(!actor||e->actor!=actor||e->manager!=manager||wire_manager!=manager||
           e->area!=FIELD(uint8_t,actor,ROLL_AREA)||(!e->contact_pending&&(p->scene.age+=step)>=e->life)||
           (steam&&(!follow||!(FIELD(uint8_t,actor,DRAWN)&1)||!weapon_basis(actor,p,false,2)))||
           (charge&&(!sword_active(actor)||!charge_stage(sword_move)))||
           (shield&&(!sword_active(actor)||sword_move!=SWORD_ELEMENT_ROUND||!shield_paid))){
            e->actor=0;
            continue;
        }
        if(e->contact_pending){
            e->contact_pending=false;
            Word result=cb_scene_result(actor,&p->scene);
            if(result!=1&&result!=CB_SCENE_DEFERRED)e->actor=0;
            else if(result==1&&(p->scene.variant==CB_BAND_AXE*8+2||
                                p->scene.variant==CB_BAND_AED*8+2))
                schedule_water_lens(actor,p->scene.center);
            continue;
        }
        if(flash){
            /* 40_0002 has two local layers and two detached emitters.
               Only the local flash follows the moving shield. */
            CbWeaponRequest socket={0};
            if(!(FIELD(uint8_t,actor,DRAWN)&1)||!expansion_red(actor)||
               !weapon_basis(actor,&socket,false,3)){e->actor=0;continue;}
            for(unsigned k=0;k<3;k++)
                p->scene.attach[k]=socket.scene.center[k]+32.f*socket.axis[2][k];
        }
        if(cog){
            body_centre(actor,p->scene.center);
            for(unsigned k=0;k<3;k++)p->scene.attach[k]=p->scene.center[k];
        }
        cb_weapon_request(actor,p);
    }
}
static bool cb_at_cog(Word actor,unsigned cue,float life){
    float point[3];
    body_centre(actor,point);
    CbWeaponRequest p=cb_at(CB_SCENE_PROGRAM,cue,point,next_effect_seed(),0);
    if(!cb_emit_at(actor,&p,life))return false;
    /* Re-activation refreshes the effect instead of stacking two clocks. */
    for(unsigned i=0;i<sizeof cb_impulses/sizeof *cb_impulses;i++){
        struct CbImpulse *e=cb_impulses+i;
        if(e->actor==actor&&e->p.scene.kind==CB_SCENE_PROGRAM&&e->p.scene.variant==cue&&
           e->p.scene.seed!=p.scene.seed)e->actor=0;
    }
    return true;
}
static bool cb_at_burst(Word actor,const float *point,enum PhialProfile profile,bool *water){
    /* Do not conflate the expansion's custom ground eruption, the slam
       contact, the shell factory and a Firing Pin detonation. */
    unsigned mode,element;
    switch(profile){
    case PHIAL_AXE_IMPACT:case PHIAL_AXE_ELEMENT:
    case PHIAL_GUARD_IMPACT:case PHIAL_GUARD_ELEMENT:mode=CB_BAND_AXE;break;
    case PHIAL_AED_IMPACT:case PHIAL_AED_ELEMENT:
    case PHIAL_HIGH_PRESSURE:mode=CB_BAND_AED;break;
    case PHIAL_SAED_IMPACT:case PHIAL_SAED_ELEMENT:
    case PHIAL_SAED_COUNTER_IMPACT:case PHIAL_SAED_COUNTER_ELEMENT:mode=CB_BAND_SAED;break;
    case PHIAL_AIRDASH_IMPACT:case PHIAL_AIRDASH_ELEMENT:mode=CB_BAND_DASH;break;
    default:return false;
    }
    if(!cb_phial_kind(actor,&element))return false;
    *water=element==2;
    CbWeaponRequest p=cb_at(CB_SCENE_PHIAL,mode*8+element,point,next_effect_seed(),0);
    /* EPV 250:230..235 raises the grounded visual by 0.5 m. The
       independently calculated hit, rumble and water lens stay put. */
    if(mode==CB_BAND_SAED)p.scene.center[1]+=.50f*p.scene.scale;
    /* Keep area shells on their existing tick. Only contacts which can
       arrive between draws need the age-zero handoff. */
    if(mode==CB_BAND_AXE||(mode==CB_BAND_AED&&profile!=PHIAL_HIGH_PRESSURE)){
        *water=false; /* Only after the first successful scene, on its draw tick. */
        return cb_register_impulse(actor,&p,element?54.f:32.f,true);
    }
    return cb_emit_at(actor,&p,element?54.f:mode==CB_BAND_DASH?36.f:32.f);
}
static bool cb_from_mount(Word actor,unsigned kind,unsigned subtype){
    /* EPV 50:0 comes from the actual action key. The shell and falling
       sparks start at _j004 once, then leave the animated hierarchy. */
    CbWeaponRequest p=cb_at(kind,subtype,0,next_effect_seed(),0);
    bool flash=kind==CB_SCENE_SPARK;
    if(!weapon_basis(actor,&p,false,flash?subtype+1:2))return false;
    if(kind==CB_SCENE_SHELL)p.scene.attach[1]=FIELD(float,actor,0x10f0);
    return cb_emit_at(actor,&p,flash?11.f:kind==CB_SCENE_SHELL?50.f:31.f);
}

enum { CBX_POWER_SHIELD,CBX_POWER_BLADE,CBX_POWER_OUTPUT,CBX_MOTOR,CBX_SPARK_EDGE,CBX_SPARK_BLADE,
       CBX_EDGE_STATUS,CBX_SAW_STATUS,CBX_HEAT_STATUS,CBX_MOUNT_COUNT };
static struct CbMounted {
    Word actor;
    unsigned slot,variant,seed;
    float frame,age;
} cb_mounted[CBX_MOUNT_COUNT];

static void cb_mount_clock(Word actor,unsigned index,unsigned slot,float frame,CbWeaponRequest *p){
    struct CbMounted *m=cb_mounted+index;
    if(m->actor!=actor||m->slot!=slot||m->variant!=p->scene.variant||frame+.01f<m->frame)
        *m=(struct CbMounted){actor,slot,p->scene.variant,next_effect_seed(),frame,0.f};
    else m->age+=cb_passive_step(actor);
    if(m->age>3800.f)m->age-=3600.f;
    m->frame=frame;
    p->scene.age=m->age;p->scene.seed=m->seed;
}
/* Use GU's sampled equipment motion at the two actual discharge tips.
   The shield joint can already include its rotation. Do not spin it twice. */
static bool cb_wheel_pose(Word actor,CbWeaponRequest *p){
    if(!weapon_basis(actor,p,false,0))return false;
    if(discharge_rotor_active(actor)){
        const int8_t *tips=discharge_feedback_slot(actor)==air_motions[AIR_SAED].attack?
            discharge_tips_168:discharge_tips_133;
        float a[3],b[3];
        if(!discharge_rotor_points(actor,0,a,0)||!discharge_rotor_points(actor,1,b,0)||tips[1]==tips[0])return false;
        for(unsigned k=0;k<3;k++){
            p->axis[0][k]=(b[k]-a[k])/((tips[1]-tips[0])*1.72f);
            p->scene.center[k]=a[k]-tips[0]*1.72f*p->axis[0][k];
        }
        for(unsigned k=0;k<3;k++){
            unsigned u=(k+1)%3,v=(k+2)%3;
            p->axis[2][k]=p->axis[0][u]*p->axis[1][v]-p->axis[0][v]*p->axis[1][u];
        }
    }else{
        struct SawRimPose rim;
        if(!saw_rim_pose(actor,&rim))return false;
        uint16_t phase=(uint16_t)(int)(rim.frame*(65536.f/12.f));
        float x=hopper_sine(phase+0x4000u),z=hopper_sine(phase);
        for(unsigned k=0;k<3;k++){
            p->scene.center[k]=rim.center[k];
            p->axis[0][k]=x*rim.x[k]+z*rim.z[k];
            p->axis[2][k]=x*rim.z[k]-z*rim.x[k];
        }
    }
    return true;
}
static void cb_activation(Word actor,unsigned cue)
{
    CbWeaponRequest p=cb_at(CB_SCENE_AUGMENT,cue,0,next_effect_seed(),0);
    bool shield=cue==CB_CUE_SHIELD_FLASH;
    if(!weapon_basis(actor,&p,false,shield?3:0))return;
    if(shield)for(unsigned k=0;k<3;k++){
        p.scene.center[k]+=32.f*p.axis[2][k];
        p.scene.attach[k]=p.scene.center[k];
    }
    cb_emit_at(actor,&p,shield?44.f:18.f);
}

static void cb_weapon_status(Word actor,bool *live,float frame){
    /* A persistent enhancement is independent of the current attack.
       Keep the same clock across moves, but clear it on form loss. */
    bool sword=FIELD(Word,actor,CB_FORM)!=0;
    for(unsigned i=CBX_EDGE_STATUS;i<=CBX_HEAT_STATUS;i++){
        unsigned cue;
        if(i==CBX_EDGE_STATUS){
            unsigned element;
            if(!sword||!sword_buff_active(actor)||!cb_phial_kind(actor,&element))continue;
            cue=CB_CUE_EDGE+element;
        }else if(i==CBX_SAW_STATUS){
            if(sword||!saw_buff_active(actor))continue;
            if(!cb_mounted[i].actor)cb_activation(actor,CB_CUE_SAW_START);
            cue=CB_CUE_AXLE;
        }else{
            /* 0x42900000 in ChargeAxe.updateOverheatEffect. */
            if(!sword||FIELD(Word,actor,SWORD_GAUGE)<72)continue;
            cue=CB_CUE_HEAT;
        }
        CbWeaponRequest p=cb_at(CB_SCENE_PROGRAM,cue,0,0,0);
        if(!weapon_basis(actor,&p,sword,0))continue;
        cb_mount_clock(actor,i,0,0,&p);
        live[i]=true;
        cb_weapon_request(actor,&p);
    }
    /* Only a paid Roundslash starts the shield ribbons. Merely drawing a
       charged shield or switching scrolls is not an activation. */
    bool round=sword&&sword_active(actor)&&sword_move==SWORD_ELEMENT_ROUND&&shield_paid&&expansion_red(actor);
    if(!round||frame<43.f)cb_shield_opened=false;
    else if(!cb_shield_opened&&frame<51.f){
        cb_shield_opened=true;
        cb_at_cog(actor,CB_CUE_SHIELD,40.f);
        cb_activation(actor,CB_CUE_SHIELD_FLASH);
    }
}
static void cb_weapon_layers(Word actor,bool drawn,bool same,bool enabled[],float frame){
    if(!same||!drawn){
        for(unsigned i=0;i<CBX_MOUNT_COUNT;i++)cb_mounted[i].actor=0;
        cb_shield_opened=false;
        if(!drawn)return;
    }
    unsigned slot=current_blade_slot(actor);
    bool live[CBX_MOUNT_COUNT]={0};
    for(unsigned j=0;j<SHIELD_PHIAL_EFFECTS;j++){
        if(!enabled[SHIELD_PHIAL+j])continue;
        unsigned band=j/6,kind=j%6;
        CbWeaponRequest p=cb_at(CB_SCENE_POWER,(CB_BAND_SHIELD+band)*8+kind,0,0,0);
        if(!weapon_basis(actor,&p,false,2))continue;
        /* Map the source roots to the stock equipment joints. Family 1
           follows the blade, family 2 is the discharge-side emitter. */
        static const float local[3][2]={{0,0},{0,-70},{-15,50}};
        for(unsigned k=0;k<3;k++){
            float delta=local[band][0]*p.axis[0][k]+local[band][1]*p.axis[2][k];
            if(band==1)p.scene.attach[k]+=delta;
            else p.scene.center[k]+=delta;
        }
        cb_mount_clock(actor,band,slot,frame,&p);
        live[band]=true;
        cb_weapon_request(actor,&p);
    }
    for(unsigned blade=0;blade<2;blade++){
        if(!enabled[blade?SWORD_CHARGE_SPARK:SHIELD_SPARK])continue;
        const struct ShieldFxWindow *windows=blade?sword_charge_spark_windows:shield_spark_windows;
        if(!(blade?SHIELD_WINDOW(actor,sword_charge_spark_windows):SHIELD_WINDOW(actor,shield_spark_windows)))continue;
        unsigned which=CBX_SPARK_EDGE+blade;
        CbWeaponRequest p=cb_at(CB_SCENE_SPARK,2+blade,0,0,0);
        if(!weapon_basis(actor,&p,blade,0))continue;
        const struct ShieldFxWindow *w=windows+slot;
        if(blade)for(unsigned k=0;k<3;k++)
            p.scene.center[k]+=(29.f+157.f*(frame-w->first)/(w->end-w->first))*p.axis[2][k];
        cb_mount_clock(actor,which,slot,frame,&p);
        live[which]=true;
        cb_weapon_request(actor,&p);
    }

    bool drain=airdash_bound(actor)&&(airdash_phase>=AIRDASH_SWING||
        (airdash_phase==AIRDASH_JUMP&&frame>=12.f));
    bool attack=SHIELD_WINDOW(actor,saw_ribbon_windows);
    if(attack||(enabled[SAW_POWER]&&!drain)){
        CbWeaponRequest p=cb_at(CB_SCENE_WHEEL,attack?510:100,0,0,0);
        if(cb_wheel_pose(actor,&p)){
            cb_mount_clock(actor,CBX_MOTOR,slot,frame,&p);
            live[CBX_MOTOR]=true;
            cb_weapon_request(actor,&p);
        }
    }
    cb_weapon_status(actor,live,frame);
    for(unsigned i=0;i<CBX_MOUNT_COUNT;i++)if(!live[i])cb_mounted[i].actor=0;

}
