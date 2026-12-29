/* EX-only provider. This file observes the equipped motion and actual
 * payments. It must never consume a phial or arm a gameplay transition.
 * 50-* numbers belong to it09, separate from the 150:* CBE provider. */
enum { ASC_BOOST,ASC_EMBLEM,ASC_POWER,ASC_SWING,ASC_SLASH,ASC_BEAM,ASC_MOUNTS };
struct AscSpot {
    CbWeaponRequest p;
    unsigned move;
    float frame;
};
struct AscDrop {
    CbWeaponRequest p;
    float life;
};
static struct AscState {
    Word actor,manager;
    unsigned area;
    struct AscSpot spot[ASC_MOUNTS];
    struct AscDrop drop[10];
    struct {
        CbWeaponRequest glow,strong;
        unsigned id,idle,option;
        float entry,frame;
        bool keep;
    } arm;
    unsigned mode,level,mask,stock;
    float frame;
    bool armed,grounded,paid;
    float tier_since,ray_age,ray_start[3],ray_step[3];
} asc;

static void asc_reset(void){asc.actor=0;}
static void asc_shift(CbWeaponRequest *p,float z){
    for(unsigned k=0;k<3;k++)p->scene.center[k]+=z*p->axis[2][k];
}

/* In this private request attach holds emitter stop, birth ground and
 * time of the latest beam band change. The normal EFX ABI is unchanged. */
/* Bits 17..20 belong only to the private EX request. Keep the selector,
   charge tier, 701 pair bit and seeds intact. The renderer uses stock for
   screen coverage, never for spawning an effect or consuming resources. */
static void asc_submit(Word actor,CbWeaponRequest *p){
    unsigned key=p->scene.variant,id=key&1023u;
    if(id==560||id==561||id==701)p->scene.variant=key|(asc.stock<<17);
    /* 468 alone. The moving swing's animation can pause while detached
       562 ages independently. Never carry this hint after the link. */
    if((id==561||id==562)&&asc.mode==EX_FULL_MOVE&&asc.frame>=29.f&&asc.frame<54.f)
        p->scene.variant|=CB_ASC_MOBILE;
    cb_weapon_request(actor,p);
    p->scene.variant=key;
}
static void asc_impulse(CbWeaponRequest p,float life,float stop){
    /* Detached wave and bracer retain the count of this swing even after
       a transition to slot 83, sheath, or the next reservation. */
    if(p.scene.variant==562||p.scene.variant==710)p.scene.variant|=asc.stock<<17;
    p.scene.seed=next_effect_seed();
    p.scene.attach[0]=stop;
    p.scene.attach[2]=0;
    for(unsigned j=0;j<sizeof asc.drop/sizeof *asc.drop;j++){
        if(asc.drop[j].life>0)continue;
        asc.drop[j]=(struct AscDrop){p,life};
        return;
    }
}
static void asc_flight(Word actor,float step,bool extras){
    /* The main discharge has priority over older cases. Detached emitters
       keep the launch pose, including after a roll or a weapon change. */
    for(unsigned pass=0;pass<2;pass++){
        for(unsigned j=0;j<sizeof asc.drop/sizeof *asc.drop;j++){
            struct AscDrop *e=asc.drop+j;
            unsigned id=e->p.scene.variant&1023u;
            if(e->life<=0 || (id>=700)!=extras || (id!=562u)!=pass)continue;
            if(e->p.scene.age>=e->life){e->life=0;continue;}
            asc_submit(actor,&e->p);
            e->p.scene.age+=step;
        }
    }
}
static bool asc_socket(Word actor,CbWeaponRequest *p,unsigned id){
    bool sword=id==500 || id==505 || id==507;
    /* Native GU handle, emblem and moving head. The per-weapon palette
       remap is checked in shield_effect_joint. Avoid the spinning saw UV
       pose for the EX VFX_Attack mount. */
    if(!weapon_basis(actor,p,sword,id==540?2:id==506?3:0))return false;
    if(id==540)asc_shift(p,-50.f);
    p->scene.attach[1]=FIELD(float,actor,FLOOR_Y);
    return true;
}
static void asc_clip(Word actor,unsigned index,unsigned id,unsigned move,float frame,
                     float start,float stop,float tail){
    struct AscSpot *s=asc.spot+index;
    if(!move || frame<start || frame>=stop+tail){s->move=0;return;}
    bool fresh=s->move!=move || frame+.01f<s->frame;
    if(fresh){
        if(frame>=stop)return;
        s->p=cb_at(CB_SCENE_ASCEND,id,0,next_effect_seed(),frame-start);
    }
    if(frame<stop && !asc_socket(actor,&s->p,id)){s->move=0;return;}
    s->move=move;s->frame=frame;
    s->p.scene.age=frame-start;
    s->p.scene.attach[0]=stop-start;s->p.scene.attach[2]=0;
    asc_submit(actor,&s->p);
}
static void asc_case(Word actor){
    CbWeaponRequest p=cb_at(CB_SCENE_ASCEND,506,0,0,0);
    if(asc_socket(actor,&p,506))asc_impulse(p,85.f,85.f);
}

/* 505 #11 is a six-frame downward test when the level reaches five.
 * Use the GU terrain query only for a segment actually crossing terrain.
 * Its linked 504 is not a permanent glow under the hunter. */
static void asc_contact(Word actor,const CbWeaponRequest *p,float age,float step){
    if(age<0.f || age>=4000.f)return;
    unsigned period=(unsigned)age/30u;
    float t=age-period*30.f;
    if(!asc.armed || t+.01f<asc.ray_age){
        asc.armed=true;asc.grounded=false;
        for(unsigned j=0;j<3;j++){
            asc.ray_start[j]=p->scene.center[j]+30.f*p->axis[2][j];
            asc.ray_step[j]=100.f*p->axis[2][j];
        }
    }
    asc.ray_age=t;
    if(asc.grounded || t>=6.f || step<=0.f || asc.ray_step[1]>=0.f)return;
    float low=t+step<6.f?t+step:6.f;
    float a=0,b=0,v=1;
    for(unsigned j=0;j<6;j++,v*=.8f){
        float f=t-j,h=low-j;
        a+=v*(f<0?0:f>1?1:f);b+=v*(h<0?0:h>1?1:h);
    }
    _Alignas(16) float lower[4]={0},upper[4]={0};
    for(unsigned j=0;j<3;j++){
        lower[j]=asc.ray_start[j]+b*asc.ray_step[j];
        upper[j]=asc.ray_start[j]+a*asc.ray_step[j];
    }
    lower[1]-=10.f;upper[1]+=10.f;
    typedef float (__attribute__((pcs("aapcs-vfp"))) *Height)(Word,const float *,const float *,
            Word,uint8_t *,Word,Word,void *);
    Height floor_at=(Height)(uintptr_t)(base+0x49b4c);
    uint8_t found=0;
    float y=floor_at(actor,lower,upper,asc.area,&found,0,0,0);
    if(!found||!(y>=lower[1] && y<=upper[1]))return;
    float h=(y-lower[1])/(upper[1]-lower[1]);
    float pos[3]={lower[0]+h*(upper[0]-lower[0]),y,lower[2]+h*(upper[2]-lower[2])};
    CbWeaponRequest spark=cb_at(CB_SCENE_ASCEND,504|(5u<<10),pos,0,0);
    asc_impulse(spark,20.f,1.f);
    asc.grounded=true;
}

static void asc_beam(Word actor,unsigned move,float f,float step){
    bool charging=move==641 || move==642;
    bool on=expansion_red(actor)&&ex.spent<=5&&
        ((charging && ex.charged>=26.f)||(move==643 && f<70.f));
    struct AscSpot *s=asc.spot+ASC_BEAM;
    if(!on){s->move=0;asc.armed=false;return;}
    unsigned group=charging?641:643;
    float elapsed=charging?ex.charged-26.f:f;
    bool fresh=s->move!=group || elapsed+.01f<s->frame;
    if(fresh){
        s->p=cb_at(CB_SCENE_ASCEND,505,0,next_effect_seed(),elapsed);
        asc.level=0;asc.armed=false;
    }
    if(!asc_socket(actor,&s->p,505)){s->move=0;return;}
    if(fresh && charging && expansion_count(actor)>0 && !ex.spent)asc_case(actor);
    /* The 642 ten-frame animation restarts. The reservation clock does
       not. Emit once for each new whole phial, not for every held tick. */
    if(charging && ex.spent>asc.level)asc_case(actor);
    unsigned band=ex.spent==5?4:ex.spent>=3?2:1;
    if(fresh || band!=asc.mask)asc.tier_since=elapsed;
    s->p.scene.attach[2]=asc.tier_since;
    asc.level=ex.spent;asc.mask=band;
    s->move=group;s->frame=elapsed;
    s->p.scene.variant=505u|(asc.level<<10);
    s->p.scene.attach[0]=charging?300.f:70.f;
    s->p.scene.age=elapsed;
    asc_submit(actor,&s->p);
    if(band==4)asc_contact(actor,&s->p,elapsed-s->p.scene.attach[2],step);
}

/* data/wp09.lua tracks use motion-local frames. Continue an existing
 * PL_GAUNTLET_BOOST_REINFORCE across a short link, including its switches.
 * The GU hunter lacks parts_02_HJ_VFX. Use its real left wrist, not the
 * model for the shield or a fixed offset in front of the camera. */
struct AscArmClip { unsigned id; float start,stop,pulse,again,scale; };
static const struct AscArmClip asc_arm_clip[]={
    {40,25,130,25,-1,100},{41,30,160,45,120,100},{44,0,130,-1,-1,0},
    {49,0,23,0,-1,120},{50,9,152,67,-1,120},{51,0,80,-1,-1,0},
    {60,34,219,34,-1,100},{70,24,109,-1,-1,0},{71,0,10,-1,-1,0},
    {72,0,70,0,-1,100},{73,0,50,0,-1,100}
};
static unsigned asc_arm_id(Word actor,unsigned mode,float *frame){
    if(mode==600)return 60;
    if(mode==EX_GP)return 41;
    if(mode==659)return 44;
    if(mode==657||mode==658)return 50;
    if(mode==EX_FULL_MOVE)return 51;
    if(mode>=641&&mode<=644)return 70+(mode-641);
    if(mode)return 0;
    if(morph_active(actor)&&morph_load_guard&&
       (morph_slot==MORPH_BOOST_AXE||morph_slot==MORPH_SWORD_MAIN_SLOT))return 40;
    if(release_active(actor)&&release_stage==RELEASE_SAED&&saed_reload.added&&*frame>=64.f){
        /* EX49 is spliced into the GU SAED after an actual refill. */
        *frame-=64.f;
        return 49;
    }
    return 0;
}
static void asc_wrist(CbWeaponRequest *p,Word mat){
    for(unsigned k=0;k<3;k++){
        p->scene.center[k]=FIELD(float,mat,48+k*4);
        for(unsigned j=0;j<3;j++)p->axis[j][k]=FIELD(float,mat,j*16+k*4);
    }
}
static void asc_arm_start(CbWeaponRequest *p,unsigned key){
    if(!p->scene.seed)*p=cb_at(CB_SCENE_ASCEND,key,0,next_effect_seed(),0);
    p->scene.variant=key;
    p->scene.attach[0]=3900.f;
}
static void asc_arm_tick(CbWeaponRequest *p,float dt){
    p->scene.age+=dt;
    if(p->scene.age>=3800.f)p->scene.age-=3000.f;
}
static void asc_arm_send(Word actor,Word mat,CbWeaponRequest *glow,CbWeaponRequest *strong,float dt){
    if(mat&&(glow||strong)){
        CbWeaponRequest p=strong?*strong:*glow;
        asc_wrist(&p,mat);
        if(glow&&strong){
            /* Identical pose, blend and depth. Keep two independent
               clocks and retain all 32 bits of the original seed. */
            p.scene.variant|=CB_ASC_PAIRED;
            p.scene.attach[0]=(float)(glow->scene.seed&65535u);
            p.scene.attach[1]=(float)(glow->scene.seed>>16);
            p.scene.attach[2]=glow->scene.age;
        }
        asc_submit(actor,&p);
    }
    if(glow)asc_arm_tick(glow,dt);
    if(strong)asc_arm_tick(strong,dt);
}
static void asc_bracer(Word actor,unsigned mode,float f,float dt,bool drawn){
    bool boosted=boost_routes_active(actor);
    float entry=recovery.actor==actor?recovery.entry_left:0;
    bool ignite=entry>asc.arm.entry && entry>0;
    asc.arm.entry=entry;
    Word mat=drawn&&(boosted||asc.arm.glow.scene.seed)?pin_joint_matrix(actor,8):0;
    if(!boosted||ignite){
        /* bracer.reignite kills the previous boost without playing the
           end emitter and deliberately skips this one frame. */
        if(!boosted&&mat&&asc.arm.glow.scene.seed){
            CbWeaponRequest p=cb_at(CB_SCENE_ASCEND,700|(1u<<10),0,0,0);
            asc_wrist(&p,mat);
            asc_impulse(p,105.f,105.f);
        }
        asc.arm.glow.scene.seed=0;
    }else asc_arm_start(&asc.arm.glow,700);
    CbWeaponRequest *glow=asc.arm.glow.scene.seed?&asc.arm.glow:0;
    unsigned id=drawn?asc_arm_id(actor,mode,&f):0;
    float prev=id==asc.arm.id&&f>=asc.arm.frame-10.f?asc.arm.frame:f>9.f?f-10.f:-1.f;
    asc.arm.id=id;asc.arm.frame=f<prev?prev:f;
    bool inside=false,guard=drawn&&boosted&&ordinary_guard_bound(actor)&&ordinary_guard.phase!=GUARD_RELEASE;
    if(boosted&&id)for(unsigned i=0;i<sizeof asc_arm_clip/sizeof *asc_arm_clip;i++){
        const struct AscArmClip *q=asc_arm_clip+i;
        if(id!=q->id)continue;
        inside=f>=q->start && f<=q->stop;
        if((prev<q->pulse && q->pulse<=f)||(prev<q->again && q->again<=f)){
            /* bracer_fx overrides the generic Slg_Base with WEAPON/root.
               Detached once. EX49 and EX50 request a scale of 1.2. */
            CbWeaponRequest p=cb_at(CB_SCENE_ASCEND,710,0,0,0);
            if(weapon_basis(actor,&p,true,0)){
                /* EX41's second F120 pulse differs from its F45 pulse:
                   data/wp09.lua specifies -45 degrees about local Y. */
                if(id==41&&prev<120.f&&f>=120.f){
                    for(unsigned k=0;k<3;k++){
                        float x=p.axis[0][k],z=p.axis[2][k];
                        p.axis[0][k]=(x+z)*.70710678f;
                        p.axis[2][k]=(z-x)*.70710678f;
                    }
                }
                p.scene.scale=q->scale;
                p.scene.attach[1]=FIELD(float,actor,FLOOR_Y);
                asc_impulse(p,65.f,65.f);
            }
        }
        break;
    }
    if(inside||guard){
        asc.arm.idle=0;asc.arm.keep=inside;
        if(id==44&&inside)asc.arm.option|=1;
        if(guard)asc.arm.option|=2;
    }else if(!drawn||!boosted||!asc.arm.keep||++asc.arm.idle>2){
        asc.arm.option=0;asc.arm.strong.scene.seed=0;asc.arm.keep=false;
        asc_arm_send(actor,mat,glow,0,dt);
        return;
    }
    asc_arm_start(&asc.arm.strong,701u|(asc.arm.option<<10));
    asc_arm_send(actor,mat,glow,&asc.arm.strong,dt);
}

static void asc_update(Word actor){
    if(!actor||!wire_manager){asc_reset();return;}
    unsigned area=FIELD(uint8_t,actor,ROLL_AREA);
    if(asc.actor!=actor||asc.manager!=wire_manager||asc.area!=area){
        asc=(struct AscState){.actor=actor,.manager=wire_manager,.area=area};
    }
    bool drawn=FIELD(uint8_t,actor,DRAWN)&1;
    unsigned m=drawn&&expansion_bound(actor)?ex.mot:0;
    bool leap=drawn&&load_phase==BOOST_LEAP&&load_bound(actor);
    unsigned mode=leap?600:m;
    bool full=full_motion(m),moving=m==EX_FULL_MOVE;
    float f=FIELD(float,actor,MAIN_FRAME),dt=cb_passive_step(actor);
    if(mode!=asc.mode || f+.01f<asc.frame){asc.paid=false;asc.stock=0;}
    if(full){
        if(!ex.fired)asc.stock=expansion_count(actor);
        else if(ex.ring&&saed_phials.owner==actor&&saed_phials.full)
            asc.stock=saed_phials.count;
        else if(!ex.ring)asc.stock=0;
    }else asc.stock=(m>=641&&m<=644)?ex.spent:0;
    if(asc.stock>10)asc.stock=0;
    /* EPVR_it09_dischargeshell category 2, element 756348031, tag
       1456767161. An empty or canceled release cannot create this shell. */
    if(full&&ex.fired&&ex.ring&&!asc.paid){
        asc.paid=true;
        float at[3]={ex.impact[0],ex.impact[1]-54.f,ex.impact[2]};
        at[1]=phial_floor(actor,at[0],at[1],at[2]);
        CbWeaponRequest p=cb_at(CB_SCENE_ASCEND,562,at,0,0);
        uint16_t face=FIELD(uint16_t,actor,HEADING);
        p.axis[2][0]=hopper_sine(face);p.axis[2][2]=hopper_sine(face+16384u);
        p.axis[0][0]=p.axis[2][2];p.axis[0][2]=-p.axis[2][0];
        asc_impulse(p,140.f,140.f);
    }
    asc.mode=mode;asc.frame=f;
    asc_beam(actor,m,f,dt);
    asc_flight(actor,dt,false);
    /* Each EX51 CLIP has its own clock. Do not use full_visual_frame,
       which intentionally seeks the legacy equipment animation. */
    asc_clip(actor,ASC_SWING,561,full?m:0,f,moving?20:90,moving?61:131,0);
    asc_clip(actor,ASC_POWER,560,full?m:0,f,moving?4:65,moving?70:131,0);
    asc_clip(actor,ASC_BOOST,500,leap?mode:0,f,34,111,0);
    asc_clip(actor,ASC_SLASH,507,m==643||m==644?m:0,f,0,m==643?39:31,0);
    float emblem=leap?106:m==641?50:moving?0:40;
    asc_clip(actor,ASC_EMBLEM,540,leap||full||m==641?mode:0,f,emblem,emblem+(full?5:6),40);
    asc_bracer(actor,mode,f,dt,drawn);
    asc_flight(actor,dt,true);
}
