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
    WIRE_LINE_COUNT = WIRE_LINE_AIKI + 8,
};
enum WireLineVariant {
    SILK_STRAIGHT, SILK_HANG, SILK_FLIGHT, SILK_HOLD,
    SILK_RING_4, SILK_RING_3, SILK_RING_2,
    SILK_READY_FLIGHT, SILK_READY_HOLD, SILK_COUNTER_ANCHOR, SAW_RIBBON, SILK_AIKI, SILK_VARIANT_COUNT,
};
static const struct {
    const char *path;
    unsigned uid, vertices;
} silk_variants[] = {
    [SILK_STRAIGHT] = {"effect/rise_cb/silk_line", 0x3e56, 2},
    [SILK_HANG] = {"effect/rise_cb/silk_line_hang", 0x3e57, 2},
    [SILK_FLIGHT] = {"effect/rise_cb/silk_line_flight", 0x3e5a, 9},
    [SILK_HOLD] = {"effect/rise_cb/silk_line_hold", 0x3e5b, 5},
    [SILK_RING_4] = {"effect/rise_cb/counter_ring_4", 0x3e5c, CPP_RING_POINTS},
    [SILK_RING_3] = {"effect/rise_cb/counter_ring_3", 0x3e5d, CPP_RING_POINTS},
    [SILK_RING_2] = {"effect/rise_cb/counter_ring_2", 0x3e5e, CPP_RING_POINTS},
    [SILK_READY_FLIGHT] = {"effect/rise_cb/ready_line_flight", 0x3e5f, 9},
    [SILK_READY_HOLD] = {"effect/rise_cb/ready_line_hold", 0x3e60, 5},
    [SILK_COUNTER_ANCHOR] = {"effect/rise_cb/counter_anchor", 0x3e61, 12},
    [SAW_RIBBON] = {"effect/rise_cb/saw_spark_ribbon", 0x3e81, 13},
    [SILK_AIKI] = {"effect/rise_cb/aiki_ribbon", 0x3e62, 5},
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
    if (wire_line_handle && wire_line_manager == manager) return true;

    Word objects = FIELD(Word, wire_line_archive, 0x64), pel = 0;
    unsigned count = FIELD(Word, wire_line_archive, 0x68);
    /* Required emitters are checked by path below. The textures and optional
       emitters may differ between builds. */
    if (!objects || count < SILK_AIKI + 1) return false;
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
        for (unsigned variant = 0; variant < SILK_VARIANT_COUNT; ++variant)
            if (wire_path_matches(object, silk_variants[variant].path)) wire_line_resources[variant] = object;
        if (FIELD(Word, object, 0) == base + 0x175261c &&
            wire_path_matches(object, "effect/pel/pl/rise_cb_line")) pel = object;
    }
    if (!pel) return false;
    for (unsigned variant = 0; variant < SILK_AIKI; ++variant)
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
    if (!wire_line_owned(line, actor) || line->resource != resource) {
        clear_wire_line(slot, actor);
        line->actor = actor;
        line->area = FIELD(uint8_t, actor, ROLL_AREA);
        line->manager = wire_line_manager;
        line->resource = resource;
        line->variant = variant;
        line->drawn = false;
        line->proof = emit_group2_fx(actor, wire_line_handle, start, silk_variants[variant].uid);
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

static float weapon_paths[4][13][3];

static bool weapon_ribbon_path(Word actor, unsigned layer)
{
    if (!actor || !(FIELD(uint8_t, actor, DRAWN) & 1)) return false;
    float (*points)[3] = weapon_paths[layer];
    if (layer < 2) {
        bool running = SHIELD_WINDOW(actor, saw_ribbon_windows) || SHIELD_WINDOW(actor, saw_run_windows);
        if (!running && (FIELD(Word, actor, CB_FORM) || !saw_buff_active(actor))) return false;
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
        charge_camera_offset(actor, 24.f, points[i]);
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
        set_wire_layer(slot, actor, points[0], points[12], SAW_RIBBON, age);
        if (line->actor == actor) line->path = points;
    }
}

static void set_wire_line(enum WireLineSlot slot, Word actor, const float start[3], const float end[3],
    bool long_lived)
{
    set_wire_layer(slot, actor, start, end, long_lived ? SILK_HANG : SILK_STRAIGHT, 0.f);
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
    if (!actor || torso_flash_resources[TORSO_SWAP] ||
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
            if (slot >= WIRE_LINE_SAW && slot < WIRE_LINE_AIKI) {
                if (!owned || !weapon_ribbon_path(line->actor, slot - WIRE_LINE_SAW)) return;
            }
            if (owned && slot >= WIRE_LINE_READY_CONNECT_LEFT && slot <= WIRE_LINE_READY_CONNECT_RIGHT_SECOND)
                refresh_ready_wire_path(line->actor, slot);
            for (unsigned sample = 0; sample < 2; ++sample)
                for (unsigned vertex = 0; vertex < count; ++vertex) {
                    float follow = counter ? (float)(count - 1 - vertex) / (float)(count - 1) : 0.f;
                    for (unsigned i = 0; i < 3; ++i) {
                        float origin = FIELD(float, particle, 0x20 + 16 * sample + 4 * i);
                        float position = line->path[vertex][i] + follow * (start[i] - line->path[0][i]);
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
    if (FIELD(Word, base, address) == 0xe92d4800 && FIELD(Word, base, address + 4) == 0xe5d0c046)
        forge_hook_create((void *)(uintptr_t)(base + address), (void *)draw_wire_line, (void **)&native_wire_line_draw);
}

static void update_travel_wire_line(Word actor)
{
    update_weapon_ribbons(actor);
    static enum TravelWireKind kind;
    static float previous_age;
    static unsigned phase;
    enum TravelWireKind next = actor && travel_wire.actor == actor ? travel_wire.kind : WIRE_NONE;
    if (!next) {
        if (kind) forge_log(1, "[rise-cb] %s silk line detached", travel_specs[kind].name);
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
    if (kind != WIRE_HOPPER && kind != WIRE_ADVANCE && kind != WIRE_AIRDASH) {
        set_wire_line(WIRE_LINE_TRAVEL, actor, start, travel_wire.point, kind == WIRE_HANG);
        wire_lines[WIRE_LINE_TRAVEL].wrist = joint;
        return;
    }
    /* EPV 20 (9007) uses mesh 1300 while the bug flies. EPV 21
       (9008) keeps that mesh for eight frames before mesh 1321. */
    enum WireLineVariant variant = phase == 3 ? SILK_HOLD : SILK_FLIGHT;
    for (unsigned strand = 0; strand < 2; ++strand) {
        enum WireLineSlot slot = WIRE_LINE_TRAVEL + strand;
        set_wire_layer(slot, actor, start, travel_wire.point, variant, previous_age);
        wire_lines[slot].wrist = joint;
        wire_lines[slot].strand = strand;
    }
}
