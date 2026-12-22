/* 50 (PC) / 150 (NSW) on the expansion. Keep the left-arm charge, red
 * shield flame, mutually exclusive phial tier and debit pulse independent. */
static void ex_light_windows(Word actor, float f, bool red, bool enabled[])
{
    enabled[EX_CLASH]=clash_flash.actor==actor && clash_flash.left>0.f;
    enabled[EX_SWITCH]=load_manual_saw && load_bound(actor) && load_phase==LOAD_SAW_START &&
        f>=41.f && f<51.f;
    if (!expansion_bound(actor)) return;
    unsigned m=ex.mot;
    bool charge=(m==641 && f>=24.f) || m==642;
    bool release=(m==643 && f<45.f) || (m==644 && f<34.f);
    bool full=m==657 || m==658;
    bool flame=red && (charge || release || m==645);
    enabled[EX_FLAME]=flame && !release;
    enabled[EX_RELEASE]=flame && release;
    enabled[EX_EMBER]=flame && (release || ex.spent>0);
    enabled[EX_CHARGE]=charge || (m==643 && f<70.f) || (m==644 && f<50.f) ||
        (m==659 && f<130.f) || (full && f>=9.f && f<152.f);
    if (flame) enabled[release && ex.spent==3 ? EX_STAGE3_RELEASE : EX_STAGE0+ex.spent]=true;
    enabled[EX_CORE]=full && f>=65.f && f<130.f;
    enabled[EX_JET]=ex.jet_left>0.f && m>=641 && m<=645;
    enabled[EX_PULSE]=((m==643 || m==644) && f<11.f) || (full && !ex.resume_full && ex.refilled && f>=67.f && f<78.f);
    if (full) {
        enabled[EX_EMBER]=f>=90.f && f<150.f;
        enabled[EX_RING]=ex.ring && f>=104.f && f<118.f;
        enabled[EX_WAVE]=ex.ring && f>=107.f && f<119.f;
    }
    if (flame) {
        enabled[SHIELD_POWER]=false;
        enabled[SWORD_POWER]=false;
    }
}

static bool ex_light_position(Word actor,unsigned i,float at[3])
{
    if (i==EX_RING || i==EX_WAVE) {
        for (unsigned j=0;j<3;++j) at[j]=ex.impact[j];
        return true;
    }
    if (i==EX_CLASH) {
        if (clash_flash.placed) {
            for (unsigned j=0;j<3;++j) at[j]=clash_flash.point[j];
            return true;
        }
        uint16_t heading=FIELD(uint16_t,actor,HEADING);
        at[0]=FIELD(float,actor,0x40)+82.f*hopper_sine(heading);
        at[1]=FIELD(float,actor,0x44)+102.f;
        at[2]=FIELD(float,actor,0x48)+82.f*hopper_sine(heading+16384u);
        return true;
    }
    bool sword=i==EX_FLAME || i==EX_RELEASE || i==EX_JET || i==EX_CHARGE;
    Word model=FIELD(Word,actor,sword ? 0x23a0 : 0x23a4);
    if (!model || FIELD(Word,model,0x30)!=actor) return false;
    Word joint=sword ? 0 : shield_effect_joint(model,0);
    Word basis=joint ? joint : model+0xb0;
    float along=0.f;
    if (i==EX_FLAME || i==EX_RELEASE) along=101.f;
    if (i==EX_CHARGE) along=15.f;
    if (i==EX_EMBER) along=38.f;
    if (i==EX_JET) along=-12.f-5.f*(12.f-ex.jet_left);
    for (unsigned j=0;j<3;++j)
        at[j]=FIELD(float,basis,48+4*j)+along*FIELD(float,basis,32+4*j);
    charge_camera_offset(actor,i==EX_JET ? 47.f : 40.f,at);
    return true;
}

static void ex_light_scale(Word actor, unsigned i, float scale[2])
{
    static const float tier[]={.45f,.60f,.74f,.90f,1.08f,1.32f};
    float f=FIELD(float,actor,MAIN_FRAME);
    bool full=ex.mot==657 || ex.mot==658;
    bool releasing=ex.mot==643 || ex.mot==644;
    float size=full ? 1.3f : tier[ex.spent];
    if (releasing && ex.spent==3) size=1.14f;
    float wave=1.f+.09f*hopper_sine((uint16_t)(unsigned)(charge_glow_clock*3276.8f));
    if (i==EX_SWITCH) size=.82f+.075f*(f-41.f);
    else if (i==EX_FLAME || i==EX_RELEASE) size=(.68f+.36f*size)*wave;
    else if (i==EX_CHARGE) size=(full || ex.mot==659 ? .84f : .55f+.37f*size)*wave;
    else if (i==EX_CORE || i>=EX_STAGE0) size*=wave*(i==EX_CORE ? 1.f : .78f);
    else if (i==EX_EMBER) size*=.92f;
    else if (i==EX_JET) size=.8f+.29f*size;
    else if (i==EX_PULSE) size=1.16f;
    else if (i==EX_CLASH) size=1.25f-.045f*clash_flash.left;
    else if (i==EX_RING) size=.52f+.12f*(f-104.f);
    else if (i==EX_WAVE) size=.5f+.13f*(f-107.f);
    scale[0]=scale[1]=size;
}
