/* Global movement shares the field wire. CB techniques are drawn only
   by the weapon EPV player, even if a scene or its assets are unavailable. */
enum WireLineSlot { WIRE_LINE_TRAVEL, WIRE_LINE_COUNT };
enum WireLineVariant { SILK_STRAIGHT, SILK_HANG, SILK_VARIANT_COUNT };
static const unsigned shared_line_index[] = {SW_SILK_LINE, SW_SILK_LINE_HANG};
static const struct { unsigned uid,vertices; } silk_variants[] = {
    {SW_UID_SILK_LINE, SW_N_SILK_LINE}, {SW_UID_SILK_LINE_HANG, SW_N_SILK_LINE_HANG}
};

struct WireLine {
    Word actor, proof, effect, resource, manager;
    unsigned area, wrist;
    enum WireLineVariant variant;
    float start[3], end[3], age;
    bool drawn;
};

static struct WireLine wire_lines[WIRE_LINE_COUNT];
static void (*native_wire_line_draw)(Word, Word, Word, Word);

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
}
static void set_wire_layer(enum WireLineSlot slot, Word actor, const float start[3], const float end[3],
    enum WireLineVariant variant, float age)
{
    Word resource = shared_effect[shared_line_index[variant]];
    if (!actor || !shared_handle || !resource || shared_manager != wire_manager) return;
    struct WireLine *line = &wire_lines[slot];
    if (!wire_line_owned(line, actor) || line->resource != resource ||
        (line->effect && !wirebug_child_matches(line->effect, resource))) {
        clear_wire_line(slot, actor);
        line->actor = actor;
        line->area = FIELD(uint8_t, actor, ROLL_AREA);
        line->manager = shared_manager;
        line->resource = resource;
        line->variant = variant;
        line->drawn = false;
        line->proof = emit_group2_fx(actor, shared_handle, start, silk_variants[variant].uid);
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

static void update_aiki_ribbon(Word actor) { (void)actor; } // shared scroll owns the effect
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
        float maximum = 4.f;
        amplitude = length * .04f < maximum ? length * .04f : maximum;
    }
    for (unsigned vertex = 0; vertex < count; ++vertex) {
        float t = (float)vertex / (float)(count - 1);
        float curve = 4.f * t * (1.f - t) * amplitude;
        unsigned clock = (unsigned)(line->age * 3129.f + t * 32768.f);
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
    if (!resource || (resource!=shared_effect[SW_SILK_LINE] && resource!=shared_effect[SW_SILK_LINE_HANG])) {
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
        float span = 0.f;
        for (unsigned i = 0; i < 3; ++i) {
            start[i] = wrist ? FIELD(float, wrist, 48 + 4 * i) : line->start[i];
            float delta = line->end[i] - start[i];
            span += delta * delta;
        }
        if (span < .01f) return;
        write_silk_vertices(line, start, particle, offset, count);
        if (!line->drawn) {
            line->drawn = true;
                forge_log(1, "[rise-cb] silk line slot %u rendered (%u vertices)", slot, count);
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

static void update_travel_wire_line(Word actor)
{
    enum TravelWireKind kind = actor && travel_wire.actor == actor ? travel_wire.kind : WIRE_NONE;
    Word wrist = kind && common_travel(kind) ? pin_joint_matrix(actor,travel_wire.wrist) : 0;
    if (!wrist || !shared_handle || wire_manager != shared_manager) {
        clear_wire_line(WIRE_LINE_TRAVEL,actor);
        return;
    }
    float start[3];
    for (unsigned i=0;i<3;i++) start[i]=FIELD(float,wrist,48+4*i);
    set_wire_layer(WIRE_LINE_TRAVEL,actor,start,travel_wire.point,
                   kind==WIRE_HANG ? SILK_HANG : SILK_STRAIGHT,travel_wire.age);
    wire_lines[WIRE_LINE_TRAVEL].wrist=travel_wire.wrist;
}
