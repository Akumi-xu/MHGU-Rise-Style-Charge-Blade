/* Consume the style's chords after Recomp has resolved the game actions. */
struct HunterJoy { Word held, previous, pressed, released; };
static Call native_blade_input;
static Word input_actor, swallowed;

enum {
    CB_INPUT_MAPPER = 0x11d42b0, CB_INPUT_EDGE = 0x13f8,
    CB_COMMAND_BITS = 0x1424, CB_COMBO_BITS = 0x1444, CB_R_COMMAND = 1u << 5,
};
static bool can_read_weapon_layout;

static void update_weapon_layout(void)
{
    if (!can_read_weapon_layout) return;
    /* Recomp resolves the R role inside GU's weapon mapper, even when the pad
     * is idle. Map one virtual WeaponR edge in a private input buffer. The
     * local-player flag, held buttons and combo bits stay zero. No action is
     * submitted and Recomp keeps the real hunter's per-weapon bindings. */
    static Word sample[CB_COMBO_BITS / sizeof(Word) + 1];
    sample[CB_INPUT_EDGE / sizeof(Word)] = HUNTER_WEAPON_R;
    sample[CB_COMMAND_BITS / sizeof(Word)] = 0;
    call(CB_INPUT_MAPPER, (Word)(uintptr_t)sample, 0, 0, 0);
    bool shared = !(sample[CB_COMMAND_BITS / sizeof(Word)] & CB_R_COMMAND);
    if (shared != shared_weapon_r) {
        shared_weapon_r = shared;
        swallowed = 0;
        forge_log(1, "[rise-cb] native weapon input: %s", shared ? "GU combined" : "Recomp split");
    }
}

static Word blade_input(Word actor, Word b, Word c, Word d)
{
    Word pad = FIELD(Word, base, PAD_SINGLETON);
    if (!pad || !combat_active(actor) || scroll_menu_open() || forge_graphics_isMenuOpen()) {
        if (input_actor == actor) input_actor = 0;
        return native_blade_input(actor, b, c, d);
    }

    update_weapon_layout();
    struct HunterJoy *joy = (struct HunterJoy *)(uintptr_t)(pad + HUNTER_JOY);
    const struct HunterJoy raw = *joy;
    bool drawn = FIELD(uint8_t, actor, DRAWN) & 1;
    Word combat_weapon = drawn || !shared_weapon_r ? weapon_button() : 0;
    Word physical = gameplay_pad();
    bool bar = (raw.held & JOY_L) || (physical && (FIELD(Word, physical, PAD_HELD) & PAD_L));
    bool wire = art_modifier_held();
    bool wheel = radial_owns_input(actor);
    if (input_actor != actor) {
        input_actor = actor;
        swallowed = 0;
    }

    Word previous = swallowed & raw.previous;
    swallowed &= raw.held;
    if (wire || wheel) {
        Word combat_buttons = BUTTON_X | BUTTON_A | BUTTON_B | combat_weapon;
        if (bar && !wire) combat_buttons &= ~BUTTON_A;
        swallowed |= raw.held & combat_buttons;
    }
    if (bar) swallowed |= raw.held & combat_weapon;
    /* The ledge handler needs the fresh edge, before GU buffers a jump attack. */
    if (!drawn && hopper_ready && FIELD(uint8_t, actor, PHYSICS_MODE) == 2 &&
        (is_action(actor, 4, LEDGE_NATIVE_JUMP) || is_action(actor, 4, LEDGE_NATIVE_ROLL_JUMP) ||
         is_action(actor, 4, LEDGE_NATIVE_DROP)))
        swallowed |= raw.held & (BUTTON_X | combat_weapon);
#ifdef RISE_LS_ITEMS
    if (actor == wall_runner.actor && is_action(actor, 1, 30)) swallowed |= raw.held & BUTTON_B;
#endif
    if (!wire && !bar && !wheel && (raw.pressed & BUTTON_Y)) {
        bool sheathing = FIELD(uint16_t, actor, ACTION_GROUP) == 1 &&
            blade_sheathe_request(FIELD(uint16_t, actor, ACTION_NO));
        if (sheathing) swallowed |= BUTTON_Y;
    }

    joy->held = raw.held & ~swallowed;
    joy->previous = raw.previous & ~previous;
    joy->pressed = raw.pressed & ~swallowed;
    joy->released = (raw.released | (raw.previous & swallowed)) & ~previous;
    Word result = native_blade_input(actor, b, c, d);
    *joy = raw;

    if (!shared_weapon_r && !drawn && !bar && !wire && !wheel && weapon_pressed(actor))
        replace_ground_draw(actor, 16, 0);
    return result;
}

static void install_blade_input(void)
{
    /* Only use the input-only MHGU 1.4.0 mapper with a known entry and the
     * WeaponR test at +0x1dc. Another replacement may expect a live hunter. */
    Word mapper = base + CB_INPUT_MAPPER;
    can_read_weapon_layout = FIELD(Word, mapper, 0) == 0xe92d41f0 &&
        FIELD(Word, mapper, 4) == 0xe1a04000 && FIELD(Word, mapper, 0x1dc) == 0xebd22d2a;
    Word address = base + 0x2a79cc;
    Word first = FIELD(Word, address, 0), second = FIELD(Word, address, 4);
    bool original = first == 0xe92d4ff0 && second == 0xe24dd014;
    bool chained = first == 0xe51ff004 && second && !(second & 3) &&
        FIELD(Word, address, 8) == 0xe1a04000 && FIELD(Word, address, 12) == 0xe59f05f0;
    if (original || chained)
        forge_hook_create((void *)(uintptr_t)address, (void *)blade_input, (void **)&native_blade_input);
    forge_log(native_blade_input ? 1 : 3, "[rise-cb] Recomp input %s",
        native_blade_input ? "ready" : "hook unavailable");
    if (native_blade_input)
        forge_log(can_read_weapon_layout ? 1 : 3, "[rise-cb] %s", can_read_weapon_layout ?
            "using GU combined R or Recomp's native split" : "unknown input mapper, using GU combined R");
}
