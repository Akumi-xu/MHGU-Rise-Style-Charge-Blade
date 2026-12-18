/* Like Rise LS, translate the local hunter's shoulders only for the duration
 * of the native reader. Never edit Recomp actions or the global pad sample. */
struct HunterJoy { Word held, previous, pressed, released; };
static Call native_blade_input;
static Word input_actor, swallowed, last_mapped;
static bool dash_sheathe;

static Word blade_input(Word actor, Word b, Word c, Word d)
{
    Word pad = FIELD(Word, base, PAD_SINGLETON);
    Word physical = gameplay_pad();
    if (!pad || !physical || !combat_active(actor) || scroll_menu_open() || forge_graphics_isMenuOpen()) {
        if (input_actor == actor) input_actor = 0;
        return native_blade_input(actor, b, c, d);
    }

    struct HunterJoy *joy = (struct HunterJoy *)(uintptr_t)(pad + HUNTER_JOY);
    const struct HunterJoy raw = *joy;
    bool shared = !book_selection(0, BOOK_SPLIT);
    if (input_actor != actor || shared_weapon_r != shared) {
        input_actor = actor;
        shared_weapon_r = shared;
        swallowed = last_mapped = 0;
        dash_sheathe = false;
    }
    const Word buttons = FIELD(Word, physical, PAD_HELD);
    const Word presses = FIELD(Word, physical, PAD_PRESSED);
    const Word dash = cb_dash_pad(), weapon = cb_weapon_pad();
    const Word shoulders = HUNTER_R | HUNTER_ZR | HUNTER_WEAPON_R;
    const Word paired = dash_button() | HUNTER_WEAPON_R;
    bool drawn = FIELD(uint8_t, actor, DRAWN) & 1;
    bool bar = (raw.held & JOY_L) || (buttons & PAD_L);
    bool wire = art_modifier_held();
    bool wheel = radial_owns_input(actor);
    bool busy = bar || wire || wheel;
    bool sheathing = FIELD(uint16_t, actor, ACTION_GROUP) == 1 &&
        blade_sheathe_request(FIELD(uint16_t, actor, ACTION_NO));
    if (shared || !drawn || busy || sheathing || !(buttons & dash) || (buttons & weapon))
        dash_sheathe = false;
    else if (presses & dash) dash_sheathe = true;

    /* A held sprint must not become a new guard/sheathe edge after drawing.
     * Emit the two equivalent GU weapon bits for one physical button. */
    Word mapped = raw.held & ~shoulders;
    Word edge = raw.pressed & ~shoulders;
    if (!drawn && (buttons & dash)) {
        mapped |= dash_button();
        if (presses & dash) edge |= dash_button();
    }
    if ((drawn || shared) && (buttons & weapon)) {
        mapped |= paired;
        if (presses & weapon) edge |= paired;
    }
    if (dash_sheathe && !(buttons & (PAD_X | PAD_A | PAD_B))) {
        mapped |= BUTTON_Y;
        if (!(last_mapped & BUTTON_Y)) edge |= BUTTON_Y;
    }
    const Word managed = shoulders | BUTTON_Y;
    Word prior = (raw.previous & ~managed) | last_mapped;
    last_mapped = mapped & managed;
    Word previous = swallowed & prior;
    swallowed &= mapped;
    Word combat_weapon = paired;
    if (wire || wheel) {
        Word combat_buttons = BUTTON_X | BUTTON_A | BUTTON_B | combat_weapon;
        if (bar && !wire) combat_buttons &= ~BUTTON_A;
        swallowed |= mapped & combat_buttons;
    }
    if (bar) swallowed |= mapped & combat_weapon;
    /* The ledge handler needs the fresh edge, before GU buffers a jump attack. */
    if (!drawn && hopper_ready && FIELD(uint8_t, actor, PHYSICS_MODE) == 2 &&
        (is_action(actor, 4, LEDGE_NATIVE_JUMP) || is_action(actor, 4, LEDGE_NATIVE_ROLL_JUMP) ||
         is_action(actor, 4, LEDGE_NATIVE_DROP)))
        swallowed |= mapped & (BUTTON_X | combat_weapon);
    if (!busy && sheathing && (edge & BUTTON_Y)) swallowed |= BUTTON_Y;

    joy->held = mapped & ~swallowed;
    joy->previous = prior & ~previous;
    joy->pressed = edge & ~swallowed;
    joy->released = ((raw.released & ~managed) | (prior & ~mapped & managed) |
        (prior & swallowed)) & ~previous;
    Word result = native_blade_input(actor, b, c, d);
    *joy = raw;

    if (!shared && !drawn && !busy && (presses & weapon))
        replace_ground_draw(actor, 16, 0);
    return result;
}

static void install_blade_input(void)
{
    Word address = base + 0x2a79cc;
    Word first = FIELD(Word, address, 0), second = FIELD(Word, address, 4);
    bool original = first == 0xe92d4ff0 && second == 0xe24dd014;
    bool chained = first == 0xe51ff004 && second && !(second & 3) &&
        FIELD(Word, address, 8) == 0xe1a04000 && FIELD(Word, address, 12) == 0xe59f05f0;
    if (original || chained)
        forge_hook_create((void *)(uintptr_t)address, (void *)blade_input, (void **)&native_blade_input);
    forge_log(native_blade_input ? 1 : 3, "[rise-cb] scroll controls %s",
        native_blade_input ? "ready" : "hook unavailable");
}
