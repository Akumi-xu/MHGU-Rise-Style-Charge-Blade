/* Like Rise LS, translate the local hunter's shoulders only for the duration
 * of the native reader. Never edit Recomp actions or the global pad sample. */
struct HunterJoy { Word held, previous, pressed, released; };
static Call native_blade_input;
static Word input_actor, swallowed, last_mapped;
static bool dash_sheathe;

/* Keep the first command responsive. Only a still-held chord that began
 * on the ground can promote its own startup to Boost. */
static struct {
    Word actor, keys, area;
    float age;
    bool sword;
} boost_window;

static void check_late_boost(Word actor, Word held, Word pressed, bool busy)
{
    Word mask = weapon_button() | BUTTON_X | BUTTON_A;
    Word keys = held & mask;
    Word area = FIELD(uint8_t,actor,ROLL_AREA);
    bool idle = scroll_idle(actor) || ordinary_guard_bound(actor);
#ifdef RISE_CB_TRACE_FEEDBACK
    if (pressed & mask) forge_log(1,"[rise-cb] chord %x edge %x hunter %x phys %x age %.2f idle %u",
        held,pressed,FIELD(uint16_t,actor,HUNTER_HELD),FIELD(Word,gameplay_pad(),PAD_HELD),(double)boost_window.age,idle);
#endif
    if (busy || !keys || (held & (BUTTON_B | BUTTON_Y)) ||
        !(FIELD(uint8_t,actor,DRAWN)&1) || FIELD(uint8_t,actor,PHYSICS_MODE) ||
        guard_link_active(actor) || morph_recoil_active(actor)) {
        boost_window.actor = 0;
        return;
    }
    if (boost_window.actor != actor || boost_window.area != area ||
        (keys & boost_window.keys) != boost_window.keys) {
        boost_window.actor = 0;
        if (idle && keys != mask && (pressed & keys))
            boost_window = (__typeof__(boost_window)){actor,keys,area,0.f,FIELD(Word,actor,CB_FORM)!=0};
        return;
    }
    boost_window.keys = keys;
    boost_window.age += cb_passive_step(actor);
    bool sword = boost_window.sword;
    unsigned group = FIELD(uint16_t,actor,ACTION_GROUP);
    unsigned action = FIELD(uint16_t,actor,ACTION_NO);
    /* X/A may have started a grounded attack or sword-to-axe morph.
       Only promote the uninterrupted chord recorded at idle above. */
    bool attack = group == 16 && action < ENERGY_BLADE_ACTION &&
        !load_bound(actor) && !morph_active(actor);
    bool to_axe = sword && morph_active(actor) && morph_action == MORPH_TO_AXE;
    bool loading = sword && load_bound(actor) && !load_committed &&
        (load_phase == LOAD_DRY_START || load_phase == LOAD_NORMAL);
    bool morph = !sword && morph_active(actor) && morph_action == MORPH_TO_SWORD && !morph_boost_requested;
    if (boost_window.age > 5.01f || (!idle && !attack && !to_axe && !loading && !morph)) {
        boost_window.actor = 0;
        return;
    }
    if (keys != mask) return;
    boost_window.actor = 0;
    /* The shoulder can reach GU's filtered held field two ticks later.
       Use the mapped, unswallowed sample for the entire chord. */
    if (idle || !(pressed & mask) || !expansion_enabled(actor) || weapon_commands_suppressed(actor)) return;

    if (morph && morph_slot == MORPH_SWORD_MAIN_SLOT) {
        /* The axe entry already owns the correct motion. Do not restart it. */
        morph_standard = false;
        morph_load_guard = morph_boost_requested = true;
        morph_buffer = 0;
        axe_follow = (__typeof__(axe_follow)){0};
        commit_morph_boost(actor);
        return;
    }
    unsigned target = sword ? sword_load_action(actor) : MORPH_TO_SWORD;
    if (!is_action(actor,16,target)) original_action(actor,16,target,0);
    if (!is_action(actor,16,target)) return;
    if (sword) start_direct_sword_boost(actor,target);
    else bind_morph_entry(actor,target,MORPH_SWORD_MAIN_SLOT,10,true);
}

static Word blade_input(Word actor, Word b, Word c, Word d)
{
    Word pad = FIELD(Word, base, PAD_SINGLETON);
    Word physical = gameplay_pad();
    if (!pad || !physical || !combat_active(actor) || scroll_menu_open() || forge_graphics_isMenuOpen()) {
        if (input_actor == actor) { input_actor = boost_window.actor = 0; saed_chord_age=0.f; }
        return native_blade_input(actor, b, c, d);
    }

    struct HunterJoy *joy = (struct HunterJoy *)(uintptr_t)(pad + HUNTER_JOY);
    const struct HunterJoy raw = *joy;
    bool shared = !book_selection(0, BOOK_SPLIT);
    if (input_actor != actor || shared_weapon_r != shared) {
        input_actor = actor;
        saed_chord_age=0.f;
        boost_window.actor = 0;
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
    Word held = joy->held, pressed = joy->pressed;
    track_saed_chord(actor,held,pressed,busy);
    Word result = native_blade_input(actor, b, c, d);
    *joy = raw;
    check_late_boost(actor,held,pressed,busy);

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
