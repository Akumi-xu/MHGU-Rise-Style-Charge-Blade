/* 50:70 -> 40_0002 + 00_9130 at F10. The portable scene owns all
   luminous layers. The sole GU request is the existing distortion sampler. */
enum { CPP_EXTRA_END=102, CPP_LENS_END=9 };
static unsigned cpp_seed;
static struct {
    Word actor,manager,proof,child;
    unsigned area;
    float center[3],age,step;
    bool native_scene,issued;
} cpp_cloud;

static Word cpp_lens_effect(void)
{
    if (!cpp_cloud.actor || cpp_cloud.manager!=FIELD(Word,base,0x18509e8) ||
        cpp_cloud.age>=CPP_LENS_END) return 0;
    if (cpp_cloud.proof) {
        cpp_cloud.child=wirebug_child(cpp_cloud.proof,cpp_lens_resource);
        if (cpp_cloud.child) cpp_cloud.proof=0;
    }
    return cpp_cloud.child;
}

static void clear_cpp_quads(void)
{
    Word child=cpp_lens_effect();
    if (child) finish_wirebug_child(child,cpp_lens_resource);
    cpp_cloud=(__typeof__(cpp_cloud)){0};
}

static void update_cpp_quads(Word actor)
{
    if (!cpp_cloud.actor) return;
    cpp_cloud.age+=cpp_cloud.step;
    if (actor!=cpp_cloud.actor || cpp_cloud.manager!=FIELD(Word,base,0x18509e8) ||
        cpp_cloud.area!=FIELD(uint8_t,actor,ROLL_AREA) || cpp_cloud.age>=CPP_EXTRA_END) {
        clear_cpp_quads();
        return;
    }
    cpp_cloud.native_scene=false;
    if (cb_relink_v1[8]) {
        CbSceneRequest req={.kind=CB_SCENE_CHARGE,.seed=cpp_seed,.age=cpp_cloud.age,.scale=100.f};
        Word shield=FIELD(Word,actor,0x23a4);
        if (shield && FIELD(Word,shield,0x30)!=actor) shield=0;
        for (unsigned i=0;i<3;i++) {
            req.center[i]=cpp_cloud.center[i];
            req.attach[i]=shield ? FIELD(float,shield,0xe0+4*i)+32.f*FIELD(float,shield,0xd0+4*i) : req.center[i];
        }
        cpp_cloud.native_scene=cb_scene(actor,&req);
    }
    if (!cpp_cloud.issued && cpp_cloud.native_scene && cpp_cloud.age<CPP_LENS_END &&
        lens_handle && cpp_lens_resource && wire_manager==cpp_cloud.manager) {
        cpp_cloud.issued=true;
        cpp_cloud.proof=emit_group2_fx(actor,lens_handle,cpp_cloud.center,CPP_LENS_UID);
    }
    cpp_cloud.step=cb_passive_step(actor);
}

static void begin_cpp_quads(Word actor, const float point[3])
{
    clear_cpp_quads();
    ++cpp_seed;
    cpp_cloud.actor=actor;
    cpp_cloud.area=FIELD(uint8_t,actor,ROLL_AREA);
    cpp_cloud.manager=FIELD(Word,base,0x18509e8);
    for (unsigned i=0; i<3; ++i) cpp_cloud.center[i]=point[i];
    update_cpp_quads(actor);
}

static bool cpp_lens_position(Word effect, float world[3], float scale[2])
{
    if (!cpp_cloud.native_scene || cpp_lens_effect()!=effect) return false;
    for (unsigned j=0;j<3;j++) world[j]=cpp_cloud.center[j];
    /* Original 40_0002 lens growth (2, .96) in the GU distortion atlas. */
    float t=cpp_cloud.age*.9f,step=2.f,radius=0.f;
    while (t>=1.f) { radius+=step; step*=.96f; t-=1.f; }
    scale[0]=.35f+.056f*(radius+t*step);
    return true;
}
