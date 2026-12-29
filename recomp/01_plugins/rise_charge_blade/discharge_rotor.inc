/* MOT 133/168, EPV 50:510. Both lights stay in shield-local space. The
   weapon joint already contains the spin. Only the angular difference
   between earlier source samples and the current frame is applied to it. */
static bool discharge_rotor_active(Word actor)
{
    if (!actor || !(FIELD(uint8_t,actor,DRAWN)&1)) return false;
    unsigned slot=discharge_feedback_slot(actor);
    return (slot==release_motions[RELEASE_SAED].slot || slot==air_motions[AIR_SAED].attack) &&
           SHIELD_WINDOW(actor,saw_ribbon_windows);
}

static bool discharge_rotor_points(Word actor, unsigned side, float *tip, float path[][3])
{
    if (side >= 2 || !discharge_rotor_active(actor)) return false;
    Word model=FIELD(Word,actor,0x23a4);
    if (!model || FIELD(Word,model,0x30)!=actor) return false;
    unsigned slot=discharge_feedback_slot(actor);
    bool air=slot==air_motions[AIR_SAED].attack;
    const struct DischargeRotorKey *keys=air ? discharge_168 : discharge_133;
    const int8_t *tips=air ? discharge_tips_168 : discharge_tips_133;
    unsigned f=(unsigned)FIELD(float,actor,MAIN_FRAME);
    unsigned start=saw_ribbon_windows[slot].first;
    unsigned count=air ? sizeof(discharge_168)/sizeof(*keys) : sizeof(discharge_133)/sizeof(*keys);
    if (f<start || f>=count) return false;
    Word rotor=shield_effect_joint(model,0);
    unsigned clip=FIELD(uint16_t,model,MAIN_MOTION)&0xff;
    float pivot[3], error=0.f;
    for (unsigned j=0;j<3;++j) {
        pivot[j]=FIELD(float,model,0xe0+4*j)+keys[f].y*FIELD(float,model,0xc0+4*j)+
                 keys[f].z*FIELD(float,model,0xd0+4*j);
        if (rotor) {
            float delta=FIELD(float,rotor,48+4*j)-pivot[j];
            error+=delta*delta;
        }
    }
    /* Body 84 uses equipment 53. A fallback covers the outgoing joint
       palette at touchdown, without ever writing to the hunter or model. */
    bool posed=rotor && clip==mount_clips[slot].weapon_slot && error<65.f*65.f;
    Word axes=posed ? rotor : model+0xb0;
    if (posed) for (unsigned j=0;j<3;++j) pivot[j]=FIELD(float,rotor,48+4*j);
    /* The RE wheel is world-space. Keep its centre on the actual rotor. */
    /* The old GU rim spans 58..72 units. Extend the two source anchors
       towards the tips so their glints clear the housing on the GU model. */
    float radius=tips[side]*1.72f;
    unsigned extent=side ? 3 : 5;
    if (extent>f-start) extent=f-start;
    for (unsigned n=path ? 0 : 12;n<=12;++n) {
        unsigned back=(12-n)*extent;
        unsigned t=f-back/12;
        int phase=keys[t].phase;
        if (back%12 && t>start) phase+=(int16_t)(keys[t-1].phase-phase)*(int)(back%12)/12;
        if (posed) phase-=keys[f].phase;
        float r=radius*(.84f+.16f*(n/12.f));
        float x=r*hopper_sine((uint16_t)(phase+16384));
        float z=r*hopper_sine((uint16_t)phase);
        float *at=path ? path[n] : tip;
        for (unsigned j=0;j<3;++j)
            at[j]=pivot[j]+x*FIELD(float,axes,4*j)+z*FIELD(float,axes,32+4*j);
    }
#ifdef RISE_CB_TRACE_FEEDBACK
    if (!side && tip && (f==start || f==70 || f==106)) {
        static Word last_actor;
        static unsigned last_frame;
        if (last_actor!=actor || last_frame!=f) {
            forge_log(1,"[rise-cb] shield tip body %u equipment %u F%u joint %u",slot,clip,f,posed);
            last_actor=actor;
            last_frame=f;
        }
    }
#endif
    return true;
}