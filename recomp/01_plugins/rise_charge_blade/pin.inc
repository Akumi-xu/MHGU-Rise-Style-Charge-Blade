/* Sunbreak ChargeAxeShell005 marks and ChargeAxeShell006 bursts. */
enum {
    PIN_STACK_SLOTS = 32, PIN_STACK_LIMIT = 6, PIN_LIFETIME = 1500, PIN_INTERVAL = 8, PIN_SHIELD_TIME = 600,
    PIN_MERGE_DISTANCE = 250,
    PIN_CONTACT_POINT = 0x3040, PIN_CONTACT_SHAPE = 0x30cc,
    PIN_ENEMIES = 0x1851fe0,
};


struct FiringPin {
    Word target;
    unsigned fx_serial; // advance on an actual mark, independent of the renderer
    Word sound_manager;
    uint16_t joint, joint_b;
    float local[3], local_b[3], blend, radius, remaining, delay;
    uint8_t charges;
    bool ignited;
    float sound_position[4];
};
static void finish_pin_mark(struct FiringPin *pin);
static void update_pin_mark(Word actor, struct FiringPin *pin);
static void start_pin_mark_sound(Word actor, struct FiringPin *pin);
static void stop_pin_mark_sound(struct FiringPin *pin);

static struct FiringPin pins[PIN_STACK_SLOTS];
static uint32_t pin_axe_hit[2];
static Word pin_actor;
static uint8_t pin_area;

static bool firing_pin_selected(Word actor)
{
    unsigned bit = actor == scroll_book_actor && scroll_blue ? RISE_PIN_BLUE : RISE_PIN_RED;
    return pin_phials_available() && (current_tag() & bit);
}

static void reset_pins(Word actor)
{
    for (unsigned i = 0; i < PIN_STACK_SLOTS; ++i) {
        stop_pin_mark_sound(&pins[i]);
        finish_pin_mark(&pins[i]);
        pins[i].target = 0;
    }
    pin_actor = actor;
    pin_area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    pin_axe_hit[0] = pin_axe_hit[1] = 0;
}

static bool pin_target_alive(Word target)
{
    Word enemies = FIELD(Word, base, PIN_ENEMIES);
    if (!enemies || !target) return false;
    for (unsigned slot = 0; slot < 10; ++slot) {
        if (FIELD(Word, enemies, 0x1c + 4 * slot) == target)
            return FIELD(uint8_t, target, ROLL_AREA) == pin_area && FIELD(int32_t, target, 0x17b0) > 0;
    }
    return false;
}

static Word pin_joint_matrix(Word target, uint16_t joint)
{
    Word entry = joint == 0xff ? 0x54 : 0xd0;
    Call joint_matrix = (Call)(uintptr_t)FIELD(Word, FIELD(Word, target, 0), entry);
    return joint_matrix(target, joint == 0xff ? (Word)-1 : joint, 0, 0);
}

static float pin_transform(Word matrix, const float local[3], unsigned axis)
{
    return FIELD(float, matrix, 48 + 4 * axis) + FIELD(float, matrix, 4 * axis) * local[0] +
        FIELD(float, matrix, 16 + 4 * axis) * local[1] + FIELD(float, matrix, 32 + 4 * axis) * local[2];
}

static bool pin_local_point(Word matrix, const float point[3], float local[3])
{
    for (unsigned i = 0; i < 3; ++i) {
        float projection = 0.f, length_squared = 0.f;
        for (unsigned j = 0; j < 3; ++j) {
            float axis = FIELD(float, matrix, 16 * i + 4 * j);
            projection += (point[j] - FIELD(float, matrix, 48 + 4 * j)) * axis;
            length_squared += axis * axis;
        }
        if (!(length_squared > .0001f)) return false;
        local[i] = projection / length_squared;
    }
    return true;
}

static float pin_length(float squared)
{
    float length;
    __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(squared));
    return length;
}

/* BDD sphere, single-joint capsule, or capsule spanning two animated joints.
   Keep the contact on its struck side but seat it inside the hurt volume.
   For a spanning capsule, blend the endpoints, not two copies of the hit
   rotated about distant origins. Only the short radial offset rotates. */
static bool bind_pin(struct FiringPin *pin, Word target, Word shape, Word contact)
{
    unsigned type = FIELD(uint16_t, shape, 4);
    pin->joint = FIELD(uint16_t, shape, 0);
    pin->blend = 0.f;
    pin->radius = 0.f;
    Word a = pin_joint_matrix(target, pin->joint);
    if (!a) {
        pin->joint = 0xff;
        a = pin_joint_matrix(target, pin->joint);
        if (!a) return false;
        type = 0xffff;
    }
    Word b = a;
    if (type == 2) {
        pin->joint_b = FIELD(uint16_t, shape, 2);
        b = pin_joint_matrix(target, pin->joint_b);
        if (!b) type = 0xffff;
    }
    float point[3];
    for (unsigned i = 0; i < 3; ++i) point[i] = FIELD(float, contact, 4 * i);
    float radius = FIELD(float, shape, 0x10);
    if (type > 2 || !(radius > 0.f)) return pin_local_point(a, point, pin->local);
    float start[3], end[3], span[3], length2 = 0.f, dot = 0.f, scale2 = 0.f;
    for (unsigned i = 0; i < 3; ++i) {
        start[i] = FIELD(float, shape, 0x14 + 4 * i);
        end[i] = FIELD(float, shape, 0x20 + 4 * i);
        float v = FIELD(float, a, 4 * i);
        scale2 += v * v;
    }
    pin->radius = radius * pin_length(scale2);
    for (unsigned i = 0; i < 3; ++i) {
        float origin = pin_transform(a, start, i);
        span[i] = type ? pin_transform(b, end, i) - origin : 0.f;
        point[i] -= origin;
        length2 += span[i] * span[i];
        dot += point[i] * span[i];
    }
    float t = length2 > .0001f ? dot / length2 : 0.f;
    t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
    float d2 = 0.f;
    for (unsigned i = 0; i < 3; ++i) {
        point[i] -= t * span[i];
        d2 += point[i] * point[i];
    }
    float inset = .62f * pin->radius;
    float factor = d2 > inset * inset ? inset / pin_length(d2) : 1.f;
    float first[3], second[3];
    for (unsigned i = 0; i < 3; ++i) {
        first[i] = pin_transform(a, start, i) + factor * point[i];
        if (type == 2) second[i] = first[i] + span[i];
        else first[i] += t * span[i];
    }
    if (type == 2 && t > 0.f) {
        if (!pin_local_point(b, second, pin->local_b)) return false;
        pin->blend = t;
    }
    return pin_local_point(a, first, pin->local);
}

static bool pin_world_position(const struct FiringPin *pin, float world[3])
{
    Word a = pin_joint_matrix(pin->target, pin->joint);
    Word b = pin->blend > 0.f ? pin_joint_matrix(pin->target, pin->joint_b) : 0;
    if (!a || (pin->blend > 0.f && !b)) return false;
    for (unsigned i = 0; i < 3; ++i) {
        world[i] = pin_transform(a, pin->local, i);
        if (b) world[i] += pin->blend * (pin_transform(b, pin->local_b, i) - world[i]);
    }
    return true;
}

static float pin_distance_squared(const struct FiringPin *pin, Word contact)
{
    float center[3], distance = 0.f;
    if (!pin_world_position(pin, center)) return PIN_MERGE_DISTANCE * PIN_MERGE_DISTANCE + 1.f;
    for (unsigned axis = 0; axis < 3; ++axis) {
        float delta = center[axis] - FIELD(float, contact, axis * 4);
        distance += delta * delta;
    }
    return distance;
}

static bool resolve_sword_phial(Word actor)
{
    if (!firing_pin_selected(actor)) return !call(0x11ddf0c, actor, 0, 0, 0);
    if (pin_actor != actor || pin_area != FIELD(uint8_t, actor, ROLL_AREA)) reset_pins(actor);
    Word target = FIELD(Word, actor, WEAPON_HIT_TARGET);
    Word shape = FIELD(Word, actor, PIN_CONTACT_SHAPE);
    if (!shape || !pin_target_alive(target)) return false;
    struct FiringPin *pin = 0, *empty = 0, *oldest = 0;
    float nearest = PIN_MERGE_DISTANCE * PIN_MERGE_DISTANCE;
    for (unsigned i = 0; i < PIN_STACK_SLOTS; ++i) {
        struct FiringPin *candidate = &pins[i];
        if (!candidate->target) {
            if (!empty) empty = candidate;
            continue;
        }
        if (candidate->ignited) continue;
        if (!oldest || candidate->remaining < oldest->remaining) oldest = candidate;
        if (candidate->target != target) continue;
        float distance = pin_distance_squared(candidate, actor + PIN_CONTACT_POINT);
        if (distance <= nearest) {
            nearest = distance;
            pin = candidate;
        }
    }
    if (pin) {
        if (pin->charges < PIN_STACK_LIMIT) ++pin->charges;
        pin->remaining = PIN_LIFETIME;
#ifdef CB_RUNTIME_ONLY
        ++pin->fx_serial;
#endif
        finish_pin_mark(pin);
        forge_log(1, "[rise-cb] Firing Pin stack %08x joint %u level %u", target, pin->joint, pin->charges);
        return true;
    }
    pin = empty ? empty : oldest;
    if (!pin) return true;
    stop_pin_mark_sound(pin);
    finish_pin_mark(pin);
    pin->target = 0;
    if (!bind_pin(pin, target, shape, actor + PIN_CONTACT_POINT)) return false;
    pin->target = target;
    pin->remaining = PIN_LIFETIME;
    pin->charges = 1;
#ifdef CB_RUNTIME_ONLY
    ++pin->fx_serial;
#endif
    pin->ignited = false;
    forge_log(1, "[rise-cb] Firing Pin marked %08x joint %u", target, pin->joint);
    start_pin_mark_sound(actor, pin);
    return true;
}

static void arm_pin_axe_hit(Word actor, unsigned work)
{
    if (pin_actor == actor)
        pin_axe_hit[work] = 1u + FIELD(uint16_t, actor, HIT_ID + work * SAW_HIT_STRIDE);
}

static void ignite_pins(Word actor, unsigned work)
{
    unsigned offset = work * SAW_HIT_STRIDE;
    if (!pin_axe_hit[work]) return;
    if (pin_axe_hit[work] != 1u + FIELD(uint16_t, actor, HIT_ID + offset)) {
        pin_axe_hit[work] = 0;
        return;
    }
    Word target = FIELD(Word, actor, WEAPON_HIT_TARGET + offset);
    if (!target) return;
    pin_axe_hit[work] = 0;
    unsigned queued = 0;
    for (unsigned i = 0; i < PIN_STACK_SLOTS; ++i) {
        struct FiringPin *pin = &pins[i];
        if (pin->target != target || pin->ignited || !pin_target_alive(target)) continue;
        if (pin_distance_squared(pin, actor + PIN_CONTACT_POINT + offset) > PIN_MERGE_DISTANCE * PIN_MERGE_DISTANCE)
            continue;
        pin->ignited = true;
        pin->remaining = PIN_LIFETIME;
        pin->delay = 0.f;
        queued += pin->charges;
    }
    if (queued) forge_log(1, "[rise-cb] Firing Pin ignited %u charge(s)", queued);
}

static bool spawn_pin(Word actor, const struct FiringPin *pin)
{
    float world[3];
    if (!pin_world_position(pin, world)) return false;
    Word equip = FIELD(Word, actor, EQUIP_RECORD);
    if (!equip || !spawn_phial_at(actor, world, FIELD(int16_t, equip, 0x356) ? PHIAL_PIN_ELEMENT : PHIAL_PIN_IMPACT))
        return false;
    if (FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f)
        cb_extend_shield(actor, PIN_SHIELD_TIME);
    return true;
}

static void update_pin_scenes(Word actor)
{
    if (actor != pin_actor || (actor && pin_area != FIELD(uint8_t, actor, ROLL_AREA))) reset_pins(actor);
    if (!actor || !pin_phials_available()) return;
    ignite_pins(actor, 0);
    ignite_pins(actor, 1);
    float tick = cb_passive_step(actor);
    for (unsigned i = 0; i < PIN_STACK_SLOTS; ++i) {
        struct FiringPin *pin = &pins[i];
        if (!pin->target) continue;
        if (!pin_target_alive(pin->target) || (pin->remaining -= tick) <= 0.f) {
            stop_pin_mark_sound(pin);
            finish_pin_mark(pin);
            pin->target = 0;
        } else if (pin->ignited) {
            stop_pin_mark_sound(pin);
            finish_pin_mark(pin);
            if (pin->delay > 0.f) pin->delay -= tick;
            if (pin->delay <= 0.f && spawn_pin(actor, pin)) {
                if (--pin->charges) pin->delay += PIN_INTERVAL;
                else pin->target = 0;
            }
        } else {
            if (pin->sound_manager) pin_world_position(pin, pin->sound_position);
            update_pin_mark(actor, pin);
        }
    }
}
/* Last visual work of the local combat tick. */
static void cb_shield_material(Word actor);
static void cb_blade_material(Word actor);
static void update_pins(Word actor)
{
    update_pin_scenes(actor);
    cb_shield_material(actor);
    cb_blade_material(actor);
}
