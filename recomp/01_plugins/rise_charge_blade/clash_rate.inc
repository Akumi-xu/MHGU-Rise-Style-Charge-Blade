/* AED/Follow-up AED only. The monster's actual GU reaction distinguishes
   a stagger from a contact. Never capture an active saw/native slowdown. */
static struct {
    Word actor;
    unsigned slot;
    float original, applied, age;
    bool stagger;
} clash_rate;

static void end_clash_rate(Word actor)
{
    if (!actor || actor != clash_rate.actor) return;
    if (FIELD(float,actor,PLAYER_MOTION_RATE)==clash_rate.applied)
        FIELD(float,actor,PLAYER_MOTION_RATE)=clash_rate.original;
    if (FIELD(float,actor,MAIN_MOTION_RATE)==clash_rate.applied)
        FIELD(float,actor,MAIN_MOTION_RATE)=clash_rate.original;
    clash_rate.actor=0;
}

static void tick_clash_rate(Word actor)
{
    if (!actor || clash_rate.actor!=actor) {
        clash_rate.actor=0;
        return;
    }
    float age=clash_rate.age;
    float duration=clash_rate.stagger ? 7.f : 3.f;
    if (age>=duration || current_blade_slot(actor)!=clash_rate.slot ||
        FIELD(float,actor,MAIN_FRAME)<clash.frame || saw_attack_actor==actor ||
        FIELD(float,actor,PLAYER_MOTION_RATE)!=clash_rate.applied ||
        FIELD(float,actor,MAIN_MOTION_RATE)!=clash_rate.applied) {
        end_clash_rate(actor);
        return;
    }
    float t=age/duration;
    float first=clash_rate.stagger ? .12f : .45f;
    float scale=first+(1.f-first)*t*t*(3.f-2.f*t);
    clash_rate.applied=clash_rate.original*scale;
    FIELD(float,actor,PLAYER_MOTION_RATE)=clash_rate.applied;
    FIELD(float,actor,MAIN_MOTION_RATE)=clash_rate.applied;
    clash_rate.age+=cb_passive_step(actor);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] Clash rate slot %u stagger %u F%.2f scale %.2f",clash_rate.slot,
        clash_rate.stagger,(double)FIELD(float,actor,MAIN_FRAME),(double)scale);
#endif
}

static void begin_clash_rate(Word actor,bool stagger)
{
    float rate=FIELD(float,actor,PLAYER_MOTION_RATE);
    if (saw_attack_actor==actor || !(rate>=.95f && rate<=2.f) ||
        FIELD(float,actor,MAIN_MOTION_RATE)!=rate) return;
    clash_rate=(__typeof__(clash_rate)){actor,clash.slot,rate,rate,0.f,stagger};
}
