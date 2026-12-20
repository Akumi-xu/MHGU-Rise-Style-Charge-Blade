/* The Firing Pin billboard belongs to the same world-space mark as the hit. */
static Word pin_mark_child(struct FiringPin *pin)
{
    if (pin->fx_proof) {
        Word child = wirebug_child(pin->fx_proof, pin->fx_resource);
        if (child) {
            pin->fx_effect = child;
            pin->fx_proof = 0;
        }
    }
    return pin->fx_effect;
}

static void finish_pin_mark(struct FiringPin *pin)
{
    if (pin->fx_manager && pin->fx_manager == wire_manager && wire_manager == FIELD(Word, base, 0x18509e8))
        finish_wirebug_child(pin_mark_child(pin), pin->fx_resource);
    pin->fx_manager = pin->fx_proof = pin->fx_effect = pin->fx_resource = 0;
}

static void update_pin_mark(Word actor, struct FiringPin *pin)
{
    Word manager = FIELD(Word, base, 0x18509e8);
    if (!native_wirebug_glow_draw || !wire_handle || !manager || wire_manager != manager) return;
    if (pin->fx_manager == manager) return;
    Word equip = FIELD(Word, actor, EQUIP_RECORD);
    bool elemental = equip && FIELD(int16_t, equip, 0x356);
    Word resource = pin_mark_resource[elemental];
    if (!resource) return;
    float world[3];
    if (!pin_world_position(pin, world)) return;
    Word proof = emit_group2_fx(actor, wire_handle, world, elemental ? PIN_ELEMENT_UID : PIN_IMPACT_UID);
    if (!proof) return;
    pin->fx_manager = manager;
    pin->fx_proof = proof;
    pin->fx_resource = resource;
    forge_log(1, "[rise-cb] Firing Pin %s effect at joint %u",
        elemental ? "element" : "impact", pin->joint);
}

static bool pin_mark_position(Word effect, Word resource, float world[3], float scale[2])
{
    Word manager = FIELD(Word, base, 0x18509e8);
    for (unsigned i = 0; i < PIN_STACK_SLOTS; ++i) {
        struct FiringPin *pin = &pins[i];
        if (pin->target && !pin->ignited && pin->fx_manager == manager &&
            pin->fx_resource == resource && pin_mark_child(pin) == effect && pin_target_alive(pin->target)) {
            if (!pin_world_position(pin, world)) return false;
            /* Bring the sprite through the skin along the exact eye ray.
               Compensate perspective so its centre and size stay registered
               to the embedded pin, even at the edge of the screen. */
            float size = .78f + .04f * (pin->charges - 1);
            Word cameras = FIELD(Word, base, 0x184d750);
            Word view = cameras ? FIELD(Word, cameras, 0x54) : 0;
            if (view && FIELD(Word, view, 0x85c) == pin_actor) {
                float ray[3], d2 = 0.f;
                for (unsigned j = 0; j < 3; ++j) {
                    ray[j] = FIELD(float, view, 0x40 + j * 4) - world[j];
                    d2 += ray[j] * ray[j];
                }
                if (d2 > 1.f) {
                    float depth = 1.55f * pin->radius;
                    if (depth > 180.f) depth = 180.f;
                    float fraction = depth / pin_length(d2);
                    if (fraction > .35f) fraction = .35f;
                    for (unsigned j = 0; j < 3; ++j) world[j] += fraction * ray[j];
                    size *= 1.f - fraction;
                }
            }
            scale[0] = scale[1] = size;
            return true;
        }
    }
    return false;
}
