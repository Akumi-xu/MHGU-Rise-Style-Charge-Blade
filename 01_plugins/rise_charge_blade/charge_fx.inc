/* GU type-0 light on equipment and at committed SAED shell positions. */
struct ChargeGlow {
    Word proof, effect;
    float age;
#ifdef RISE_CB_TRACE_FEEDBACK
    bool drawn;
#endif
};
enum ChargeGlowIndex {
    SHIELD_SPARK, SWORD_CHARGE_SPARK, SHIELD_POWER, SAW_POWER, MORPH_LOCK, SWORD_IGNITE,
    ROTOR_HOT, ROTOR_RED, EX_FLAME, EX_EMBER, EX_CORE, EX_CHARGE, EX_JET, EX_PULSE,
    EX_CLASH, EX_RING, EX_WAVE, EX_SWITCH, EX_RELEASE, EX_STAGE0, EX_STAGE1, EX_STAGE2,
    EX_STAGE3, EX_STAGE4, EX_STAGE5, EX_STAGE3_RELEASE, SHIELD_PHIAL,
    CHARGE_GLOW_COUNT = SHIELD_PHIAL + SHIELD_PHIAL_EFFECTS };
static struct ChargeGlow charge_glows[CHARGE_GLOW_COUNT];
static Word charge_glow_actor, charge_glow_manager;
static unsigned charge_glow_area;
static float charge_glow_clock;
static void (*native_shield_visual)(Word actor);

static void update_saw_shield_visual(Word actor)
{
    /* Use the same per-frame material queue as GU's red shield. The
       primary model is the sword, the secondary model carries the rotor. */
    typedef void (*WeaponMaterial)(Word, Word, Word, Word, Word);
    WeaponMaterial submit = (WeaponMaterial)(uintptr_t)(base + 0x289e04);
    if (sword_buff_active(actor) && FIELD(Word,actor,CB_FORM) && (FIELD(uint8_t,actor,DRAWN)&1))
        submit(actor, 0, 4, 0x40000400, 1000);
    if (saw_buff_active(actor) && FIELD(Word, actor, SHIELD_CHARGE) != RED_SHIELD)
        submit(actor, 1, 4, 0x40000400, 1000);
    native_shield_visual(actor);
}

static void install_saw_shield_visual(void)
{
    const Word entry = 0x11d3fbc;
    if (FIELD(Word, base, entry) == 0xe92d4830 && FIELD(Word, base, entry + 4) == 0xe24dd008 &&
        FIELD(Word, base, 0x289e04) == 0xe92d41f0)
        forge_hook_create((void *)(uintptr_t)(base + entry), (void *)update_saw_shield_visual,
                          (void **)&native_shield_visual);
}
enum { GLOW_REFRESH_FRAME = 78 };
enum { CHARGE_GLOW_CYCLE = 96, SWORD_ATTACH_FIRST = 12, SWORD_ATTACH_END = 52 };
#include "source_phial_fx.h"

static void charge_camera_offset(Word actor, float distance, float at[3])
{
    Word manager = FIELD(Word, base, 0x184d750);
    Word view = manager ? FIELD(Word, manager, 0x54) : 0;
    if (!view || FIELD(Word, view, 0x85c) != actor) return;
    uint16_t pitch = FIELD(uint16_t, view, 0x9d8);
    uint16_t yaw = FIELD(uint16_t, view, 0x9dc);
    float horizontal = hopper_sine(pitch + 16384u);
    at[0] += distance * horizontal * hopper_sine(yaw);
    at[1] -= distance * hopper_sine(pitch);
    at[2] += distance * horizontal * hopper_sine(yaw + 16384u);
}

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
    charge_camera_offset(actor, 24.f, pose->center);
    return true;
}

static void saw_rim_point(const struct SawRimPose *pose, unsigned vertex, float at[3])
{
    /* Two half-strips meet at vertex 12 and wrap at 24. The short
       trailing flank follows the rotor back from each tooth tip. */
    vertex %= 24;
    uint16_t phase = (uint16_t)(int)((pose->frame - .5f * vertex) * (65536.f / 12.f));
    static const float tooth_radius[] = {72.f, 58.f, 62.f};
    float radius = tooth_radius[vertex % 3];
    float x = radius * hopper_sine(phase + 0x4000u), z = radius * hopper_sine(phase);
    for (unsigned i = 0; i < 3; ++i)
        at[i] = pose->center[i] + x * pose->x[i] + z * pose->z[i];
}

static const struct {
    Word *resource;
    unsigned uid;
} charge_glow_specs[SHIELD_PHIAL] = {
    [SWORD_IGNITE] = {&red_sword_start_resource, RED_SWORD_START_UID},
    [SHIELD_POWER] = {&red_shield_resource, RED_SHIELD_UID},
    [SAW_POWER] = {&saw_rim_resource, SAW_RIM_UID},
    [ROTOR_HOT] = {&rotor_tip_resource[0], ROTOR_HOT_UID},
    [ROTOR_RED] = {&rotor_tip_resource[1], ROTOR_RED_UID},
    [MORPH_LOCK] = {&lock_flash_resource, LOCK_FLASH_UID},
    [SHIELD_SPARK] = {&shield_spark_resource, SHIELD_SPARK_UID},
    [SWORD_CHARGE_SPARK] = {&sword_charge_spark_resource, SWORD_CHARGE_SPARK_UID},
    [EX_FLAME] = {&expansion_lights[0],0x3f20},
    [EX_EMBER] = {&expansion_lights[1],0x3f21},
    [EX_CORE] = {&expansion_lights[2],0x3f22},
    [EX_CHARGE] = {&expansion_lights[3],0x3f23},
    [EX_JET] = {&expansion_lights[4],0x3f24},
    [EX_PULSE] = {&expansion_lights[5],0x3f25},
    [EX_CLASH] = {&expansion_lights[6],0x3f26},
    [EX_RING] = {&expansion_lights[7],0x3f27},
    [EX_WAVE] = {&expansion_lights[8],0x3f28},
    [EX_SWITCH] = {&expansion_lights[9],0x3f29},
    [EX_RELEASE] = {&expansion_lights[10],0x3f2a},
    [EX_STAGE0] = {&expansion_lights[11],0x3f2b},
    [EX_STAGE1] = {&expansion_lights[12],0x3f2c},
    [EX_STAGE2] = {&expansion_lights[13],0x3f2d},
    [EX_STAGE3] = {&expansion_lights[14],0x3f2e},
    [EX_STAGE4] = {&expansion_lights[15],0x3f2f},
    [EX_STAGE5] = {&expansion_lights[16],0x3f30},
    [EX_STAGE3_RELEASE] = {&expansion_lights[17],0x3f31},
};

static bool source_sword_charge_spark_ready(void)
{
    return SOURCE_SWORD_CHARGE_SPARK && native_wirebug_glow_draw && wire_handle &&
        (sword_charge_spark_resource || shield_spark_resource) &&
        wire_manager == FIELD(Word, base, 0x18509e8);
}

static Word charge_glow_resource(unsigned index)
{
    if (index == SWORD_CHARGE_SPARK && !sword_charge_spark_resource) return shield_spark_resource;
    return index < SHIELD_PHIAL ? *charge_glow_specs[index].resource : shield_phial_resource[index - SHIELD_PHIAL];
}

static bool is_equipment_light(Word resource)
{
    for (unsigned i = 0; i < CHARGE_GLOW_COUNT; ++i)
        if (charge_glow_resource(i) == resource) return true;
    return false;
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

static Word charge_glow_child(struct ChargeGlow *glow, Word resource)
{
    if (glow->proof) {
        Word child = wirebug_child(glow->proof, resource);
        if (child) {
            glow->effect = child;
            glow->proof = 0;
        }
    }
    return glow->effect;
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
#include "expansion_fx.inc"

static bool charge_light_point(Word actor, unsigned index, float at[3])
{
    if (index>=EX_FLAME && index<SHIELD_PHIAL) return ex_light_position(actor,index,at);
    Word model = FIELD(Word, actor, index == SWORD_CHARGE_SPARK || index == SWORD_IGNITE ? 0x23a0 : 0x23a4);
    if (!model || FIELD(Word, model, 0x30) != actor) return false;
    if (index == ROTOR_HOT || index == ROTOR_RED)
        return discharge_rotor_points(actor,index-ROTOR_HOT,at,0);
    if (index == SWORD_IGNITE) {
        float f=FIELD(float,actor,MAIN_FRAME)-SWORD_ATTACH_FIRST;
        for (unsigned i=0;i<3;++i)
            at[i]=FIELD(float,model,0xe0+4*i)+(29.f+2.65f*f)*FIELD(float,model,0xd0+4*i);
        charge_camera_offset(actor,4.f,at);
        return true;
    }
    if (index == SAW_POWER) {
        struct SawRimPose pose;
        if (!saw_rim_pose(actor,&pose)) return false;
        for (unsigned i=0; i<3; ++i) at[i]=pose.center[i];
        return true;
    }
    if (index == SWORD_CHARGE_SPARK) {
        float length = 0.f;
        if (sword_charge_spark_resource) {
            if (!SHIELD_WINDOW(actor, sword_charge_spark_windows)) return false;
            const struct ShieldFxWindow *window = &sword_charge_spark_windows[current_blade_slot(actor)];
            float t = (FIELD(float, actor, MAIN_FRAME) - window->first) / (window->end - window->first);
            length = 29.f + 157.f * t;
        }
        for (unsigned i = 0; i < 3; ++i)
            at[i] = FIELD(float, model, 0xe0 + 4*i) + length * FIELD(float, model, 0xd0 + 4*i);
        if (sword_charge_spark_resource) charge_camera_offset(actor, 46.f, at);
        return true;
    }
    if (index == SHIELD_SPARK || index == SHIELD_POWER || index == MORPH_LOCK || index >= SHIELD_PHIAL) {
        /* Child 91, _j002 (spark) or _j004 (phial). The GU shield merges
           the first into its rotor and maps _j004 to the second wing. */
        Word joint = shield_effect_joint(model, index < SHIELD_PHIAL ? 0 : 2);
        Word axes = joint ? joint : model + 0xb0;
        for (unsigned i = 0; i < 3; ++i) at[i] = FIELD(float, axes, 48 + 4*i);
        if (index >= SHIELD_PHIAL) {
            const struct ShieldPhialFx *fx = &shield_phial_fx[index - SHIELD_PHIAL];
            for (unsigned i = 0; i < 3; ++i)
                at[i] += fx->x * FIELD(float, axes, 4*i) + fx->z * FIELD(float, axes, 32 + 4*i);
        }
        charge_camera_offset(actor, 23.f, at);
        return true;
    }
    return false;
}

static bool charge_glow_position(Word effect, Word resource, float at[3], float scale[2])
{
    if (!charge_glow_actor || charge_glow_manager != FIELD(Word, base, 0x18509e8)) return false;
    for (unsigned i = 0; i < CHARGE_GLOW_COUNT; ++i) {
        struct ChargeGlow *glow = &charge_glows[i];
        if (charge_glow_resource(i) != resource || charge_glow_child(glow, resource) != effect) continue;
        bool visible = charge_light_point(charge_glow_actor, i, at);
        if (visible && i==SWORD_IGNITE) scale[0]=scale[1]=.54f;
        if (visible && i>=EX_FLAME && i<SHIELD_PHIAL) {
            ex_light_scale(charge_glow_actor,i,scale);
#ifdef RISE_CB_TRACE_FEEDBACK
            if (!glow->drawn) {
                forge_log(1,"[rise-cb] expansion light %u drawn slot %u F%.1f",i-EX_FLAME,
                    current_blade_slot(charge_glow_actor),(double)FIELD(float,charge_glow_actor,MAIN_FRAME));
                glow->drawn=true;
            }
#endif
        }
        if (visible && i == SAW_POWER) {
            /* Edge-on, keep only the two rotating 3D tooth strips. A full
               camera-facing ring would float above the flat of the axe. */
            struct SawRimPose pose;
            float view[3]={0.f,0.f,0.f}, x=0.f, z=0.f;
            charge_camera_offset(charge_glow_actor,1.f,view);
            if (!saw_rim_pose(charge_glow_actor,&pose)) return false;
            for (unsigned axis=0;axis<3;++axis) {
                x+=view[axis]*pose.x[axis];
                z+=view[axis]*pose.z[axis];
            }
            visible=x*x+z*z < .54f;
        }
#ifdef RISE_CB_TRACE_FEEDBACK
        if (visible && i>=SHIELD_PHIAL && !glow->drawn && expansion_bound(charge_glow_actor)) {
            glow->drawn=true;
            forge_log(1,"[rise-cb] phial light %u drawn slot %u F%.1f",i-SHIELD_PHIAL,
                current_blade_slot(charge_glow_actor),(double)FIELD(float,charge_glow_actor,MAIN_FRAME));
        }
        if (visible && i == SWORD_CHARGE_SPARK && !glow->drawn) {
            glow->drawn = true;
            forge_log(1, "[rise-cb] sword charge spark drawn at slot %u F%.1f",
                current_blade_slot(charge_glow_actor), (double)FIELD(float, charge_glow_actor, MAIN_FRAME));
        }
#endif
        return visible;
    }
    return false;
}

#include "native_charge.inc"

static void update_charge_glows(Word actor)
{
    Word manager = FIELD(Word, base, 0x18509e8);
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    bool same_view = charge_glow_manager == manager && (!actor || area == charge_glow_area);
    bool same_hunter = charge_glow_actor == actor && same_view;
    charge_glow_actor = actor;
    charge_glow_manager = manager;
    charge_glow_area = area;
    bool ready = actor && manager && wire_manager == manager && wire_handle && native_wirebug_glow_draw;
    bool drawn = ready && (FIELD(uint8_t, actor, DRAWN) & 1);
    if (!drawn || !same_hunter) charge_glow_clock = 0.f;
    else {
        charge_glow_clock += FIELD(float, actor, 0x1c);
        if (charge_glow_clock >= CHARGE_GLOW_CYCLE) charge_glow_clock -= CHARGE_GLOW_CYCLE;
    }
    bool spark = drawn && SHIELD_WINDOW(actor, shield_spark_windows);
    bool charge_spark = drawn && SOURCE_SWORD_CHARGE_SPARK && SHIELD_WINDOW(actor, sword_charge_spark_windows);
    if (charge_spark && sword_active(actor) &&
        (charge_stage(sword_move) || sword_move==SWORD_TO_CHARGE)) charge_spark=false;
    bool enabled[CHARGE_GLOW_COUNT] = {
        [SHIELD_SPARK] = spark, [SWORD_CHARGE_SPARK] = charge_spark,
    };
    bool red = drawn && FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f;
    bool sword = drawn && FIELD(Word,actor,CB_FORM);
    bool loading = drawn && load_bound(actor) && (load_phase==PRESSURE_START || load_phase==PRESSURE_LOOP ||
        load_phase==LOAD_SAW_START || load_phase==LOAD_SAW_LOOP);
    bool compress = drawn && load_bound(actor) && load_phase == LOAD_NORMAL;
    float f = drawn ? FIELD(float,actor,MAIN_FRAME) : 0.f;
    bool latch = drawn && morph_active(actor) && morph_gp_sound_due(f) && !morph_gp_sound_due(f - 12.f);
    /* Red shield resonance belongs to MOT116 only. It can finish before
       the release, or be followed by MOT117 -> 305 with no sword buff. */
    bool resonance = red && loading && load_phase==PRESSURE_START && f>=85.f && f<97.f;
    bool gp = drawn && morph_recoil_active(actor) && morph_recoil.playing &&
        morph_recoil.counter && f < 12.f;
    bool boost_refill = drawn && (boost_refill_active(actor,f) || saed_reload_cue(actor,f));
    enabled[MORPH_LOCK] = latch || resonance || gp || boost_refill || (compress && f >= 40.f && f < 52.f);
    /* MOT 118 F12 is the authored release cue. Follow the sword, even if
       the player turns on the way out. Stop when the motion is interrupted. */
    enabled[SWORD_IGNITE] = sword && sword_active(actor) && sword_move==SWORD_PRESSURE &&
        pressure_burst_pending && sword_buff_active(actor) && f>=SWORD_ATTACH_FIRST && f<SWORD_ATTACH_FIRST+22;
    /* GU paints both equipment models. No idle facing cards on top. */
    bool release_spin = drawn && discharge_rotor_active(actor);
    enabled[ROTOR_HOT]=enabled[ROTOR_RED]=release_spin;
    enabled[SAW_POWER] = drawn && !sword && !release_spin && saw_driven(actor) && saw_teeth_visible(actor);
    enabled[SHIELD_POWER] = (compress && f>=19.f && f<42.f) || loading;
    if (drawn) ex_light_windows(actor,f,red,enabled);
    cb_weapon_accents(actor,enabled,drawn,same_view,same_hunter,compress,boost_refill,latch,resonance,f);
    tick_arts(actor,drawn,enabled[SAW_POWER],f);
    if (art_mounts[ART_GATHER].proof || art_mounts[ART_WHEEL].uid==FULL_RING ||
        art_mounts[ART_FLARE].proof || (ex.ring && f>=104.f))
        enabled[EX_CORE]=false;
    if (art_mounts[ART_WHEEL].proof) enabled[SAW_POWER]=false;
    if (drawn) enable_shield_phial(actor,red,f,enabled);
    for (unsigned i = 0; i < CHARGE_GLOW_COUNT; ++i) {
        struct ChargeGlow *glow = &charge_glows[i];
        Word resource = charge_glow_resource(i);
        const struct ShieldPhialFx *phial_fx = i < SHIELD_PHIAL ? 0 : &shield_phial_fx[i - SHIELD_PHIAL];
        unsigned refresh = phial_fx ? phial_fx->refresh : GLOW_REFRESH_FRAME;
        bool active = resource && enabled[i];
        bool has_glow = glow->proof || glow->effect;
        if (has_glow && (!same_hunter || !active || glow->age >= refresh)) {
            if (same_view) finish_wirebug_child(charge_glow_child(glow, resource), resource);
            *glow = (struct ChargeGlow){0};
#ifdef RISE_CB_TRACE_FEEDBACK
            if (!active || !same_hunter)
                forge_log(1, "[rise-cb] equipment light %u stopped", i);
#endif
        }
        if (!active) continue;
        if (glow->proof || glow->effect) {
            glow->age += FIELD(float, actor, 0x1c);
        } else {
            float at[3];
            if (!charge_light_point(actor, i, at)) continue;
            unsigned uid = phial_fx ? phial_fx->uid : charge_glow_specs[i].uid;
            if (i == SWORD_CHARGE_SPARK && !sword_charge_spark_resource) uid = SHIELD_SPARK_UID;
            glow->proof = emit_group2_fx(actor, wire_handle, at, uid);
#ifdef RISE_CB_TRACE_FEEDBACK
            if (glow->proof && phial_fx)
                forge_log(1, "[rise-cb] shield phial UID %u slot %u F%.1f bottles %u", uid,
                    current_blade_slot(actor), (double)FIELD(float, actor, MAIN_FRAME),
                    FIELD(uint8_t, actor, LOADED_PHIALS));
            else if (glow->proof)
                forge_log(1, "[rise-cb] equipment light %u at %.1f %.1f %.1f", i,
                    (double)at[0], (double)at[1], (double)at[2]);
#endif
        }
    }
}

static struct AttachedPhialBuildup {
    Word actor, shell, setup, manager, proof;
    unsigned area, layer;
    float age;
#ifdef RISE_CB_TRACE_FEEDBACK
    bool drawn, aed;
#endif
} attached_phial_buildups[8];

static void clear_attached_phial_buildup(struct AttachedPhialBuildup *buildup)
{
    if (buildup->manager == wire_manager && wire_manager == FIELD(Word, base, 0x18509e8)) {
        Word resource = source_body_resources[buildup->layer];
        finish_wirebug_child(wirebug_child(buildup->proof, resource), resource);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] %s buildup ended for %08x at %.1f",
            buildup->aed ? "AED" : "Axe discharge", buildup->shell, (double)buildup->age);
#endif
    }
    *buildup = (struct AttachedPhialBuildup){0};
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
    unsigned layer = equip && FIELD(int16_t, equip, 0x356) ? BODY_SRC_AED_ELEMENT_BUILDUP : BODY_SRC_AED_PHIAL_BUILDUP;
    if (!source_body_resources[layer] || !wire_handle || !native_wirebug_glow_draw ||
        wire_manager != FIELD(Word, base, 0x18509e8)) return;
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    if (!setup) return;
    const float *position = (const float *)(uintptr_t)(shell + 0x40);
    for (unsigned i = 0; i < sizeof(attached_phial_buildups) / sizeof(*attached_phial_buildups); ++i) {
        struct AttachedPhialBuildup *buildup = &attached_phial_buildups[i];
        if (buildup->shell) continue;
        Word proof = emit_group2_fx(actor, wire_handle, position, source_body_fx[layer].uid);
        if (proof) {
            *buildup = (struct AttachedPhialBuildup){.actor = actor, .shell = shell, .setup = setup,
                .manager = wire_manager, .proof = proof, .area = FIELD(uint8_t, actor, ROLL_AREA), .layer = layer};
#ifdef RISE_CB_TRACE_FEEDBACK
            buildup->aed = find_aed_hit(shell) != 0;
#endif
        }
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
            buildup->age >= source_body_fx[buildup->layer].life) {
            clear_attached_phial_buildup(buildup);
            continue;
        }
        buildup->age += FIELD(float, actor, 0x1c);
    }
}

static bool attached_phial_buildup_position(Word effect, Word resource, float point[3])
{
    Word manager = FIELD(Word, base, 0x18509e8);
    for (unsigned i = 0; i < sizeof(attached_phial_buildups) / sizeof(*attached_phial_buildups); ++i) {
        struct AttachedPhialBuildup *buildup = &attached_phial_buildups[i];
        if (!buildup->shell || buildup->manager != manager || source_body_resources[buildup->layer] != resource ||
            wirebug_child(buildup->proof, resource) != effect ||
            !attached_phial_buildup_valid(buildup)) continue;
        for (unsigned axis = 0; axis < 3; ++axis)
            point[axis] = FIELD(float, buildup->shell, 0x40 + 4 * axis);
#ifdef RISE_CB_TRACE_FEEDBACK
        if (!buildup->drawn) {
            buildup->drawn = true;
            forge_log(1, "[rise-cb] %s buildup drawn for %08x UID %u at %.1f %.1f %.1f",
                buildup->aed ? "AED" : "Axe discharge", buildup->shell, source_body_fx[buildup->layer].uid,
                (double)point[0], (double)point[1], (double)point[2]);
        }
#endif
        return true;
    }
    return false;
}

enum { SAED_RESIDUAL_UID = 0x3ed6, SAED_SLAM_UID, SAED_SLAM_RIM_UID, SAED_IGNITION_UID,
       SAED_AIR_CONTACT_UID=0x3edc, SAED_FORK_UID, SAED_RETURN_UID, SAED_ELEMENT_FOOT_UID=0x3ee0, SAED_FLASH_LEAD = 3 };
static struct PhialVisual {
    Word actor, manager;
    unsigned area, uid;
    enum PhialProfile profile;
    float position[3], delay;
} pending_phial_visuals[PIN_STACK_SLOTS + 12];

static bool emit_phial_visual(Word actor, const float at[3], unsigned uid, enum PhialProfile profile)
{
    Word proof = emit_group2_fx(actor, wire_handle, at, uid);
#ifdef RISE_CB_TRACE_FEEDBACK
    if (proof) {
        if (uid>=SAED_SLAM_UID && uid<=SAED_IGNITION_UID) {
            forge_log(1, "[rise-cb] SAED FX %s at %.1f %.1f %.1f", uid==SAED_IGNITION_UID ? "ignition" :
                uid==SAED_SLAM_UID ? "slam" : "rim", (double)at[0],(double)at[1],(double)at[2]);
        } else if (profile >= PHIAL_SAED_IMPACT && profile <= PHIAL_SAED_COUNTER_ELEMENT) {
            bool electric = uid == SAED_GU_ELECTRIC_UID || uid == source_body_fx[BODY_SRC_SAED_IMPACT_ELECTRIC].uid;
            bool foot = uid>SAED_ELEMENT_FOOT_UID && uid<=SAED_ELEMENT_FOOT_UID+5;
            bool fork = uid==SAED_FORK_UID || uid==SAED_RETURN_UID;
            bool residual = uid==SAED_RESIDUAL_UID || uid==SAED_AIR_CONTACT_UID || fork;
            bool elemental = !electric && !residual && uid!=SAED_IMPACT_UID && uid!=SAED_GU_CORE_UID;
            forge_log(1, "[rise-cb] SAED FX %s element %u UID %u at %.1f %.1f %.1f",
                foot ? "foot" : elemental ? "column" : electric ? "electric" : fork ? "fork" : residual ? "residual" : "shock",
                foot ? uid - SAED_ELEMENT_FOOT_UID : elemental ? uid - SAED_ELEMENT_UID : 0,
                uid, (double)at[0], (double)at[1], (double)at[2]);
        } else {
            const char *name = "Air Dash";
            if (profile == PHIAL_PIN_IMPACT || profile == PHIAL_PIN_ELEMENT) name = "Firing Pin";
            if (profile == PHIAL_AED_IMPACT || profile == PHIAL_AED_ELEMENT) name = "AED";
            if (profile == PHIAL_AXE_IMPACT || profile == PHIAL_AXE_ELEMENT) name = "Axe discharge";
            if (profile == PHIAL_GUARD_IMPACT || profile == PHIAL_GUARD_ELEMENT) name = "Guard";
            if (profile == PHIAL_HIGH_PRESSURE) name = "High Pressure";
            forge_log(1, "[rise-cb] %s phial FX UID %u at %.1f %.1f %.1f",
                name, uid, (double)at[0], (double)at[1], (double)at[2]);
        }
    }
#else
    (void)profile;
#endif
    return proof != 0;
}

static bool schedule_phial_visual(Word actor, const float center[3], unsigned uid, unsigned delay, enum PhialProfile profile)
{
    if (!delay) return emit_phial_visual(actor, center, uid, profile);
    for (unsigned i = 0; i < sizeof(pending_phial_visuals) / sizeof(*pending_phial_visuals); ++i) {
        struct PhialVisual *visual = &pending_phial_visuals[i];
        if (visual->actor) continue;
        *visual = (struct PhialVisual){actor, wire_manager, FIELD(uint8_t, actor, ROLL_AREA), uid, profile,
            {center[0], center[1], center[2]}, (float)delay};
        return true;
    }
    return false;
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
            emit_phial_visual(actor, visual->position, visual->uid, visual->profile);
            visual->actor = 0;
        }
    }
}

static float phial_floor(Word actor, float x, float y, float z);

static bool show_phial_visual(Word actor, const float at[3], enum PhialProfile profile)
{
    float ground[3];
    if (actor && profile >= PHIAL_SAED_IMPACT && profile <= PHIAL_SAED_COUNTER_ELEMENT) {
        ground[0]=at[0]; ground[2]=at[2];
        ground[1]=phial_floor(actor,at[0],at[1],at[2]);
        at=ground;
    }
    if (!wire_handle || wire_manager != FIELD(Word, base, 0x18509e8)) return false;
#ifdef CB_EXPANSION_MOUNTS
    /* Native construction calls here synchronously before advancing next.
       Keep the world-space burst independent of the hunter's recovery. */
    if (saed_phials.owner==actor && saed_phials.full && cb_resources[GU_CB_FULL_GOLD-GU_CB_EMBER]) {
        if (profile==PHIAL_SAED_SLAM) {
            float origin[3]={at[0],phial_floor(actor,at[0],at[1],at[2])+67.f,at[2]};
            bool shown=cb_burst(actor,origin,GU_CB_FULL_SPARK);
            shown|=cb_burst(actor,origin,GU_CB_FULL_WIND);
            shown|=cb_burst(actor,origin,GU_CB_FULL_HALO);
            if (shown) return true;
        } else if (profile==PHIAL_SAED_IMPACT) {
            unsigned i=saed_phials.next;
            bool leading=i<2;
            float core[3]={at[0],at[1]+(leading ? 68.f : 31.f),at[2]};
            bool shown=false;
            if (leading || (saed_phials.count<=5 && i==2))
                shown=cb_burst(actor,core,GU_CB_FULL_GOLD);
            if (saed_phials.count<=5 || !(i&1u))
                shown|=cb_burst(actor,core,GU_CB_FULL_FORK);
            if (!leading || saed_phials.count==1)
                shown|=cb_burst(actor,at,GU_CB_FULL_SOIL);
            if (shown) return true;
        }
    }
    /* Ordinary and counter SAED retain the existing lightning path. */
    bool slam=profile==PHIAL_SAED_SLAM || profile==PHIAL_SAED_COUNTER_SLAM;
    if (slam || (profile>=PHIAL_SAED_IMPACT && profile<=PHIAL_SAED_COUNTER_ELEMENT)) {
        float center[3]={at[0],slam ? phial_floor(actor,at[0],at[1],at[2])+65.f : at[1]+35.f,at[2]};
        bool storm=saed_phials.owner==actor && saed_phials.ground &&
            (profile==PHIAL_SAED_IMPACT || (slam && saed_phials.profile==PHIAL_SAED_IMPACT));
        if (!storm || slam) emit_phial_visual(actor,center,0x3f32,profile);
        if (storm && slam) {
            float soil[3]={center[0],center[1]-65.f,center[2]};
            cb_burst(actor,soil,GU_CB_FULL_SOIL);
            cb_burst(actor,soil,GU_CB_DUST);
        }
        if (!slam) {
            add_impact_wave(actor,at,profile,0);
            center[1]=at[1]+14.f;
            if (!storm) schedule_phial_visual(actor,center,0x3f33,SAED_FLASH_LEAD,profile);
            else {
                unsigned i=saed_phials.next, count=saed_phials.count;
                bool paired=count>5 && (i|1u)<count;
                bool main=!paired || !((i^(i>>1))&1u);
                bool last=i+1==count || (paired && i+2==count);
                if (main && i) {
                    cb_burst(actor,at,last ? GU_CB_FULL_SOIL : GU_CB_DUST);
                    if (last) schedule_phial_visual(actor,center,0x3f32,SAED_FLASH_LEAD,profile);
                }
            }
        }
        return true;
    }
#endif
    if (!saed_impact_resource) return false;
    if (profile==PHIAL_SAED_SLAM || profile==PHIAL_SAED_COUNTER_SLAM) {
        float hit[3]={at[0],phial_floor(actor,at[0],at[1],at[2])+65.f,at[2]};
        bool burst=emit_phial_visual(actor,hit,SAED_SLAM_UID,profile);
        if (burst) emit_phial_visual(actor,hit,SAED_SLAM_RIM_UID,profile);
        return burst;
    }
    bool dash = profile == PHIAL_AIRDASH_IMPACT || profile == PHIAL_AIRDASH_ELEMENT;
    if (dash && !source_body_resources[BODY_SRC_AIRDASH_PHIAL_FLASH]) return false;
    bool pressure = profile == PHIAL_HIGH_PRESSURE;
    if (cb_grind_resource && (pressure || profile==PHIAL_AED_IMPACT || profile==PHIAL_AED_ELEMENT ||
        profile==PHIAL_AXE_IMPACT || profile==PHIAL_AXE_ELEMENT))
        cb_burst(actor,at,pressure ? GU_CB_PULSE : GU_CB_HIT);
    bool small = profile == PHIAL_PIN_IMPACT || profile == PHIAL_PIN_ELEMENT ||
        profile == PHIAL_AED_IMPACT || profile == PHIAL_AED_ELEMENT ||
        profile == PHIAL_AXE_IMPACT || profile == PHIAL_AXE_ELEMENT ||
        profile == PHIAL_GUARD_IMPACT || profile == PHIAL_GUARD_ELEMENT || pressure;
    if (small && !source_body_resources[BODY_SRC_PIN_PHIAL_BURST]) return false;
    bool elemental = profile == PHIAL_SAED_ELEMENT || profile == PHIAL_SAED_COUNTER_ELEMENT ||
        profile == PHIAL_AIRDASH_ELEMENT || profile == PHIAL_PIN_ELEMENT || profile == PHIAL_AED_ELEMENT ||
        profile == PHIAL_GUARD_ELEMENT || profile == PHIAL_AXE_ELEMENT;
    if (pressure) {
        Word equip = FIELD(Word, actor, EQUIP_RECORD);
        if (!equip) return false;
        elemental = FIELD(int16_t, equip, 0x356) != 0;
    }
    unsigned kind = 0;
    if (elemental) {
        Call weapon_property = (Call)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x15c);
        kind = weapon_property(actor, 17, 0, 0);
    }
    bool use_element_layer = kind >= 1 && kind <= 5;
    if (!elemental || use_element_layer) add_impact_wave(actor, at, profile, kind);
    if (use_element_layer && (profile==PHIAL_SAED_ELEMENT || profile==PHIAL_SAED_COUNTER_ELEMENT)) {
        /* A low GU contact keeps the shell legible under the source water
           refraction and the other 20_0030 columns. No additional hit. */
        float foot[3] = {at[0],at[1]+50.f,at[2]};
        emit_phial_visual(actor,foot,SAED_ELEMENT_FOOT_UID+kind,profile);
    }
    if (small && !use_element_layer) {
        /* Source EPV 250:210, 250:220 and 250:510 all use 20_0020. */
        const unsigned layer = BODY_SRC_PIN_PHIAL_BURST;
        return schedule_phial_visual(actor, at, source_body_fx[layer].uid, source_body_fx[layer].delay, profile);
    }
    float center[3] = {at[0], at[1] + (small ? 0.f : use_element_layer ? 128.f : 35.f), at[2]};
    if ((profile == PHIAL_SAED_IMPACT || profile == PHIAL_SAED_COUNTER_IMPACT) && saed_gu_core_resource && saed_gu_electric_resource) {
        /* Keep the original collision, audio and ignition on the shell.
           Delay only the peak so the first pulse clears the slam. */
        emit_phial_visual(actor,center,SAED_IGNITION_UID,profile);
        center[1]+=16.f;
        bool core = schedule_phial_visual(actor, center, SAED_GU_CORE_UID, saed_phials.next ? SAED_FLASH_LEAD : 5, profile);
        if (core) {
            /* These are copies of this shell's coordinates, never a handle
               to the moving front. The 70 GU flying pattern needs a
               narrower footprint than the 110 GU ground pattern. */
            const float residual[3]={at[0],at[1]+14.f,at[2]};
            bool alternate=(saed_phials.next & 1u)!=0;
            const float fork[3]={at[0],at[1]+(alternate ? 51.f : 57.f),at[2]};
            unsigned uid=saed_phials.path==air_impact_phials ? SAED_AIR_CONTACT_UID : SAED_RESIDUAL_UID;
            schedule_phial_visual(actor,residual,uid,SAED_FLASH_LEAD+2,profile);
            schedule_phial_visual(actor,fork,alternate ? SAED_RETURN_UID : SAED_FORK_UID,SAED_FLASH_LEAD+4,profile);
        }
        center[1] += 6.f;
        return core && schedule_phial_visual(actor, center, SAED_GU_ELECTRIC_UID,
            SAED_FLASH_LEAD+source_body_fx[BODY_SRC_SAED_IMPACT_ELECTRIC].delay, profile);
    }
    if (dash) {
        const unsigned layers[] = {BODY_SRC_AIRDASH_PHIAL_RING, BODY_SRC_AIRDASH_PHIAL_FLASH};
        for (unsigned i = 0; i < sizeof(layers) / sizeof(*layers); ++i) {
            unsigned layer = layers[i];
            if (source_body_resources[layer])
                schedule_phial_visual(actor, at, source_body_fx[layer].uid, source_body_fx[layer].delay, profile);
        }
    }
    unsigned uid = use_element_layer ? SAED_ELEMENT_UID + kind : dash ? AIRDASH_IMPACT_UID : SAED_IMPACT_UID;
    unsigned delay = use_element_layer ? source_phial_delays[kind] : 0;
    bool emitted = schedule_phial_visual(actor, center, uid, delay, profile);
    const unsigned electric = BODY_SRC_SAED_IMPACT_ELECTRIC;
    if (uid == SAED_IMPACT_UID)
        return emitted && source_body_resources[electric] &&
            schedule_phial_visual(actor, center, source_body_fx[electric].uid, source_body_fx[electric].delay, profile);
    return emitted;
}
