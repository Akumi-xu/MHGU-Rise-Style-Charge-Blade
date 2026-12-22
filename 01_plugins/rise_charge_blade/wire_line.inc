/* GU type-1 polyline. One native effect follows each active pair of endpoints. */
#include "counter_burst_data.h"
#include "aiki_ribbon_data.h"

enum WireLineSlot {
    WIRE_LINE_TRAVEL, WIRE_LINE_TRAVEL_SECOND, WIRE_LINE_READY_FLASH = 4, WIRE_LINE_READY_SPARK0,
    WIRE_LINE_READY_CONNECT_LEFT = WIRE_LINE_READY_SPARK0 + 6, WIRE_LINE_READY_CONNECT_RIGHT,
    WIRE_LINE_READY_CONNECT_LEFT_SECOND, WIRE_LINE_READY_CONNECT_RIGHT_SECOND,
    WIRE_LINE_COUNTER0, WIRE_LINE_COUNTER_BURST0 = WIRE_LINE_COUNTER0 + 6,
    WIRE_LINE_SAW = WIRE_LINE_COUNTER_BURST0 + 2 * CPP_RING_PARTICLES,
    WIRE_LINE_BLADE = WIRE_LINE_SAW + 2, WIRE_LINE_AIKI = WIRE_LINE_BLADE + 2,
    WIRE_LINE_CHARGE = WIRE_LINE_AIKI + 8,
    WIRE_LINE_BOOK = WIRE_LINE_CHARGE + 2, WIRE_LINE_SHOCK = WIRE_LINE_BOOK + 2,
    SHOCK_CAPACITY = 10, SHOCK_STRIPS = 8, WIRE_LINE_GUARD = WIRE_LINE_SHOCK + SHOCK_CAPACITY * SHOCK_STRIPS,
    WIRE_LINE_DISCHARGE = WIRE_LINE_GUARD + 3, WIRE_LINE_SWING = WIRE_LINE_DISCHARGE + 4,
    WIRE_LINE_COUNT = WIRE_LINE_SWING + 2,
};
enum WireLineVariant {
    SILK_STRAIGHT, SILK_HANG, SILK_FLIGHT, SILK_HOLD,
    SILK_RING_4, SILK_RING_3, SILK_RING_2,
    SILK_READY_FLIGHT, SILK_READY_HOLD, SILK_COUNTER_ANCHOR, SILK_ANCHOR_FADE, SILK_RING_GLOW,
    SILK_RETRACT, SILK_RETRACT_GLOW, SILK_CAST, SAW_RIBBON, SILK_AIKI,
#define CB_BRUSH(name, path, uid) BRUSH_##name,
#include "brushes.h"
#ifdef CB_EXPANSION_MOUNTS
#include "expansion_brushes.h"
#endif
#undef CB_BRUSH
    SILK_VARIANT_COUNT,
};
_Static_assert((int)CPP_RING_POINTS == (int)SW_N_RING_OUTER, "Counter geometry changed");
static const unsigned shared_line_index[SAW_RIBBON] = {
    [SILK_STRAIGHT] = SW_SILK_LINE,
    [SILK_HANG] = SW_SILK_LINE_HANG,
    [SILK_FLIGHT] = SW_FLIGHT,
    [SILK_HOLD] = SW_HOLD,
    [SILK_RING_4] = SW_RING_OUTER,
    [SILK_RING_3] = SW_RING_MIDDLE,
    [SILK_RING_2] = SW_RING_INNER,
    [SILK_READY_FLIGHT] = SW_TWIST,
    [SILK_READY_HOLD] = SW_TWIST_HOLD,
    [SILK_COUNTER_ANCHOR] = SW_ANCHOR,
    [SILK_ANCHOR_FADE] = SW_ANCHOR_FADE,
    [SILK_RETRACT] = SW_RETRACT,
    [SILK_RETRACT_GLOW] = SW_RETRACT_GLOW,
    [SILK_CAST] = SW_CAST_SILK,
    [SILK_RING_GLOW] = SW_RING_GLOW,
};
static const struct {
    const char *path;
    unsigned uid, vertices;
} silk_variants[] = {
    [SILK_STRAIGHT] = {0, SW_UID_SILK_LINE, SW_N_SILK_LINE},
    [SILK_HANG] = {0, SW_UID_SILK_LINE_HANG, SW_N_SILK_LINE_HANG},
    [SILK_FLIGHT] = {0, SW_UID_FLIGHT, SW_N_FLIGHT},
    [SILK_HOLD] = {0, SW_UID_HOLD, SW_N_HOLD},
    [SILK_RING_4] = {0, SW_UID_RING_OUTER, SW_N_RING_OUTER},
    [SILK_RING_3] = {0, SW_UID_RING_MIDDLE, SW_N_RING_MIDDLE},
    [SILK_RING_2] = {0, SW_UID_RING_INNER, SW_N_RING_INNER},
    [SILK_READY_FLIGHT] = {0, SW_UID_TWIST, SW_N_TWIST},
    [SILK_READY_HOLD] = {0, SW_UID_TWIST_HOLD, SW_N_TWIST_HOLD},
    [SILK_COUNTER_ANCHOR] = {0, SW_UID_ANCHOR, SW_N_ANCHOR},
    [SILK_ANCHOR_FADE] = {0, SW_UID_ANCHOR_FADE, SW_N_ANCHOR_FADE},
    [SILK_RING_GLOW] = {0, SW_UID_RING_GLOW, SW_N_RING_GLOW},
    [SILK_RETRACT] = {0, SW_UID_RETRACT, SW_N_RETRACT},
    [SILK_RETRACT_GLOW] = {0, SW_UID_RETRACT_GLOW, SW_N_RETRACT_GLOW},
    [SILK_CAST] = {0, SW_UID_CAST_SILK, SW_N_CAST_SILK},
    [SAW_RIBBON] = {"effect/rise_cb/saw_spark_ribbon", 0x3e81, 13},
    [SILK_AIKI] = {"effect/rise_cb/aiki_ribbon", 0x3e62, 5},
#define CB_BRUSH(name, path, uid) [BRUSH_##name] = {path, uid, 13},
#include "brushes.h"
#ifdef CB_EXPANSION_MOUNTS
#include "expansion_brushes.h"
#endif
#undef CB_BRUSH
};

struct WireLine {
    Word actor, proof, effect, resource, manager;
    unsigned area, wrist, strand;
    enum WireLineVariant variant;
    float start[3], end[3], age;
    const float (*path)[3];
    bool drawn;
};

static struct WireLine wire_lines[WIRE_LINE_COUNT];
static Word wire_line_archive, wire_line_manager, wire_line_handle, wire_line_resources[SILK_VARIANT_COUNT];
static bool wire_line_failed;
static void (*native_wire_line_draw)(Word, Word, Word, Word);
static bool counter_wire_mount(Word actor, float position[3]);
static void refresh_ready_wire_path(Word actor, unsigned slot);
static bool refresh_discharge_wire(Word actor, unsigned slot, unsigned count);

static bool load_wire_lines(void)
{
    if (!native_wire_line_draw || wire_line_failed) return false;
    if (!wire_line_archive) {
        Word resources = FIELD(Word, base, 0x2126a64);
        if (!resources) return false;
        typedef Word (*Load)(Word, Word, const char *, unsigned);
        Load load = (Load)(uintptr_t)FIELD(Word, FIELD(Word, resources, 0), 0x30);
        wire_line_archive = load(resources, base + 0x2124df0, "arc/forge/rise_cb_line", 1);
        if (!wire_line_archive) {
            wire_line_failed = true;
            return false;
        }
    }
    Word manager = FIELD(Word, base, 0x18509e8);
    unsigned flags = FIELD(uint8_t, wire_line_archive, 0x50);
    if (flags & 0x50) {
        wire_line_failed = true;
        forge_log(2, "[rise-cb] silk line archive could not load (%x)", flags);
        return false;
    }
    if (!(flags & 1) || !manager || FIELD(Word, base, 0x188a0d4) != manager ||
        FIELD(Word, manager, 0) != base + 0x1731534) return false;
    if (shared_manager == manager && shared_handle && !wire_line_resources[SILK_STRAIGHT])
        for (unsigned i=0; i<SAW_RIBBON; ++i) wire_line_resources[i]=shared_effect[shared_line_index[i]];
    if (wire_line_handle && wire_line_manager == manager) return true;

    Word objects = FIELD(Word, wire_line_archive, 0x64), pel = 0;
    unsigned count = FIELD(Word, wire_line_archive, 0x68);
    /* Required emitters are checked by path below. The textures and optional
       emitters may differ between builds. */
    if (!objects || !count) return false;
    for (unsigned i = 0; i < count; ++i) {
        Word object = FIELD(Word, objects, 4 * i);
        if (!object) return false;
        unsigned child = FIELD(uint8_t, object, 0x50);
        if (child & 0x50) {
            wire_line_failed = true;
            forge_log(2, "[rise-cb] silk line member could not load (%u, %x)", i, child);
            return false;
        }
        if (!(child & 1)) return false;
        for (unsigned variant = SAW_RIBBON; variant < SILK_VARIANT_COUNT; ++variant)
            if (wire_path_matches(object, silk_variants[variant].path)) wire_line_resources[variant] = object;
        if (FIELD(Word, object, 0) == base + 0x175261c &&
            wire_path_matches(object, "effect/pel/pl/rise_cb_line")) pel = object;
    }
    if (!pel) return false;
    for (unsigned variant = SAW_RIBBON; variant < SILK_AIKI; ++variant)
        if (!wire_line_resources[variant]) return false;
    wire_line_handle = call(0x3268d8, manager, pel, 0, 0);
    if (!wire_line_handle || FIELD(Word, wire_line_handle, 4) >= FIELD(Word, manager, 0x5c)) {
        wire_line_failed = true;
        return false;
    }
    wire_line_manager = manager;
    forge_log(1, "[rise-cb] silk line bank ready (%u members)", count);
    return true;
}

static Word wire_line_child(struct WireLine *line)
{
    if (line->proof) {
        Word child = wirebug_child(line->proof, line->resource);
        if (child) {
            line->effect = child;
            line->proof = 0;
        }
    }
    return line->effect;
}

static bool wire_line_owned(const struct WireLine *line, Word actor)
{
    return actor && actor == line->actor && line->area == FIELD(uint8_t, actor, ROLL_AREA) &&
        line->manager == FIELD(Word, base, 0x18509e8);
}

static void clear_wire_line(enum WireLineSlot slot, Word actor)
{
    struct WireLine *line = &wire_lines[slot];
    if (wire_line_owned(line, actor)) {
        Word effect = wire_line_child(line);
        if (wirebug_child_matches(effect, line->resource) &&
            FIELD(Word, FIELD(Word, effect, 0), 0x70) == base + 0x9bd2d4)
            call(0x9bd2d4, effect, 0, 0, 0);
    }
    line->actor = line->proof = line->effect = 0;
    line->wrist = 0;
    line->strand = 0;
    line->path = 0;
}

static void set_wire_layer(enum WireLineSlot slot, Word actor, const float start[3], const float end[3],
    enum WireLineVariant variant, float age)
{
    if (!actor || !load_wire_lines()) return;
    struct WireLine *line = &wire_lines[slot];
    Word resource = wire_line_resources[variant];
    if (!resource || (variant < SAW_RIBBON && (shared_manager != wire_line_manager || !shared_handle))) return;
    if (!wire_line_owned(line, actor) || line->resource != resource ||
        (line->effect && !wirebug_child_matches(line->effect, resource))) {
        clear_wire_line(slot, actor);
        line->actor = actor;
        line->area = FIELD(uint8_t, actor, ROLL_AREA);
        line->manager = wire_line_manager;
        line->resource = resource;
        line->variant = variant;
        line->drawn = false;
        line->proof = emit_group2_fx(actor, variant < SAW_RIBBON ? shared_handle : wire_line_handle, start, silk_variants[variant].uid);
        if (!line->proof) {
            line->actor = 0;
            return;
        }
    }
    line->age = age;
    for (unsigned i = 0; i < 3; ++i) {
        line->start[i] = start[i];
        line->end[i] = end[i];
    }
}

static void set_wire_path(enum WireLineSlot slot, Word actor, const float points[][3], enum WireLineVariant variant)
{
    set_wire_layer(slot, actor, points[0], points[silk_variants[variant].vertices - 1], variant, 0.f);
    if (wire_lines[slot].actor == actor) wire_lines[slot].path = points;
}

#include "blade_flow.inc"
#ifdef CB_EXPANSION_MOUNTS
#include "expansion_trail.inc"
#endif

static float weapon_paths[4][13][3];

static bool weapon_ribbon_path(Word actor, unsigned layer)
{
    if (!actor || !(FIELD(uint8_t, actor, DRAWN) & 1)) return false;
    float (*points)[3] = weapon_paths[layer];
    if (layer < 2) {
        /* MOT133/168 50:510 has no bottle filter. 50:10..15 uses one. */
        if (discharge_rotor_active(actor)) return discharge_rotor_points(actor,layer,0,points);
        if (!saw_teeth_visible(actor)) return false;
        struct SawRimPose pose;
        if (!saw_rim_pose(actor, &pose)) return false;
        for (unsigned i = 0; i < 13; ++i)
            saw_rim_point(&pose, 12 * layer + i, points[i]);
        return true;
    }
    if (!FIELD(Word, actor, CB_FORM) || !sword_buff_active(actor)) return false;
    Word model = FIELD(Word, actor, 0x23a0);
    if (!model || FIELD(Word, model, 0x30) != actor) return false;
    float extent = 1.f;
    if (sword_active(actor) && sword_move == SWORD_PRESSURE) {
        float frame = FIELD(float, actor, MAIN_FRAME);
        if (frame <= SWORD_ATTACH_FIRST) return false;
        if (frame < SWORD_ATTACH_END) extent = (frame - SWORD_ATTACH_FIRST) / (SWORD_ATTACH_END - SWORD_ATTACH_FIRST);
    }
    float first = 0.f, last = extent;
    if (layer == 3) {
        float phase = charge_glow_clock / 32.f;
        float head = (phase - (int)phase) * 1.45f;
        first = (head > .45f ? head - .45f : 0.f) * extent;
        last = (head < 1.f ? head : 1.f) * extent;
    }
    for (unsigned i = 0; i < 13; ++i) {
        float t = first + (last - first) * (i / 12.f);
        for (unsigned j = 0; j < 3; ++j)
            points[i][j] = FIELD(float, model, 0xe0 + 4*j) + (26.f + 120.f*t) * FIELD(float, model, 0xd0 + 4*j);
        if (layer == 3) {
            /* A short climbing spark. Both endpoints stay on this frame's sword. */
            float zig = hopper_sine((uint16_t)(i*25793u + (unsigned)(charge_glow_clock*2600.f)));
            for (unsigned j=0;j<3;++j)
                points[i][j] += 8.f*zig*hopper_sine((uint16_t)(i*2731u))*FIELD(float,model,0xb0+4*j);
        }
        charge_camera_offset(actor, 18.f, points[i]);
    }
    return true;
}

static void update_weapon_ribbons(Word actor)
{
    for (unsigned layer = 0; layer < 4; ++layer) {
        enum WireLineSlot slot = WIRE_LINE_SAW + layer;
        struct WireLine *line = &wire_lines[slot];
        bool active = weapon_ribbon_path(actor, layer);
        if (!active || !wire_line_owned(line, actor) || line->age >= 110.f)
            clear_wire_line(slot, actor);
        if (!active) continue;
        float (*points)[3] = weapon_paths[layer];
        float age = line->actor ? line->age + FIELD(float, actor, 0x1c) : 0.f;
        enum WireLineVariant color = layer < 2 ? SAW_RIBBON : layer == 2 ? BRUSH_BLADE : BRUSH_EMBER;
        if (layer < 2 && discharge_rotor_active(actor))
            color = layer ? BRUSH_ROTOR_RED : BRUSH_ROTOR_HOT;
        set_wire_layer(slot, actor, points[0], points[12], color, age);
        if (line->actor == actor) line->path = points;
    }
}

static void set_wire_line(enum WireLineSlot slot, Word actor, const float start[3], const float end[3],
    bool long_lived)
{
    set_wire_layer(slot, actor, start, end, long_lived ? SILK_HANG : SILK_CAST, 0.f);
}

#ifdef AIKI_RIBBON_ENABLED
static float aiki_motion(float initial, float damping, float age)
{
    float distance = 0.f;
    for (; age >= 1.f; age -= 1.f, initial *= damping) distance += initial;
    return distance + initial * age;
}

static void update_aiki_ribbon(Word actor)
{
    static Word owner;
    static unsigned area, serial;
    static float age, origin[3], paths[8][5][3];
    if (!actor || (actor != owner && owner) || (owner && area != FIELD(uint8_t, actor, ROLL_AREA))) {
        for (unsigned strand = 0; strand < 8; ++strand) clear_wire_line(WIRE_LINE_AIKI + strand, actor);
        owner = 0;
    }
    if (!actor || shared_handle || torso_flash_resources[TORSO_SWAP] ||
            !load_wire_lines() || !wire_line_resources[SILK_AIKI]) return;
    if (scroll_bound(actor) && scroll_pose < SCROLL_EVADE_SWORD && scroll_feedback_serial != serial &&
            FIELD(float, actor, MAIN_FRAME) < 5.f) {
        owner = actor;
        area = FIELD(uint8_t, actor, ROLL_AREA);
        serial = scroll_feedback_serial;
        age = FIELD(float, actor, MAIN_FRAME);
        body_centre(actor, origin);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] Aiki acceptance ribbon start serial %u area %u", serial, area);
#endif
    } else if (owner) {
        age += FIELD(float, actor, 0x1c);
    }
    if (!owner) return;
    for (unsigned strand = 0; strand < 8; ++strand) {
        unsigned slot = WIRE_LINE_AIKI + strand;
        float spread = (float)((strand * 5 + serial) % 8) / 7.f;
        float end = AIKI_RIBBON_MIN + (AIKI_RIBBON_MAX - AIKI_RIBBON_MIN) * spread;
        if (age >= end + AIKI_RIBBON_FADE) {
            clear_wire_line(slot, actor);
            continue;
        }
        float fade = age <= end ? 1.f : (end + AIKI_RIBBON_FADE - age) / AIKI_RIBBON_FADE;
        for (unsigned vertex = 0; vertex < 5; ++vertex) {
            float sample = age - (4 - vertex) * fade;
            if (sample < 0.f) sample = 0.f;
            float radius = aiki_ribbon_radius + aiki_motion(aiki_ribbon_outward + aiki_ribbon_outward_jitter * spread,
                                                               aiki_ribbon_outward_coef, sample);
            float rise = aiki_motion(aiki_ribbon_rise + aiki_ribbon_rise_jitter * spread, aiki_ribbon_rise_coef, sample);
            unsigned turn = strand * 8192 + (unsigned)aiki_motion(aiki_ribbon_spin, aiki_ribbon_spin_coef, sample);
            paths[strand][vertex][0] = origin[0] + radius * hopper_sine((uint16_t)turn);
            paths[strand][vertex][1] = origin[1] + rise;
            paths[strand][vertex][2] = origin[2] + radius * hopper_sine((uint16_t)(turn + 16384));
        }
        set_wire_layer(slot, actor, paths[strand][0], paths[strand][4], SILK_AIKI, age);
        wire_lines[slot].path = paths[strand];
#ifdef RISE_CB_TRACE_FEEDBACK
        if (!strand && age < 1.f)
            forge_log(1, "[rise-cb] Aiki acceptance ribbon proof %x", wire_lines[slot].proof);
#endif
    }
    if (age >= AIKI_RIBBON_MAX + AIKI_RIBBON_FADE) owner = 0;
}
#else
static void update_aiki_ribbon(Word actor) { (void)actor; }
#endif

static bool silk_resource(Word resource)
{
    for (unsigned variant = 0; variant < SILK_VARIANT_COUNT; ++variant)
        if (wire_line_resources[variant] == resource) return true;
    return false;
}

static void write_silk_vertices(const struct WireLine *line, const float start[3], Word particle,
    unsigned offset, unsigned count)
{
    float d[3], cross[3] = {0}, up[3] = {0}, amplitude = 0.f;
    for (unsigned i = 0; i < 3; ++i) d[i] = line->end[i] - start[i];
    if (count > 2) {
        float length, ground;
        float plane = d[0] * d[0] + d[2] * d[2];
        float square = plane + d[1] * d[1];
        __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(square));
        __asm__("vsqrt.f32 %0, %1" : "=t"(ground) : "t"(plane));
        cross[0] = ground > 0.1f ? d[2] / ground : 1.f;
        cross[2] = ground > 0.1f ? -d[0] / ground : 0.f;
        up[0] = cross[2] * d[1] / length;
        up[1] = (cross[0] * d[2] - cross[2] * d[0]) / length;
        up[2] = -cross[0] * d[1] / length;
        float maximum = line->variant == SILK_FLIGHT || line->variant == SILK_READY_FLIGHT ? 12.f : 4.f;
        amplitude = length * .04f < maximum ? length * .04f : maximum;
    }
    for (unsigned vertex = 0; vertex < count; ++vertex) {
        float t = (float)vertex / (float)(count - 1);
        float curve = 4.f * t * (1.f - t) * amplitude;
        /* Translate the crossed source ribbons to two GU camera-facing strips
           sharing their hand and wirebug tips. */
        unsigned clock = (unsigned)(line->age * 3129.f + t * 32768.f) + line->strand * 32768;
        float a = curve * hopper_sine((uint16_t)clock);
        float b = curve * hopper_sine((uint16_t)(clock + 16384));
        for (unsigned sample = 0; sample < 2; ++sample) {
            for (unsigned i = 0; i < 3; ++i) {
                float origin = FIELD(float, particle, 0x20 + 16 * sample + 4 * i);
                float position = start[i] + t * d[i] + a * cross[i] + b * up[i];
                FIELD(float, particle, offset + 16 * (sample * count + vertex) + 4 * i) = position - origin;
            }
        }
    }
}

static void draw_wire_line(Word generator, Word render, Word pass, Word output)
{
    Word effect = FIELD(Word, generator, 8);
    Word resource = effect ? FIELD(Word, effect, 0xf4) : 0;
    if (!resource || !silk_resource(resource)) {
        native_wire_line_draw(generator, render, pass, output);
        return;
    }
    for (unsigned slot = 0; slot < WIRE_LINE_COUNT; ++slot) {
        struct WireLine *line = &wire_lines[slot];
        if (!line->actor || line->resource != resource || line->manager != FIELD(Word, base, 0x18509e8) ||
            wire_line_child(line) != effect) continue;
        Word particle = FIELD(Word, generator, 0xb0);
        unsigned offset = FIELD(uint16_t, generator, 0xd4);
        unsigned count = silk_variants[line->variant].vertices;
        if (!particle || FIELD(uint8_t, particle, 125) != count || offset < 0x80 || offset > 0x300) return;
        /* The actor pose may have advanced since the plugin update. */
        bool owned = wire_line_owned(line, line->actor);
        Word wrist = line->wrist && owned ? pin_joint_matrix(line->actor, line->wrist) : 0;
        float start[3];
        bool counter = owned && slot >= WIRE_LINE_COUNTER0 && slot < WIRE_LINE_COUNTER_BURST0 &&
            counter_wire_mount(line->actor, start);
        float span = 0.f;
        for (unsigned i = 0; i < 3; ++i) {
            if (!counter) start[i] = wrist ? FIELD(float, wrist, 48 + 4 * i) : line->start[i];
            float delta = line->end[i] - start[i];
            span += delta * delta;
        }
        /* GU adds each particle's translation sample before interpolation. */
        if (line->path) {
            if (!owned) return;
            if (slot >= WIRE_LINE_SAW && slot < WIRE_LINE_AIKI) {
                if (!owned || !weapon_ribbon_path(line->actor, slot - WIRE_LINE_SAW)) return;
            }
            if (owned && slot >= WIRE_LINE_READY_CONNECT_LEFT && slot <= WIRE_LINE_READY_CONNECT_RIGHT_SECOND)
                refresh_ready_wire_path(line->actor, slot);
            if (slot >= WIRE_LINE_DISCHARGE && slot < WIRE_LINE_SWING &&
                !refresh_discharge_wire(line->actor, slot, count)) return;
            float lead[3]={0};
#ifdef CB_EXPANSION_MOUNTS
            if (slot>=WIRE_LINE_SWING) {
                bool sword=line->variant==BRUSH_EX_EDGE || line->variant==BRUSH_EX_ARC || line->variant==BRUSH_HOT_SWORD;
                Word model=FIELD(Word,line->actor,sword ? 0x23a0 : 0x23a4);
                if (sword!=!!FIELD(Word,line->actor,CB_FORM) ||
                    !ex_swing_tip(line->actor,model,sword,lead)) return;
                for (unsigned i=0;i<3;i++) lead[i]-=line->path[count-1][i];
            }
#endif
            for (unsigned sample = 0; sample < 2; ++sample)
                for (unsigned vertex = 0; vertex < count; ++vertex) {
                    float follow = counter ? (float)(count - 1 - vertex) / (float)(count - 1) : 0.f;
                    for (unsigned i = 0; i < 3; ++i) {
                        float origin = FIELD(float, particle, 0x20 + 16 * sample + 4 * i);
                        float position = line->path[vertex][i] + follow * (start[i] - line->path[0][i]);
                        if (slot>=WIRE_LINE_SWING) {
                            float t=(float)vertex/(count-1);
                            position+=lead[i]*t*t*t;
                        }
                        FIELD(float, particle, offset + 16 * (sample * count + vertex) + 4 * i) =
                            position - origin;
                    }
                }
        } else {
            if (!(span >= 4.f)) return;
            write_silk_vertices(line, start, particle, offset, count);
        }
        if (!line->drawn) {
            line->drawn = true;
            if (slot < WIRE_LINE_SAW)
                forge_log(1, "[rise-cb] silk line slot %u rendered (%u vertices)", slot, count);
#ifdef RISE_CB_TRACE_FEEDBACK
            else if (slot >= WIRE_LINE_DISCHARGE)
                forge_log(1, "[rise-cb] Discharge silk %u material %u rendered slot %u F%.1f",
                    slot - WIRE_LINE_DISCHARGE, line->variant, current_blade_slot(line->actor),
                    (double)FIELD(float, line->actor, MAIN_FRAME));
            else if (slot >= WIRE_LINE_CHARGE) forge_log(1, "[rise-cb] stroke %u rendered slot %u F%.1f", slot - WIRE_LINE_CHARGE,
                current_blade_slot(line->actor), (double)FIELD(float, line->actor, MAIN_FRAME));
            else if (slot >= WIRE_LINE_AIKI) forge_log(1, "[rise-cb] Aiki acceptance ribbon %u rendered", slot - WIRE_LINE_AIKI);
            else forge_log(1, "[rise-cb] shield saw ribbon %u rendered at slot %u F%.1f",
                slot - WIRE_LINE_SAW, current_blade_slot(line->actor), (double)FIELD(float, line->actor, MAIN_FRAME));
#endif
        }
        native_wire_line_draw(generator, render, pass, output);
        return;
    }
    /* Old instances can stay alive until GU recycles the generator. */
}

static void install_wire_line(void)
{
    unsigned address = 0xab1bec;
    if (cb_renderer(address,0xe92d4800,0xe5d0c046,0xe24cc001,0xe35c002f))
        forge_hook_create((void *)(uintptr_t)(base + address), (void *)draw_wire_line, (void **)&native_wire_line_draw);
}

/* EFX 0004_cm_00_0200, entry 7. Three short red trails orbit
 * Cog at 12 degrees/tick. Contract their tails over the last 8 ticks.
 * These use the CB charge material, outside all shared silkbind slots. */
static void update_guard_orbit(Word actor)
{
    static float paths[3][13][3];
    const struct BodyBurst *burst = &body_bursts[GUARD_BURST];
    float t = burst->age;
    if (!actor || burst->actor != actor || t >= 26.f) {
        for (unsigned i = 0; i < 3; ++i)
            if (wire_lines[WIRE_LINE_GUARD+i].actor) clear_wire_line(WIRE_LINE_GUARD+i,actor);
        return;
    }
    float center[3];
    body_centre(actor, center);
    float extent = t < 8.f ? (t+1.f)/9.f : t < 18.f ? 1.f : (26.f-t)/8.f;
    float radius = t < 10.f ? 44.f+4.3f*t : 87.f+.8f*(t-10.f);
    for (unsigned i = 0; i < 3; ++i) {
        for (unsigned j = 0; j < 13; ++j) {
            float along = 1.f - j/12.f;
            float delay = along * 6.f * extent;
            uint16_t yaw = (uint16_t)((int)((t-delay)*2184.5333f) + i*21845 + 4077);
            float width = radius - delay*2.f;
            float x = width * hopper_sine(yaw);
            float z = width * hopper_sine(yaw+16384);
            float *v = paths[i][j];
            v[0] = center[0] + x;
            v[1] = center[1] + (i==0 ? .46f*x : i==1 ? -.51f*z : .38f*z-.39f*x) +
                2.35f * (t-9.f-delay);
            v[2] = center[2] + z;
        }
        set_wire_path(WIRE_LINE_GUARD+i, actor, paths[i], BRUSH_SEAL);
    }
}

static void update_travel_wire_line(Word actor)
{
    update_guard_orbit(actor);
    update_blade_flow(actor);
    update_weapon_ribbons(actor);
#ifdef CB_EXPANSION_MOUNTS
    ex_swing_trail(actor);
#endif
    static enum TravelWireKind kind;
    static float previous_age;
    static unsigned phase;
    static float release, last_start[3], last_end[3];
    enum TravelWireKind next = actor && travel_wire.actor == actor ? travel_wire.kind : WIRE_NONE;
    if (!next) {
        if (kind) {
            forge_log(1, "[rise-cb] %s silk line detached", travel_specs[kind].name);
            release=!common_travel(kind) && wire_line_owned(&wire_lines[WIRE_LINE_TRAVEL],actor) ? 10.f : 0.f;
            kind=WIRE_NONE;
        }
        if (release>0.f && wire_line_owned(&wire_lines[WIRE_LINE_TRAVEL],actor)) {
            /* Let the light die on the last valid segment. A new action may
               already have moved the wrist or bound the other weapon. */
            float end[3], t=release*.1f;
            for (unsigned j=0;j<3;++j)
                end[j]=last_start[j]+(last_end[j]-last_start[j])*t*(2.f-t);
            for (unsigned k=0;k<2;++k) {
                unsigned slot=WIRE_LINE_TRAVEL+k;
                set_wire_layer(slot,actor,last_start,end,k ? SILK_RETRACT_GLOW : SILK_RETRACT,previous_age);
                wire_lines[slot].wrist=0;
            }
            release-=FIELD(float,actor,0x1c);
            return;
        }
        release=0.f;
        clear_wire_line(WIRE_LINE_TRAVEL, actor);
        clear_wire_line(WIRE_LINE_TRAVEL_SECOND, actor);
        kind = WIRE_NONE;
        if (actor) load_wire_lines();
        return;
    }
    if (next != kind || travel_wire.age < previous_age) {
        clear_wire_line(WIRE_LINE_TRAVEL, actor);
        clear_wire_line(WIRE_LINE_TRAVEL_SECOND, actor);
        phase = 0;
        kind = next;
    }
    previous_age = travel_wire.age;
    unsigned next_phase = kind == WIRE_HANG ? 4 : previous_age >= WIRE_FLY_DURATION + 8.f ? 3 :
        previous_age >= WIRE_FLY_DURATION ? 2 : 1;
    if (next_phase != phase) {
        phase = next_phase;
        forge_log(1, "[rise-cb] %s silk line phase %u at %.1f", travel_specs[kind].name,
            phase, (double)previous_age);
    }
    unsigned joint = travel_wire.wrist;
    Word wrist = pin_joint_matrix(actor, joint);
    if (!wrist) {
        clear_wire_line(WIRE_LINE_TRAVEL, actor);
        clear_wire_line(WIRE_LINE_TRAVEL_SECOND, actor);
        return;
    }
    float start[3];
    for (unsigned i = 0; i < 3; ++i) start[i] = FIELD(float, wrist, 48 + 4 * i);
    for (unsigned i=0;i<3;++i) {
        last_start[i]=start[i];
        last_end[i]=travel_wire.point[i];
    }
    /* Match rise_travel_feedback.inc. A single native LS strip runs from
       the live wrist to the shared anchor. Its own material handles the glow. */
    if (common_travel(kind)) {
        set_wire_layer(WIRE_LINE_TRAVEL,actor,start,travel_wire.point,
                       kind==WIRE_HANG ? SILK_HANG : SILK_STRAIGHT,previous_age);
        wire_lines[WIRE_LINE_TRAVEL].wrist=joint;
        return;
    }
    bool tight=phase>=3;
    for (unsigned k=0;k<2;++k) {
        enum WireLineSlot slot=WIRE_LINE_TRAVEL+k;
        enum WireLineVariant variant=k ? (tight ? SILK_READY_HOLD : SILK_READY_FLIGHT) :
            (tight ? SILK_HOLD : SILK_FLIGHT);
        set_wire_layer(slot,actor,start,travel_wire.point,variant,previous_age);
        wire_lines[slot].wrist=joint;
        /* Bright spine and diffuse halo share exactly the same curve. */
        wire_lines[slot].strand=0;
    }
}
