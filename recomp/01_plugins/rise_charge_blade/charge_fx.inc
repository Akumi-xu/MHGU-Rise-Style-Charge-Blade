/* The stock 11d3fbc routine only queues GU material presets. Own the
   local CB entry, never touch a foreign actor or the global tint system. */
static void (*native_shield_visual)(Word actor);

static void update_saw_shield_visual(Word actor)
{
    if (!combat_active(actor)) {
        native_shield_visual(actor);
        return;
    }
#ifdef CB_TRACE_SCENE
    ++cb_audit.masked;
#endif
}
static void install_saw_shield_visual(void)
{
    const Word entry = 0x11d3fbc;
    if (FIELD(Word, base, entry) == 0xe92d4830 && FIELD(Word, base, entry + 4) == 0xe24dd008 &&
        FIELD(Word, base, 0x289e04) == 0xe92d41f0)
        forge_hook_create((void *)(uintptr_t)(base + entry), (void *)update_saw_shield_visual,
                          (void **)&native_shield_visual);
}
#include "source_phial_fx.h"

/* Only source timing, eligibility and live equipment transforms enter
   scene requests. No private weapon billboards are attached to joints. */
enum { SHIELD_SPARK,SWORD_CHARGE_SPARK,SAW_POWER,SHIELD_PHIAL,
       SHIELD_PHIAL_EFFECTS=18, CHARGE_GLOW_COUNT=SHIELD_PHIAL+SHIELD_PHIAL_EFFECTS };
static Word charge_glow_actor, charge_glow_manager;
static unsigned charge_glow_area;
/* Both source ribbons follow _j003, a child of the rotating shield joint.
   The GU axe pose carries that joint 180 units from the equipment origin.
   Use its animated centre for the compress/release clips (about 149 units). */
struct SawRimPose { float center[3], x[3], z[3], frame; };

static bool saw_rim_pose(Word actor, struct SawRimPose *pose)
{
    Word model = FIELD(Word, actor, 0x23a4);
    if (!model || FIELD(Word, model, 0x30) != actor) return false;
    unsigned slot = current_blade_slot(actor);
    float center_z = (slot == 40 || slot == 41) ? 148.8f : 180.f;
    float center_y = (slot == 40 || slot == 41) ? -7.f : 0.f;
    Word remap = FIELD(Word, model, 0x498), joints = FIELD(Word, model, 0x494);
    Word rotor = remap && joints && FIELD(uint8_t, remap, 0) == 0 ? joints + 16 : 0;
    float center[3], delta_squared = 0.f;
    for (unsigned i = 0; i < 3; ++i) {
        center[i] = FIELD(float, model, 0xe0 + 4*i) + center_z * FIELD(float, model, 0xd0 + 4*i) +
            center_y * FIELD(float, model, 0xc0 + 4*i);
        if (rotor) {
            float delta = center[i] - FIELD(float, rotor, 48 + 4*i);
            delta_squared += delta * delta;
        }
    }
    /* During model binding the joint palette can still hold its rest pose. */
    bool posed = rotor && delta_squared < 80.f * 80.f;
    unsigned clip = FIELD(uint16_t, model, MAIN_MOTION);
    /* GU stores the local clip index on the model, not the hunter's
       0x500-prefixed motion. The joint palette already includes the spin. */
    clip &= 0xff;
    bool turning = posed && (clip==SAW_LOOP || clip==SAW_COAST || clip==40 || clip==41);
    pose->frame = turning ? 0.f : slot == 40 || SHIELD_WINDOW(actor, saw_ribbon_windows) ?
        FIELD(float, actor, MAIN_FRAME) : saw_visual_frame;
    for (unsigned i = 0; i < 3; ++i) {
        pose->center[i] = posed ? FIELD(float, rotor, 48 + 4*i) : center[i];
        pose->x[i] = turning ? FIELD(float, rotor, 4*i) : FIELD(float, model, 0xb0 + 4*i);
        pose->z[i] = turning ? FIELD(float, rotor, 32 + 4*i) : FIELD(float, model, 0xd0 + 4*i);
    }
    return true;
}
static bool shield_phial_loaded(Word actor)
{
    if (axe_active(actor) && (axe_move == AXE_ELEMENT_ONE || axe_move == AXE_ELEMENT_TWO)) return axe_loaded;
    if (release_active(actor) && (release_stage == RELEASE_AED || release_stage == RELEASE_SAED)) return release_loaded;
    return FIELD(uint8_t, actor, LOADED_PHIALS) != 0;
}

static int shield_phial_family(Word actor, bool red, float frame)
{
    /* Expansion attacks pay on entry. In particular a last phial must
       stay visible after the HUD reaches zero. MOT659 is the held pause. */
    if (expansion_bound(actor)) {
        if (!ex.loaded) return -1;
        unsigned move=ex_move_kind(ex.mot);
        if (move==1) return frame>=46.f && frame<93.f ? 0 : -1;
        if (move) return frame>=19.f && frame<66.f ? 0 : -1;
        if (ex.mot==646) return frame<97.f ? 0 : -1;
        if (ex.mot==631) return frame<70.f ? 0 : -1;
    }
    unsigned slot = current_blade_slot(actor);
    for (unsigned i = 0; i < sizeof(shield_phial_windows) / sizeof(*shield_phial_windows); ++i) {
        if (slot != shield_phial_windows[i].slot || frame < shield_phial_windows[i].first ||
                frame >= shield_phial_windows[i].end) continue;
        if (shield_phial_windows[i].needs_bottle ? !shield_phial_loaded(actor) : !red) continue;
        return shield_phial_windows[i].family;
    }
    return -1;
}

static void enable_shield_phial(Word actor, bool red, float frame, bool enabled[])
{
    int family=shield_phial_family(actor,red,frame);
    if (family<0) return;
    Word equip=FIELD(Word,actor,EQUIP_RECORD);
    if (!equip) return;
    unsigned type=0;
    if (FIELD(int16_t,equip,0x356)) {
        Call property=(Call)(uintptr_t)FIELD(Word,FIELD(Word,actor,0),0x15c);
        unsigned element=property(actor,17,0,0);
        if (element<=5) type=element;
    }
    unsigned offset=(unsigned)family*6;
    if (offset+type>=SHIELD_PHIAL_EFFECTS) offset=0;
    enabled[SHIELD_PHIAL+offset+type]=true;
    /* The second MOT631 group, 4776..4781, shares the element filter
       but is present only across the outgoing swing, not the entire hold. */
    if (frame>=50.f && frame<70.f && expansion_bound(actor) && ex.mot==631 &&
        12+type<SHIELD_PHIAL_EFFECTS) enabled[SHIELD_PHIAL+12+type]=true;
}
static Word shield_effect_joint(Word model, unsigned bone)
{
    Word palette = FIELD(Word, model, 0x494), remap = FIELD(Word, model, 0x498);
    unsigned mapped = remap ? FIELD(uint8_t, remap, bone) : 255;
    Word joint = palette && mapped <= 2 ? palette + mapped * 160 + 16 : 0;
    if (!joint) return 0;
    float distance = 0.f;
    for (unsigned i = 0; i < 3; ++i) {
        float delta = FIELD(float, joint, 48 + 4*i) - FIELD(float, model, 0xe0 + 4*i);
        distance += delta * delta;
    }
    return distance < 260.f * 260.f ? joint : 0;
}

#include "discharge_rotor.inc"
#include "weapon_scene.inc"

/* Program 150:60, part 0x100. The default GU routine is always
   suppressed for this hunter. Vanish can run only on that same model. */
static void cb_shield_material(Word actor)
{
    static struct {
        Word actor,manager,model;
        unsigned area;
        float age,release;
    } active;
    Word model=actor?FIELD(Word,actor,0x23a4):0;
    if (!model || !wire_manager || !cb_relink_v1[8] || !(FIELD(uint8_t,actor,DRAWN)&1) ||
        FIELD(Word,model,0x30)!=actor) {
#ifdef CB_TRACE_SCENE
        if(active.actor && actor)cb_native(CB_AUDIT_RIM,actor,active.model,0);
#endif
        active.actor=0;
        return;
    }
    unsigned area=FIELD(uint8_t,actor,ROLL_AREA);
    bool red=FIELD(Word,actor,SHIELD_CHARGE)==RED_SHIELD && FIELD(float,actor,SHIELD_TIME)>0.f;
    if (active.actor!=actor || active.manager!=wire_manager || active.model!=model ||
        active.area!=area || (red && active.release>0.f)) {
        active.actor=0;
        if (!red) return;
        active=(__typeof__(active)){actor,wire_manager,model,area,0.f,0.f};
#ifdef CB_TRACE_SCENE
        cb_native(CB_AUDIT_RIM,actor,model,1);
#endif
    } else {
        float step=cb_passive_step(actor);
        active.age+=step;
        if (active.age>=7000.f) active.age-=6930.f;
        if (!red && (active.release+=step)>=8.f) {
#ifdef CB_TRACE_SCENE
            cb_native(CB_AUDIT_RIM,actor,model,2);
#endif
            active.actor=0;
            return;
        }
    }
    Word cameras=FIELD(Word,base,0x184d750);
    Word view=cameras?FIELD(Word,cameras,0x54):0;
    if (view && FIELD(Word,view,0x85c)==actor) {
        CbRimRequest p={model,active.age,active.release,CBX_RED_SHIELD};
        cb_native(CB_RIM_DRAW,actor,(Word)(uintptr_t)&p,view);
    }
}

static void update_charge_glows(Word actor)
{
    Word manager = FIELD(Word, base, 0x18509e8);
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    bool same_view = charge_glow_manager == manager && (!actor || area == charge_glow_area);
    bool same_hunter = charge_glow_actor == actor && same_view;
    charge_glow_actor = actor;
    charge_glow_manager = manager;
    charge_glow_area = area;
    bool ready=actor && manager && wire_manager==manager;
    bool drawn = ready && (FIELD(uint8_t, actor, DRAWN) & 1);
    bool spark = drawn && SHIELD_WINDOW(actor, shield_spark_windows);
    bool charge_spark = drawn && SOURCE_SWORD_CHARGE_SPARK && SHIELD_WINDOW(actor, sword_charge_spark_windows);
    /* 50:503, including the F5-26 lead-in on 104 / 301 / 302. */
    bool enabled[CHARGE_GLOW_COUNT] = {
        [SHIELD_SPARK] = spark, [SWORD_CHARGE_SPARK] = charge_spark,
    };
    bool red = drawn && FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f;
    bool sword = drawn && FIELD(Word,actor,CB_FORM);
    float f = drawn ? FIELD(float,actor,MAIN_FRAME) : 0.f;
    bool release_spin = drawn && discharge_rotor_active(actor);
    enabled[SAW_POWER] = drawn && !sword && !release_spin && saw_driven(actor) && saw_teeth_visible(actor);
    if (drawn) enable_shield_phial(actor,red,f,enabled);
    cb_weapon_layers(actor,drawn,same_hunter,enabled,f);
}

static struct AttachedPhialBuildup {
    Word actor, shell, setup, manager;
    unsigned area, layer;
    unsigned scene_seed;
    float age;
    bool pending;
} attached_phial_buildups[8];
static void clear_attached_phial_buildup(struct AttachedPhialBuildup *buildup)
{
    buildup->shell=0;
}
static void stop_attached_phial_buildup(Word shell)
{
    if (!shell) return;
    for (unsigned i = 0; i < sizeof(attached_phial_buildups) / sizeof(*attached_phial_buildups); ++i)
        if (attached_phial_buildups[i].shell == shell) clear_attached_phial_buildup(&attached_phial_buildups[i]);
}

static bool attached_phial_buildup_valid(const struct AttachedPhialBuildup *buildup)
{
    return FIELD(Word, buildup->shell, 0) == base + ATTACHED_PHIAL_VTABLE &&
        FIELD(Word, buildup->shell, PHIAL_SETUP) == buildup->setup;
}

static void start_attached_phial_buildup(Word actor, Word shell)
{
    Word equip = FIELD(Word, actor, EQUIP_RECORD);
    if (!wire_manager || wire_manager!=FIELD(Word,base,0x18509e8)) return;
    unsigned kind=equip && FIELD(int16_t,equip,0x356);
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    if (!setup) return;
    if (!cb_relink_v1[8]) return;
    for (unsigned i = 0; i < sizeof(attached_phial_buildups) / sizeof(*attached_phial_buildups); ++i) {
        struct AttachedPhialBuildup *buildup = &attached_phial_buildups[i];
        if (buildup->shell) continue;
        /* The shell factory can run after the host closes this scene.
           Keep the binding, not a stale copy of the moving impact. The
           normal weapon pass samples its first valid position at age 0. */
        *buildup=(struct AttachedPhialBuildup){.actor=actor,.shell=shell,.setup=setup,.manager=wire_manager,
            .area=FIELD(uint8_t,actor,ROLL_AREA),.layer=kind,.scene_seed=next_effect_seed(),.pending=true};
        return;
    }
}
static void update_attached_phial_buildup(Word actor)
{
    Word manager = FIELD(Word, base, 0x18509e8);
    for (unsigned i = 0; i < sizeof(attached_phial_buildups) / sizeof(*attached_phial_buildups); ++i) {
        struct AttachedPhialBuildup *buildup = &attached_phial_buildups[i];
        if (!buildup->shell) continue;
        if (actor != buildup->actor || buildup->manager != manager ||
            buildup->area != FIELD(uint8_t, actor, ROLL_AREA) ||
            !attached_phial_buildup_valid(buildup) ||
            (!buildup->pending && (buildup->age+=cb_passive_step(actor))>=20.f)) {
            clear_attached_phial_buildup(buildup);
            continue;
        }
        CbWeaponRequest fx=cb_at(CB_SCENE_PHIAL,buildup->layer,
            (const float *)(uintptr_t)(buildup->shell+0x40),buildup->scene_seed,buildup->age);
        bool first=buildup->pending;
        buildup->pending=false;
        if (!cb_weapon_request(actor,&fx) && first) clear_attached_phial_buildup(buildup);
    }
}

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

static struct PhialVisual {
    Word actor, manager;
    unsigned area;
    float position[3], delay;
} pending_phial_visuals[PIN_STACK_SLOTS + 12];

static void schedule_water_lens(Word actor,const float center[3])
{
    if (!wire_handle) return;
    for (unsigned i = 0; i < sizeof(pending_phial_visuals) / sizeof(*pending_phial_visuals); ++i) {
        struct PhialVisual *visual = &pending_phial_visuals[i];
        if (visual->actor) continue;
        *visual=(struct PhialVisual){actor,wire_manager,FIELD(uint8_t,actor,ROLL_AREA),
            {center[0],center[1],center[2]},(float)source_phial_delays[2]};
        return;
    }
}
static void update_phial_visuals(Word actor)
{
    Word manager = FIELD(Word, base, 0x18509e8);
    for (unsigned i = 0; i < sizeof(pending_phial_visuals) / sizeof(*pending_phial_visuals); ++i) {
        struct PhialVisual *visual = &pending_phial_visuals[i];
        if (!visual->actor) continue;
        if (visual->actor != actor || visual->manager != manager || wire_manager != manager ||
                visual->area != FIELD(uint8_t, actor, ROLL_AREA)) {
            visual->actor = 0;
            continue;
        }
        visual->delay -= FIELD(float, actor, 0x1c);
        if (visual->delay <= 0.f) {
            emit_group2_fx(actor,wire_handle,visual->position,WATER_LENS_UID);
            visual->actor = 0;
        }
    }
}
static bool show_phial_visual(Word actor, const float at[3], enum PhialProfile profile)
{
    float ground[3];
    if (actor && profile >= PHIAL_SAED_IMPACT && profile <= PHIAL_SAED_COUNTER_ELEMENT) {
        ground[0]=at[0]; ground[2]=at[2];
        ground[1]=phial_floor(actor,at[0],at[1],at[2]);
        at=ground;
    }
    if (!actor) return false;
    bool water=false;
    if(cb_at_burst(actor,at,profile,&water)){
        if(water){
            /* 250:212/222/232/602 retain their EFX rim, dust and arcs.
               Their two Distortion nodes were excluded at conversion.
               Submit just the existing refractive column once. */
            bool large=profile==PHIAL_SAED_ELEMENT||profile==PHIAL_SAED_COUNTER_ELEMENT||
                       profile==PHIAL_AIRDASH_ELEMENT;
            float center[3]={at[0],at[1]+(large?128.f:0.f),at[2]};
            schedule_water_lens(actor,center);
        }
        return true;
    }
    return false;
}


