/* GU type-0 light on equipment and at committed SAED shell positions. */
struct ChargeGlow {
    Word proof, effect;
    float age;
#ifdef RISE_CB_TRACE_FEEDBACK
    bool drawn;
#endif
};
enum ChargeGlowIndex { SAW_RIM_FIRST, SAW_RIM_SECOND, SHIELD_GLOW, SWORD_GLOW_BASE, SWORD_GLOW_OUTER,
    SHIELD_SPARK, SHIELD_PHIAL, CHARGE_GLOW_COUNT = SHIELD_PHIAL + 6 };
static struct ChargeGlow charge_glows[CHARGE_GLOW_COUNT];
static Word charge_glow_actor, charge_glow_manager;
static unsigned charge_glow_area;
enum { GLOW_REFRESH_FRAME = 78 };
#include "saw_run_windows.h"

static bool shield_effect_window(Word actor, const struct ShieldFxWindow *windows, unsigned count)
{
    unsigned slot = current_blade_slot(actor);
    float frame = FIELD(float, actor, MAIN_FRAME);
    return slot < count && frame >= windows[slot].first && frame < windows[slot].end;
}

#define SHIELD_WINDOW(actor, table) shield_effect_window((actor), (table), sizeof(table) / sizeof(*(table)))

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
    bool turning = posed && (clip == 0x526 || clip == 0x528 || clip == 0x529);
    pose->frame = turning ? 0.f : slot == 40 || SHIELD_WINDOW(actor, saw_ribbon_windows) ?
        FIELD(float, actor, MAIN_FRAME) : saw_visual_frame;
    for (unsigned i = 0; i < 3; ++i) {
        pose->center[i] = posed ? FIELD(float, rotor, 48 + 4*i) : center[i];
        pose->x[i] = turning ? FIELD(float, rotor, 4*i) : FIELD(float, model, 0xb0 + 4*i);
        pose->z[i] = turning ? FIELD(float, rotor, 32 + 4*i) : FIELD(float, model, 0xd0 + 4*i);
    }
    charge_camera_offset(actor, 36.f, pose->center);
    return true;
}

static void saw_rim_point(const struct SawRimPose *pose, unsigned strand, float lag, float at[3])
{
    uint16_t phase = (uint16_t)(int)((pose->frame - lag) * (65536.f / 12.f));
    if (strand) phase += 0x8000u;
    float radius = strand ? 72.f : 78.f;
    float x = radius * hopper_sine(phase + 0x4000u), z = radius * hopper_sine(phase);
    for (unsigned i = 0; i < 3; ++i)
        at[i] = pose->center[i] + x * pose->x[i] + z * pose->z[i];
}

static const struct {
    Word *resource;
    unsigned uid;
} charge_glow_specs[CHARGE_GLOW_COUNT] = {
    [SAW_RIM_FIRST] = {&saw_rim_resource, SAW_RIM_UID},
    [SAW_RIM_SECOND] = {&saw_rim_resource, SAW_RIM_UID},
    [SHIELD_GLOW] = {&red_shield_resource, RED_SHIELD_UID},
    [SWORD_GLOW_BASE] = {&red_sword_resource, RED_SWORD_UID},
    [SWORD_GLOW_OUTER] = {&red_sword_resource, RED_SWORD_UID},
    [SHIELD_SPARK] = {&shield_spark_resource, SHIELD_SPARK_UID},
    [SHIELD_PHIAL] = {&shield_phial_resource[0], SHIELD_PHIAL_UID},
    [SHIELD_PHIAL+1] = {&shield_phial_resource[1], SHIELD_PHIAL_UID+1},
    [SHIELD_PHIAL+2] = {&shield_phial_resource[2], SHIELD_PHIAL_UID+2},
    [SHIELD_PHIAL+3] = {&shield_phial_resource[3], SHIELD_PHIAL_UID+3},
    [SHIELD_PHIAL+4] = {&shield_phial_resource[4], SHIELD_PHIAL_UID+4},
    [SHIELD_PHIAL+5] = {&shield_phial_resource[5], SHIELD_PHIAL_UID+5},
};

static bool is_equipment_light(Word resource)
{
    for (unsigned i = 0; i < CHARGE_GLOW_COUNT; ++i)
        if (*charge_glow_specs[i].resource == resource) return true;
    return false;
}

static int shield_phial_layer(Word actor, bool red)
{
    unsigned slot = current_blade_slot(actor);
    float frame = FIELD(float, actor, MAIN_FRAME);
    for (unsigned i = 0; i < sizeof(shield_phial_windows) / sizeof(*shield_phial_windows); ++i) {
        if (slot != shield_phial_windows[i].slot || frame < shield_phial_windows[i].first ||
                frame >= shield_phial_windows[i].end) continue;
        if (shield_phial_windows[i].needs_bottle ? !FIELD(uint8_t, actor, LOADED_PHIALS) : !red) continue;
        Word equip = FIELD(Word, actor, EQUIP_RECORD);
        if (!equip) return -1;
        if (!FIELD(int16_t, equip, 0x356)) return SHIELD_PHIAL;
        Call property = (Call)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x15c);
        unsigned element = property(actor, 17, 0, 0);
        if (element >= 1 && element <= 5) return SHIELD_PHIAL + (int)element;
    }
    return -1;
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

static bool charge_light_point(Word actor, unsigned index, float at[3])
{
    if (index < SHIELD_GLOW) {
        struct SawRimPose pose;
        if (!saw_rim_pose(actor, &pose)) return false;
        saw_rim_point(&pose, index, 0.f, at);
        return true;
    }
    bool sword_glow = index == SWORD_GLOW_BASE || index == SWORD_GLOW_OUTER;
    Word model = FIELD(Word, actor, sword_glow ? 0x23a0 : 0x23a4);
    if (!model || FIELD(Word, model, 0x30) != actor) return false;
    if (index == SHIELD_SPARK || index >= SHIELD_PHIAL) {
        /* Child 91, _j002 (spark) or _j004 (phial). The GU shield merges
           the first into its rotor and maps _j004 to the second wing. */
        unsigned bone = index == SHIELD_SPARK ? 0 : 2;
        Word palette = FIELD(Word, model, 0x494), remap = FIELD(Word, model, 0x498);
        unsigned mapped = remap ? FIELD(uint8_t, remap, bone) : 255;
        Word joint = palette && mapped <= 2 ? palette + mapped * 160 + 16 : 0;
        float distance = 0.f;
        for (unsigned i = 0; i < 3; ++i) {
            at[i] = FIELD(float, model, 0xe0 + 4*i);
            if (joint) {
                float delta = FIELD(float, joint, 48 + 4*i) - at[i];
                distance += delta * delta;
            }
        }
        if (joint && distance < 260.f * 260.f)
            for (unsigned i = 0; i < 3; ++i) at[i] = FIELD(float, joint, 48 + 4*i);
        charge_camera_offset(actor, 23.f, at);
        return true;
    }
    float length = 63.f, width = 0.f, lift = 5.f;
    if (sword_glow) {
        /* GU blade art extends past local +Z 210. Space the two cores
           along the middle of the blade so their soft edges can overlap. */
        length = index == SWORD_GLOW_BASE ? 83.f : 132.f;
        lift = 0.f;
    }
    for (unsigned i = 0; i < 3; ++i) {
        at[i] = FIELD(float, model, 0xe0 + 4 * i) +
            width * FIELD(float, model, 0xb0 + 4 * i) +
            lift * FIELD(float, model, 0xc0 + 4 * i) +
            length * FIELD(float, model, 0xd0 + 4 * i);
    }
    if (sword_glow) charge_camera_offset(actor, 31.f, at);
    return true;
}

static bool charge_glow_position(Word effect, Word resource, float at[3])
{
    if (!charge_glow_actor || charge_glow_manager != FIELD(Word, base, 0x18509e8)) return false;
    for (unsigned i = 0; i < CHARGE_GLOW_COUNT; ++i) {
        struct ChargeGlow *glow = &charge_glows[i];
        if (*charge_glow_specs[i].resource != resource || charge_glow_child(glow, resource) != effect) continue;
        bool visible = charge_light_point(charge_glow_actor, i, at);
#ifdef RISE_CB_TRACE_FEEDBACK
        if (visible && (i == SWORD_GLOW_BASE || i == SWORD_GLOW_OUTER) && !glow->drawn) {
            glow->drawn = true;
            forge_log(1, "[rise-cb] red sword glow draw %u at %.1f %.1f %.1f",
                i, (double)at[0], (double)at[1], (double)at[2]);
        }
#endif
        return visible;
    }
    return false;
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
    bool ready = actor && manager && wire_manager == manager && wire_handle && native_wirebug_glow_draw;
    bool drawn = ready && (FIELD(uint8_t, actor, DRAWN) & 1);
    bool saw = drawn && (saw_buff_active(actor) || SHIELD_WINDOW(actor, saw_ribbon_windows));
    bool red = drawn &&
        FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f;
    bool sword = drawn && FIELD(Word, actor, CB_FORM) && sword_buff_active(actor);
    bool spark = drawn && SHIELD_WINDOW(actor, shield_spark_windows);
    bool enabled[CHARGE_GLOW_COUNT] = {saw, saw, red, sword, sword, spark};
    int phial = drawn ? shield_phial_layer(actor, red) : -1;
    if (phial >= 0) enabled[phial] = true;
    for (unsigned i = 0; i < CHARGE_GLOW_COUNT; ++i) {
        struct ChargeGlow *glow = &charge_glows[i];
        Word resource = *charge_glow_specs[i].resource;
        bool active = resource && enabled[i];
        bool has_glow = glow->proof || glow->effect;
        if (has_glow && (!same_hunter || !active || glow->age >= GLOW_REFRESH_FRAME)) {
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
            glow->proof = emit_group2_fx(actor, wire_handle, at, charge_glow_specs[i].uid);
#ifdef RISE_CB_TRACE_FEEDBACK
            if (glow->proof)
                forge_log(1, "[rise-cb] equipment light %u at %.1f %.1f %.1f", i,
                    (double)at[0], (double)at[1], (double)at[2]);
#endif
        }
    }
}

static bool show_saed_phial(Word actor, const float at[3], enum PhialProfile profile)
{
    if (!saed_impact_resource || !wire_handle || wire_manager != FIELD(Word, base, 0x18509e8)) return false;
    bool elemental = profile == PHIAL_SAED_ELEMENT || profile == PHIAL_SAED_COUNTER_ELEMENT;
    unsigned kind = 0;
    if (elemental) {
        /* The same native weapon-property getter supplies element identity
           to the contact routine. Status or no element uses a neutral column. */
        Call weapon_property = (Call)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x15c);
        kind = weapon_property(actor, 17, 0, 0);
        if (kind > 5) kind = 0;
    }
    float center[3] = {at[0], at[1] + (elemental ? 128.f : 35.f), at[2]};
    unsigned uid = elemental ? SAED_ELEMENT_UID + kind : SAED_IMPACT_UID;
    Word proof = emit_group2_fx(actor, wire_handle, center, uid);
#ifdef RISE_CB_TRACE_FEEDBACK
    if (proof)
        forge_log(1, "[rise-cb] SAED FX %s element %u UID %u at %.1f %.1f %.1f",
            elemental ? "column" : "shock", kind, uid, (double)center[0], (double)center[1], (double)center[2]);
#endif
    return proof != 0;
}
