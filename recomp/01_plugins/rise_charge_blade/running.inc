/* Sunbreak sustained run costs at the native GU settlement entry. */
typedef void (__attribute__((pcs("aapcs-vfp"))) *RunAmount)(Word, float);
static RunAmount native_run_stamina, native_run_advance;
static Call native_escape_check;
static bool run_target_status_ready;
#ifdef RISE_LS_ITEMS
static Word active_drink_runner;
#endif
static Word dash_runner;
static float dash_running_frames;

static bool donor_dash_active(Word actor)
{
    return field_gait_bound(actor) && is_action(actor, 2, FIELD_DASH_ACTION) &&
        !(FIELD(uint8_t, actor, DRAWN) & 1) && !FIELD(uint8_t, actor, PHYSICS_MODE) &&
        combat_active(actor);
}

static bool hunter_is_targeted(Word actor)
{
    /* The native hunt status plate and Latent Power timer use status 1. */
    Word enemies = FIELD(Word, base, 0x1851fe0);
    return run_target_status_ready && enemies && call(0x66f5c, enemies, actor, 0, 0) == 1;
}

static Word rise_native_escape_check(Word actor, Word b, Word c, Word d)
{
    /* Keep common 2:2 as the carrier for both Sunbreak dash clips. */
    if ((Word)(uintptr_t)__builtin_return_address(0) == base + 0x2e7964 &&
        donor_dash_active(actor) && field_has_escape_motion(actor))
        return 0;
    return native_escape_check(actor, b, c, d);
}

static bool field_can_escape_dash(Word actor)
{
    Word enemies = FIELD(Word, base, 0x1851fe0);
    unsigned hunter = FIELD(uint8_t, actor, 0x1051);
    if (!enemies || hunter >= 4 || !hunter_is_targeted(actor)) return false;
    unsigned area = FIELD(uint8_t, actor, ROLL_AREA);
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    float facing_x = hopper_sine(heading), facing_z = hopper_sine(heading + 16384u);
    float x = FIELD(float, actor, 0x40), y = FIELD(float, actor, 0x44), z = FIELD(float, actor, 0x48);
    for (unsigned slot = 0; slot < 10; ++slot) {
        Word enemy = FIELD(Word, enemies, 0x1c + 4 * slot);
        if (!enemy || !FIELD(uint8_t, enemy, 0xb5f9) || FIELD(uint8_t, enemy, ROLL_AREA) != area)
            continue;
        Word status = FIELD(Word, enemy, 0x1428);
        if (!status || !(FIELD(uint8_t, status, 0x1a8) & 1) ||
            FIELD(uint8_t, status, 0x2c0) != 1 || !(FIELD(uint8_t, status, 0x24d) & (1u << hunter)) ||
            !call(0x70824, enemy, 0, 0, 0)) continue;
        float dx = FIELD(float, status, 0x40) - x, dy = FIELD(float, status, 0x44) - y;
        float dz = FIELD(float, status, 0x48) - z;
        /* Rise uses 60 world units. Motion conversion establishes 100 GU units per world unit. */
        if (dx * facing_x + dz * facing_z < 0.f && dx * dx + dy * dy + dz * dz <= 6000.f * 6000.f)
            return true;
    }
    return false;
}

static void __attribute__((pcs("aapcs-vfp"))) rise_run_stamina(Word actor, float amount)
{
    Word caller = (Word)(uintptr_t)__builtin_return_address(0);
#ifdef RISE_LS_ITEMS
    if (actor == active_drink_runner && amount < 0.f) {
        /* The GU drink helper already applies its no-cost and half-cost
           statuses. Keep those modifiers and convert -1 to -0.2. */
        amount *= .2f;
    } else
#endif
    if (caller == base + 0x2e735c && amount < 0.f && field_tired_bound(actor) &&
               combat_active(actor)) {
        amount = -.2f;
    } else if (caller == base + 0x2e77c0 && amount < 0.f && donor_dash_active(actor)) {
        /* RunStart has no debit action. Normal dash uses -1 or -4
           per 60 Hz step in Rise, with five Rise units per GU unit. */
        if (field_gait.source == FIELD_ESCAPE_LOOP) amount = -1.2f;
        else if (field_gait.source == FIELD_DASH_LOOP) amount = hunter_is_targeted(actor) ? -.8f : -.2f;
        else amount = 0.f;
    }
    native_run_stamina(actor, amount);
}

static void __attribute__((pcs("aapcs-vfp"))) rise_run_advance(Word actor, float distance)
{
    Word caller = (Word)(uintptr_t)__builtin_return_address(0);
    if ((caller == base + 0x2e7824 && donor_dash_active(actor)) ||
        (caller == base + 0x2e7368 && field_tired_bound(actor) && combat_active(actor)))
        return;
    native_run_advance(actor, distance);
}

#ifdef RISE_LS_ITEMS
static void settle_drink_run(Word actor)
{
    active_drink_runner = actor;
    call(0x2a6294, actor, 0, 0, 0);
    active_drink_runner = 0;
}

#endif

static void scale_dash_root(Word actor)
{
    if (!native_run_advance || !donor_dash_active(actor) || !field_dash_loop(field_gait.source)) {
        if (dash_runner == actor) dash_runner = 0;
        return;
    }
    if (dash_runner != actor) {
        dash_runner = actor;
        dash_running_frames = 0.f;
    }
    float step = FIELD(float, actor, 0x1c);
    if (!(step > 0.f)) return;
    /* PlayerFsm2ActionChangeDashSpeed scales only the forward translation. */
    float frames = dash_running_frames;
    float gain = .30f;
    if (frames < 30.f) gain *= frames / 30.f;
    else if (frames > 300.f) gain += .22f * (frames < 344.f ? (frames - 300.f) / 44.f : 1.f);
    dash_running_frames = frames < 344.f ? frames + step : 344.f;
    if (FIELD(uint8_t, actor, 0x2ed4)) return;

    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    float side = hopper_sine(heading), forward = hopper_sine(heading + 16384u);
    float dx = FIELD(float, actor, 0x40) - FIELD(float, actor, 0x1000);
    float dz = FIELD(float, actor, 0x48) - FIELD(float, actor, 0x1008);
    float extra = (dx * side + dz * forward) * gain;
    FIELD(float, actor, 0x40) += side * extra;
    FIELD(float, actor, 0x48) += forward * extra;
}

static void clear_rise_running(void)
{
    dash_runner = 0;
    field_dive.actor = 0;
    field_slope.actor = 0;
    field_gait.actor = field_gait.entering = field_gait.carry_step_actor = 0;
}

static void install_rise_running(bool ground_hook_ready)
{
    run_target_status_ready = morph_weapon_entry(0x66f5c, 0xe92d4ff0, 0xe24dd004);
    if (morph_weapon_entry(0x2a5ce4, 0xe92d4830, 0xed2d8b06) &&
        FIELD(Word, base, 0x2e77bc) == 0xebfef948)
        forge_hook_create((void *)(uintptr_t)(base + 0x2a5ce4), (void *)rise_run_stamina,
            (void **)&native_run_stamina);
    if (run_target_status_ready && native_run_stamina &&
        morph_weapon_entry(0x2a641c, 0xe92d4010, 0xe1a04000) &&
        FIELD(Word, base, 0x2e7960) == 0xe12fff31) {
        forge_hook_create((void *)(uintptr_t)(base + 0x2a641c), (void *)rise_native_escape_check,
            (void **)&native_escape_check);
        field_escape_ready = native_escape_check != 0;
    }

    /* The donated root already supplies the forward step. Keep the
       native ground sweep and remove the GU dash's separate 2.5-unit step. */
    if (ground_hook_ready && morph_weapon_entry(0x28015c, 0xe92d4010, 0xed2d8b10) &&
        FIELD(Word, base, 0x2e7820) == 0xebfe624d)
        forge_hook_create((void *)(uintptr_t)(base + 0x28015c), (void *)rise_run_advance,
            (void **)&native_run_advance);
}
