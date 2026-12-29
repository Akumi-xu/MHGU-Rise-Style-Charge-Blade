/* Like Rise LS, translate the local hunter's shoulders only for the duration
 * of the native reader. Never edit Recomp actions or the global pad sample. */
struct HunterJoy { Word held, previous, pressed, released; };
static Call native_blade_input;
static Word input_actor, swallowed, last_mapped;
static bool dash_sheathe;

/* A chord in recovery belongs to this exact attack, not to the GU
   action carrier (several unrelated clips share 16:8). A complete chord
   can be released in the pre-input window. Do not award energy until the
   attack reaches its actual exit, after its last hit and phial debit. */
struct BoostWindow {
    Word actor, keys, area;
    float age;
    unsigned source, start;
    bool sword, queued;
};
static struct BoostWindow boost_window;

static bool guard_success(Word actor)
{
    return (morph_recoil.playing && morph_recoil_active(actor)) ||
           (expansion_bound(actor) && ex.mot==630) ||
           counter_success_bound(actor) || ready_success_bound(actor);
}

/* The two success motions form one block. The visually identical empty
 * stance and the sword recovery may never consume its reservation. */
static unsigned boost_source_slot(Word actor)
{
    return ready_success_bound(actor) ? READY_SUCCESS_SLOT : current_blade_slot(actor);
}

static bool guard_boost_waiting(Word actor)
{
    /* Keep X+A available to a slightly later shoulder. Singles already
     * wait on their own 90 ms input clock, including released taps. */
    return boost_window.actor==actor &&
           (boost_window.queued || boost_window.keys==(PAD_X|PAD_A));
}

static void reset_guard_boost(Word actor)
{
    if (boost_window.actor==actor) boost_window=(struct BoostWindow){0};
}

static unsigned combo_boost_start(Word actor)
{
    unsigned start=0, pre=0;
    if (morph_recoil.playing && morph_recoil_active(actor)) {
        switch (morph_recoil.reaction) {
        case 3: start=25; pre=25; break;
        case 4: start=45; pre=30; break;
        case 5: start=55; pre=20; break;
        }
    } else if (counter_success_bound(actor)) {
        /* Accept the first edge in CPP's F0-72 window. A shoulder may
         * complete a held pair on the last of its five simulation steps. */
        if (!boost_window.actor && !cb_open(cb_command(4315,4),FIELD(float,actor,MAIN_FRAME))) return 0;
        start=pre=20;
    } else if ((expansion_bound(actor) && ex.mot==630) || ready_success_bound(actor)) {
        start=pre=24;
    } else if (sword_active(actor)) {
        const struct SwordMotion *m=&sword_motions[sword_move];
        start=m->follow_start;
        pre=m->pre;
    } else if (axe_active(actor) && !axe_transition) {
        const struct CbFsmEdge *x=cb_axe_x(false);
        if (x) { start=x->begin; pre=x->pre; }
    } else if (morph_active(actor) && !morph_load_guard) {
        if (morph_slot==MORPH_AXE_MAIN_SLOT || morph_slot==MORPH_NORMAL_AXE ||
            morph_slot==MORPH_SWORD_MAIN_SLOT || morph_slot==MORPH_NORMAL_SWORD) {
            bool sword=morph_action==MORPH_TO_SWORD;
            start=morph_follow_start(sword);
            const struct CbFsmEdge *e=cb_command(cb_morph_main(sword),2);
            pre=e ? e->pre : 0;
        }
    } else if (release_active(actor)) {
        if (release_stage==RELEASE_AED) { start=87; pre=28; }
        else if (release_stage==RELEASE_AED_END || release_stage==RELEASE_SAED_END) {
            start=20; pre=10;
        }
    } else if (expansion_bound(actor)) {
        if (ex.mot==631) { start=99; pre=79; }
        else if (ex.mot==643 || ex.mot==644 || ex.mot==646 || ex_move_kind(ex.mot))
            ex_follow_window(ex.mot,&start,&pre);
    }
    return start && in_input_window(FIELD(float,actor,MAIN_FRAME),start,0,pre) ? start : 0;
}

/* X+A can already have started its next cue when the third key lands.
   Promote only that pair, in the same form, before any hit or cost. Keep
   the normal two-button action immediate when the shoulder never comes. */
static bool boost_pair_cue(Word actor)
{
    float frame=FIELD(float,actor,MAIN_FRAME);
    if (boost_window.sword!=!!FIELD(Word,actor,CB_FORM) || frame>6.01f) return false;
    if (sword_active(actor)) return sword_move==SWORD_TO_SHIELD || sword_move==SWORD_SHIELD;
    if (release_active(actor)) return release_stage<=RELEASE_ED2_CUE;
    return expansion_bound(actor) && (ex.mot==640 || ex.mot==657 || ex.mot==658);
}

static bool same_combo_attack(Word actor)
{
    return boost_window.actor==actor && boost_window.area==FIELD(uint8_t,actor,ROLL_AREA) &&
           boost_window.source==boost_source_slot(actor) &&
           boost_window.sword==!!FIELD(Word,actor,CB_FORM) &&
           (boost_window.start ? combo_boost_start(actor)==boost_window.start : boost_pair_cue(actor));
}

/* Read physical shoulders before GU folds the weapon key into R.
   The original idle chord can promote a just-started face-button attack. */
static bool read_boost(Word actor, Word held, Word pressed, bool blocked)
{
    const Word mask = cb_boost_pad() | PAD_X | PAD_A;
    Word keys = held & mask;
    Word area = FIELD(uint8_t,actor,ROLL_AREA);
    bool link=guard_link_active(actor);
    bool guarding=guard_success(actor) || (link && guard_link.perfect);
    if (blocked || !counter_ready || (held & (PAD_B | PAD_Y)) ||
        FIELD(uint8_t,actor,PHYSICS_MODE) ||
        (!guarding && ((held & cb_weapon_pad()) || link || morph_recoil_active(actor)))) {
        boost_window=(struct BoostWindow){0};
        return false;
    }
    if (boost_window.queued) {
        if (same_combo_attack(actor)) return false;
        boost_window=(struct BoostWindow){0};
    }
    if (!keys) {
        boost_window.actor=0;
        return false;
    }
    bool idle = scroll_idle(actor) || ordinary_guard_bound(actor) || (link && guard_link.perfect);
    if (boost_window.actor != actor || boost_window.area != area ||
        (keys & boost_window.keys) != boost_window.keys) {
        boost_window.actor = 0;
        if ((pressed&keys)!=keys) return false;
        unsigned start=idle ? 0 : combo_boost_start(actor);
        if (!idle && !start) return false;
        boost_window=(struct BoostWindow){.actor=actor,.keys=keys,.area=area,
            .sword=FIELD(Word,actor,CB_FORM)!=0,.start=start,
            .source=start ? boost_source_slot(actor) : 0};
    } else {
        boost_window.age += cb_passive_step(actor);
        bool attack = FIELD(uint16_t,actor,ACTION_GROUP) == 16 &&
            FIELD(uint16_t,actor,ACTION_NO) < ENERGY_BLADE_ACTION &&
            !load_bound(actor) && !morph_active(actor) && !expansion_bound(actor);
        if (boost_window.age>5.01f || (!boost_window.source && !idle && !attack)) {
            boost_window.actor=0;
            return false;
        }
        if (boost_window.source && !same_combo_attack(actor)) {
            /* Keep the two-button cue alive on every intervening input
               tick, including those before the shoulder is pressed. */
            if (!boost_window.start || boost_window.keys!=(PAD_X|PAD_A) || !boost_pair_cue(actor)) {
                boost_window.actor=0;
                return false;
            }
            boost_window.source=current_blade_slot(actor);
            boost_window.start=0;
        }
        boost_window.keys = keys;
    }
    if (keys != mask || !(pressed & mask)) {
        if (boost_window.age >= 5.f) boost_window.actor = 0;
        return false;
    }
    bool allowed=expansion_enabled(actor);
    boost_window.queued=allowed && boost_window.source;
    if (allowed && guarding) {
        /* The earlier button edges belong to this Boost even if an evade
         * or another hit cancels the reservation before execution. */
        if (counter_success_bound(actor)) {
            counter_follow=(struct SilkFollow){0};
        } else if (ready_success_bound(actor)) {
            ready_follow=(struct SilkFollow){0};
            ready_morph_chord=(struct CommandChord){0};
            ready_buffer=0;
        } else if (morph_recoil_active(actor)) {
            morph_recoil.commands=0;
            morph_recoil.link=(struct InputLink){0};
        } else if (expansion_bound(actor)) {
            ex.keys=0;
            ex.chord=(struct CommandChord){0};
        } else guard_link.actor=0;
    }
    if (!boost_window.queued) boost_window.actor=0;
    return allowed;
}

static void dispatch_boost(Word actor, bool sword)
{
    const unsigned boost = MORPH_BOOST_AXE;
    if (!sword && !contains_motion_set(actor,&boost,1)) return;
    unsigned target = sword ? sword_load_action(actor) : MORPH_TO_SWORD;
    if (!is_action(actor,16,target)) original_action(actor,16,target,0);
    if (!is_action(actor,16,target)) return;
    if (sword) start_direct_sword_boost(actor,target);
    else bind_morph_entry(actor,target,boost,10,true);
}

static bool commit_combo_boost(Word actor)
{
    if (!boost_window.queued || boost_window.actor!=actor) return false;
    if (!combat_active(actor) || weapon_commands_suppressed(actor) ||
        FIELD(uint8_t,actor,PHYSICS_MODE) || !same_combo_attack(actor)) {
        boost_window=(struct BoostWindow){0};
        return false;
    }
    if (FIELD(float,actor,MAIN_FRAME)<boost_window.start) return false;
    bool sword=boost_window.sword;
    boost_window=(struct BoostWindow){0};
    if (sword_actor==actor) { close_sword_hit(actor); sword_actor=0; }
    if (axe_actor==actor) { close_axe_hit(actor); axe_actor=0; }
    if (morph_actor==actor) { close_morph_hit(actor); morph_actor=0; }
    if (morph_recoil.actor==actor) morph_recoil.actor=0;
    if (counter_actor==actor) counter_actor=0;
    if (ready_actor==actor) ready_actor=0;
    if (release_actor==actor) { close_release_hit(actor); release_actor=0; }
    if (ex.actor==actor) ex_leave(actor);
    dispatch_boost(actor,sword);
    return true;
}

/* The platform can present and clear a pad edge between hunter updates.
 * On a fresh grounded weapon chord, recover only keys seen up on both
 * channels last tick and down on both now. Do not extend a hold or send
 * anything to the global pad. Suppression breaks continuity. */
static unsigned cb_idle_chord_edges(unsigned current, unsigned mapped, unsigned pad_weapon, unsigned paired)
{
    if (!pad_weapon || cb_sample.idle_weapon != pad_weapon || !(current & pad_weapon) ||
        (mapped & paired) != paired || !(((current & PAD_X) && (mapped & BUTTON_X)) ||
        ((current & PAD_A) && (mapped & BUTTON_A)))) return 0;
    unsigned down = current & ~cb_sample.physical;
    unsigned edge = (down & pad_weapon) ? paired : 0;
    if (down & PAD_X) edge |= BUTTON_X;
    if (down & PAD_A) edge |= BUTTON_A;
    if (down & PAD_B) edge |= BUTTON_B;
    return edge & mapped & ~cb_sample.held;
}

static Word blade_input(Word actor, Word b, Word c, Word d)
{
    Word pad = FIELD(Word, base, PAD_SINGLETON);
    Word physical = gameplay_pad();
    if (!pad || !physical || !combat_active(actor) || scroll_menu_open() || forge_graphics_isMenuOpen()) {
        if (cb_sample.actor == actor) {
            cb_drop_wire_inputs(actor);
            cb_sample.actor = 0;
        }
        if (cb_last_attack.actor == actor) cb_last_attack.actor = 0;
        if (input_actor == actor) { input_actor=0; boost_window=(struct BoostWindow){0}; saed_chord_age=0.f; }
        return native_blade_input(actor, b, c, d);
    }

    struct HunterJoy *joy = (struct HunterJoy *)(uintptr_t)(pad + HUNTER_JOY);
    const struct HunterJoy raw = *joy;
    bool shared = !book_selection(0, BOOK_SPLIT);
    if (input_actor != actor || shared_weapon_r != shared) {
        input_actor = actor;
        cb_last_attack.actor = 0;
        saed_chord_age=0.f;
        boost_window=(struct BoostWindow){0};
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
    bool hit = FIELD(uint16_t,actor,ACTION_GROUP) == 64;
    if (bar || wheel) cb_drop_wire_inputs(actor);
    bool busy = bar || wire || wheel || hit;
    bool sheathing = FIELD(uint16_t, actor, ACTION_GROUP) == 1 &&
        blade_sheathe_request(FIELD(uint16_t, actor, ACTION_NO));
    /* In split mode R alone still sheathes. Hold just that request for the
     * five-step chord window, or deliver a short tap as soon as R is up.
     * Consuming the chord disarms the entire R hold, including its tail. */
    bool tap = dash_sheathe && boost_window.actor == actor && boost_window.keys == dash &&
        !(buttons & (dash | weapon | PAD_X | PAD_A | PAD_B | PAD_Y)) &&
        !shared && drawn && !busy && !sheathing;
    bool boost = read_boost(actor,buttons,presses,!drawn || busy || sheathing ||
        (swallowed & (BUTTON_X | BUTTON_A)));
    bool boost_sword = boost_window.sword;
    if (shared || !drawn || busy || sheathing || !(buttons & dash) || (buttons & weapon) || boost)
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
    if (tap || (dash_sheathe && !boost_window.actor && !(buttons & (PAD_X | PAD_A | PAD_B)))) {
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
    unsigned idle_weapon = drawn && !busy && !boost && !swallowed && !sheathing &&
        !(buttons & (cb_boost_pad() | PAD_Y)) && !FIELD(uint8_t,actor,PHYSICS_MODE) &&
        !FIELD(uint8_t,actor,0x31e0) && !(FIELD(Word,actor,0x2514)&0x400) &&
        (is_action(actor,1,0) || is_action(actor,2,0)) ? weapon : 0;
    if (idle_weapon && cb_ground_sample_valid(actor)) {
#if defined(CB_TRACE_FSM) && defined(CB_TEST_CHORD_LOSS)
        /* Isolated fault injection. Leave pad state, held keys, action,
         * command selection and the consumer unchanged. */
        if ((buttons & weapon) && (buttons & (PAD_X|PAD_A))) {
            unsigned lost = edge & (paired|BUTTON_X|BUTTON_A|BUTTON_B);
            if (lost) obs_line(actor,'d',cb_idle_node(actor),lost,FIELD(float,actor,MAIN_FRAME));
            edge &= ~lost;
        }
#endif
        unsigned recovered = cb_idle_chord_edges(buttons,joy->held,idle_weapon,paired) & ~edge;
#ifdef CB_TRACE_FSM
        if (recovered) obs_line(actor,'r',cb_idle_node(actor),recovered,FIELD(float,actor,MAIN_FRAME));
#endif
        edge |= recovered;
    }
    /* Keep held A for the shield branch, but do not replay the initiating
     * X+A edge as a sword thrust, discharge or held SAED. */
    joy->pressed = edge & ~swallowed;
    if (boost) joy->pressed &= ~(BUTTON_X | BUTTON_A);
    joy->released = ((raw.released & ~managed) | (prior & ~mapped & managed) |
        (prior & swallowed)) & ~previous;
    Word held = joy->held, pressed = joy->pressed;
    bool from_guard=guard_success(actor) || (guard_link.perfect && guard_link_active(actor));
    track_saed_chord(actor,from_guard ? held & ~weapon_button() : held,pressed,busy || boost);
    Word result = native_blade_input(actor, b, c, d);
    *joy = raw;
    cb_sample_ground(actor, buttons, presses);
    cb_sample.idle_weapon = idle_weapon;
    cb_sample.blocked = busy || boost;
    if (cb_sample.blocked) cb_sample.pressed = 0;
    if (cb_last_attack.idle && cb_last_attack.actor == actor) {
        unsigned dest = cb_last_attack.idle;
        bool free = idle_weapon && is_action(actor,1,0) &&
            (FIELD(Word,actor,CB_FORM) != 0) == (dest == 241) &&
            !(buttons & (weapon | PAD_B | PAD_L | PAD_ZL | PAD_Y)) &&
            !(cb_sample.pressed & ~(BUTTON_X | BUTTON_A));
        unsigned attack = cb_take_idle_attack(actor,free);
        if (attack) cb_finish_form(actor,dest,attack);
    }
    if (boost && !boost_window.queued) dispatch_boost(actor,boost_sword);

    if (!shared && !drawn && !busy && (presses & weapon))
        replace_ground_draw(actor, 16, 0);
    return result;
}

static const char *cb_morph_hint(Word actor)
{
    bool sword = FIELD(Word,actor,CB_FORM) != 0;
    if (cb_boost_pad() == PAD_R)
        return sword ? CB_TEXT("变形 ZR+X  增幅 R+X+A","Morph ZR+X  Boost R+X+A") :
                       CB_TEXT("变形 ZR  增幅 R+X+A","Morph ZR  Boost R+X+A");
    return sword ? CB_TEXT("变形 R+X  增幅 ZR+X+A","Morph R+X  Boost ZR+X+A") :
                   CB_TEXT("变形 R  增幅 ZR+X+A","Morph R  Boost ZR+X+A");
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
