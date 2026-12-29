/* Persistent Shell005 is drawn only by the EFX scene. Each draw lasts
   one frame. There is no independent GU mark or strand to finish. */
static unsigned pin_noise(unsigned seed)
{
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    return seed ^ (seed >> 16);
}

static unsigned pin_effect_seed(const struct FiringPin *pin, unsigned birth)
{
    return pin_noise(((unsigned)pin->joint << 16) ^ ((unsigned)(pin-pins) << 8) ^ pin->charges ^ (birth*1327u));
}

static void finish_pin_mark(struct FiringPin *pin) { (void)pin; }

/* Offset both quads and filaments along the eye ray to clear the skin.
   Perspective compensation keeps their projected size independent of depth. */
static float pin_visual_center(const struct FiringPin *pin, float world[3])
{
    float size = .78f + .04f * (pin->charges - 1);
    Word cameras = FIELD(Word, base, 0x184d750);
    Word view = cameras ? FIELD(Word, cameras, 0x54) : 0;
    if (view && FIELD(Word, view, 0x85c) == pin_actor) {
        float ray[3], d2 = 0.f;
        for (unsigned j=0; j<3; ++j) {
            ray[j] = FIELD(float, view, 0x40 + j*4) - world[j];
            d2 += ray[j]*ray[j];
        }
        if (d2 > 1.f) {
            float depth = 1.55f * pin->radius;
            if (depth > 180.f) depth = 180.f;
            float fraction = depth / pin_length(d2);
            if (fraction > .35f) fraction = .35f;
            for (unsigned j=0; j<3; ++j) world[j] += fraction*ray[j];
            size *= 1.f-fraction;
        }
    }
    return size;
}

static void update_pin_mark(Word actor, struct FiringPin *pin)
{
    Word equip = FIELD(Word, actor, EQUIP_RECORD);
    bool elemental = equip && FIELD(int16_t, equip, 0x356);
    float world[3];
    if (!pin_world_position(pin,world)) return;
    float age = PIN_LIFETIME-pin->remaining;
    CbSceneRequest req={.kind=CB_SCENE_PIN,.age=age,.variant=elemental,
        .seed=pin_effect_seed(pin,0)^(pin->fx_serial*0x9e3779b9u)};
    for (unsigned i=0;i<3;i++) req.center[i]=world[i];
    req.scale=100.f*pin_visual_center(pin,req.center);
    cb_scene(actor,&req);
}
