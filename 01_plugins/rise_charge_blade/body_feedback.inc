/* One-shot player feedback uses the already loaded GU type-0 effects. */
enum BodyFeedbackKind { BODY_SWAP_RED, BODY_SWAP_BLUE, BODY_EVADE, BODY_REDIRECTION, BODY_CPP, BODY_CPP_CAST,
    BODY_RELEASE_STEAM, BODY_TIMEOUT_STEAM, BODY_PHIAL_CASING, BODY_BLADE_SPARK, BODY_SHIELD_SPARK, BODY_CHARGE };
enum BodyMaterial { BOOK_TINT, GOLD_GLOW, BLUE_CHARGE, PALE_FLASH, SILK_MOTES, SWAP_CORE, REDIRECTION_CORE,
    SKILL_ARC, SKILL_WAKE, STEAM_PLUME, STEAM_CORE, CPP_CHARGE_RING, EVADE_MOTES, EQUIPMENT_SPARK,
    TORSO_FIRST, BODY_SRC_FIRST = TORSO_FIRST + TORSO_COUNT };
enum {
#define SOURCE_BODY_LAYER(id, path, uid, delay, life) id##_DELAY = delay, id##_LIFE = life,
#include "source_body_fx.h"
#undef SOURCE_BODY_LAYER
};
#define BODY_SOURCE(mount, id) {mount, BODY_SRC_FIRST + BODY_SRC_##id, id##_DELAY, id##_LIFE}
enum BodyMount { CHEST, ORBIT_LEFT, ORBIT_RIGHT, DEPARTURE, FOLLOW_TRAIL, BLADE_PART, SHIELD_PART, CAST_HAND,
    STEAM_LEFT, STEAM_RIGHT, SOURCE_SHIELD, SOURCE_BLADE, STEAM_SOURCE_JET, STEAM_SOURCE_FLASH, FLASH_SPINE };
struct BodyCue { uint8_t mount, material, delay, life; };
#include "source_steam_data.h"

static const struct BodyCue torso_flash_cues[TORSO_COUNT] = {
    [TORSO_CHARGE] = {FLASH_SPINE, TORSO_FIRST + TORSO_CHARGE, 0, 19},
    [TORSO_SWAP] = {FLASH_SPINE, TORSO_FIRST + TORSO_SWAP, 0, 22},
    [TORSO_EVADE] = {FLASH_SPINE, TORSO_FIRST + TORSO_EVADE, 0, 17},
    [TORSO_AIKI] = {FLASH_SPINE, TORSO_FIRST + TORSO_AIKI, 0, 20},
    [TORSO_COUNTER] = {FLASH_SPINE, TORSO_FIRST + TORSO_COUNTER, 0, 27},
};

static const struct BodyCue swap_body_cues[] = {
    {CHEST, SKILL_ARC, 0, 24}, {ORBIT_RIGHT, SILK_MOTES, 3, 23},
    {CHEST, SWAP_CORE, 17, 16}, {FOLLOW_TRAIL, SKILL_WAKE, 40, 27},
};
static const struct BodyCue source_swap_body_cues[] = {
    {CHEST, SKILL_ARC, 0, 24}, {CHEST, SWAP_CORE, 17, 16}, BODY_SOURCE(CHEST, AIKI_READY),
    BODY_SOURCE(SOURCE_SHIELD, SWITCH_SIGN), BODY_SOURCE(SOURCE_SHIELD, SWITCH_LINE), BODY_SOURCE(SOURCE_SHIELD, SWITCH_CORE),
};
static const struct BodyCue source_redirection_body_cues[] = {
    BODY_SOURCE(CHEST, AIKI_LINE), BODY_SOURCE(CHEST, AIKI_CORE),
};
static const struct BodyCue source_casing_cues[] = {BODY_SOURCE(SOURCE_SHIELD, PHIAL_CASING_FLASH)};
static const struct BodyCue source_blade_spark[] = {BODY_SOURCE(SOURCE_BLADE, WEAPON_SPARK_FLASH)};
static const struct BodyCue source_shield_spark[] = {BODY_SOURCE(SOURCE_SHIELD, WEAPON_SPARK_FLASH)};
static const struct BodyCue blade_spark_cue = {SOURCE_BLADE, EQUIPMENT_SPARK, WEAPON_SPARK_FLASH_DELAY, WEAPON_SPARK_FLASH_LIFE};
static const struct BodyCue shield_spark_cue = {SOURCE_SHIELD, EQUIPMENT_SPARK, WEAPON_SPARK_FLASH_DELAY, WEAPON_SPARK_FLASH_LIFE};
static const struct BodyCue source_cpp_body_cues[] = {
    {SHIELD_PART, CPP_CHARGE_RING, 0, 44},
    BODY_SOURCE(SOURCE_SHIELD, CPP_CHARGE_HALO), BODY_SOURCE(SOURCE_SHIELD, CPP_CHARGE_FLASH),
};
#undef BODY_SOURCE

static const struct BodyCue evade_body_cues[] = {
    {DEPARTURE, SKILL_WAKE, 0, 27}, {FOLLOW_TRAIL, EVADE_MOTES, 4, 23}, {CHEST, SKILL_ARC, 6, 24},
    {BLADE_PART, GOLD_GLOW, 0, 19}, {SHIELD_PART, GOLD_GLOW, 2, 19},
};
static const struct BodyCue redirection_body_cues[] = {
    {CHEST, REDIRECTION_CORE, 0, 18}, {CHEST, SKILL_ARC, 0, 24}, {CHEST, SWAP_CORE, 9, 16},
    {FOLLOW_TRAIL, SILK_MOTES, 7, 23}, {DEPARTURE, SKILL_WAKE, 14, 27}, {FOLLOW_TRAIL, SKILL_WAKE, 27, 27},
};
static const struct BodyCue cpp_body_cues[] = {
    {SHIELD_PART, CPP_CHARGE_RING, 0, 44}, {CHEST, PALE_FLASH, 0, 16},
    {ORBIT_LEFT, SILK_MOTES, 2, 23}, {ORBIT_RIGHT, BLUE_CHARGE, 5, 21},
};
static const struct BodyCue cast_hand_cue[] = {{CAST_HAND, PALE_FLASH, 0, 16}};
static const struct BodyCue steam_cues[] = {
    {STEAM_LEFT, STEAM_CORE, 0, 19}, {STEAM_RIGHT, STEAM_CORE, 0, 19},
    {STEAM_LEFT, STEAM_PLUME, 2, 25}, {STEAM_RIGHT, STEAM_PLUME, 2, 25},
    {STEAM_LEFT, STEAM_PLUME, 3, 25}, {STEAM_RIGHT, STEAM_PLUME, 4, 25},
};
static const struct BodyCue source_steam_cues[] = {
    {STEAM_SOURCE_JET, STEAM_PLUME, 0, SOURCE_STEAM_KEEP + SOURCE_STEAM_FADE},
    {STEAM_SOURCE_JET, STEAM_PLUME, 0, SOURCE_STEAM_KEEP + SOURCE_STEAM_FADE},
    {STEAM_SOURCE_JET, STEAM_PLUME, 0, SOURCE_STEAM_KEEP + SOURCE_STEAM_FADE},
    {STEAM_SOURCE_JET, STEAM_PLUME, 0, SOURCE_STEAM_KEEP + SOURCE_STEAM_FADE},
    {STEAM_SOURCE_JET, STEAM_PLUME, 0, SOURCE_STEAM_KEEP + SOURCE_STEAM_FADE},
    {STEAM_SOURCE_FLASH, STEAM_CORE, 0, SOURCE_STEAM_FLASH_KEEP + SOURCE_STEAM_FLASH_FADE},
};
_Static_assert(!SOURCE_STEAM_JETS || SOURCE_STEAM_JETS + 1 == sizeof(source_steam_cues) / sizeof(*source_steam_cues),
               "One sprite per source steam jet, plus the flash");
static bool counter_wire_mount(Word actor, float position[3]);

struct BodyBurst {
    Word actor, manager;
    unsigned area, slot, count, issued;
#ifdef RISE_CB_TRACE_FEEDBACK
    unsigned drawn;
#endif
    bool blue, weapon_glints, red_exhaust;
    float age, departure[3];
    const struct BodyCue *cues;
    struct { Word proof, resource; float origin[3]; } sprites[7];
};
static struct BodyBurst body_bursts[8]; /* swap, evade, CPP, steam, casing, blade, shield, charge */

static bool blade_floor_is_wet(Word actor)
{
    /* The native movement effect and wake sound check the floor's contact flags. */
    return (FIELD(uint8_t, actor, 0x1068) & 6) != 0;
}

static void body_centre(Word actor, float point[3])
{
    Word cog = pin_joint_matrix(actor, 0);
    for (unsigned i = 0; i < 3; ++i)
        point[i] = FIELD(float, actor, 0x40 + 4*i) + (i == 1 ? 96.f : 0.f);
    if (cog && FIELD(float, cog, 52) > point[1] - 86.f && FIELD(float, cog, 52) < point[1] + 95.f)
        for (unsigned i = 0; i < 3; ++i) point[i] = FIELD(float, cog, 48 + 4*i);
}

static void body_sight_ray(Word actor, float fraction, float point[3])
{
    Word manager = FIELD(Word, base, 0x184d750);
    Word view = manager ? FIELD(Word, manager, 0x54) : 0;
    if (!view || FIELD(Word, view, 0x85c) != actor) return;
    for (unsigned i = 0; i < 3; ++i)
        point[i] += fraction * (FIELD(float, view, 0x40 + 4*i) - point[i]);
}

static void body_point(const struct BodyBurst *burst, unsigned index, float point[3])
{
    const struct BodyCue *cue = &burst->cues[index];
    Word actor = burst->actor;
    body_centre(actor, point);
    if (cue->mount == FLASH_SPINE) {
        Word spine = pin_joint_matrix(actor, 2);
        if (spine)
            for (unsigned i = 0; i < 3; ++i) point[i] = FIELD(float, spine, 48 + 4*i);
        else
            point[1] += 26.f;
        /* Set the centre between the shoulders and the hips. Place the veil
           in front of the silhouette even when the shield crosses it. */
        point[1] -= 17.f;
        body_sight_ray(actor, .40f, point);
        return;
    } else if (cue->mount == STEAM_SOURCE_JET || cue->mount == STEAM_SOURCE_FLASH) {
        Word shield = FIELD(Word, actor, 0x23a4);
        if (!shield || FIELD(Word, shield, 0x30) != actor) return;
        struct SawRimPose rotor;
        if (burst->slot == axe_motions[AXE_SAW_CUT].slot && saw_rim_pose(actor, &rotor)) {
            /* The closed shield's outlet sits behind the open rotor face.
               Exhaust starts at the teeth and expands in the rotor plane. */
            uint16_t angle = (uint16_t)(index * (65536u / 5u));
            float radius = cue->mount == STEAM_SOURCE_JET ? 63.f + burst->age * 2.8f : 0.f;
            for (unsigned i = 0; i < 3; ++i)
                point[i] = rotor.center[i] + radius * (hopper_sine(angle) * FIELD(float, shield, 0xb0 + 4*i)
                    + hopper_sine(angle + 16384u) * FIELD(float, shield, 0xd0 + 4*i));
            point[1] += burst->age * .75f;
            return;
        }
        Word joint = shield_effect_joint(shield, 2); /* Source child 91, _j004. */
        Word axes = joint ? joint : shield + 0xb0;
        const float *center = cue->mount == STEAM_SOURCE_JET ? source_steam_centers[index] : 0;
        float spread = 1.f;
        if (center && burst->red_exhaust) {
            float travel = burst->age / cue->life;
            spread = .48f + .70f * travel;
        }
        for (unsigned i = 0; i < 3; ++i) {
            point[i] = FIELD(float, axes, 48 + 4*i);
            if (center)
                for (unsigned axis = 0; axis < 3; ++axis)
                    point[i] += spread * center[axis] * FIELD(float, axes, 4*i + 16*axis);
        }
        charge_camera_offset(actor, 10.f, point);
        return;
    } else if (cue->mount == STEAM_LEFT || cue->mount == STEAM_RIGHT) {
        float age = burst->age - cue->delay;
        float spread = (cue->mount == STEAM_LEFT ? -1.f : 1.f) * age * 1.45f;
        uint16_t heading = FIELD(uint16_t, actor, HEADING);
        const float *origin = burst->sprites[index].origin;
        point[0] = origin[0] + spread * hopper_sine(heading + 0x4000u);
        point[1] = origin[1] + age * (cue->material == STEAM_CORE ? 1.8f : 3.35f);
        point[2] = origin[2] - spread * hopper_sine(heading);
        return;
    } else if (cue->mount == CAST_HAND) {
        if (!counter_wire_mount(actor, point)) {
            Word wrist = pin_joint_matrix(actor, 12);
            if (wrist) for (unsigned i = 0; i < 3; ++i) point[i] = FIELD(float, wrist, 48 + 4*i);
        }
    } else if (cue->mount == BLADE_PART || cue->mount == SHIELD_PART || cue->mount == SOURCE_SHIELD ||
               cue->mount == SOURCE_BLADE) {
        bool shield = cue->mount == SHIELD_PART || cue->mount == SOURCE_SHIELD;
        Word model = FIELD(Word, actor, shield ? 0x23a4 : 0x23a0);
        if (model && FIELD(Word, model, 0x30) == actor) {
            for (unsigned i = 0; i < 3; ++i)
                point[i] = FIELD(float, model, 0xe0 + 4*i) +
                    (shield ? 32.f : 78.f) * FIELD(float, model, 0xd0 + 4*i);
        }
    } else if (cue->mount == DEPARTURE || cue->mount == FOLLOW_TRAIL) {
        float follow = cue->mount == DEPARTURE ? 0.f : .45f;
        for (unsigned i = 0; i < 3; ++i)
            point[i] = burst->departure[i] + follow * (point[i] - burst->departure[i]);
        point[1] += cue->mount == DEPARTURE ? 6.f : 18.f;
    } else if (cue->mount == ORBIT_LEFT || cue->mount == ORBIT_RIGHT) {
        float age = burst->age - cue->delay;
        uint16_t heading = FIELD(uint16_t, actor, HEADING) + (uint16_t)(int)(age * 1200.f);
        if (cue->mount == ORBIT_RIGHT) heading += 0x8000u;
        float radius = 44.f + age * 1.1f;
        point[0] += radius * hopper_sine(heading + 0x4000u);
        point[2] -= radius * hopper_sine(heading);
        point[1] += 12.f + age * 1.6f;
    } else point[1] += 19.f;
    if (cue->material == SWAP_CORE || cue->material == REDIRECTION_CORE || cue->material == SKILL_ARC ||
        (cue->material >= BODY_SRC_FIRST && cue->mount != SOURCE_SHIELD && cue->mount != SOURCE_BLADE)) {
        Word spine = pin_joint_matrix(actor, 2); /* GU Spine_01 */
        if (spine)
            for (unsigned i = 0; i < 3; ++i) point[i] = FIELD(float, spine, 48 + 4*i);
        /* Retain the screen anchor on the torso while stepping back. */
        body_sight_ray(actor, .44f, point);
    } else if (cue->material == SKILL_WAKE) body_sight_ray(actor, .30f, point);
    else charge_camera_offset(actor, 48.f, point);
}

static Word body_material(const struct BodyBurst *burst, unsigned kind, unsigned *uid)
{
    if (kind >= BODY_SRC_FIRST) {
        unsigned layer = kind - BODY_SRC_FIRST;
        *uid = source_body_fx[layer].uid;
        return source_body_resources[layer];
    }
    if (kind >= TORSO_FIRST) {
        unsigned flash = kind - TORSO_FIRST;
        *uid = TORSO_FLASH_UID + flash;
        return torso_flash_resources[flash];
    }
    if (burst->red_exhaust) {
        if (kind == STEAM_PLUME && vent_plume_resource) {
            *uid = VENT_PLUME_UID;
            return vent_plume_resource;
        }
        if (kind == STEAM_CORE && vent_throat_resource) {
            *uid = VENT_THROAT_UID;
            return vent_throat_resource;
        }
    }
    switch (kind) {
    case GOLD_GLOW: *uid = REDIRECTION_GLOW_UID; return scroll_glow_resource[2];
    case SWAP_CORE:
        *uid = scroll_flash_resource[0] ? SWAP_FLASH_UID : burst->blue ? SWAP_BLUE_UID : SWAP_RED_UID;
        return scroll_flash_resource[0] ? scroll_flash_resource[0] : scroll_glow_resource[burst->blue];
    case REDIRECTION_CORE:
        *uid = scroll_flash_resource[1] ? REDIRECTION_FLASH_UID : REDIRECTION_GLOW_UID;
        return scroll_flash_resource[1] ? scroll_flash_resource[1] : scroll_glow_resource[2];
    case SKILL_ARC:
        *uid = scroll_arc_resource[0] ? SWAP_ARC_UID : SWAP_BLUE_UID;
        return scroll_arc_resource[0] ? scroll_arc_resource[0] : scroll_glow_resource[1];
    case SKILL_WAKE:
        *uid = scroll_arc_resource[1] ? SWAP_WAKE_UID : WIRE_MOTES_UID;
        return scroll_arc_resource[1] ? scroll_arc_resource[1] : wire_motes_resource;
    case STEAM_PLUME: *uid = STEAM_PLUME_UID; return steam_resource[0];
    case STEAM_CORE: *uid = STEAM_CORE_UID; return steam_resource[1];
    case PALE_FLASH: *uid = READY_LIGHT_UID; return ready_light_resource;
    case CPP_CHARGE_RING:
        *uid = cpp_charge_ring_resource ? CPP_CHARGE_RING_UID : SWAP_BLUE_UID;
        return cpp_charge_ring_resource ? cpp_charge_ring_resource : scroll_glow_resource[1];
    case SILK_MOTES: *uid = WIRE_MOTES_UID; return wire_motes_resource;
    case EVADE_MOTES:
        *uid = scroll_evade_motes_resource ? SCROLL_EVADE_MOTES_UID : WIRE_MOTES_UID;
        return scroll_evade_motes_resource ? scroll_evade_motes_resource : wire_motes_resource;
    case EQUIPMENT_SPARK: *uid = EQUIPMENT_SPARK_UID; return equipment_spark_resource;
    default: {
        bool blue = kind == BLUE_CHARGE || burst->blue;
        *uid = blue ? SWAP_BLUE_UID : SWAP_RED_UID;
        return scroll_glow_resource[blue];
    }}
}

static void steam_origin(Word actor, bool left, float point[3])
{
    Word shield = FIELD(Word, actor, 0x23a4);
    float side = left ? -36.f : 36.f;
    if (shield && FIELD(Word, shield, 0x30) == actor) {
        for (unsigned i = 0; i < 3; ++i)
            point[i] = FIELD(float, shield, 0xe0 + 4*i) + side * FIELD(float, shield, 0xc0 + 4*i) +
                28.f * FIELD(float, shield, 0xd0 + 4*i);
    } else {
        body_centre(actor, point);
        uint16_t heading = FIELD(uint16_t, actor, HEADING);
        point[0] += side * hopper_sine(heading + 0x4000u);
        point[2] -= side * hopper_sine(heading);
    }
    body_sight_ray(actor, .27f, point);
}

static Word issue_body_cues(struct BodyBurst *burst, bool original_slot)
{
    Word accepted = 0;
    for (unsigned n = 0; n < burst->count; ++n) {
        const struct BodyCue *cue = &burst->cues[n];
        if ((burst->issued & (1u << n)) || burst->age < cue->delay) continue;
        if (!original_slot && cue->mount != SOURCE_SHIELD) continue;
        burst->issued |= 1u << n;
        if (!burst->weapon_glints && (cue->mount == BLADE_PART || cue->mount == SHIELD_PART)) continue;
        unsigned uid;
        Word resource = body_material(burst, cue->material, &uid);
        if (!resource) continue;
        if (cue->mount == STEAM_LEFT || cue->mount == STEAM_RIGHT)
            steam_origin(burst->actor, cue->mount == STEAM_LEFT, burst->sprites[n].origin);
        float at[3];
        body_point(burst, n, at);
        Word proof = emit_group2_fx(burst->actor, wire_handle, at, uid);
        burst->sprites[n].proof = proof;
        burst->sprites[n].resource = resource;
#ifdef RISE_CB_TRACE_FEEDBACK
        if (proof && cue->material >= BODY_SRC_FIRST)
            forge_log(1, "[rise-cb] source %s effect UID %u at %.1f",
                cue->material == BODY_SRC_FIRST + BODY_SRC_PHIAL_CASING_FLASH ? "casing" : "scroll", uid, (double)burst->age);
#endif
        if (proof) accepted = proof;
    }
    return accepted;
}

static void clear_body_burst(struct BodyBurst *burst)
{
    if (burst->actor && burst->manager == FIELD(Word, base, 0x18509e8)) {
        for (unsigned n = 0; n < burst->count; ++n) {
            Word resource = burst->sprites[n].resource;
            if (resource && burst->age < burst->cues[n].delay + burst->cues[n].life)
                finish_wirebug_child(wirebug_child(burst->sprites[n].proof, resource), resource);
        }
    }
    *burst = (struct BodyBurst){0};
}

static bool source_cpp_charge_ready(void)
{
    return torso_flash_resources[TORSO_COUNTER] ||
        (cpp_charge_ring_resource && source_body_resources[BODY_SRC_CPP_CHARGE_HALO] &&
         source_body_resources[BODY_SRC_CPP_CHARGE_FLASH]);
}

static Word emit_body_feedback_fx(Word actor, enum BodyFeedbackKind kind, bool sheathed_origin)
{
    if (!actor || !native_wirebug_glow_draw || !load_wire_fx()) return 0;
    enum TorsoFlash flash = TORSO_COUNT;
    switch (kind) {
    case BODY_CHARGE: flash = TORSO_CHARGE; break;
    case BODY_SWAP_RED:
    case BODY_SWAP_BLUE: flash = TORSO_SWAP; break;
    case BODY_EVADE: flash = TORSO_EVADE; break;
    case BODY_REDIRECTION: flash = TORSO_AIKI; break;
    case BODY_CPP: flash = TORSO_COUNTER; break;
    default: break;
    }
    bool torso = flash < TORSO_COUNT && torso_flash_resources[flash];
    if (kind == BODY_CHARGE && !torso) return 0;
    struct BodyBurst *burst = &body_bursts[kind == BODY_CHARGE ? 7 :
        kind == BODY_SHIELD_SPARK ? 6 : kind == BODY_BLADE_SPARK ? 5 :
        kind == BODY_PHIAL_CASING ? 4 :
        kind >= BODY_RELEASE_STEAM ? 3 : kind >= BODY_CPP ? 2 : kind >= BODY_EVADE ? 1 : 0];
    if (kind == BODY_REDIRECTION && body_bursts[0].actor == actor &&
        body_bursts[0].cues != source_swap_body_cues) clear_body_burst(&body_bursts[0]);
    clear_body_burst(burst);
    burst->actor = actor;
    burst->area = FIELD(uint8_t, actor, ROLL_AREA);
    burst->manager = wire_manager;
    burst->slot = current_blade_slot(actor);
    burst->blue = kind == BODY_SWAP_BLUE || (kind >= BODY_EVADE && scroll_blue);
    burst->weapon_glints = sheathed_origin || kind == BODY_CPP;
    if (torso) {
        burst->cues = &torso_flash_cues[flash];
        burst->count = 1;
    } else if (kind == BODY_BLADE_SPARK || kind == BODY_SHIELD_SPARK) {
        bool cast = burst->slot == SWORD_GUARD_SLOT || burst->slot == AXE_GUARD_SLOT;
        if (equipment_spark_resource && !cast)
            burst->cues = kind == BODY_BLADE_SPARK ? &blade_spark_cue : &shield_spark_cue;
        else burst->cues = kind == BODY_BLADE_SPARK ? source_blade_spark : source_shield_spark;
        burst->count = 1;
    } else if (kind == BODY_PHIAL_CASING) {
        burst->cues = source_casing_cues;
        burst->count = sizeof(source_casing_cues) / sizeof(*source_casing_cues);
    } else if (kind >= BODY_RELEASE_STEAM) {
        burst->red_exhaust = burst->slot != load_motions[PRESSURE_START].slot ||
            (load_bound(actor) && load_phase == PRESSURE_START && FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD);
        burst->cues = SOURCE_STEAM_JETS ? source_steam_cues : steam_cues;
        burst->count = SOURCE_STEAM_JETS ? sizeof(source_steam_cues) / sizeof(*source_steam_cues) :
            sizeof(steam_cues) / sizeof(*steam_cues);
    } else if (kind == BODY_CPP_CAST) {
        burst->cues = cast_hand_cue; burst->count = 1;
    } else if (kind == BODY_CPP) {
        if (source_cpp_charge_ready()) {
            burst->cues = source_cpp_body_cues;
            burst->count = sizeof(source_cpp_body_cues) / sizeof(*source_cpp_body_cues);
        } else {
            burst->cues = cpp_body_cues;
            burst->count = sizeof(cpp_body_cues) / sizeof(*cpp_body_cues);
        }
    } else if (kind == BODY_REDIRECTION) {
        if (source_body_resources[BODY_SRC_AIKI_LINE] && source_body_resources[BODY_SRC_AIKI_CORE]) {
            burst->cues = source_redirection_body_cues;
            burst->count = sizeof(source_redirection_body_cues) / sizeof(*source_redirection_body_cues);
        } else {
            burst->cues = redirection_body_cues;
            burst->count = sizeof(redirection_body_cues) / sizeof(*redirection_body_cues);
        }
    } else if (kind == BODY_EVADE) {
        burst->cues = evade_body_cues; burst->count = sizeof(evade_body_cues) / sizeof(*evade_body_cues);
    } else {
        if (source_body_resources[BODY_SRC_SWITCH_SIGN]) {
            burst->cues = source_swap_body_cues;
            burst->count = sizeof(source_swap_body_cues) / sizeof(*source_swap_body_cues);
        } else {
            burst->cues = swap_body_cues;
            burst->count = sizeof(swap_body_cues) / sizeof(*swap_body_cues);
        }
    }
    body_centre(actor, burst->departure);
    return issue_body_cues(burst, true);
}

static bool emit_sword_charge_flash(Word actor)
{
    Word effect = emit_body_feedback_fx(actor, BODY_CHARGE, false);
    if (effect) forge_log(1, "[rise-cb] sword charge torso FX %x", effect);
    return effect != 0;
}

static void emit_blade_steam_fx(Word actor, bool counter_timeout)
{
    Word effect = emit_body_feedback_fx(actor, counter_timeout ? BODY_TIMEOUT_STEAM : BODY_RELEASE_STEAM, false);
    if (effect) {
        unsigned slot = current_blade_slot(actor);
        const char *label = counter_timeout ? "CPP timeout" :
            body_bursts[3].red_exhaust && (slot == load_motions[PRESSURE_START].slot || slot == sword_motions[SWORD_PRESSURE].slot) ?
            "Sword pressure" : slot == axe_motions[AXE_SAW_CUT].slot ? "Saw activation" : "Discharge windup";
        forge_log(1, "[rise-cb] %s shield steam FX %x slot %u F%.1f", label, effect, slot,
                  (double)FIELD(float, actor, MAIN_FRAME));
    }
}

static void update_body_feedback(Word actor)
{
    for (unsigned i = 0; i < sizeof(body_bursts) / sizeof(*body_bursts); ++i) {
        struct BodyBurst *burst = &body_bursts[i];
        if (!burst->actor) continue;
        if (burst->actor != actor || burst->manager != FIELD(Word, base, 0x18509e8) ||
                burst->area != FIELD(uint8_t, actor, ROLL_AREA)) {
            clear_body_burst(burst);
            continue;
        }
        burst->age += FIELD(float, actor, 0x1c);
        float end = 0.f;
        for (unsigned n = 0; n < burst->count; ++n) {
            float stop = burst->cues[n].delay + burst->cues[n].life;
            if (stop > end) end = stop;
        }
        if (burst->age >= end) clear_body_burst(burst);
        else issue_body_cues(burst, burst->slot == current_blade_slot(actor));
    }
}

static bool body_feedback_position(Word effect, Word resource, float point[3])
{
    bool source_layer = false;
    for (unsigned layer = 0; layer < SOURCE_BODY_COUNT; ++layer)
        if (resource == source_body_resources[layer]) source_layer = true;
    for (unsigned flash = 0; flash < TORSO_COUNT; ++flash)
        if (resource == torso_flash_resources[flash]) source_layer = true;
    if (!source_layer && resource != scroll_glow_resource[0] && resource != scroll_glow_resource[1] &&
        resource != scroll_glow_resource[2] && resource != scroll_flash_resource[0] &&
        resource != scroll_flash_resource[1] && resource != ready_light_resource && resource != wire_motes_resource &&
        resource != scroll_arc_resource[0] && resource != scroll_arc_resource[1] && resource != scroll_evade_motes_resource &&
        resource != vent_plume_resource && resource != vent_throat_resource && resource != equipment_spark_resource &&
        resource != steam_resource[0] && resource != steam_resource[1] && resource != cpp_charge_ring_resource)
        return false;
    for (unsigned i = 0; i < sizeof(body_bursts) / sizeof(*body_bursts); ++i) {
        struct BodyBurst *burst = &body_bursts[i];
        if (!burst->actor || burst->manager != FIELD(Word, base, 0x18509e8)) continue;
        for (unsigned n = 0; n < burst->count; ++n) {
            if (burst->sprites[n].resource != resource || burst->age >= burst->cues[n].delay + burst->cues[n].life ||
                wirebug_child(burst->sprites[n].proof, resource) != effect) continue;
            body_point(burst, n, point);
#ifdef RISE_CB_TRACE_FEEDBACK
            if (burst->cues[n].mount == FLASH_SPINE && !(burst->drawn & (1u << n))) {
                burst->drawn |= 1u << n;
                forge_log(1, "[rise-cb] torso flash %u drew at slot %u F%.1f, position %.1f %.1f %.1f",
                    burst->cues[n].material - TORSO_FIRST, burst->slot, (double)burst->age,
                    (double)point[0], (double)point[1], (double)point[2]);
            }
            if (burst->cues == source_steam_cues && !(burst->drawn & (1u << n))) {
                burst->drawn |= 1u << n;
                forge_log(1, "[rise-cb] source steam layer %u drawn slot %u at %.1f %.1f %.1f",
                    n, burst->slot, (double)point[0], (double)point[1], (double)point[2]);
            }
            if (burst->cues[n].material >= BODY_SRC_FIRST && !(burst->drawn & (1u << n))) {
                burst->drawn |= 1u << n;
                unsigned layer = burst->cues[n].material - BODY_SRC_FIRST;
                forge_log(1, "[rise-cb] source effect UID %u entered native draw", source_body_fx[layer].uid);
            }
#endif
            return true;
        }
    }
    return false;
}
