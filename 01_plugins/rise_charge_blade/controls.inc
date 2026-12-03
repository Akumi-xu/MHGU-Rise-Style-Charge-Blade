/* Translate the local hunter's gameplay sample. The raw pad stays available
 * to the wheel, Wirebug chords and combo timing throughout the update. */
enum {
    HUNTER_JOY = 0x6b9c,
    JOY_L = 0x400, JOY_ZL = 0x200,
};

struct HunterJoy { Word held, previous, pressed, released; };
static Word input_actor, last_rise_held, swallowed;
static bool sheathe_from_r, last_combined;

bool charge_blade_control_context(Word actor, bool enabled)
{
    if (enabled && combat_active(actor)) return true;
    if (actor == input_actor) input_actor = 0;
    return false;
}

Word charge_blade_input(Call next, Word actor, Word b, Word c, Word d, bool combined)
{
    Word pad = FIELD(Word, base, PAD_SINGLETON);
    if (!pad || scroll_menu_open() || forge_graphics_isMenuOpen()) {
        if (input_actor == actor) input_actor = 0;
        return next(actor, b, c, d);
    }

    struct HunterJoy *joy = (struct HunterJoy *)(uintptr_t)(pad + HUNTER_JOY);
    const struct HunterJoy raw = *joy;
    unsigned native_weapon = weapon_button();
    bool swapped = native_weapon == HUNTER_ZR;
    bool drawn = FIELD(uint8_t, actor, DRAWN) & 1;
    bool wheel_l = raw.held & JOY_L;
    bool wire = raw.held & JOY_ZL;
    bool wheel = radial_owns_input(actor);
    const Word faces = BUTTON_X | BUTTON_A | BUTTON_B;
    const Word shoulders = HUNTER_R | HUNTER_ZR | JOY_ZL | JOY_L;
    const Word managed = shoulders | faces | BUTTON_Y;

    if (input_actor != actor || last_combined != combined) {
        input_actor = actor;
        last_combined = combined;
        last_rise_held = raw.previous & (faces | BUTTON_Y);
        swallowed = 0;
        sheathe_from_r = false;
    }

    swallowed &= raw.held;
    /* ledge_update reads physical draw edges. GU otherwise buffers an early X
       until its own jump slash opens, even after the button was released. */
    if (!drawn && counter_ready && hopper_ready && FIELD(uint8_t, actor, PHYSICS_MODE) == 2 &&
        (is_action(actor, 4, LEDGE_NATIVE_JUMP) || is_action(actor, 4, LEDGE_NATIVE_ROLL_JUMP) ||
         is_action(actor, 4, LEDGE_NATIVE_DROP)))
        swallowed |= raw.held & (BUTTON_X | HUNTER_ZR);
    if (actor == wall_runner.actor && is_action(actor, 1, 30))
        swallowed |= raw.held & BUTTON_B;
    if (wire || wheel) swallowed |= raw.held & (faces | HUNTER_ZR);
    /* Physical Y uses the selected item. The separate R translation below
       still sends GU's sheathe command without queuing any item. */
    if (!combined && !wire && !wheel_l && !wheel && (raw.pressed & BUTTON_Y)) {
        bool sheathing = FIELD(uint16_t, actor, ACTION_GROUP) == 1 &&
            blade_sheathe_request(FIELD(uint16_t, actor, ACTION_NO));
        if (sheathing || (drawn && queue_selected_item(actor))) swallowed |= BUTTON_Y;
    }
    /* A and Y still reach the original item bar while L is held. */
    Word effective = raw.held & ~(shoulders | swallowed);
    if (wheel_l) effective |= (swapped ? JOY_ZL : JOY_L) | (raw.held & BUTTON_A);
    if (!drawn && (raw.held & HUNTER_R)) effective |= native_weapon;
    Word weapon_key = combined ? HUNTER_R : HUNTER_ZR;
    if (!wire && !wheel_l && !wheel && (raw.held & weapon_key) && !(swallowed & weapon_key)) {
        if (drawn) effective |= native_weapon;
        else if (!combined && (raw.pressed & HUNTER_ZR)) {
            effective &= ~faces;
            effective |= native_weapon | BUTTON_X | BUTTON_A;
        }
    }

    if (!drawn || !(raw.held & HUNTER_R)) sheathe_from_r = false;
    else if (raw.pressed & HUNTER_R) sheathe_from_r = true;
    Word retrigger = 0;
    if (!combined && sheathe_from_r && !wheel_l && !wire && !(raw.held & (HUNTER_ZR | faces | BUTTON_Y))) {
        effective |= BUTTON_Y;
        retrigger |= BUTTON_Y;
    }

    Word previous = (last_rise_held & managed) | (raw.previous & ~managed);
    joy->held = effective;
    joy->previous = previous;
    joy->pressed = (raw.pressed & ~managed) | ((effective & ~previous) & managed) |
        (raw.pressed & effective & (faces | BUTTON_Y) & ~swallowed) | retrigger;
    joy->released = (raw.released & ~managed) | ((previous & ~effective) & managed);
    last_rise_held = effective;
    Word result = next(actor, b, c, d);
    *joy = raw;
    return result;
}
