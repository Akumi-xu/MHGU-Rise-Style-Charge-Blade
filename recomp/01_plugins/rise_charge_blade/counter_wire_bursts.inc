/* Counter Peak Performance 9102. The four emitters share the right weapon mount
   at birth and keep their particles in world space for the source lifetime. */
enum { CPP_RING_END=54 };
static struct {
    Word actor, manager;
    unsigned area, serial;
    float frame;
    bool casting;
} counter_bursts;

static void seed_cpp_success(Word actor)
{
    Word shield=FIELD(Word,actor,0x23a4);
    float mount[3];
    if (shield && FIELD(Word,shield,0x30)==actor) {
        for (unsigned i=0;i<3;++i)
            mount[i]=FIELD(float,shield,0xe0+4*i)+32.f*FIELD(float,shield,0xd0+4*i);
    } else if (!counter_wire_mount(actor,mount)) return;
    begin_cpp_quads(actor,mount);
}

static void update_counter_bursts(Word actor)
{
    Word manager = actor ? FIELD(Word, base, 0x18509e8) : 0;
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    bool casting = actor && counter_wire_guard(actor);
    float frame = actor ? FIELD(float, actor, MAIN_FRAME) : 0.f;
    static unsigned prior_serial;
    static bool confirmed;
    update_cpp_quads(actor);
    bool playing=manager && actor==counter_actor && counter_phase==COUNTER_SUCCESS &&
        frame>=10.f && FIELD(uint16_t,actor,MAIN_MOTION)==0x500+COUNTER_SUCCESS_SLOT;
    if (playing && (!confirmed || prior_serial!=counter_serial)) {
        prior_serial=counter_serial;
        seed_cpp_success(actor);
    }
    confirmed=playing;
    if (!counter_bursts.actor && (!casting || frame >= CPP_RING_END)) return;
    if (counter_bursts.actor != actor || counter_bursts.manager != manager || counter_bursts.area != area ||
        (casting && (!counter_bursts.casting || frame + 1.f < counter_bursts.frame))) {
        counter_bursts.frame = 0.f;
        counter_bursts.actor = casting ? actor : 0;
        counter_bursts.manager = manager;
        counter_bursts.area = area;
        ++counter_bursts.serial;
    }
    counter_bursts.casting = casting;
    if (!counter_bursts.actor) return;
    float previous = counter_bursts.frame;
    counter_bursts.frame = casting ? frame : previous + FIELD(float, actor, 0x1c);
    if (counter_bursts.frame >= CPP_RING_END) {
        if (!casting) counter_bursts.actor=0;
        return;
    }
    float mount[3];
    bool have_mount = casting && counter_wire_mount(actor, mount);
    if (cb_relink_v1[8]) {
        CbSceneRequest req={.kind=CB_SCENE_WIRE,.seed=counter_bursts.serial,
                            .age=counter_bursts.frame,.scale=78.f,.variant=have_mount};
        if (have_mount) for (unsigned k=0;k<3;k++) req.center[k]=mount[k];
        cb_scene(actor,&req);
    }
}
