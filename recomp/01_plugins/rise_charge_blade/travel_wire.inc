/* Follow HunterWireCreate/Detach for field casts and the traveling skills. */
enum TravelWireKind { WIRE_NONE, WIRE_HOPPER, WIRE_ADVANCE, WIRE_AIRDASH, WIRE_FIELD, WIRE_RECOVERY, WIRE_HANG };
enum { WIRE_FLY_DURATION = 10, WIREBUG_UID = SW_UID_WIREBUG, WIREBUG_HANG_UID = SW_UID_WIREBUG_HANG };
struct TravelWireSpec {
    const char *name;
    unsigned cast_frame;
    float from[3], to[3];
};
static const struct TravelWireSpec travel_specs[] = {
    [WIRE_FIELD] = {.name = "Wiredash"},
    [WIRE_HOPPER] = {"Axe Hopper", 40, {0, 150, 100}, {0, 450, 270}},
    [WIRE_ADVANCE] = {"Morphing Advance", 28, {0, 100, 150}, {20, 70, 650}},
    [WIRE_AIRDASH] = {"Air Dash", 38, {0, 100, 150}, {0, 500, 320}},
    /* Bank 4 MOT 130 and 62 use the right hand. Hang keeps the source
       height but places the shared world anchor directly over the hunter. */
    [WIRE_RECOVERY] = {"Wirefall", 12, {0, 100, 100}, {0, 250, 600}},
    [WIRE_HANG] = {"Wire Hang", 0, {0, 100, 0}, {0, 217.245f, 0}},
};

static struct {
    Word actor, manager;
    uint8_t area;
    enum TravelWireKind kind;
    float age;
    float start[3], end[3], point[3];
    uint16_t heading;
    uint8_t wrist;
    Word proof, effect;
    bool spawned, drawn;
} travel_wire;

static bool common_travel(enum TravelWireKind kind)
{
    return kind == WIRE_FIELD || kind == WIRE_RECOVERY || kind == WIRE_HANG;
}

static Word travel_wire_effect(void)
{
    if (travel_wire.proof) {
        Word resource = travel_wire.kind == WIRE_HANG ? wire_hang_resource : wire_resource;
        Word effect = wirebug_child(travel_wire.proof, resource);
        if (effect) {
            /* A long-lived child outlasts the native PEL slot that created it. */
            travel_wire.effect = effect;
            travel_wire.proof = 0;
        }
    }
    return travel_wire.effect;
}

static enum TravelWireKind travel_wire_clock(Word actor, float *frame)
{
    unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
    *frame = FIELD(float, actor, MAIN_FRAME);
    if (dash_bound(actor)) {
        if (wiredash.phase == DASH_CAST) {
            /* Bank 4 pl_wire_action cast markers for high, low and aimed. */
            static const unsigned starts[2][3] = {{7, 10, 10}, {5, 10, 10}};
            unsigned start = wiredash.wait_cast ? (wiredash.kind == DASH_HIGH ? 13 : 10) :
                             starts[wiredash.airborne][wiredash.kind];
            *frame -= start;
            if (*frame >= 0.f) return WIRE_FIELD;
        } else if (wiredash.phase == DASH_PULL && travel_wire.kind == WIRE_FIELD) {
            *frame = travel_wire.age + FIELD(float, actor, 0x1c);
            return WIRE_FIELD;
        } else if (wiredash.phase == DASH_WIREFALL_CAST) {
            return WIRE_RECOVERY;
        } else if (wiredash.phase == DASH_WIREFALL_FLIGHT && travel_wire.kind == WIRE_RECOVERY &&
                *frame < (wiredash.ground_wirefall ? 30.f : 16.f)) {
            *frame = travel_wire.age + FIELD(float, actor, 0x1c) + travel_specs[WIRE_RECOVERY].cast_frame;
            return WIRE_RECOVERY;
        } else if (wiredash.phase == DASH_HANG) {
            *frame = wiredash.age;
            return WIRE_HANG;
        }
    }
    if (actor == hopper_actor && is_action(actor, 16, LIMIT_BREAK_ACTION)) {
        if (motion == 0x500 + HOPPER_MORPH_SLOT || motion == 0x500 + HOPPER_START_SLOT)
            return WIRE_HOPPER;
        if (motion == 0x500 + HOPPER_AIR_SLOT && *frame < 12.f) {
            *frame += HOPPER_START_END;
            return WIRE_HOPPER;
        }
    }
    if (actor == advance_actor && !advance_follow && is_action(actor, 16, ENERGY_BLADE_ACTION) &&
            motion == 0x500 + advance_start_slot && *frame < (advance_start_slot == ADVANCE_SWORD_SLOT ? 50.f : 46.f))
        return WIRE_ADVANCE;
    if (airdash_bound(actor)) {
        /* MOT175/356 create at F38. MOT176 keeps the fixed anchor;
           the following MOT177 cuts it as soon as the second swing starts. */
        if (airdash_phase == AIRDASH_START || airdash_phase == AIRDASH_COMBO_START) return WIRE_AIRDASH;
        if (airdash_phase == AIRDASH_JUMP) {
            *frame += airdash_motions[AIRDASH_START].length;
            return WIRE_AIRDASH;
        }
    }
    return WIRE_NONE;
}

static void travel_wire_origin(Word actor, enum TravelWireKind kind)
{
    const struct TravelWireSpec *spec = &travel_specs[kind];
    /* Raw bone zero is the waist. The source offsets for silkbinds use COG. */
    bool field_anchor = kind == WIRE_RECOVERY || kind == WIRE_HANG;
    Word bones = field_anchor ? 0 : FIELD(Word, actor, 0x494);
    Word position = bones ? bones + 0x40 : actor + 0x40;
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    float sine = hopper_sine(heading), cosine = hopper_sine(heading + 16384u);
    travel_wire.start[0] = FIELD(float, position, 0) + spec->from[0] * cosine + spec->from[2] * sine;
    travel_wire.start[1] = FIELD(float, position, 4) + spec->from[1];
    travel_wire.start[2] = FIELD(float, position, 8) - spec->from[0] * sine + spec->from[2] * cosine;
    travel_wire.end[0] = FIELD(float, position, 0) + spec->to[0] * cosine + spec->to[2] * sine;
    travel_wire.end[1] = FIELD(float, position, 4) + spec->to[1];
    travel_wire.end[2] = FIELD(float, position, 8) - spec->to[0] * sine + spec->to[2] * cosine;
    if (kind == WIRE_RECOVERY) {
        Word wrist = pin_joint_matrix(actor, 12);
        if (wrist) for (unsigned i = 0; i < 3; ++i)
            travel_wire.start[i] = FIELD(float, wrist, 48 + i * 4);
    }
}

static void update_travel_wire(Word actor)
{
    uint8_t area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    Word manager = FIELD(Word, base, 0x18509e8);
    if (travel_wire.actor != actor || travel_wire.area != area || travel_wire.manager != manager) {
        travel_wire.actor = actor;
        travel_wire.area = area;
        travel_wire.manager = manager;
        travel_wire.kind = WIRE_NONE;
        travel_wire.proof = travel_wire.effect = 0;
        travel_wire.spawned = travel_wire.drawn = false;
    }
    float frame = 0.f;
    enum TravelWireKind kind = actor ? travel_wire_clock(actor, &frame) : WIRE_NONE;
    if (kind && frame < travel_specs[kind].cast_frame) kind = WIRE_NONE;
    if (kind != travel_wire.kind) {
        if (travel_wire.effect || travel_wire.proof) {
            forge_log(1, "[rise-cb] %s wirebug hidden", travel_specs[travel_wire.kind].name);
            if (travel_wire.kind == WIRE_HANG) finish_hanging_wirebug(travel_wire_effect());
        }
        travel_wire.kind = kind;
        travel_wire.proof = travel_wire.effect = 0;
        travel_wire.spawned = travel_wire.drawn = false;
        if (!kind) return;
        /* ChargeAxe 4295 switches to the right hand only for the sword cast.
         * Keep the emitting hand through the shared Axe Hopper animation. */
        bool right = kind == WIRE_HANG || kind == WIRE_RECOVERY ||
            (kind == WIRE_ADVANCE && advance_start_slot == ADVANCE_SWORD_SLOT);
        travel_wire.wrist = right ? 12 : 8;
        if (kind == WIRE_FIELD) {
            /* Field casts leave the hunter's left wrist for the fixed anchor. */
            Word wrist = pin_joint_matrix(actor, 8);
            for (unsigned i = 0; i < 3; ++i) {
                travel_wire.start[i] = wrist ? FIELD(float, wrist, 48 + i * 4) : FIELD(float, actor, 0x40 + i * 4);
                travel_wire.end[i] = wiredash.anchor[i];
            }
        } else {
            travel_wire_origin(actor, kind);
        }
        uint16_t heading = FIELD(uint16_t, actor, HEADING);
        travel_wire.heading = kind == WIRE_HANG ? heading :
            wire_aim_heading(travel_wire.end[0] - travel_wire.start[0],
                travel_wire.end[2] - travel_wire.start[2], heading);
    }
    if (!kind) return;
    bool hanging = kind == WIRE_HANG;
    if (!travel_wire.spawned && native_wirebug_draw && manager && shared_manager == manager && shared_handle &&
        (hanging ? wire_hang_resource : wire_resource)) {
        travel_wire.proof = emit_group2_fx(actor, shared_handle, hanging ? travel_wire.end : travel_wire.start,
            hanging ? WIREBUG_HANG_UID : WIREBUG_UID);
        travel_wire.spawned = travel_wire.proof != 0;
        forge_log(1, "[rise-cb] %s wirebug cast at %.1f (%u)", travel_specs[kind].name,
            (double)frame, !!travel_wire.proof);
    }
    travel_wire_effect();
    travel_wire.age = frame - travel_specs[kind].cast_frame;
    float amount = kind != WIRE_HANG && travel_wire.age < WIRE_FLY_DURATION ?
        travel_wire.age / WIRE_FLY_DURATION : 1.f;
    for (unsigned i = 0; i < 3; ++i)
        travel_wire.point[i] = travel_wire.start[i] + (travel_wire.end[i] - travel_wire.start[i]) * amount;
}
