/* Android 150:114514 / 114515. Keep recent equipment poses, not the
 * hunter root. Feed the game two strips only during a real attack window.
 * The samples preceding attack activation form the start of the swing. */
static bool ex_swing_tip(Word actor,Word model,bool sword,float tip[3])
{
    if (!model || FIELD(Word,model,0x30)!=actor) return false;
    if (sword) {
        for (unsigned j=0;j<3;j++)
            tip[j]=FIELD(float,model,0xe0+4*j)+140.f*FIELD(float,model,0xd0+4*j);
    } else {
        struct SawRimPose pose;
        if (!saw_rim_pose(actor,&pose)) return false;
        for (unsigned j=0;j<3;j++) tip[j]=pose.center[j]+53.f*FIELD(float,model,0xd0+4*j);
    }
    return true;
}

/* Round the measured tip history with a cubic B-spline. Reflected end
 * samples keep the head on the weapon even for a two-pose swing. */
static float swing_sample(const float tip[][3], unsigned count, unsigned j, float u)
{
    unsigned a=(unsigned)u;
    if (a>=count-1) return tip[count-1][j];
    float p=tip[a][j], q=tip[a+1][j], t=u-a, s=1.f-t;
    float before=a ? tip[a-1][j] : 2.f*p-q;
    float after=a+2<count ? tip[a+2][j] : 2.f*q-p;
    return p+t*(q-p)+(s*s*s*(before-2.f*p+q)+t*t*t*(p-2.f*q+after))/6.f;
}

static void ex_swing_trail(Word actor)
{
    static struct {
        Word actor, model;
        unsigned count, area, slot;
        bool sword;
        float last, tail, tip[16][3], path[13][3];
    } trail;
    if (!actor || !(FIELD(uint8_t,actor,DRAWN)&1) ||
        FIELD(uint16_t,actor,ACTION_GROUP)!=16) goto stop;
    bool sword=FIELD(Word,actor,CB_FORM)!=0;
    Word model=FIELD(Word,actor,sword ? 0x23a0 : 0x23a4);
    unsigned area=FIELD(uint8_t,actor,ROLL_AREA), slot=current_blade_slot(actor);
    float frame=FIELD(float,actor,MAIN_FRAME);
    float tip[3];
    if (!ex_swing_tip(actor,model,sword,tip)) goto stop;
    if (trail.actor!=actor || trail.model!=model || trail.area!=area || trail.slot!=slot ||
        trail.sword!=sword || frame+.5f<trail.last) {
        trail.actor=actor; trail.area=area; trail.model=model; trail.slot=slot; trail.sword=sword;
        trail.tail=trail.count=0;
    }
    trail.last=frame;
    float dt=cb_passive_step(actor);
    if (dt>0.f) {
        if (trail.count<16) ++trail.count;
        for (unsigned k=trail.count-1;k;k--)
            for (unsigned j=0;j<3;j++) trail.tip[k][j]=trail.tip[k-1][j];
        for (unsigned j=0;j<3;j++) trail.tip[0][j]=tip[j];
    }
    bool twin=sword && sword_active(actor) && sword_move==SWORD_DOUBLE;
    bool second=twin && frame>=sword_motions[SWORD_DOUBLE].hits[1].start;
    unsigned duration=sword ? (second ? 4 : 3) : 8;
    bool active=FIELD(uint8_t,actor,HIT_ENABLE) && FIELD(float,actor,WEAPON_HIT_TIME_LEFT)>0.f;
    if (active) trail.tail=(float)duration;
    else trail.tail-=dt;
    if (trail.count<2 || trail.tail<=0.f) goto clear;
    float limit=(sword ? (second ? 4.5f : 3.f) : 12.f)*(trail.tail/duration);
    if (limit>trail.count-1) limit=trail.count-1;
    float span=0.f;
    for (unsigned n=0;n<13;n++) {
        float u=(12-n)*(limit/12.f);
        for (unsigned j=0;j<3;j++) {
            float v=swing_sample(trail.tip,trail.count,j,u);
            float delta=v-tip[j];
            span+=delta*delta;
            trail.path[n][j]=v;
        }
    }
    if (!(span>700.f && span<3500000.f)) goto clear;
    /* When the weapon accelerates, the last pose can span several
       vertices. Smooth that turn without moving either endpoint. */
    for (unsigned pass=0;pass<3;pass++) {
        for (unsigned j=0;j<3;j++) {
            float prev=trail.path[0][j];
            for (unsigned n=1;n<12;n++) {
                float here=trail.path[n][j];
                trail.path[n][j]=.25f*(prev+2.f*here+trail.path[n+1][j]);
                prev=here;
            }
        }
    }
    set_wire_path(WIRE_LINE_SWING,actor,trail.path,sword ? BRUSH_EX_EDGE : BRUSH_EX_AXE);
    bool hot=!airdash_bound(actor) && (sword ? sword_buff_active(actor) && sword_active(actor) :
        axe_active(actor) && (axe_loaded || saw_buff_active(actor)));
    enum WireLineVariant veil=hot ? (sword ? BRUSH_HOT_SWORD : BRUSH_HOT_AXE) :
        (sword ? BRUSH_EX_ARC : BRUSH_EX_AXE_HALO);
    if (twin && wire_line_resources[BRUSH_TWIN_FIRST])
        veil=hot ? (second ? BRUSH_TWIN_HOT_SECOND : BRUSH_TWIN_HOT_FIRST) :
                   (second ? BRUSH_TWIN_SECOND : BRUSH_TWIN_FIRST);
    set_wire_path(WIRE_LINE_SWING+1,actor,trail.path,veil);
    return;
stop:
    trail.actor=0;
clear:
    clear_wire_line(WIRE_LINE_SWING,actor);
    clear_wire_line(WIRE_LINE_SWING+1,actor);
}
