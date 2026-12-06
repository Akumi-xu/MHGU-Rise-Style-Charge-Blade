/* Native 1:7 supplies the one-off cost and owns the base dodge action. */
enum {
    FIELD_DIVE_ACTION = 7, FIELD_DIVE_NATIVE_MOTION = 22,
    FIELD_DIVE_START = 396, FIELD_DIVE_FLY, FIELD_DIVE_FALL, FIELD_DIVE_GROUND,
};

static struct {
    Word actor;
    unsigned clip, alias, area;
    bool roll_buffered;
} field_dive;
static Call native_field_dive_update;

static bool field_dive_owned(Word actor)
{
    return actor && field_dive.actor == actor && is_action(actor, 1, FIELD_DIVE_ACTION) &&
        field_dive.area == FIELD(uint8_t, actor, ROLL_AREA);
}

static bool field_dive_in_flight(Word actor)
{
    return field_dive_owned(actor) &&
        (field_dive.clip == FIELD_DIVE_FLY || field_dive.clip == FIELD_DIVE_FALL);
}

static bool field_prepare_dive(Word actor)
{
    const unsigned clips[] = {FIELD_DIVE_START, FIELD_DIVE_FLY, FIELD_DIVE_FALL, FIELD_DIVE_GROUND};
    if (!native_field_dive_update || !field_gait_bound(actor) || field_gait.source != FIELD_ESCAPE_LOOP ||
        !combat_active(actor) || FIELD(uint8_t, actor, PHYSICS_MODE) ||
        FIELD(float, actor, ROLL_STAMINA) < RISE_RUN_STAMINA_LIMIT ||
        weapon_commands_suppressed(actor) || scroll_menu_open() || forge_graphics_isMenuOpen() ||
        !contains_motion_set(actor, clips, sizeof(clips) / sizeof(*clips))) return false;
    field_dive.actor = actor;
    field_dive.area = FIELD(uint8_t, actor, ROLL_AREA);
    field_dive.clip = 0;
    field_dive.roll_buffered = false;
    return true;
}

static void bind_field_dive(Word actor, Word *motion, Word *flags, float *blend, float *start, float *rate)
{
    if (*motion != FIELD_DIVE_NATIVE_MOTION || !field_dive_owned(actor)) return;
    field_dive.clip = FIELD_DIVE_START;
    field_dive.alias = private_motion_slot(actor, field_dive.clip);
    *motion = 5000 + field_dive.alias;
    *flags |= 0x81;
    *blend = 2.f;
    *start = 0.f;
    *rate = 1.f;
    FIELD(float, actor, ROLL_INVULNERABILITY) = 2.f;
}

static bool dive_stage(Word actor, unsigned clip, unsigned blend)
{
    unsigned alias = private_motion_slot(actor, clip);
    if (!play_blade_motion_blended(actor, alias, 0.f, 1.f, blend)) return false;
    field_dive.clip = clip;
    field_dive.alias = alias;
    return true;
}

static void finish_field_dive(Word actor)
{
    field_dive.actor = 0;
    if (FIELD(float, actor, ROLL_INVULNERABILITY) <= 2.f)
        FIELD(float, actor, ROLL_INVULNERABILITY) = 0.f;
}

static void update_field_dive(Word actor)
{
    if (scroll_menu_open() || forge_graphics_isMenuOpen()) return;

    /* checkMuteki accepts the same FSM flag throughout start, flight and ground. */
    if (FIELD(float, actor, ROLL_INVULNERABILITY) < 2.f)
        FIELD(float, actor, ROLL_INVULNERABILITY) = 2.f;
    float frame = FIELD(float, actor, MAIN_FRAME);
    bool ended = FIELD(uint8_t, actor, 0x4b6) & 4;
    if (field_dive.clip == FIELD_DIVE_START) {
        if (ended && dive_stage(actor, FIELD_DIVE_FLY, 0))
            hopper_impulse(actor, 4.f, 10.f, -.22f);
    } else if (field_dive_in_flight(actor)) {
        if (hopper_grounded(actor)) {
            FIELD(float, actor, POSITION_Y) = FIELD(float, actor, FLOOR_Y);
            stop_air_motion(actor);
            dive_stage(actor, FIELD_DIVE_GROUND, 8);
        } else if (field_dive.clip == FIELD_DIVE_FLY && ended) {
            dive_stage(actor, FIELD_DIVE_FALL, 0);
        }
    } else {
        Word pad = gameplay_pad();
        bool commands = pad && !weapon_commands_suppressed(actor);
        if (commands && frame >= 92.f && (FIELD(Word, pad, PAD_PRESSED) & PAD_B))
            field_dive.roll_buffered = true;
        if (commands && frame >= 90.f && field_sprint_held() &&
            FIELD(uint16_t, actor, STICK_MAGNITUDE) >= FIELD_STICK_MIN) {
            finish_field_dive(actor);
            enter_field_gait(actor, FIELD_DASH_ACTION, 0.f, 10);
        } else if (commands && frame >= 96.f && field_dive.roll_buffered &&
                   FIELD(float, actor, ROLL_STAMINA) >= RISE_RUN_STAMINA_LIMIT) {
            finish_field_dive(actor);
            request_rise_roll(actor, input_heading(actor));
        } else if (ended) {
            finish_field_dive(actor);
            request_action(actor, 1, 0);
        }
    }
}

static Word scoped_field_dive_update(Word actor, Word kind, Word c, Word d)
{
    /* GU's subsequent phases select a second stock clip after MOT22.
       Only the entry call owns stamina and native action initialization. */
    if (kind == 1 && field_dive_owned(actor) && field_dive.clip &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + field_dive.alias) {
        update_field_dive(actor);
        return 0;
    }
    return native_field_dive_update(actor, kind, c, d);
}

static void install_field_dive(void)
{
    if (morph_weapon_entry(0x2cf8a4, 0xe92d41f0, 0xe24dd010))
        forge_hook_create((void *)(uintptr_t)(base + 0x2cf8a4), (void *)scoped_field_dive_update,
            (void **)&native_field_dive_update);
}
