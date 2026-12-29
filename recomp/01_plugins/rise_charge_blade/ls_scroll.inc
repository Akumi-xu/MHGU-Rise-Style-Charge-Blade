/* Standard LS veil.inc (EPV 100/4500) and effects.inc (model 44).
   Preserve the release across a swap evade and latch the destination book. */
static struct {
    Word actor, manager;
    unsigned area, serial, next, remaining;
    bool blue, emitted, deflected;
    float age, center[3], yaw, size;
} ls_scroll;

static bool draw_ls_aiki(Word generator)
{
    Word particle=FIELD(Word,generator,0xb0);
    if (!particle || !ls_scroll.actor || ls_scroll.size <= 0.f ||
        ls_scroll.manager != FIELD(Word,base,0x18509e8)) return false;
#ifdef RISE_CB_TRACE_FEEDBACK
    if (ls_scroll.remaining==14) forge_log(1,"[rise-cb] LS Redirection model 44 drawn");
#endif
    for (unsigned j=0;j<2;++j) {
        unsigned off=j*16;
        for (unsigned k=0;k<3;++k) {
            FIELD(float,particle,0x20+off+4*k)=ls_scroll.center[k];
            FIELD(float,particle,0x80+off+4*k)=0.f;
            FIELD(float,particle,0xd0+off+4*k)=ls_scroll.size;
        }
        FIELD(float,particle,0x40+4*j)=1.f;
        FIELD(float,particle,0x60+off)=0.f;
        FIELD(float,particle,0x64+off)=ls_scroll.yaw;
        FIELD(float,particle,0x68+off)=0.f;
    }
    return true;
}

static void update_ls_scroll(Word actor)
{
    if (!actor || !shared_handle || shared_manager != FIELD(Word,base,0x18509e8)) {
        ls_scroll.actor=0;
        return;
    }
    unsigned area=FIELD(uint8_t,actor,ROLL_AREA);
    bool active=scroll_bound(actor);
    if (ls_scroll.actor!=actor || ls_scroll.area!=area || ls_scroll.manager!=shared_manager ||
            ls_scroll.serial!=scroll_feedback_serial) {
        if (!active) {
            ls_scroll.actor=0;
            return;
        }
        ls_scroll.actor=actor;
        ls_scroll.manager=shared_manager;
        ls_scroll.area=area;
        ls_scroll.serial=scroll_feedback_serial;
        ls_scroll.blue=scroll_blue;
        ls_scroll.emitted=ls_scroll.deflected=false;
        ls_scroll.remaining=ls_scroll.next=0;
        ls_scroll.size=0.f;
        ls_scroll.age=-1.f;
    }
    if (active && scroll_pose>=SCROLL_EVADE_SWORD && scroll_auto_evade && !ls_scroll.deflected) {
        ls_scroll.remaining=15;
        ls_scroll.deflected=true;
    }
    if (ls_scroll.remaining && native_wirebug_draw) {
        unsigned n=ls_scroll.remaining--;
        body_centre(actor,ls_scroll.center);
        ls_scroll.yaw=(int16_t)FIELD(uint16_t,actor,HEADING)*.0000958738f+n*.27f;
        ls_scroll.size=.62f+n*.045f;
        Word proof=emit_group2_fx(actor,shared_handle,ls_scroll.center,SW_UID_AIKI);
        if (n==15) forge_log(1,"[rise-cb] LS Redirection model 44 emitted %u",!!proof);
    }
    if (!ls_scroll.emitted) {
        float frame=FIELD(float,actor,MAIN_FRAME);
        if (!active || scroll_pose>=SCROLL_EVADE_SWORD || frame<40.f || frame>=70.f) return;
        ls_scroll.emitted=true;
        ls_scroll.age=frame-40.f;
    } else {
        if (ls_scroll.age<0.f) return;
        ls_scroll.age+=FIELD(float,actor,0x1c);
    }
    if (ls_scroll.age>=48.f || (!active && FIELD(uint16_t,actor,ACTION_GROUP)!=1)) {
        ls_scroll.age=-1.f;
        return;
    }
    unsigned tick=(unsigned)(ls_scroll.age+.005f);
    if (tick<ls_scroll.next || tick>=48) return;
    ls_scroll.next=tick+1;
    float pos[3];
    body_centre(actor,pos);
    pos[1]+=10.f;
    static const struct {unsigned start,count,uid;} layers[]={
        {0,30,SW_UID_MIST6600}, {8,3,SW_UID_MIST6640}, {10,6,SW_UID_MIST6680}, {10,38,SW_UID_MIST66C0}
    };
    unsigned sent=0;
    for (unsigned i=0;i<4;++i) {
        unsigned offset=tick-layers[i].start;
        if (offset<layers[i].count)
            sent+=!!emit_group2_fx(actor,shared_handle,pos,layers[i].uid+offset);
    }
    if (tick<22)
        sent+=!!emit_group2_fx(actor,shared_handle,pos,(ls_scroll.blue ? SW_UID_PRISM6B00 : SW_UID_PRISM6B20)+tick);
    if (tick==10) forge_log(1,"[rise-cb] LS veil %s tick 10 emitted %u layers",ls_scroll.blue?"blue":"red",sent);
}
