/* Quest camera, MHGU 1.4.0. Work on the local hunter's final view after
 * targeting and wall correction, before the engine publishes the matrices.
 * Return only our own contributions before the next native integration. */
#ifdef CB_EXPANSION_MOUNTS
static Call cb_next_camera_update, cb_next_camera_finish;
static struct {
    Word actor, view;
    unsigned area, slot;
    float frame;
    bool pulling;
    float before[4], after[4], aim_before[3], aim_after[3];
    float up_before[3], up_after[3];
    bool shifted, rolled;
} cb_lens;

static Word cb_camera_begin(Word view,Word b,Word c,Word d)
{
    if (view && cb_lens.view==view) {
        for (unsigned i=0;i<4;i++)
            if (FIELD(float,view,0x3c+4*i)==cb_lens.after[i])
                FIELD(float,view,0x3c+4*i)=cb_lens.before[i];
        if (cb_lens.shifted) for (unsigned i=0;i<3;i++)
            if (FIELD(float,view,0x60+4*i)==cb_lens.aim_after[i])
                FIELD(float,view,0x60+4*i)=cb_lens.aim_before[i];
        if (cb_lens.rolled) for (unsigned i=0;i<3;i++)
            if (FIELD(float,view,0x50+4*i)==cb_lens.up_after[i])
                FIELD(float,view,0x50+4*i)=cb_lens.up_before[i];
        cb_lens.rolled=false;
        cb_lens.shifted=false;
        cb_lens.view=0;
    }
    return cb_next_camera_update(view,b,c,d);
}

static bool cb_clear_view(Word actor,const float *from,const float *to)
{
    typedef unsigned (*Ray)(Word,const float*,const float*,unsigned,float*,float*,unsigned,unsigned);
    _Alignas(16) float hit[4]={0},normal[4]={0};
    if (((Ray)(uintptr_t)(base+0x49d00))(actor,from,to,cb_lens.area,hit,normal,0,16)!=1)
        return true;
    float x=hit[0]-to[0], y=hit[1]-to[1], z=hit[2]-to[2];
    return x*x+y*y+z*z<=36.f;
}

/* Ascendance 2ad91002 Wp09 PlayerCamera GUIDs, resolved in
   wp09cameraattachparam. Offsets in metres, vertical FOV in degrees.
   Key zero is the native view, so exit returns to the current player camera. */
struct CbView { float side, height, boom, fov, mix; };
static const struct CbView cb_views[]={
    {0,0,0,0,0}, {-.5f,1.4f,7,35,1}, {-.5f,1.2f,4,35,1},
    {-.5f,1,4.5f,40,1}, {-.5f,1.2f,6,35,1}, {-.2f,1.8f,8,48,1},
    /* 6..10: main 519/520. 11: EX60. 12..14: EX70/71/72. */
    {-.2f,1.18f,4.5f,31,1},{-.2f,1.2f,5.5f,42,1},{-.2f,1.3f,7,42,1},
    {-.2f,1.3f,8.8f,42,1},{-.2f,1.38f,5.4f,40,1},{0,1.4f,5.5f,42,1},
    {.3f,1.2f,5,45,1},{.3f,1.2f,4,45,1},{0,1.4f,6,45,1},
    /* 15..17: sword thrust / common windup, AED and follow-up. */
    {0,1.35f,4.4f,40,1},{-.2f,1.4f,5,40,1},{-.25f,1.35f,5.1f,40,1}
};
static struct {
    struct CbView start, value;
    unsigned key;
    float elapsed, duration;
    bool tail_exit;
} cb_track;

static void cb_blend_view(unsigned key,float step,bool cut)
{
    if (key!=cb_track.key || (cut && !key && cb_track.duration>12.f)) {
        cb_track.start=cb_track.value;
        unsigned old=cb_track.key;
        cb_track.key=key;
        cb_track.elapsed=0.f;
        cb_track.tail_exit=old==5 && key==10;
        static const float frames[]={0,60,150,24,18,60,36,27,24,18,22.2f,30,42,72,30,30,24,30};
        cb_track.duration=cut ? 12.f : old==5 && (key==10 || !key) ? 180.f : key ? frames[key] :
            old==10 ? 48.f : old==11 ? 60.f : old==14 ? 120.f : 42.f;
    }
    cb_track.elapsed+=step;
    float t=cb_track.elapsed/cb_track.duration;
    if (t>=1.f) { cb_track.value=cb_views[key]; return; }
    float u=1.f-t;
    float w;
    switch (key) {
    case 3: case 12: w=.5f-.5f*hopper_sine((uint16_t)(16384.f+32768.f*t)); break;
    case 5: w=1.f-u*u*u*u; break;
    case 8: case 9: case 13: w=t; break;
    case 10: w=cb_track.tail_exit ? (t<.5f ? 2.f*t*t : 1.f-2.f*u*u) : t*t*t*t; break;
    case 11: w=hopper_sine((uint16_t)(16384.f*t)); break;
    case 14: case 16: w=1.f-u*u; break;
    default: w=t<.5f ? 2.f*t*t : 1.f-2.f*u*u;
    }
#define CB_BLEND(member) cb_track.value.member=cb_track.start.member+w*(cb_views[key].member-cb_track.start.member)
    CB_BLEND(side); CB_BLEND(height); CB_BLEND(boom); CB_BLEND(fov); CB_BLEND(mix);
#undef CB_BLEND
}

/* wp09_csk position envelopes. Angle and speeds in degrees, time in
   seconds, amplitude converted from metres to GU units. */
enum CbPulse { P_SLAM,P_WIND,P_ROUND,P_DOUBLE1,P_DOUBLE2,P_SLIDE,P_PRESSURE,
               P_AXE,P_LIGHT,P_ED2,P_AED,P_FOLLOW,P_SAW };
static const struct CbEnvelope {
    float angle, noise, start, peak, finish, power, tail, attack, decay;
} cb_pulses[]={
    {180,30,6500,4000,2000,15,12,.30f,1},
    {60,40,8000,6000,5000,6,4,.11f,.40f},
    {90,30,7000,4000,500,7,2,.11f,.25f},
    {330,30,7000,5000,1500,6.5f,3,.07f,.20f},
    {160,20,6000,5000,5000,3,2,.05f,.40f},
    {90,30,6000,3000,1000,7.5f,2.5f,.13f,.40f},
    {0,0,4000,3000,500,8,3,.20f,.70f},
    {180,30,6000,3500,500,7.5f,3,.13f,.50f},
    {0,50,5000,3000,1000,4,2,.18f,.70f},
    {90,40,8000,6000,1500,10,2.5f,.12f,.40f},
    {200,40,7000,4000,1500,10,4,.17f,.70f},
    {100,40,7000,5000,1000,8,4,.14f,.50f},
    {150,40,6000,4000,700,8,3,.13f,.50f}
};
/* Only active rotation rows from wp09_csk. X is pitch, Z is roll.
   Duration is independent of the position envelope. */
static const struct CbEnvelope cb_rotation[P_SAW+1]={
    [P_SLAM]={0,0,3000,1000,500,2,.2f,.5f,1},
    [P_ROUND]={0,0,8000,5000,500,.1f,.06f,.11f,.25f},
    [P_PRESSURE]={0,0,4000,2000,500,.3f,.2f,.2f,.5f},
    [P_AXE]={0,0,6000,3000,500,.15f,.08f,.13f,.5f},
    [P_SAW]={0,0,6000,1000,500,.4f,.15f,.13f,.5f},
    [P_AED]={0,0,5000,1500,500,.3f,.18f,.15f,.7f}
};
static struct {
    const struct CbEnvelope *env;
    float t,side,up,angle,noise,roll,pitch;
    unsigned half_cycle;
} cb_pulse;

/* Keep the camera's random stream separate from combat and drops. */
static unsigned cb_camera_rng=0x9e3779b9u;
static float cb_camera_random(void)
{
    unsigned x=cb_camera_rng;
    x^=x<<13; x^=x>>17; x^=x<<5;
    cb_camera_rng=x;
    return (float)(x>>8)*(1.f/8388608.f)-1.f;
}
static float cb_wave(const struct CbEnvelope *e,float t,float *phase)
{
    if (t>=e->attack+e->decay) return 0.f;
    float a=t<e->attack ? t : e->attack, b=t-a;
    *phase=a*(e->start+.5f*(e->peak-e->start)*a/e->attack)
          +b*(e->peak+.5f*(e->finish-e->peak)*b/e->decay);
    float amp=b>0 ? e->tail*(1.f-b/e->decay) : e->power+(e->tail-e->power)*a/e->attack;
    return amp*hopper_sine((uint16_t)(unsigned)(*phase*(65536.f/360.f)));
}
static void cb_sample_pulse(float dt)
{
    const struct CbEnvelope *e=cb_pulse.env;
    if (!e) return;
    unsigned id=(unsigned)(e-cb_pulses);
    const struct CbEnvelope *rot=&cb_rotation[id];
    float t=cb_pulse.t, phase=0.f;
    if (t>=e->attack+e->decay && t>=rot->attack+rot->decay) {
        cb_pulse=(__typeof__(cb_pulse)){0};
        return;
    }
    float wave=cb_wave(e,t,&phase);
    unsigned half=(unsigned)(phase/180.f);
    if (half!=cb_pulse.half_cycle) {
        cb_pulse.half_cycle=half;
        if (id==P_LIGHT) cb_pulse.angle+=cb_pulse.noise;
        cb_pulse.noise=e->noise*cb_camera_random();
    }
    uint16_t dir=(uint16_t)(int)((cb_pulse.angle+cb_pulse.noise)*(65536.f/360.f));
    cb_pulse.side=wave*hopper_sine(dir);
    cb_pulse.up=wave*hopper_sine(dir+16384u);
    float rad=cb_wave(rot,t,&phase)*.0174532925f;
    bool pitch=id==P_ROUND || id==P_AXE;
    cb_pulse.pitch=pitch ? rad : 0.f;
    cb_pulse.roll=pitch ? 0.f : rad;
    cb_pulse.t+=dt/60.f;
}

/* atan(y/flat) in degrees, with the argument reduced to [0,1]. */
static float cb_pitch_degrees(float y,float flat)
{
    float h=y<0.f ? -y : y;
    float x=h>flat ? flat/h : h/flat;
    float q=x*x;
    float a=x*(.999866f+q*(-.3302995f+q*(.180141f+q*(-.085133f+q*.0208351f))))*57.29578f;
    if (h>flat) a=90.f-a;
    return y<0.f ? -a : a;
}
static float cb_pitch_weight(float v)
{
    return v<0.f ? 0.f : v>1.f ? 1.f : v;
}

static Word cb_camera_finish(Word view,Word b,Word c,Word d)
{
    Word result=cb_next_camera_finish(view,b,c,d);
    Word actor=cb_lens.actor;
    if (!view || !actor || (!cb_lens.pulling && !cb_pulse.env) || cb_lens.view ||
        FIELD(Word,view,0x85c)!=actor || FIELD(uint8_t,actor,ROLL_AREA)!=cb_lens.area ||
        !combat_active(actor)) return result;
    float fov=FIELD(float,view,0x3c);
    if (!(fov>=20.f && fov<=105.f)) return result;
    _Alignas(16) float eye[4]={0}, next[4]={0}, aim[4]={0};
    float dist=0.f;
    for (unsigned i=0;i<3;++i) {
        eye[i]=FIELD(float,view,0x40+4*i);
        aim[i]=FIELD(float,view,0x60+4*i);
        float v=eye[i]-aim[i];
        dist+=v*v;
    }
    if (!(dist>6400.f && dist<25000000.f)) return result;
    float length;
    __asm__ volatile ("vsqrt.f32 %0, %1" : "=t"(length) : "t"(dist));
    struct CbView v=cb_track.value;
    float shift[3]={0}, offset, lens, pitch_delta[3], lift_limit;
    {
        float x=eye[0]-aim[0], z=eye[2]-aim[2], flat=x*x+z*z;
        if (!(flat>1.f)) return result;
        __asm__ volatile ("vsqrt.f32 %0, %1" : "=t"(flat) : "t"(flat));
        float pitch=cb_pitch_degrees(aim[1]-eye[1],flat);
        float up=cb_pitch_weight((pitch-10.f)/50.f)*v.mix;
        float down=cb_pitch_weight((-pitch-30.f)/45.f)*v.mix;
        float side=(100.f*v.side+cb_pulse.side)/flat;
        float vertical=cb_pulse.pitch*flat;
        float along=cb_pulse.pitch*(eye[1]-aim[1])/flat;
        pitch_delta[0]=x*along; pitch_delta[1]=-vertical; pitch_delta[2]=z*along;
        shift[0]=side*z; shift[2]=-side*x;
        float height=aim[1]-FIELD(float,actor,0x44);
        if (height>-50.f && height<300.f) shift[1]=100.f*v.height-v.mix*height;
        /* Default pitch settings: raise the pivot and offset along camera up. */
        float lift=30.f*up+60.f*down;
        float slope=(aim[1]-eye[1])/(length*flat);
        shift[0]+=x*slope*lift; shift[2]+=z*slope*lift;
        shift[1]+=cb_pulse.up+30.f*up+lift*flat/length;
        /* GU shortens the native boom automatically at steep positive
           pitch. Blend toward the authored distance only once. Rays
           still veto any extension through geometry. */
        float native_mix=cb_pitch_weight((pitch-10.f)/12.f);
        lift_limit=up;
        /* GU normally retracts its camera at ground contact. Keep the
           hunter in frame when the source profile would cross the floor. */
        shift[1]-=45.f*up;
        offset=100.f*v.boom-(490.f+(length-490.f)*native_mix)*v.mix-280.f*up+100.f*down;
        lens=v.fov-50.f*v.mix+9.f*(up+down);
    }
    if (fov+lens<15.f) lens=15.f-fov;
    float zoom=offset/length;
    /* Preserve at least 1.6 m of clearance on the closest upward profile. */
    if (length>160.f && length+offset<160.f) zoom=160.f/length-1.f;
    if (length<=160.f && zoom<0.f) zoom=0.f;
    for (unsigned i=0;i<3;i++) next[i]=eye[i]+shift[i]+zoom*(eye[i]-aim[i]);
    if (lift_limit>0.f) {
        float floor_y=FIELD(float,actor,FLOOR_Y);
        float limit=floor_y+24.f;
        if (limit>eye[1]) limit=eye[1];
        float dy=aim[1]+shift[1]-limit;
        float radius=length*(1.f+zoom);
        float minimum=length+(300.f-length)*lift_limit;
        if (radius<minimum && length<300.f) radius=minimum;
        if (next[1]<limit || radius>length*(1.f+zoom)) {
            float dx=eye[0]-aim[0], dz=eye[2]-aim[2];
            float horiz=dx*dx+dz*dz;
            float want=(radius*radius-dy*dy)/horiz;
            if (want>0.f && want<400.f) {
                float scale;
                __asm__ volatile ("vsqrt.f32 %0, %1" : "=t"(scale) : "t"(want));
                next[0]=aim[0]+shift[0]+dx*scale;
                next[1]=limit;
                next[2]=aim[2]+shift[2]+dz*scale;
            }
        }
    }
    bool clear=(cb_clear_view(actor,eye,next) && cb_clear_view(actor,aim,next));
    cb_lens.shifted=clear;
    if (cb_lens.shifted) for (unsigned i=0;i<3;i++) {
        cb_lens.aim_before[i]=aim[i];
        cb_lens.aim_after[i]=aim[i]+shift[i]+pitch_delta[i];
        FIELD(float,view,0x60+4*i)=cb_lens.aim_after[i];
    }
    /* Rotate the native up vector about the actual line of sight.
       Restore only our own writes on the next camera integration. */
    float r=cb_pulse.roll;
    if (r!=0.f) {
        float axis[3], *u=cb_lens.up_before;
        for (unsigned i=0;i<3;i++) {
            axis[i]=(aim[i]-eye[i])/length;
            u[i]=FIELD(float,view,0x50+4*i);
        }
        float dot=u[0]*axis[0]+u[1]*axis[1]+u[2]*axis[2];
        float sn=r*(1.f-r*r/6.f), one_minus_cos=.5f*r*r;
        for (unsigned i=0;i<3;i++) {
            unsigned j=(i+1)%3,k=(i+2)%3;
            float cross=axis[j]*u[k]-axis[k]*u[j];
            cb_lens.up_after[i]=u[i]+sn*cross+one_minus_cos*(dot*axis[i]-u[i]);
            FIELD(float,view,0x50+4*i)=cb_lens.up_after[i];
        }
        cb_lens.rolled=true;
    }
    cb_lens.view=view;
    for (unsigned i=0;i<4;++i) {
        cb_lens.before[i]=FIELD(float,view,0x3c+4*i);
        cb_lens.after[i]=i ? (clear ? next[i-1] : eye[i-1]) : fov+lens;
        FIELD(float,view,0x3c+4*i)=cb_lens.after[i];
    }
    return result;
}

/* Each pulse belongs to a motion, including when a chain enters mid-clip.
   Never replay earlier events on a late join or on a frozen hit frame. */
static void cb_update_lens(Word actor)
{
    unsigned area=actor ? FIELD(uint8_t,actor,ROLL_AREA) : 0;
    if (!actor || cb_lens.actor!=actor || cb_lens.area!=area) {
        cb_lens.actor=actor;
        cb_lens.area=area;
        cb_pulse=(__typeof__(cb_pulse)){0};
        cb_lens.slot=0;
        cb_lens.pulling=false;
        cb_track=(__typeof__(cb_track)){0};
    }
    if (!actor) return;
    float f=FIELD(float,actor,MAIN_FRAME);
    bool cut=!(FIELD(uint8_t,actor,DRAWN)&1) || FIELD(uint16_t,actor,ACTION_GROUP)==64;
    unsigned key=0, id=0;
    enum CbPulse pulse=P_SLAM;
    float first=-1.f, second=-1.f;
    if (!cut && expansion_bound(actor)) {
        id=1000+ex.mot;
        switch (ex.mot) {
        case 657: case 658: {
            key=f<25.f ? 1 : f<54.f ? 2 : f<102.f ? 3 : f<113.f ? 4 : 5;
            first=108.f;
            break;
        }
        case EX_FULL_MOVE: {
            key=f<13.f ? 3 : f<33.f ? 2 : f<44.f ? 4 : 5;
            first=33.f;
            break;
        }
        case 641: key=f<34.f ? 0 : f<63.f ? 12 : 13; break;
        case 642: case 645: key=13; break;
        case 643: key=f<9.f ? 13 : 14; break;
        case 640: key=6; pulse=P_WIND; first=44.f; break;
        case 631: key=17; pulse=P_FOLLOW; first=61.f; break;
        case EX_GP: pulse=P_AED; first=119.f; break;
        case 409: pulse=P_AED; if (ex.guard_counter) first=165.f; break;
        case 646: pulse=P_ED2; first=85.f; break;
        default: {
            unsigned kind=ex_move_kind(ex.mot);
            if (kind) {
                static const float at[]={0,75,67,48,49};
                first=at[kind];
                pulse=kind==1 ? P_SAW : kind==2 ? P_AXE : P_LIGHT;
            }
            break;
        }
        }
    } else if (!cut && release_actor==actor && release_active(actor)) {
        id=2000+release_stage;
        switch (release_stage) {
        /* Main 468, 613, 616 and 516 share the 1fac viewpoint. */
        case RELEASE_AXE_CUE: case RELEASE_ED2_CUE:
        case RELEASE_SWORD_CUE: case RELEASE_WINDUP: key=15; break;
        case RELEASE_AED: pulse=P_AED; key=f<28.f ? 15 : 16; first=65.f; break;
        case RELEASE_SAED:
            key=f<40.f ? 6 : f<57.f ? 7 : f<77.f ? 8 : f<90.f ? 9 : 10;
            /* This port embeds EX49 in the parent swing. */
            if (saed_reload.added && f>=64.f && f<84.f && boost_routes_active(actor)) key=1;
            first=37.f; second=110.f; pulse=f<110.f ? P_WIND : P_SLAM;
            break;
        case RELEASE_SAED_END:
            /* wp09_axe.lua continues EX50/51 into main 520. The outgoing
               key 5 has higher blend priority than the incoming tail. */
            key=10;
            break;
        default: break;
        }
    } else if (!cut && load_bound(actor) && load_phase==BOOST_LEAP) {
        id=3060; key=f>=31.f ? 11 : 0;
    } else if (!cut && morph_active(actor) && morph_load_guard) {
        id=3040; pulse=P_FOLLOW; first=84.f; second=122.f;
    } else if (!cut && sword_active(actor)) {
        id=6000+sword_move;
        switch (sword_move) {
        case SWORD_ROUND: pulse=P_ROUND; first=33.f; break;
        case SWORD_DOUBLE: pulse=f<33.f ? P_DOUBLE1 : P_DOUBLE2; first=17.f; second=33.f; break;
        case SWORD_PRESSURE: pulse=P_PRESSURE; first=62.f; break;
        case SWORD_SLIDE_FORWARD: case SWORD_SLIDE_BACK:
        case SWORD_SLIDE_LEFT: case SWORD_SLIDE_RIGHT: {
            static const float at[]={53,51,55,56};
            pulse=P_SLIDE; first=at[sword_move-SWORD_SLIDE_FORWARD]; break;
        }
        default: break;
        }
    } else if (!cut && axe_active(actor)) {
        pulse=P_AXE;
        id=4000+axe_move;
        switch (axe_move) {
        case AXE_SMASH: first=73.f; break;
        case AXE_RUSH: first=76.f; break;
        case AXE_UP: pulse=P_LIGHT; first=54.f; break;
        case AXE_DOWN: first=39.f; break;
        case AXE_ELEMENT_TWO: pulse=P_ED2; first=85.f; break;
        default: break;
        }
    } else if (!cut && air_follow_bound(actor)) {
        id=5000+air_index*10+air_phase;
        if (air_phase==AIR_LAND) {
            if (air_index==AIR_SAED) { key=10; first=110.f; }
            if (air_index==AIR_AED) { key=16; first=65.f; pulse=P_AED; }
            if (air_index==AIR_AXE) { first=7.f; pulse=P_AXE; }
        } else if (air_phase==AIR_RECOVER && air_index==AIR_SAED) key=10;
    }
    float prev=(id==cb_lens.slot && f+.1f>=cb_lens.frame) ? cb_lens.frame : f-cb_passive_step(actor);
    if ((first>=0.f && prev<first && f>=first) || (second>=0.f && prev<second && f>=second)) {
        cb_pulse=(__typeof__(cb_pulse)){.env=&cb_pulses[pulse]};
        cb_pulse.t=0.f;
        cb_pulse.angle=pulse==P_LIGHT ? 180.f*cb_camera_random() : cb_pulse.env->angle;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] shake id %u F%.1f",id,(double)f);
#endif
    }
    if (!cb_pulse.env && !cut) (void)cb_camera_random();
    if (cut) cb_pulse=(__typeof__(cb_pulse)){0};
    else cb_sample_pulse(cb_passive_step(actor));
    cb_lens.slot=id;
    cb_lens.frame=f;
    if (!key && !cb_lens.pulling) return;
    cb_blend_view(key,cb_passive_step(actor),cut);
    cb_lens.pulling=key || cb_track.value.mix>0.f;
}

static void cb_install_lens(void)
{
    if (!morph_weapon_entry(0x21a90,0xe92d4070,0xed2d8b10) ||
        !morph_weapon_entry(0x22350,0xe92d4830,0xed2d8b04)) {
        forge_log(2,"[rise-cb] incompatible camera update");
        return;
    }
    forge_hook_create((void *)(uintptr_t)(base+0x21a90),(void *)cb_camera_begin,(void **)&cb_next_camera_update);
    if (cb_next_camera_update)
        forge_hook_create((void *)(uintptr_t)(base+0x22350),(void *)cb_camera_finish,(void **)&cb_next_camera_finish);
}
#endif
