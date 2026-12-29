/* The imported carriers have no GU animation sound records. The foot keys
 * 141874946 and 1955087591 land on GU joints 16 and 19 respectively.
 * GU resolves the hunter, equipment, material, position and voice variant. */
enum { STEP_AXE = 0, STEP_WALK = 1, STEP_RUN = 2 };
struct BladeStepTrack { uint8_t gait; int16_t time[6]; };
/* Signed hundredths of an animation frame. The sign selects the joint. */
#define J16(f) ((int)((f)*100+.5))
#define J19(f) (-J16(f))
static const struct BladeStepTrack blade_steps[] = {
    [238] = {STEP_AXE,  {J19(5),J16(21)}},
    [276] = {STEP_RUN,  {J19(8),J16(25)}},
    [347] = {STEP_RUN,  {J16(18),J19(44)}},
    [348] = {STEP_RUN,  {J19(11),J16(36),J19(57)}},
    [349] = {STEP_RUN,  {J16(14),J19(39),J16(62)}},
    [350] = {STEP_RUN,  {J19(13),J16(38),J19(62)}},
    [352] = {STEP_AXE,  {J19(8),J16(22)}},
    [353] = {STEP_AXE,  {J19(10),J16(27)}},
    [354] = {STEP_AXE,  {J19(12),J16(26)}},
    [355] = {STEP_AXE,  {J19(14),J16(30)}},
    [356] = {STEP_AXE,  {J19(12)}},
    [357] = {STEP_AXE,  {J16(19),J19(52)}},
    /* Only the first contact of a directional start precedes the loop.
       Stop slots 367..371 already have material cues of their own. */
    [362] = {STEP_RUN,  {J16(19)}},
    [363] = {STEP_RUN,  {J19(21)}},
    [364] = {STEP_RUN,  {J16(19),J19(45)}},
    [365] = {STEP_RUN,  {J16(19),J19(44)}},
    [366] = {STEP_WALK, {J16(21),J19(57)}},
    [372] = {STEP_WALK, {J16(22)}},
    [373] = {STEP_WALK, {J19(30)}},
    [374] = {STEP_WALK, {J19(18),J16(44),J19(78)}},
    [375] = {STEP_WALK, {J16(18),J19(44),J16(78)}},
    [376] = {STEP_RUN,  {J16(18)}},
    [377] = {STEP_RUN,  {J16(16)}},
    [378] = {STEP_RUN,  {J16(20)}},
    [379] = {STEP_RUN,  {J16(24)}},
    [380] = {STEP_RUN,  {J19(19)}},
    [381] = {STEP_RUN,  {J19(17)}},
    [382] = {STEP_RUN,  {J19(17)}},
    [383] = {STEP_RUN,  {J19(16)}},
    [384] = {STEP_WALK, {J16(22)}},
    [385] = {STEP_WALK, {J16(21)}},
    [386] = {STEP_WALK, {J16(22)}},
    [387] = {STEP_WALK, {J16(22)}},
    [388] = {STEP_WALK, {J19(30)}},
    [389] = {STEP_WALK, {J19(29)}},
    [390] = {STEP_WALK, {J19(26)}},
    [391] = {STEP_WALK, {J19(23)}},
    [392] = {STEP_RUN,  {J16(17),J19(42)}},
    [393] = {STEP_RUN,  {J16(17),J19(43)}},
    [394] = {STEP_RUN,  {J16(19),J19(44),J16(71),J19(93)}},
    [395] = {STEP_RUN,  {J16(19),J19(44)}},
    /* Expansion MOT630..659, and the guard counter MOT409. Keep only
       authored foot contacts, never a generic movement or armor sound. */
    [432] = {STEP_RUN,  {J19(23),J16(33)}},
    [433] = {STEP_AXE,  {J16(12),J19(29),J16(75),J16(113),J19(182),J16(196)}},
    [434 ... 437] = {STEP_AXE,{J19(33)}},
    [438] = {STEP_AXE,  {J19(19),J16(21)}},
    [439] = {STEP_AXE,  {J16(15),J19(22)}},
    [440] = {STEP_AXE,  {J19(15),J16(22)}},
    [441] = {STEP_AXE,  {J16(8),J19(15)}},
    [443] = {STEP_RUN,  {J16(5.37),J19(14.32)}},
    [445] = {STEP_RUN,  {J19(5.47),J16(17.2)}},
    [446] = {STEP_RUN,  {J19(5.47),J16(19.6)}},
    [447] = {STEP_RUN,  {J19(3.33),J16(7.33)}},
    [448] = {STEP_AXE,  {J19(35),J16(86)}},
    [449 ... 450] = {STEP_AXE,{J19(9)}},
    [451 ... 458] = {STEP_AXE,{J19(33)}},
    [461] = {STEP_AXE,  {J16(25),J19(32)}},
    [462] = {STEP_AXE,  {J19(24),J16(45)}},
};
#undef J16
#undef J19

static void update_blade_steps(Word actor, unsigned slot, float frame)
{
    static Word owner;
    static unsigned previous,area;
    static float last,cooldown;
    if (!actor || !native_terrain_sound || slot>=sizeof(blade_steps)/sizeof(*blade_steps) ||
        !blade_steps[slot].time[0] || (slot>=432 ? !expansion_bound(actor) :
        slot>=362 ? !field_gait_bound(actor) : !has_drawn_walk(actor))) {
        owner=0;
        return;
    }
    const struct BladeStepTrack *track=&blade_steps[slot];
    unsigned here=FIELD(uint8_t,actor,ROLL_AREA);
    float dt=FIELD(float,actor,0x1c);
    bool fresh=owner!=actor || area!=here;
    if (fresh) cooldown=0.f;
    if (cooldown>0.f && dt>0.f) cooldown-=dt;
    /* Loops wrap through zero. A stance change may instead enter halfway
       through a cycle, or resume a paid attack after a delay. */
    if (fresh || previous!=slot || frame+.01f<last) {
        last=frame<=dt+.01f ? -1.f : frame-.01f;
        /* The shortened sword stop enters with joint 19 already planted.
           Catch only that footfall, keeping the shared step cooldown.
           Ledge clips sharing 276 fail has_drawn_walk above. */
        if (slot==276 && frame>=SWORD_STOP_ENTRY && frame<=SWORD_STOP_ENTRY+dt+.01f)
            last=-1.f;
    }
    owner=actor;
    area=here;
    previous=slot;
    for (unsigned i=0;i<6 && track->time[i];++i) {
        int key=track->time[i];
        float at=(key<0 ? -key : key)*.01f;
        if (last>=at || frame<at || cooldown>0.f) continue;
        Word manager=FIELD(Word,base,0x1896f5c);
        if (!manager) break;
        unsigned joint=key<0 ? 19 : 16;
        native_terrain_sound(manager,actor,0,joint,0,NATIVE_MATERIAL_FAMILY,track->gait);
        /* A run/dash swap can cross the same contact on adjacent ticks. */
        cooldown=slot>=432 ? 2.f : 8.f;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] Ground step slot %u F%.1f joint %u gait %u material %u",
            slot,(double)frame,joint,track->gait,FIELD(uint8_t,actor,NATIVE_FOOTSTEP_MATERIAL));
#endif
    }
    last=frame;
}
