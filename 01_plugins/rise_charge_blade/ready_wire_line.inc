/* Ready Stance calls two EPV 600 connectors and one EPV 601 support effect. */
enum { READY_CONNECT_SIDES = 2, READY_CONNECT_STRIPS = 2, READY_CONNECT_POINTS = 9 };
static struct {
    Word actor, manager;
    unsigned area;
    float origin[3], axis[3][3];
    float age, release;
    float connector_amount;
    float connectors[READY_CONNECT_SIDES * READY_CONNECT_STRIPS][READY_CONNECT_POINTS][3];
    unsigned connector_points;
    bool active, connecting;
    bool sampled, flashed, lit;
} ready_wire;

static void clear_ready_support(Word actor)
{
    for (unsigned slot = WIRE_LINE_READY_FLASH; slot < WIRE_LINE_READY_SPARK0 + 6; ++slot)
        clear_wire_line((enum WireLineSlot)slot, actor);
}

static void clear_ready_wire(Word actor)
{
    clear_ready_support(actor);
    for (unsigned slot = WIRE_LINE_READY_CONNECT_LEFT; slot <= WIRE_LINE_READY_CONNECT_RIGHT_SECOND; ++slot)
        clear_wire_line((enum WireLineSlot)slot, actor);
    ready_wire.actor = 0;
    ready_wire.active = false;
}

static void refresh_ready_wire_path(Word actor, unsigned slot)
{
    Word shield = FIELD(Word, actor, 0x23a4), blade = FIELD(Word, actor, 0x23a0);
    if (!shield || !blade || FIELD(Word, shield, 0x30) != actor || FIELD(Word, blade, 0x30) != actor)
        return;
    unsigned index = slot - WIRE_LINE_READY_CONNECT_LEFT;
    float side = index % READY_CONNECT_SIDES ? 1.f : -1.f;
    float face = side; /* Keep each halo on its filament. */
    float (*points)[3] = ready_wire.connectors[index];
    uint16_t twist = (uint16_t)((unsigned)(ready_wire.age * 12014.f) & 0xffffu);
    float bend = ready_wire.connector_points == READY_CONNECT_POINTS ? 3.f * hopper_sine(twist) : 0.f;
    float sword_grip[3], shield_tip[3], clearance[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        float across = side * FIELD(float, shield, 0xb0 + axis * 4);
        float outward = FIELD(float, shield, 0xc0 + axis * 4);
        shield_tip[axis] = FIELD(float, shield, 0xe0 + axis * 4) +
            80.f * FIELD(float, shield, 0xd0 + axis * 4) + 28.f * across;
        sword_grip[axis] = FIELD(float, blade, 0xe0 + axis * 4) +
            20.f * FIELD(float, blade, 0xd0 + axis * 4) + 4.f * across;
        /* GU joins both weapon matrices in this pose. Bow out around the
           shield, keeping the two crossed strips on opposite shield faces. */
        clearance[axis] = 48.f * across + (39.f * face + bend) * outward;
    }
    for (unsigned vertex = 0; vertex < ready_wire.connector_points; ++vertex) {
        float t = ready_wire.connector_amount * (float)vertex / (float)(ready_wire.connector_points - 1);
        float arch = 4.f * t * (1.f - t);
        for (unsigned axis = 0; axis < 3; ++axis)
            points[vertex][axis] = sword_grip[axis] + t * (shield_tip[axis] - sword_grip[axis]) + arch * clearance[axis];
    }
}

static void draw_ready_connectors(Word actor, float amount)
{
    bool flying = ready_wire.age < 28.f && ready_wire.active;
    ready_wire.connector_amount = amount;
    ready_wire.connector_points = flying ? READY_CONNECT_POINTS : 5;
    for (unsigned index = 0; index < READY_CONNECT_SIDES * READY_CONNECT_STRIPS; ++index) {
        unsigned slot = WIRE_LINE_READY_CONNECT_LEFT + index;
        refresh_ready_wire_path(actor, slot);
        set_wire_path((enum WireLineSlot)slot, actor, ready_wire.connectors[index],
            !ready_wire.active ? (index < READY_CONNECT_SIDES ? SILK_RETRACT : SILK_RETRACT_GLOW) :
            index < READY_CONNECT_SIDES ? (flying ? SILK_FLIGHT : SILK_HOLD) :
            (flying ? SILK_READY_FLIGHT : SILK_READY_HOLD));
    }
}

static void update_ready_support(Word actor, Word shield, float frame, Word manager)
{
    /* impact2 is a 0.5 m ribbon around +0.8 m from _j005. Its local
       -90 degree X turn puts it along the shield length. */
    float start[3], end[3], point[3];
    float half = 25.f * (20.f - frame) / 10.f;
    for (unsigned i = 0; i < 3; ++i) {
        float length_axis = FIELD(float, shield, 0xd0 + i * 4);
        float center = FIELD(float, shield, 0xe0 + i * 4) + 80.f * length_axis;
        start[i] = center - half * length_axis;
        end[i] = center + half * length_axis;
        point[i] = center;
    }
    set_wire_line(WIRE_LINE_READY_FLASH, actor, start, end, false);
    if (!ready_wire.flashed && frame < 12.f && ready_flash_resource && shared_manager == manager) {
        ready_wire.flashed = emit_group2_fx(actor, shared_handle, point, READY_FLASH_UID) != 0;
        if (ready_wire.flashed) forge_log(1, "[rise-cb] Ready Stance flash at %.1f", (double)frame);
    }
    if (frame < 12.f) return;

    /* kan0 emits six world-space ribbons from +0.5 m on the shield.
       Use the lower bound of its 15-25 m/s speed and 0.9 decay. */
    if (!ready_wire.sampled) {
        for (unsigned axis = 0; axis < 3; ++axis)
            for (unsigned i = 0; i < 3; ++i)
                ready_wire.axis[axis][i] = FIELD(float, shield, 0xb0 + axis * 16 + i * 4);
        for (unsigned i = 0; i < 3; ++i)
            ready_wire.origin[i] = FIELD(float, shield, 0xe0 + i * 4) + 50.f * ready_wire.axis[2][i];
        ready_wire.sampled = true;
    }
    if (!ready_wire.lit && frame < 14.f && ready_light_resource && shared_manager == manager) {
        for (unsigned i = 0; i < 3; ++i) point[i] = ready_wire.origin[i] - 30.f * ready_wire.axis[2][i];
        ready_wire.lit = emit_group2_fx(actor, shared_handle, point, READY_LIGHT_UID) != 0;
        if (ready_wire.lit) forge_log(1, "[rise-cb] Ready Stance light at %.1f", (double)frame);
    }
    static const float distance[] = {0.f, 1.f, 1.9f, 2.71f, 3.439f, 4.0951f, 4.68559f, 5.217031f, 5.695328f};
    float age = frame - 12.f;
    unsigned step = (unsigned)age;
    float flight = 25.f * (distance[step] + (age - (float)step) * (distance[step + 1] - distance[step]));
    float tail = age < 4.f ? 12.f : 3.f * (8.f - age);
    for (unsigned spark = 0; spark < 6; ++spark) {
        uint16_t angle = (uint16_t)(spark * 65536u / 6u);
        float sine = hopper_sine(angle), cosine = hopper_sine(angle + 0x4000);
        for (unsigned i = 0; i < 3; ++i) {
            float radial = sine * ready_wire.axis[0][i] + cosine * ready_wire.axis[1][i];
            float direction = 0.5f * radial - 0.933f * ready_wire.axis[2][i];
            end[i] = ready_wire.origin[i] + 20.f * radial + flight * direction;
            start[i] = end[i] - tail * direction;
        }
        set_wire_line((enum WireLineSlot)(WIRE_LINE_READY_SPARK0 + spark), actor, start, end, false);
    }
}

static void update_ready_wire_line(Word actor)
{
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    Word manager = FIELD(Word, base, 0x18509e8);
    if (ready_wire.actor && (ready_wire.actor != actor || ready_wire.manager != manager || ready_wire.area != area))
        clear_ready_wire(actor);
    if (!actor) return;
    /* The native light/medium response hands off to MOT 183 on its next
       update. Preserve the current effects during this transient phase. */
    if (ready_actor == actor && ready_phase == READY_HIT) return;

    float frame = FIELD(float, actor, MAIN_FRAME);
    bool holding = ready_bound(actor) && frame >= 0.f && frame < 110.f &&
        ready_phase != READY_ED1 && ready_phase != READY_ED2;
    float step = FIELD(float, actor, 0x1c);
    if (!holding) {
        if (!ready_wire.actor) return;
        ready_wire.active = false;
        clear_ready_support(actor);
        if (!ready_wire.connecting || (ready_wire.release += step) >= 10.f)
            clear_ready_wire(actor);
        else
            draw_ready_connectors(actor, 1.f - ready_wire.release / 10.f);
        return;
    }

    /* The source gate is local to each motion. The emission clock begins
       only when that gate opens, and survives transitions while it stays on. */
    if (!ready_wire.active) {
        if (ready_wire.actor) clear_ready_wire(actor);
        ready_wire.actor = actor;
        ready_wire.manager = manager;
        ready_wire.area = area;
        ready_wire.age = 0.f;
        ready_wire.release = 0.f;
        ready_wire.active = true;
        ready_wire.connecting = ready_wire.sampled = ready_wire.flashed = ready_wire.lit = false;
    } else {
        ready_wire.age += step;
    }
    Word shield = FIELD(Word, actor, 0x23a4), blade = FIELD(Word, actor, 0x23a0);
    if (!shield || !blade || FIELD(Word, shield, 0x30) != actor || FIELD(Word, blade, 0x30) != actor) {
        clear_ready_wire(actor);
        return;
    }
    float age = ready_wire.age;
    if (age >= 10.f && age < 20.f) update_ready_support(actor, shield, age, manager);
    else clear_ready_support(actor);
    if (age < 20.f) return;

    ready_wire.connecting = true;
    draw_ready_connectors(actor, 1.f);
}
