/* A GU Great Thunderbug and a cyan light mark the HunterWire endpoint. */
static Word wire_archive, wire_manager, wire_handle, wire_resource, wire_hang_resource;
static Word wire_glow_resource, wire_hang_glow_resource;
static Word wire_arrive_resource, wire_motes_resource;
static Word ready_flash_resource, ready_light_resource, cpp_charge_ring_resource;
static Word scroll_glow_resource[3];
enum {
#define SOURCE_BODY_LAYER(id, path, uid, delay, life) BODY_SRC_##id,
#include "source_body_fx.h"
#undef SOURCE_BODY_LAYER
    SOURCE_BODY_COUNT
};
static const struct { const char *path; uint16_t uid; uint8_t delay, life; } source_body_fx[] = {
#define SOURCE_BODY_LAYER(id, path, uid, delay, life) {path, uid, delay, life},
#include "source_body_fx.h"
#undef SOURCE_BODY_LAYER
};
static Word source_body_resources[SOURCE_BODY_COUNT];
static Word scroll_flash_resource[2];
static Word scroll_arc_resource[2], scroll_evade_motes_resource, steam_resource[2];
enum TorsoFlash { TORSO_CHARGE, TORSO_SWAP, TORSO_EVADE, TORSO_AIKI, TORSO_COUNTER, TORSO_COUNT };
enum { TORSO_FLASH_UID = 0x3ec5 };
static const char *const torso_flash_paths[TORSO_COUNT] = {
    "effect/rise_cb/torso_charge", "effect/rise_cb/torso_swap", "effect/rise_cb/torso_evade",
    "effect/rise_cb/torso_aiki", "effect/rise_cb/torso_counter",
};
static Word torso_flash_resources[TORSO_COUNT];
static Word equipment_spark_resource;
static Word pin_mark_resource[2];
enum { READY_FLASH_UID = 0x3e54, READY_LIGHT_UID = 0x3e55 };
enum { WIRE_ARRIVE_UID = 0x3e56, WIRE_MOTES_UID = 0x3e57 };
enum { PIN_IMPACT_UID = 0x3e62, PIN_ELEMENT_UID = 0x3e63 };
static bool wire_failed;
static void (*native_wirebug_draw)(Word, Word, Word, Word);
static void (*native_wirebug_glow_draw)(Word, Word, Word, Word);
#ifdef RISE_CB_TRACE_FEEDBACK
static Call native_textured_scene_sampler, native_untextured_scene_sampler;
static bool traced_textured_water, traced_untextured_water;

static Word trace_textured_scene_sampler(Word queue, Word context, Word packet, Word args)
{
    Word result = native_textured_scene_sampler(queue, context, packet, args);
    if (!traced_textured_water && (FIELD(Word, packet, 4) & 0x200001u) == 0x200001u) {
        traced_textured_water = true;
        forge_log(1, "[rise-cb] textured distortion program %u texture slot %u",
            FIELD(Word, context, 0x4110) & 0xfff, FIELD(uint16_t, packet, 2) & 0x3ff);
    }
    return result;
}

static Word trace_untextured_scene_sampler(Word queue, Word context, Word packet, Word mode)
{
    Word result = native_untextured_scene_sampler(queue, context, packet, mode);
    if (!traced_untextured_water && mode == 12) {
        traced_untextured_water = true;
        forge_log(1, "[rise-cb] secondary distortion program %u texture slot %u",
            FIELD(Word, context, 0x4110) & 0xfff, FIELD(uint16_t, packet, 2) & 0x3ff);
    }
    return result;
}
#endif

static bool wire_path_matches(Word object, const char *path)
{
    const char *stored = (const char *)(uintptr_t)(object + 8);
    for (unsigned i = 0; i < 64; ++i) {
        char c = stored[i] == '\\' ? '/' : stored[i];
        if (c != path[i]) return false;
        if (!c) return true;
    }
    return false;
}

static Word saw_rim_resource, vent_plume_resource, red_sword_resource, saed_impact_resource;
static Word saed_gu_core_resource, saed_gu_electric_resource;
static Word shield_spark_resource, sword_charge_spark_resource, red_sword_start_resource, vent_throat_resource;
#include "shield_phial_fx.h"
static Word shield_phial_resource[SHIELD_PHIAL_EFFECTS];
enum { SAW_RIM_UID = 0x3e70, VENT_PLUME_UID, SAED_IMPACT_UID, SAED_ELEMENT_UID };
enum { SAED_GU_CORE_UID = 0x3ec0, SAED_GU_ELECTRIC_UID };
enum { SWAP_RED_UID = 0x3e79, SWAP_BLUE_UID, REDIRECTION_GLOW_UID, SWAP_FLASH_UID, REDIRECTION_FLASH_UID };
enum { SWAP_ARC_UID = 0x3e7e, SWAP_WAKE_UID, STEAM_PLUME_UID = 0x3e89, STEAM_CORE_UID };
enum { RED_SWORD_UID = 0x3e80, CPP_CHARGE_RING_UID = 0x3e8b };
enum { SHIELD_SPARK_UID = 0x3e82 };
enum { SWORD_CHARGE_SPARK_UID = 0x3ec2, RED_SWORD_START_UID, SCROLL_EVADE_MOTES_UID };
enum { VENT_THROAT_UID = TORSO_FLASH_UID + TORSO_COUNT, EQUIPMENT_SPARK_UID };

static bool load_wire_fx(void)
{
    if (!native_wirebug_draw || wire_failed) return false;
    if (!wire_archive) {
        Word resources = FIELD(Word, base, 0x2126a64);
        if (!resources) return false;
        typedef Word (*Load)(Word, Word, const char *, unsigned);
        Load load = (Load)(uintptr_t)FIELD(Word, FIELD(Word, resources, 0), 0x30);
        wire_archive = load(resources, base + 0x2124df0, "arc/forge/rise_cb_wire", 1);
        if (!wire_archive) {
            wire_failed = true;
            return false;
        }
    }
    unsigned flags = FIELD(uint8_t, wire_archive, 0x50);
    Word manager = FIELD(Word, base, 0x18509e8);
    if (flags & 0x50) {
        forge_log(2, "[rise-cb] wirebug model archive could not load (%x)", flags);
        wire_failed = true;
        return false;
    }
    if (!(flags & 1) || !manager || FIELD(Word, base, 0x188a0d4) != manager ||
            FIELD(Word, manager, 0) != base + 0x1731534) return false;
    if (wire_handle && wire_manager == manager) return true;

    Word objects = FIELD(Word, wire_archive, 0x64);
    unsigned count = FIELD(Word, wire_archive, 0x68);
    if (!objects || !count) return false;
    Word pel = 0;
    for (unsigned i = 0; i < count; ++i) {
        Word object = FIELD(Word, objects, 4 * i);
        if (!object) return false;
        unsigned child = FIELD(uint8_t, object, 0x50);
        if (child & 0x50) {
            forge_log(2, "[rise-cb] wirebug model member could not load (%u, %x)", i, child);
            wire_failed = true;
            return false;
        }
        if (!(child & 1)) return false;
        if (wire_path_matches(object, "effect/rise_cb/wirebug")) wire_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/wirebug_hang")) wire_hang_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/wirebug_glow")) wire_glow_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/wirebug_hang_glow")) wire_hang_glow_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/wirebug_arrive")) wire_arrive_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/wirebug_motes")) wire_motes_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/ready_flash")) ready_flash_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/ready_light")) ready_light_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/cpp_charge_ring")) cpp_charge_ring_resource = object;
        for (unsigned layer = 0; layer < SOURCE_BODY_COUNT; ++layer)
            if (wire_path_matches(object, source_body_fx[layer].path)) source_body_resources[layer] = object;
        for (unsigned flash = 0; flash < TORSO_COUNT; ++flash)
            if (wire_path_matches(object, torso_flash_paths[flash])) torso_flash_resources[flash] = object;
        if (wire_path_matches(object, "effect/rise_cb/swap_red")) scroll_glow_resource[0] = object;
        if (wire_path_matches(object, "effect/rise_cb/swap_blue")) scroll_glow_resource[1] = object;
        if (wire_path_matches(object, "effect/rise_cb/redirection")) scroll_glow_resource[2] = object;
        if (wire_path_matches(object, "effect/rise_cb/swap_flash")) scroll_flash_resource[0] = object;
        if (wire_path_matches(object, "effect/rise_cb/redirection_flash")) scroll_flash_resource[1] = object;
        if (wire_path_matches(object, "effect/rise_cb/swap_arc")) scroll_arc_resource[0] = object;
        if (wire_path_matches(object, "effect/rise_cb/swap_wake")) scroll_arc_resource[1] = object;
        if (wire_path_matches(object, "effect/rise_cb/scroll_evade_motes")) scroll_evade_motes_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/vent_steam")) steam_resource[0] = object;
        if (wire_path_matches(object, "effect/rise_cb/vent_steam_core")) steam_resource[1] = object;
        if (wire_path_matches(object, "effect/rise_cb/saw_rim")) saw_rim_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/discharge_plume")) vent_plume_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/red_sword")) red_sword_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/shield_spark")) shield_spark_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/sword_charge_spark")) sword_charge_spark_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/red_sword_start")) red_sword_start_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/discharge_throat")) vent_throat_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/equipment_spark")) equipment_spark_resource = object;
        for (unsigned variant = 0; variant < SHIELD_PHIAL_EFFECTS; ++variant)
            if (wire_path_matches(object, shield_phial_fx[variant].path)) shield_phial_resource[variant] = object;
        if (wire_path_matches(object, "effect/rise_cb/saed_impact")) saed_impact_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/saed_gu_core")) saed_gu_core_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/saed_gu_electric")) saed_gu_electric_resource = object;
        if (wire_path_matches(object, "effect/rise_cb/pin_impact")) pin_mark_resource[0] = object;
        if (wire_path_matches(object, "effect/rise_cb/pin_element")) pin_mark_resource[1] = object;
        if (FIELD(Word, object, 0) == base + 0x175261c &&
                wire_path_matches(object, "effect/pel/pl/rise_cb_wire")) pel = object;
    }
    if (!pel || !wire_resource) return false;
    wire_handle = call(0x3268d8, manager, pel, 0, 0);
    if (!wire_handle || FIELD(Word, wire_handle, 4) >= FIELD(Word, manager, 0x5c)) {
        wire_failed = true;
        return false;
    }
    wire_manager = manager;
    forge_log(1, "[rise-cb] wirebug model bank ready (%u members)", count);
    return true;
}

static Word emit_group2_fx(Word actor, Word handle, const float point[3], unsigned uid)
{
    uint8_t storage[0x110] __attribute__((aligned(16)));
    Word request = (Word)(uintptr_t)storage;
    call(0x40b10, request, 0, 0, 0);
    FIELD(Word, request, 8) = 2;
    FIELD(Word, request, 20) |= 1;
    for (unsigned i = 0; i < 3; ++i) FIELD(float, request, 32 + 4 * i) = point[i];
    FIELD(Word, request, 44) = 0;
    typedef Word (*Spawn)(Word, Word, Word, Word, Word, Word);
    Spawn spawn = (Spawn)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x138);
    Word proof = spawn(actor, handle, 2, uid, request, FIELD(Word, actor, 0x3310));
    call(0x40b50, request, 0, 0, 0);
    return proof;
}

static bool is_wirebug_effect(Word effect)
{
    if (!effect) return false;
    Word resource = FIELD(Word, effect, 0xf4);
    return resource && (resource == wire_resource || resource == wire_hang_resource);
}

static bool wirebug_child_matches(Word effect, Word resource)
{
    return resource && effect && FIELD(Word, effect, 0) == base + 0x17317dc &&
        FIELD(Word, effect, 0xf4) == resource;
}

static Word wirebug_child(Word proof, Word resource)
{
    /* The PEL instance is uMHEffectCore and owns a uMHProofEffect child. */
    if (!proof || FIELD(Word, proof, 0) != base + 0x1731578) return 0;
    Word effect = FIELD(Word, proof, 0x150);
    return wirebug_child_matches(effect, resource) ? effect : 0;
}

static void finish_wirebug_child(Word effect, Word resource)
{
    if (wire_manager != FIELD(Word, base, 0x18509e8)) return;
    if (!wirebug_child_matches(effect, resource)) return;
    /* uEffect::Finish closes the native generators before their full lifetime. */
    Word finish = FIELD(Word, FIELD(Word, effect, 0), 0x70);
    if (finish == base + 0x9bd2d4) call(0x9bd2d4, effect, 0, 0, 0);
}

static void finish_hanging_wirebug(Word effect)
{
    finish_wirebug_child(effect, wire_hang_resource);
}

#include "pin_fx.inc"
#include "charge_fx.inc"
#include "body_feedback.inc"
#include "travel_wire.inc"

static struct {
    Word actor, manager, resource, proof, effect;
    unsigned area;
    enum TravelWireKind kind;
} wirebug_glow;

static Word wirebug_glow_child(void)
{
    if (wirebug_glow.manager != wire_manager || wire_manager != FIELD(Word, base, 0x18509e8)) return 0;
    if (wirebug_glow.proof) {
        Word child = wirebug_child(wirebug_glow.proof, wirebug_glow.resource);
        if (child) {
            wirebug_glow.effect = child;
            wirebug_glow.proof = 0;
        }
    }
    return wirebug_glow.effect;
}

static void update_wirebug_glow(Word actor)
{
    enum TravelWireKind next = actor ? travel_wire.kind : WIRE_NONE;
    if (wirebug_glow.actor != actor || wirebug_glow.manager != travel_wire.manager ||
        wirebug_glow.area != travel_wire.area || wirebug_glow.kind != next) {
        if (wirebug_glow.manager == travel_wire.manager && wirebug_glow.area == travel_wire.area)
            finish_wirebug_child(wirebug_glow_child(), wirebug_glow.resource);
        wirebug_glow.actor = actor;
        wirebug_glow.manager = travel_wire.manager;
        wirebug_glow.area = travel_wire.area;
        wirebug_glow.kind = next;
        wirebug_glow.resource = wirebug_glow.proof = wirebug_glow.effect = 0;
    }
    if (!next || !native_wirebug_glow_draw || wirebug_glow.resource ||
        wire_manager != wirebug_glow.manager || !wire_handle) return;
    bool hanging = next == WIRE_HANG;
    if (!hanging && travel_wire.age < WIRE_FLY_DURATION) return;
    Word resource = hanging ? wire_hang_glow_resource : wire_glow_resource;
    if (!resource) return;
    wirebug_glow.proof = emit_group2_fx(actor, wire_handle, travel_wire.point, hanging ? 0x3e53 : 0x3e52);
    if (wirebug_glow.proof) {
        wirebug_glow.resource = resource;
        forge_log(1, "[rise-cb] %s wirebug glow at %.1f", travel_specs[next].name, (double)travel_wire.age);
        // The short 9010 flash and 9009 motes fade in world space after the insect arrives.
        if (!hanging && travel_wire.age < WIRE_FLY_DURATION + 4.f && wire_arrive_resource && wire_motes_resource) {
            Word flash = emit_group2_fx(actor, wire_handle, travel_wire.end, WIRE_ARRIVE_UID);
            Word motes = emit_group2_fx(actor, wire_handle, travel_wire.end, WIRE_MOTES_UID);
            forge_log(1, "[rise-cb] %s wirebug arrival flash/motes %u/%u", travel_specs[next].name, !!flash, !!motes);
        }
    }
}

static void draw_wirebug_glow(Word generator, Word render, Word pass, Word output)
{
    Word effect = FIELD(Word, generator, 8);
    Word resource = effect ? FIELD(Word, effect, 0xf4) : 0;
    float mark[3];
    const float *point = 0;
    Word scaled_particle = 0;
    float original_scale[2][2];
    if (resource && (resource == pin_mark_resource[0] || resource == pin_mark_resource[1])) {
        if (!pin_mark_position(effect, resource, mark)) return;
        point = mark;
    } else if (resource && (resource == source_body_resources[BODY_SRC_AED_PHIAL_BUILDUP] ||
                           resource == source_body_resources[BODY_SRC_AED_ELEMENT_BUILDUP])) {
        if (!attached_phial_buildup_position(effect, resource, mark)) return;
        point = mark;
    } else if (resource && body_feedback_position(effect, resource, mark)) {
        point = mark;
    } else if (resource && is_equipment_light(resource)) {
        if (!charge_glow_position(effect, resource, mark)) return;
        point = mark;
    } else if (wirebug_glow.kind == travel_wire.kind && wirebug_child_matches(effect, wirebug_glow.resource) &&
            wirebug_glow_child() == effect) {
        point = travel_wire.point;
    }
    if (point) {
        Word particle = FIELD(Word, generator, 0xb0);
        if (particle) {
            /* Like the model generator, the native billboard interpolates two
               position samples. Keep both at the shared world-space endpoint. */
            for (unsigned sample = 0; sample < 2; ++sample)
                for (unsigned i = 0; i < 3; ++i)
                    FIELD(float, particle, 0x20 + 16 * sample + 4 * i) = point[i];
            float width = 1.f, height = 1.f, minimum_aspect = 0.f, short_axis_gain = 1.f;
            if (resource == scroll_arc_resource[0] || resource == scroll_arc_resource[1]) {
                width = 2.8f;
                height = 2.3f;
            } else if (resource == scroll_flash_resource[0]) {
                width = height = 1.65f;
            } else if (resource == scroll_flash_resource[1]) {
                width = 2.75f;
                height = 1.5f;
            } else if (resource == vent_plume_resource || resource == vent_throat_resource) {
                width = 2.3f;
                height = 3.0f;
                minimum_aspect = .68f;
                short_axis_gain = 1.8f;
            } else if (resource == steam_resource[0] || resource == steam_resource[1]) {
                width = 2.3f;
                height = 3.0f;
            } else if (resource == sword_charge_spark_resource) {
                width = height = 2.45f;
                minimum_aspect = .43f;
                short_axis_gain = 2.08f;
            }
            for (unsigned flash = 0; flash < TORSO_COUNT; ++flash) {
                if (resource != torso_flash_resources[flash]) continue;
                width = 3.35f;
                height = 3.15f;
                minimum_aspect = .83f;
                short_axis_gain = 2.86f;
                break;
            }
            /* The GU type-0 draw reads X/Y size from the two interpolation
               samples at 0x70/0x78. Keep other generators and the sim state native. */
            if (width > 1.f && FIELD(uint8_t, generator, 0x46) == 0) {
                scaled_particle = particle;
                for (unsigned sample = 0; sample < 2; ++sample) {
                    unsigned at = 0x70 + 16 * sample;
                    original_scale[sample][0] = FIELD(float, particle, at);
                    original_scale[sample][1] = FIELD(float, particle, at + 8);
                    float x = original_scale[sample][0], y = original_scale[sample][1];
                    float extent_x = (x < 0.f ? -x : x) * width;
                    float extent_y = (y < 0.f ? -y : y) * height;
                    /* Bound the long axis from the short axis. Some native
                       sprites use a very long streak at the apex. */
                    if (minimum_aspect > 0.f) {
                        float thickness = (extent_x < extent_y ? extent_x : extent_y) * short_axis_gain;
                        float limit = thickness / minimum_aspect;
                        extent_x = extent_x < thickness ? thickness : extent_x > limit ? limit : extent_x;
                        extent_y = extent_y < thickness ? thickness : extent_y > limit ? limit : extent_y;
                    }
                    FIELD(float, particle, at) = x < 0.f ? -extent_x : extent_x;
                    FIELD(float, particle, at + 8) = y < 0.f ? -extent_y : extent_y;
                }
            }
        }
    }
    native_wirebug_glow_draw(generator, render, pass, output);
    if (scaled_particle) {
        for (unsigned sample = 0; sample < 2; ++sample) {
            unsigned at = 0x70 + 16 * sample;
            FIELD(float, scaled_particle, at) = original_scale[sample][0];
            FIELD(float, scaled_particle, at + 8) = original_scale[sample][1];
        }
    }
}

static void draw_wirebug(Word generator, Word render, Word pass, Word unused)
{
    Word effect = FIELD(Word, generator, 8);
    if (is_wirebug_effect(effect)) {
        if (travel_wire_effect() != effect) return;
        Word particle = FIELD(Word, generator, 0xb0);
        if (!particle) return;
        if (!travel_wire.drawn) {
            travel_wire.drawn = true;
            forge_log(1, "[rise-cb] %s wirebug model draw at %.1f",
                travel_specs[travel_wire.kind].name, (double)travel_wire.age);
        }
        float yaw = (int16_t)travel_wire.heading * (3.14159265f / 32768.f);
        float roll = 0.18f * hopper_sine((uint16_t)(travel_wire.age * 5900.f));
        for (unsigned sample = 0; sample < 2; ++sample) {
            unsigned next = sample * 16;
            /* Model interpolation reads world position, Euler angles,
             * offsets and scale from the native type-5 particle samples. */
            for (unsigned i = 0; i < 3; ++i) {
                FIELD(float, particle, 0x20 + next + 4 * i) = travel_wire.point[i];
                FIELD(float, particle, 0x80 + next + 4 * i) = 0.f;
                FIELD(float, particle, 0xd0 + next + 4 * i) = 2.f;
            }
            FIELD(float, particle, 0x40 + 4 * sample) = 1.f;
            FIELD(float, particle, 0x60 + next) = 0.f;
            FIELD(float, particle, 0x64 + next) = yaw;
            FIELD(float, particle, 0x68 + next) = roll;
        }
    }
    native_wirebug_draw(generator, render, pass, unused);
}

static void update_wire_fx(Word actor)
{
    if (actor) load_wire_fx();
    update_travel_wire(actor);
    update_wirebug_glow(actor);
    update_charge_glows(actor);
    update_attached_phial_buildup(actor);
    update_phial_visuals(actor);
    update_body_feedback(actor);
}

static void install_wire_fx(void)
{
#ifdef RISE_CB_TRACE_FEEDBACK
    unsigned textured = 0xbb2b0c, secondary = 0xbb4dd8;
    if (morph_weapon_entry(textured, 0xe92d4ff0u, 0xe5927004u))
        forge_hook_create((void *)(uintptr_t)(base + textured), (void *)trace_textured_scene_sampler,
            (void **)&native_textured_scene_sampler);
    if (morph_weapon_entry(secondary, 0xe92d4ff0u, 0xe28db01cu))
        forge_hook_create((void *)(uintptr_t)(base + secondary), (void *)trace_untextured_scene_sampler,
            (void **)&native_untextured_scene_sampler);
#endif
    unsigned address = 0xa956d8;
    if (FIELD(Word, base, address) == 0xe5d03046 && FIELD(Word, base, address + 4) == 0xe353001e)
        forge_hook_create((void *)(uintptr_t)(base + address), (void *)draw_wirebug, (void **)&native_wirebug_draw);
    unsigned sprite = 0xa7b580;
    if (FIELD(Word, base, sprite) == 0xe5d03046 && FIELD(Word, base, sprite + 4) == 0xe3530018)
        forge_hook_create((void *)(uintptr_t)(base + sprite), (void *)draw_wirebug_glow,
            (void **)&native_wirebug_glow_draw);
}
