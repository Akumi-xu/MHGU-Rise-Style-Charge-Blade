/* Attached Charge Blade energy, scroll and committed phials in GU world space. */
enum { STORM_RETRACT_STEPS = 10 };
static struct BlastWave {
    Word actor, manager;
    unsigned area;
    unsigned element;
    float age, center[3], path[SHOCK_STRIPS][13][3], end[3][3];
    unsigned seed;
    bool storm, paired, secondary, last, opening;
    unsigned shafts;
    float cast_sin,cast_cos,release_age;
} waves[SHOCK_CAPACITY];

/* Same GU terrain probe as the CPP anchors. Never move the hitbox or sound
   to fit the render surface. Keep the previous height on gaps and cliffs. */
static float phial_floor(Word actor, float x, float y, float z)
{
    typedef float (__attribute__((pcs("aapcs-vfp"))) *FloorHeight)(Word, const float *,
        const float *, Word, uint8_t *, Word, Word, void *);
    FloorHeight height = (FloorHeight)(uintptr_t)(base + 0x49b4c);
    _Alignas(16) float lower[4]={x,y-165.f,z,0.f}, upper[4]={x,y+145.f,z,0.f};
    uint8_t found=0;
    float h=height(actor,lower,upper,FIELD(uint8_t,actor,ROLL_AREA),&found,0,0,0);
    return found && h>=lower[1] && h<=upper[1] ? h : y;
}

/* Only 20_0030 has a ground discharge. 20_0020 keeps the charge on the
   struck part. Its mesh alone supplies the small burst, without a shaft. */
static void add_impact_wave(Word actor, const float at[3], enum PhialProfile profile, unsigned element)
{
    if (!actor || profile<PHIAL_SAED_IMPACT || profile>PHIAL_SAED_COUNTER_ELEMENT) return;
    /* 20_0030 only assigns TypeLightning3D to impact, thunder and dragon. */
    if (element && element!=3 && element!=4) return;
    for (unsigned i=0;i<SHOCK_CAPACITY;++i) {
        struct BlastWave *w=&waves[i];
        if (w->actor) continue;
        w->actor=actor;
        w->manager=FIELD(Word,base,0x18509e8);
        w->area=FIELD(uint8_t,actor,ROLL_AREA);
        w->age=element ? 0.f : -(float)SAED_FLASH_LEAD;
        w->element=element;
        w->seed=saed_phials.next*21371u;
#ifdef CB_EXPANSION_MOUNTS
        // The shell owner expires before the last wave finishes.
        unsigned index=saed_phials.next, count=saed_phials.count;
        w->storm=saed_phials.owner==actor && saed_phials.ground &&
            profile==PHIAL_SAED_IMPACT && index<count;
        bool paired=count>5 && ((index|1u)<count);
        // One visual volley per selected depth. All physical shells and
        // their local ground sparks still follow the paid phial layout.
        unsigned rows=count>5 ? (count+1)/2 : count;
        unsigned row=count>5 ? index/2 : index;
        bool first_lane=count<=5 || !(index&1u);
        w->shafts=!first_lane ? 0 : !row ? 1 :
            row+1==rows ? (rows==2 ? 2 : 3) : row==rows/2 ? 2 : 0;
        // Measure from this shell to the final physical row. Retire the
        // surviving shafts near-to-far, allowing the first shaft to finish its retreat.
        w->release_age=w->storm ? 9.f*(rows-1-row)+5.f*w->shafts : 0.f;
        w->opening=w->storm && !index;
        w->cast_sin=saed_phials.sine;
        w->cast_cos=saed_phials.cosine;
        w->paired=w->storm && paired;
        w->secondary=paired && ((index^(index>>1))&1u);
        w->last=index+1==count || (paired && index+2==count);
#endif
        for (unsigned j=0;j<3;++j) w->center[j]=at[j];
        /* Use the committed Shell003 heading even if the user has turned.
           Keep the two side leaders low and asymmetric. */
        for (unsigned k=0;k<3;++k) {
            float forward=k==0 ? 135.f : k==1 ? 61.f : -49.f;
            float side=k==0 ? 0.f : (k==1 ? 193.f : -182.f)*(saed_phials.next&1 ? -1.f : 1.f);
            if (!k && !element) {
                /* Short hot cracks instead of a solid line joining the
                   impact centres. Orient even the last one along the cast. */
                forward=saed_phials.path==air_impact_phials ? 38.f : 62.f;
                side=(saed_phials.next&1 ? 1.f : -1.f)*26.f;
            }
            if (element) { forward*=.69f; side*=.69f; }
            else if (k) {
                /* Stagger the forks on successive bottles. Keep a clear
                   strip between the hot roots, especially after Axe Hopper. */
                forward*=saed_phials.path==air_impact_phials ? .38f : .64f;
                side*=.86f+.12f*hopper_sine((uint16_t)(w->seed+11905u*k));
            }
            // Send paired bolts away from the centre line. Both ground
            // arms stay on their own side, including on sloping terrain.
            if (w->paired && k) {
                side=(saed_phials.next&1 ? 1.f : -1.f)*(k==1 ? 248.f : 84.f);
                forward=k==1 ? 36.f : -98.f;
            }
            float *end=w->end[k];
            end[0]=at[0]+saed_phials.sine*forward+saed_phials.cosine*side;
            end[2]=at[2]+saed_phials.cosine*forward-saed_phials.sine*side;
            end[1]=phial_floor(actor,end[0],at[1],end[2]);
        }
        return;
    }
}

/* Impact phials only. The two ground arms give a fixed, mirrored local
   frame for each bottle. Bend along and across each arm so a turn of the
   camera never flattens both strokes. Strip 5 branches off a live joint
   of strip 3 and ends before that strip changes to the return stroke. */
static void impact_leaders(struct BlastWave *w, unsigned slot, Word actor)
{
    for (unsigned k=3;k<6;++k) {
        bool main=k==3, fork=k==5;
        float age=w->age-(main ? 0.f : fork ? 1.f : 3.f);
        if (age<0.f) continue;
        if (age>=(main ? 35.f : fork ? 6.f : 8.f)) {
            clear_wire_line(slot+k,actor);
            continue;
        }
#ifdef CB_EXPANSION_MOUNTS
        /* Elemental rows can be sixteen frames apart. Keep the shaft lit
           through the next row, then retract the thinner afterglow. */
        const float echo_start=16.f;
#else
        const float echo_start=8.f;
#endif
        bool echo=age>=echo_start;
        const float *root=fork ? w->path[3][5] : w->center;
        const float *arm=w->end[main ? 1 : 2];
        float dx=arm[0]-w->center[0], dz=arm[2]-w->center[2];
        unsigned pulse=w->seed+((unsigned)age/(echo ? 4 : 2))*8273+k*4919;
        float variation=hopper_sine((uint16_t)(w->seed+13249u*k));
        /* Shorten from the tip. Letting the root climb off the ground
           makes a tall flash look like a disconnected arc in midair. */
        float reach=age<2.f ? .57f+.215f*age : 1.f;
        if (echo) reach=1.f-(age-echo_start)/(45.f-echo_start);
        else if (fork && age>3.f) reach=(6.f-age)/3.f;
        else if (!fork && age>4.f) reach=1.f-(age-4.f)*(main ? .38f/(echo_start-4.f) : .21f);
        float height=echo ? 224.f+16.f*variation :
            main ? 364.f+22.f*variation : fork ? 163.f+17.f*variation : 244.f+24.f*variation;
        float lean=echo ? .24f : main ? .52f : fork ? .64f : .74f;
        float depth=echo ? .13f : fork ? -.63f : .29f+.16f*variation;
        /* GU lightning carries the fine forks and jagged edge. Only
           bend the whole stroke here, keeping the root and tip pinned. */
        float sway=hopper_sine((uint16_t)(pulse+12953u));
        float curl=hopper_sine((uint16_t)(pulse+3191u));
        for (unsigned n=0;n<13;++n) {
            float t=n/12.f, u=reach*t;
            float bow=4.f*u*(1.f-t)*(fork ? .55f : 1.f);
            float weave=hopper_sine((uint16_t)(w->seed+k*4489u+n*7937u));
            float side=u*lean+bow*(.16f*variation+.07f*sway+.113f*weave);
            float front=u*depth+bow*(.14f*curl+.16f*(2.f*t-1.f)-.068f*weave);
            float *out=w->path[k][n];
            out[0]=root[0]+side*dx+front*dz;
            out[1]=root[1]+(fork ? 0.f : 7.f)+u*height;
            out[2]=root[2]+side*dz-front*dx;
        }
        enum WireLineVariant brush=echo ? BRUSH_RESTRIKE : fork ? BRUSH_BOLT_TIP :
            !main ? BRUSH_BRANCH : (w->seed&1) ? BRUSH_SPINE_ALT : BRUSH_SPINE;
#ifdef CB_EXPANSION_MOUNTS
        brush=echo ? BRUSH_EX_RETURN : fork ? BRUSH_EX_TIP :
            !main ? BRUSH_EX_ARM : (w->seed&1) ? BRUSH_EX_AGAIN : BRUSH_EX_STRIKE;
        if (main) {
            for (unsigned n=0;n<13;n++) {
                float *v=w->path[k][n];
                v[1]+=height*(n/12.f)*.48f;
                v[0]+=(n ? 9.f : 0.f)*hopper_sine((uint16_t)(pulse+22153u*n));
            }
        }
#endif
        set_wire_path(slot+k,actor,w->path[k],brush);
    }
#ifdef CB_EXPANSION_MOUNTS
    /* Both passes follow the same seeded lightning spine and leave the
       thinner restrike intact. They do not emit damage or new shells. */
    if (w->age>=0.f && w->age<16.f) {
        set_wire_path(slot+6,actor,w->path[3],BRUSH_EX_BLOOM);
        set_wire_path(slot+7,actor,w->path[3],BRUSH_EX_LEADER);
    } else {
        clear_wire_line(slot+6,actor);
        clear_wire_line(slot+7,actor);
    }
#endif
}

#ifdef CB_EXPANSION_MOUNTS
// A long rising gust, a delayed counter-current and a low wake. Project
// open, asymmetric sweeps into the original attack heading, not the camera.
static void storm_front(struct BlastWave *w,unsigned slot,Word actor)
{
    float sn=w->cast_sin,cs=w->cast_cos;
    for (unsigned k=0;k<3;k++) {
        float age=w->age+3.f-(k==1 ? 2.f : k==2 ? 1.f : 0.f);
        float life=k==2 ? 21.f : k ? 21.f : 25.f;
        if (age<0.f || age>=life) {
            clear_wire_line(slot+k,actor);
            continue;
        }
        float u=age/life, travel=u*(1.72f-.72f*u);
        for (unsigned n=0;n<13;n++) {
            float f=n/12.f, t=f*(1.f-.25f*u)+.25f*u;
            float bow=4.f*t*(1.f-t);
            float lateral,forward,h;
            if (k==2) {
                lateral=(t-.54f)*(360.f+685.f*travel);
                forward=62.f+165.f*t-(110.f+202.f*travel)*bow;
                h=8.f+31.f*t*t+17.f*bow;
            } else {
                float reach=80.f+travel*(k ? 422.f : 490.f);
                float side=k ? 1.f : -1.f;
                lateral=side*reach*(.76f+.19f*bow-.93f*t*t);
                forward=reach*(.86f*t-.29f)+travel*86.f;
                h=15.f+reach*(k ? .76f*t+.20f*bow : 1.03f*t+.25f*bow);
            }
            lateral+=w->paired ? 55.f : 0.f;
            float *v=w->path[k][n];
            v[0]=w->center[0]+cs*lateral+sn*forward;
            v[1]=w->center[1]+h;
            v[2]=w->center[2]-sn*lateral+cs*forward;
        }
        set_wire_path(slot+k,actor,w->path[k],k!=2 && u<.72f ? BRUSH_STORM_WIND : BRUSH_STORM_RIM);
    }
}

static void storm_leaders(struct BlastWave *w, unsigned slot, Word actor)
{
    if (!w->shafts) return;
    // Three depth cues: a central strike, two flanking shafts, then
    // a broad final fan. Draw both layers on the same seeded path.
    for (unsigned k=0;k<w->shafts;k++) {
        unsigned strip=3+2*k;
        unsigned glow=strip==7 ? 2 : strip+1;
        float age=w->age-(k==1 ? 1.f : 0.f);
        float peak=w->last ? 7.f : 5.f;
        float release=w->release_age;
        if (age>=release+STORM_RETRACT_STEPS || age< -3.f) {
            clear_wire_line(slot+strip,actor);
            clear_wire_line(slot+glow,actor);
            continue;
        }
        float lane=2.f*k+1.f-w->shafts;
        unsigned seed=w->seed+18749u*k;
        float variation=hopper_sine((uint16_t)(seed+4521u));
        float height=796.f+94.f*variation;
        float low=age<0.f ? -age*.16f : 0.f;
        float retreat=age>release ? (age-release)/STORM_RETRACT_STEPS : 0.f;
        float high=1.f-retreat*(.65f+.35f*retreat);
        float (*line)[3]=w->path[strip];
        for (unsigned n=0;n<13;++n) {
            float t=low+(high-low)*(n/12.f);
            float bend=hopper_sine((uint16_t)(seed+25331u*n));
            if (age>=peak)
                bend+=.29f*hopper_sine((uint16_t)(seed+11071u*n+((unsigned)age/2)*18971u));
            float flare=t*(2.75f-1.75f*t);
            float x=(w->paired ? 55.f : 0.f)+lane*(w->shafts==2 ? 62.f : 54.f);
            x+=(lane*69.f+variation*53.f)*flare+4.f*t*(1.f-t)*42.f*bend;
            float z=t*(44.f+23.f*hopper_sine((uint16_t)(seed+16907u*n)));
            line[n][0]=w->center[0]+x*w->cast_cos+z*w->cast_sin;
            line[n][1]=w->center[1]+7.f+t*height;
            line[n][2]=w->center[2]-x*w->cast_sin+z*w->cast_cos;
        }
        bool hot=age>=0.f && age<peak;
        bool held=age>=peak && retreat<.2f;
        set_wire_path(slot+strip,actor,line,hot ? BRUSH_STORM_CORE :
            held ? BRUSH_EX_LEADER : BRUSH_STORM_THREAD);
        if (hot || held)
            set_wire_path(slot+glow,actor,line,hot ? BRUSH_STORM_GLOW : BRUSH_EX_BLOOM);
        else clear_wire_line(slot+glow,actor);
    }
}
#endif

static void advance_waves(Word actor)
{
    for (unsigned i=0; i<SHOCK_CAPACITY; ++i) {
        struct BlastWave *w=&waves[i];
        if (!w->actor) continue;
        unsigned slot=WIRE_LINE_SHOCK+i*SHOCK_STRIPS;
        float lifetime=w->element ? 16.f : 50.f;
        if (w->storm && w->release_age+STORM_RETRACT_STEPS>lifetime)
            lifetime=w->release_age+STORM_RETRACT_STEPS;
        if (actor!=w->actor || w->manager!=FIELD(Word,base,0x18509e8) ||
            w->area!=FIELD(uint8_t,actor,ROLL_AREA) || w->age>=lifetime) {
            for (unsigned k=0;k<SHOCK_STRIPS;++k) clear_wire_line(slot+k,actor);
            w->actor=0;
            continue;
        }
#ifdef CB_EXPANSION_MOUNTS
        if (w->opening) {
            storm_front(w,slot,actor);
            storm_leaders(w,slot,actor);
            w->age+=FIELD(float,actor,0x1c);
            continue;
        }
#endif
        /* 20_0030 電気_拡散: three strokes, two frames apart. Each lateral
           fork retracts towards its OWN root and changes more slowly as
           it cools. The link between two bottles goes dark first. */
        for (unsigned k=0;k<3;++k) {
            if (w->storm && w->shafts==3 && k==2) continue;
            float age=w->age-2.f*k;
            if (age<0.f) continue;
            float life=w->element ? 12.f : k ? 46.f : 16.f;
            if (w->storm) life=w->secondary ? 7.f : w->last ? 15.f : 10.f;
            if (age>=life) { clear_wire_line(slot+k,actor); continue; }
            float tip=age>=4.f ? 1.f : .36f+.16f*age;
            float tail=0.f;
            if (w->element) tail=age<=6.f ? 0.f : (age-6.f)/6.f;
            else if (!k && age>7.f) tip=1.f-(age-7.f)/9.f;
            else if (k && age>7.f) {
                /* Keep short lateral arcs around older impact points. */
                tip=age<15.f ? 1.f-.44f*((age-7.f)/8.f) : .56f-.36f*((age-15.f)/31.f);
            }
            if (w->storm && age>6.f) tip=(life-age)/(life-6.f);
            const float *end=w->end[k];
            float dx=end[0]-w->center[0], dz=end[2]-w->center[2];
            unsigned tick=age<10.f ? (unsigned)age/2 : 5+(unsigned)(age-10.f)/5;
            unsigned pulse=w->seed+tick*8191+k*21845;
            for (unsigned n=0;n<13;++n) {
                float u=tail+(tip-tail)*(n/12.f);
                float env=4.f*u*(1.f-u);
                float jitter=env*((age<10.f ? .138f : .065f)*hopper_sine((uint16_t)(n*23659u+pulse))+
                                  .09f*hopper_sine((uint16_t)(n*7717u+w->seed)));
                float *out=w->path[k][n];
                out[0]=w->center[0]+u*dx+jitter*dz;
                out[2]=w->center[2]+u*dz-jitter*dx;
                out[1]=w->center[1]+u*(end[1]-w->center[1])+6.f+
                    env*tip*(21.f+16.f*hopper_sine((uint16_t)(pulse+n*17371u)));
            }
            enum WireLineVariant ground=w->element==4 ? BRUSH_DRAGON : w->element ? BRUSH_MIST :
                !k ? BRUSH_BURST : k==1 ? BRUSH_FORK : BRUSH_WAVE;
#ifdef CB_EXPANSION_MOUNTS
            if (!w->element) ground=k ? BRUSH_EX_GEAR : BRUSH_EX_LEADER;
            if (w->storm && (!k || w->secondary)) ground=BRUSH_STORM_THREAD;
#endif
            set_wire_path(slot+k,actor,w->path[k],ground);
        }
#ifdef CB_EXPANSION_MOUNTS
        if (w->storm) storm_leaders(w,slot,actor);
        else
#endif
        if (!w->element) impact_leaders(w,slot,actor);
        w->age+=FIELD(float,actor,0x1c);
    }
}

static void advance_seal(Word actor)
{
    static float path[2][13][3];
    bool drawn=actor && (FIELD(uint8_t,actor,DRAWN)&1);
    bool sword=drawn && FIELD(Word,actor,CB_FORM);
    bool red=sword && FIELD(Word,actor,SHIELD_CHARGE)==RED_SHIELD && FIELD(float,actor,SHIELD_TIME)>0.f;
    bool loading=drawn && load_bound(actor) && (load_phase==PRESSURE_START || load_phase==PRESSURE_LOOP ||
        load_phase==LOAD_SAW_START || load_phase==LOAD_SAW_LOOP);
    bool release=drawn && release_active(actor) && release_loaded &&
        (release_stage==RELEASE_AED || release_stage==RELEASE_SAED);
    bool thrust=sword && sword_active(actor) && sword_move==SWORD_SHIELD;
    float frame=drawn ? FIELD(float,actor,MAIN_FRAME) : 0.f;
    bool latch=drawn && morph_active(actor) && morph_gp_sound_due(frame+7.f) && !morph_gp_sound_due(frame-13.f);
    bool feeding=drawn && load_bound(actor) && load_phase==LOAD_NORMAL && frame>=16.f && frame<52.f;
    loading=loading || feeding;
    thrust=thrust && frame>=12.f && frame<31.f;
    /* 50:510 takes over once the rotor starts. A second, clock-driven
       ring here would spin independently of the moving equipment. */
    if (release) release=frame<(release_stage==RELEASE_AED ? 59.f :
        saw_ribbon_windows[release_motions[RELEASE_SAED].slot].first);
    /* Leave the idle shield to GU's material, including during Boost.
       Only mechanical actions own a temporary rim. */
    Word model=drawn ? FIELD(Word,actor,0x23a4) : 0;
    bool active=(loading || release || thrust || latch) &&
        model && FIELD(Word,model,0x30)==actor;
    Word joint=active ? shield_effect_joint(model,0) : 0;
    float clock=charge_glow_clock;
    for (unsigned k=0;k<2;++k) {
        unsigned slot=WIRE_LINE_CHARGE+k;
        if (!active) {
            clear_wire_line(slot,actor);
            continue;
        }
        float age=wire_line_owned(&wire_lines[slot],actor) ? wire_lines[slot].age+FIELD(float,actor,0x1c) : 0.f;
        if (age>150.f) {clear_wire_line(slot,actor); age=0.f;}
        float r=release ? 61.f : thrust ? 52.f : loading ? 47.f : 53.f;
        float speed=release || loading || latch ? 2730.6667f : 682.6667f;
        for (unsigned n=0;n<13;++n) {
            float u=n/12.f;
            uint16_t ang=(uint16_t)(unsigned)(clock*speed+32768.f*k+u*21600.f);
            float rim=r;
            if (feeding) rim *= frame<40.f ? (1.3f-(frame-16.f)*.035f) : .46f+(frame-40.f)*.058f;
            if (loading || latch || release) rim += 8.f*hopper_sine((uint16_t)(n*23771u+ang));
            else if (red) rim -= (n==3 || n==9) ? 12.f : 0.f;
            float dx=rim*hopper_sine(ang), dy=rim*hopper_sine(ang+16384u);
            for (unsigned j=0;j<3;++j) {
                float origin=joint ? FIELD(float,joint,48+4*j) :
                    FIELD(float,model,0xe0+4*j)+(sword ? 46.f : 0.f)*FIELD(float,model,0xd0+4*j);
                path[k][n][j]=origin+dx*FIELD(float,model,0xb0+4*j)+
                    dy*FIELD(float,model,0xd0+4*j);
            }
            charge_camera_offset(actor,9.f,path[k][n]);
        }
        enum WireLineVariant variant=release || loading || latch ? (k ? BRUSH_EMBER : BRUSH_CHARGE) :
            thrust && !red ? BRUSH_EMBER : BRUSH_SEAL;
        set_wire_layer(slot,actor,path[k][0],path[k][12],variant,age);
        if (wire_lines[slot].actor==actor) wire_lines[slot].path=path[k];
    }
}

static void update_blade_flow(Word actor)
{
    advance_seal(actor);
    advance_waves(actor);
}
