/* Quest camera, MHGU 1.4.0. Work on the local hunter's final view after
 * targeting and wall correction, before the engine publishes the matrices.
 * Return only our own contributions before the next native integration. */
#ifdef CB_EXPANSION_MOUNTS
static Call cb_next_camera_update, cb_next_camera_finish;
static struct {
    Word actor, view;
    unsigned area, slot;
    float frame, age, distance, fov, blur;
    bool loaded, triggered, shook, pulling, full;
    float before[4], after[4];
} cb_lens;

/* Use the same one-frame screen-space request as the game's blur EFX
 * generator. sEffect copies the entry into its own uMultiBlurFilter.
 * Leave the engine in charge of the queue, render targets and teardown. */
static bool cb_blur_ready;
static void cb_submit_blur(float strength)
{
    if (!cb_blur_ready || !(strength>.1f)) return;
    Word manager=FIELD(Word,base,0x2126554);
    if (!manager || !FIELD(Word,base,0x2126f48) ||
        FIELD(uint8_t,manager,664)!=0 || !FIELD(uint8_t,manager,666)) return;
    _Alignas(16) Word request[60]={0};
    Word entry=(Word)(uintptr_t)request;
    call(0x8b8c08,entry+64,0,0,0);
    request[0]=1;
    request[3]=0x43424c53;
    request[4]=84;
    /* The multi-filter tests the current view's contribution before
       drawing. A zeroed EFX header queues successfully and draws nothing. */
    for (unsigned i=0;i<8;i++) FIELD(float,entry,0x20+4*i)=1.f;
    FIELD(float,entry,0x44)=.58f;
    /* The 1.4.0 shader bank contains the screen-space mode 3,
       15-sample variant with no occlusion or mask. */
    request[32]=0x00000f03;
    FIELD(float,entry,0x6c)=.75f;
    FIELD(float,entry,0x88)=-.0034f*strength;
    call(0xb92024,manager,entry,0,0);
#ifdef RISE_CB_TRACE_FEEDBACK
    if (cb_lens.age>=106.f && cb_lens.age<109.f) {
        Word unit=FIELD(Word,manager,632);
        forge_log(1,"[rise-cb] radial %.2f unit %x queued %u/%u", (double)strength,unit,
            unit?FIELD(Word,unit,68):0,unit?FIELD(Word,unit,60):0);
    }
#endif
}

static Word cb_camera_begin(Word view,Word b,Word c,Word d)
{
    if (view && cb_lens.view==view) {
        for (unsigned i=0;i<4;i++)
            if (FIELD(float,view,0x3c+4*i)==cb_lens.after[i])
                FIELD(float,view,0x3c+4*i)=cb_lens.before[i];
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

static Word cb_camera_finish(Word view,Word b,Word c,Word d)
{
    Word result=cb_next_camera_finish(view,b,c,d);
    Word actor=cb_lens.actor;
    if (!view || !actor || !cb_lens.pulling || cb_lens.view ||
        FIELD(Word,view,0x85c)!=actor || FIELD(uint8_t,actor,ROLL_AREA)!=cb_lens.area ||
        !combat_active(actor)) return result;
    float fov=FIELD(float,view,0x3c);
    if (!(fov>=10.f && fov<=105.f)) return result;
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
    float zoom=cb_lens.distance/length;
    if (zoom<-.24f) zoom=-.24f;
    for (unsigned i=0;i<3;i++) next[i]=eye[i]+zoom*(eye[i]-aim[i]);
    bool clear=zoom<=0.f || (cb_clear_view(actor,eye,next) && cb_clear_view(actor,aim,next));
    cb_lens.view=view;
    for (unsigned i=0;i<4;++i) {
        cb_lens.before[i]=FIELD(float,view,0x3c+4*i);
        cb_lens.after[i]=i ? (clear ? next[i-1] : eye[i-1]) : fov+cb_lens.fov;
        FIELD(float,view,0x3c+4*i)=cb_lens.after[i];
    }
    cb_submit_blur(cb_lens.blur);
#ifdef RISE_CB_TRACE_FEEDBACK
    if (cb_lens.age<=1.f || (cb_lens.age>7.f && cb_lens.age<9.f) ||
        (cb_lens.age>107.f && cb_lens.age<109.f))
        forge_log(1,"[rise-cb] lens view %x F%.1f dist %.1f + %.1f fov %.1f + %.1f",view,
            (double)cb_lens.frame,(double)length,(double)(clear?zoom*length:0.f),(double)fov,(double)cb_lens.fov);
#endif
    return result;
}

static void cb_update_lens(Word actor)
{
    unsigned area=actor ? FIELD(uint8_t,actor,ROLL_AREA) : 0;
    if (!actor || cb_lens.actor!=actor || cb_lens.area!=area) {
        cb_lens.actor=actor;
        cb_lens.area=area;
        cb_lens.slot=0;
        cb_lens.pulling=false;
        cb_lens.blur=0.f;
    }
    if (!actor) return;
    bool air=air_index==AIR_SAED && air_phase==AIR_LAND && air_follow_bound(actor);
    bool super=air || (release_actor==actor && release_stage==RELEASE_SAED && release_active(actor));
    bool full=(ex.mot==657 || ex.mot==658) && expansion_bound(actor);
    unsigned slot=super ? 84 : full ? ex.slot : 0;
    float frame=FIELD(float,actor,MAIN_FRAME);
    if (slot!=cb_lens.slot || frame+.1f<cb_lens.frame) {
        if (cb_lens.slot && !cb_lens.shook && cb_lens.triggered) {
            cb_lens.pulling=false;
            cb_lens.blur=0.f;
        }
        cb_lens.slot=slot;
        cb_lens.loaded=super && (air ? air_has_phials : release_loaded);
        cb_lens.triggered=cb_lens.shook=false;
    }
    cb_lens.frame=frame;
    if (!(FIELD(uint8_t,actor,DRAWN)&1) || FIELD(uint16_t,actor,ACTION_GROUP)==64) {
        cb_lens.pulling=false;
        cb_lens.blur=0;
        return;
    }
    if (cb_lens.pulling) cb_lens.age+=cb_passive_step(actor);
    /* An empty start can gain phials during the swing. */
    if (super && !air && !cb_lens.loaded && release_loaded && saed_reload.added) {
        cb_lens.loaded=true;
        cb_lens.triggered=false;
    }
    if (slot && !cb_lens.triggered && frame>=(full ? 100.f : 20.f)) {
        cb_lens.triggered=true;
        /* Landing joins MOT133 late. Do not replay its ground windup. */
        if (full || (cb_lens.loaded && !air)) {
            cb_lens.age=0.f;
            cb_lens.pulling=true;
            cb_lens.full=full;
        }
    }
    if (slot && !cb_lens.shook && (full || cb_lens.loaded) && frame>=(full ? 104.f : 110.f)) {
        cb_lens.shook=true;
        call(0x2a063c,actor,15,0x400,0);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] shake slot %u F%.1f",slot,(double)frame);
#endif
    }
    if (!cb_lens.pulling) return;
    float age=cb_lens.age;
    bool impact=cb_lens.full;
    float rise=impact ? 6.f : 108.f, end=impact ? 9.f : 108.f, fall=impact ? 24.f : 90.f;
    float u=age/rise;
    float weight=impact ? u*u*(3.f-2.f*u) : u*(2.f-u);
    if (age>=rise) weight=1.f;
    if (age>end) {
        u=(age-end)/fall;
        weight=impact ? 1.f-u*u*(3.f-2.f*u) : 1.f-u*u;
    }
    if (age>=end+fall) { cb_lens.pulling=false; weight=0.f; }
    /* GU's 50 degree vertical lens and 490-unit default boom make the
       unscaled Rise +36/+3 combination shrink the hunter threefold. */
    cb_lens.distance=(impact ? -70.f : 80.f)*weight;
    cb_lens.fov=impact ? 0.f : 10.f*weight;
    /* Let the phial chain resolve sharply after the strike. The camera
       itself completes its slower return while the effect fades out. */
    float focus=age<=89.f ? 1.f : age>=119.f ? 0.f : (119.f-age)/30.f;
    cb_lens.blur=impact ? 0.f : 10.f*weight*focus;
}

static void cb_install_lens(void)
{
    if (!morph_weapon_entry(0x21a90,0xe92d4070,0xed2d8b10) ||
        !morph_weapon_entry(0x22350,0xe92d4830,0xed2d8b04)) {
        forge_log(2,"[rise-cb] incompatible camera update");
        return;
    }
    cb_blur_ready=morph_weapon_entry(0xb92024,0xe92d4070,0xe1a06001) &&
                  morph_weapon_entry(0x8b8c08,0xe92d4800,0xe59f30e0);
    forge_hook_create((void *)(uintptr_t)(base+0x21a90),(void *)cb_camera_begin,(void **)&cb_next_camera_update);
    if (cb_next_camera_update)
        forge_hook_create((void *)(uintptr_t)(base+0x22350),(void *)cb_camera_finish,(void **)&cb_next_camera_finish);
}
#endif
