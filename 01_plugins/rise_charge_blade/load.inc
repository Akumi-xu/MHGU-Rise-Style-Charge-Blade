/* Sunbreak ChargeAxe FSM 4139, 4145, 4151-4153, 4194-4197 and 4204. */
enum LoadPhase {
    LOAD_NORMAL, LOAD_DRY_START, LOAD_DRY, LOAD_DRY_END, PRESSURE_START, PRESSURE_LOOP,
    LOAD_TO_UP, LOAD_TO_AXE, LOAD_TO_SHIELD, PRESSURE_TO_CHARGE, PRESSURE_TO_ROUND, PRESSURE_TO_LOAD,
    LOAD_SAW_START, LOAD_SAW_LOOP, BOOST_DRAW, BOOST_FEED, BOOST_LEAP,
};
/* Transition 4151 -> 4152 exits MOT 110 at F30 even though the full clip is 100 frames. */
enum { LOAD_DRY_START_END = 30 };

static const struct { uint8_t slot, length; } load_motions[] = {
    [LOAD_NORMAL] = {57, 100}, [LOAD_DRY_START] = {57, LOAD_DRY_START_END},
    [LOAD_DRY] = {56, 104}, [LOAD_DRY_END] = {57, 100},
    [PRESSURE_START] = {55, 106}, [PRESSURE_LOOP] = {50, 60},
    [LOAD_TO_UP] = {48, 14}, [LOAD_TO_AXE] = {47, 38}, [LOAD_TO_SHIELD] = {LOAD_SHIELD_BRIDGE_SLOT, 16},
    /* Node 4202 exits MOT313 at F10; the remaining 20 frames are unused. */
    [PRESSURE_TO_CHARGE] = {45, 48}, [PRESSURE_TO_ROUND] = {44, 33}, [PRESSURE_TO_LOAD] = {43, 10},
    [BOOST_DRAW] = {55,76}, [BOOST_FEED] = {57,100},
    [LOAD_SAW_START] = {42, 60}, [LOAD_SAW_LOOP] = {41, 60},
};

static Word load_actor;
static enum LoadPhase load_phase;
static unsigned load_action, load_buffer, load_art_slot;
static struct InputLink load_link;
static uint16_t load_heading;
static bool load_committed;
static bool load_manual_saw, boost_loaded;

static unsigned sword_load_action(Word actor)
{
    unsigned energy = FIELD(Word, actor, SWORD_GAUGE);
    return energy >= 46 ? 35 : energy >= 30 ? 3 : 36;
}

static bool contains_load_motions(Word actor)
{
    static const unsigned slots[] = {43, 44, 45, LOAD_SHIELD_BRIDGE_SLOT, 47, 48, 49, 50, 55, 56, 57, SWORD_PREP_SLOT};
    return contains_motion_set(actor, slots, sizeof(slots) / sizeof(slots[0]));
}

static bool load_bound(Word actor)
{
#ifdef CB_BOOST_LEAP
    if (load_phase == BOOST_LEAP)
        return actor && actor == load_actor && is_action(actor,16,load_action) &&
               current_blade_slot(actor)==CB_BOOST_LEAP;
#endif
    return actor && actor == load_actor && is_action(actor, 16, load_action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + load_motions[load_phase].slot;
}

/* A successful refill, not just a shared motion or a full magazine.
   Use the same twelve-frame latch window as a normal reload. */
static bool boost_refill_active(Word actor, float frame)
{
    if (morph_loaded && morph_load_guard && morph_slot==MORPH_SWORD_MAIN_SLOT &&
        morph_active(actor)) return frame>=45.f && frame<57.f;
    if (!load_committed || !boost_loaded ||
        (load_phase!=BOOST_FEED && load_phase!=BOOST_LEAP) || !load_bound(actor)) return false;
    float start=load_phase==BOOST_LEAP ? 115.f : 40.f;
    return frame>=start && frame<start+12.f;
}

static bool load_axe_clip(Word actor)
{
    return actor == load_actor &&
        (load_phase == LOAD_TO_AXE || load_phase == LOAD_SAW_START || load_phase == LOAD_SAW_LOOP);
}

static bool stage_load(Word actor, enum LoadPhase phase)
{
    unsigned blend = 10;
    if (phase == LOAD_NORMAL || phase == LOAD_DRY_START) blend = 8;
    if (phase == LOAD_DRY || phase == LOAD_DRY_END || phase == PRESSURE_LOOP) blend = 0;
    if (phase == LOAD_TO_UP) blend = 4;
    if (phase == LOAD_TO_SHIELD && load_action != 3) blend = 4;
    if (phase == LOAD_TO_AXE && load_phase != LOAD_DRY) blend = 8;
    if (load_phase==BOOST_LEAP && phase==LOAD_TO_SHIELD) blend=8;
    /* The loaded transitions first present F1. Dry reload and the two
       sustained loops have a distinct F0 sample in the training log. */
    float start = phase == BOOST_FEED ? 20.f : phase == LOAD_DRY_END ? 76.f :
        phase == LOAD_DRY || phase == PRESSURE_LOOP || phase == LOAD_SAW_LOOP ? 0.f : 1.f;
    if (!play_blade_motion_blended(actor, load_motions[phase].slot, start, 1.f, blend)) {
        load_actor = 0;
        return false;
    }
    if (phase == LOAD_TO_AXE || phase == LOAD_SAW_START || phase == LOAD_SAW_LOOP)
        cb_transform(actor, false);
    load_actor = actor;
    load_phase = phase;
    load_buffer = 0;
    load_link = (struct InputLink){0};
    load_art_slot = NO_ART_SLOT;
    return true;
}

static void start_pressure_slash(Word actor)
{
    /* Nodes 4194/4195 -> 4196 use the lever on release and a 40 degree limit. */
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    int turn = limit_blade_turn((int16_t)(input_heading(actor) - heading), 7282);
    /* 4318 -> 4205 joins the high-pressure slash at F4 with no fade.
       The ordinary 4194/4195 release has its own ten-frame transition. */
    bool counter = current_blade_slot(actor) == SWORD_PREP_SLOT;
    load_actor = 0;
    next_sword_at_blended(actor, SWORD_PRESSURE, counter ? 4.f : 1.f, counter ? 0 : 10);
    if (sword_actor == actor && sword_move == SWORD_PRESSURE) {
        sword_pressure_turn = (struct BladeEntryTurn){heading, (int16_t)turn};
        face_heading(actor, heading);
    }
}

static bool load_x_follow(Word actor, bool held)
{
    if (!held) return stage_load(actor, LOAD_TO_UP);
    if (!scroll_selects_saw(actor) || !contains_saw_motions(actor)) {
        if (!stage_load(actor, PRESSURE_START)) return false;
        if (!FIELD(Word, actor, CB_FORM)) set_blade_form(actor, 1);
        return true;
    }
    if (!stage_load(actor, LOAD_SAW_START)) return false;
    load_manual_saw=false;
    set_blade_form(actor, 0);
    return true;
}

static bool pressure_follow(Word actor, unsigned follow)
{
    enum LoadPhase phase = PRESSURE_TO_LOAD;
    if (follow == SWORD_X) phase = PRESSURE_TO_ROUND;
    if (follow == SWORD_A) phase = PRESSURE_TO_CHARGE;
    load_action = sword_motions[SWORD_PRESSURE].action;
    if (!stage_load(actor, phase)) return false;
    close_sword_hit(actor);
    sword_actor = 0;
    return true;
}

static bool update_loading_commands(Word actor, float frame)
{
    bool failed = load_phase == LOAD_DRY;
    bool tail = load_phase == LOAD_DRY_END;
    bool small = load_action == 3;
    unsigned start = tail ? 0 : failed ? 53 : small ? 48 : 50;
    unsigned end = failed ? 90 : 72;
    unsigned press = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned chord = BUTTON_X | BUTTON_A;
    if (in_input_window(frame, start, 0, failed ? 43 : small ? 28 : 30))
        buffer_hunter_art(actor, &load_art_slot);
    if (!weapon_commands_suppressed(actor)) {
        if ((press & BUTTON_B) && in_input_window(frame, start, 0, failed ? 20 : 10)) {
            load_buffer |= 1u << SWORD_EVADE;
            load_heading = action_input_heading(actor);
        }
        if (sheathe_requested(actor) && in_input_window(frame, start, 0, failed ? 20 : 10))
            load_buffer |= 1u << SWORD_SHEATHE;
        if (!failed && (held & weapon_button()) && !(held & chord) &&
            in_input_window(frame, 90, 0, small ? 20 : 18))
            load_buffer |= 1u << SWORD_GUARD;
        bool combo_open = !tail && in_input_window(frame, start, end, failed ? 43 : small ? 28 : 30);
        bool x_open = !tail && in_input_window(frame, start, failed ? 100 : end, failed ? 53 : small ? 38 : 40);
        unsigned before = load_buffer;
        unsigned fresh = press & chord;
        /* Empty reload uses the authored held-X path. Normal reload
         * accepts a short X before its combo window opens. */
        bool paired = failed ? fresh && (held & chord) == chord :
            link_keys(actor, &load_link, fresh, 0) == chord;
        if (combo_open && paired) {
            consume_link(&load_link, &load_buffer);
            load_buffer |= 1u << SWORD_COMBO;
        } else if (x_open && ((failed ? held : press) & BUTTON_X)) {
            load_buffer |= 1u << SWORD_X;
        } else if (!tail && (press & BUTTON_A) && !(held & weapon_button()) &&
            in_input_window(frame, start, end, failed ? 33 : small ? 18 : 20)) {
            load_buffer |= 1u << SWORD_A;
        }
        if (!failed && x_open && !paired)
            link_single(&load_link, fresh, load_buffer & ~before);
    } else {
        consume_link(&load_link, &load_buffer);
    }
    if (frame < start) return false;
    if ((load_buffer & (1u << SWORD_EVADE)) && FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
        load_actor = 0;
        request_rise_roll(actor, load_heading);
    } else if (failed && (load_buffer & (1u << SWORD_X))) {
        return load_x_follow(actor, held & BUTTON_X);
    } else {
        struct HunterArtAction art = {0};
        if (prepare_hunter_art(actor, &load_art_slot, &art)) {
            load_actor = 0;
            perform_hunter_art(actor, &art);
        } else if (load_buffer & (1u << SWORD_COMBO)) {
            /* 110 -> 309 redirected to 4252 on sustained X+A. A buffered
             * tap retains the existing shield-thrust branch. */
            if (load_phase == LOAD_NORMAL && (held & chord) == chord && expansion_enabled(actor) &&
                !book_reload_thrust(actor)) {
                load_actor = 0;
                return begin_wound_release(actor);
            }
            return stage_load(actor, LOAD_TO_SHIELD);
        } else if (!failed && (load_buffer & ((1u << SWORD_X) | (1u << SWORD_A))) &&
                   link_waiting(actor, &load_link, load_buffer) &&
                   in_input_window(frame + FIELD(float, actor, 0x1c), start, end, 0)) {
            return true;
        } else if (load_buffer & (1u << SWORD_X)) {
            return load_x_follow(actor, held & BUTTON_X);
        } else if (load_buffer & (1u << SWORD_A)) {
            if (!stage_load(actor, LOAD_TO_AXE)) return false;
            set_blade_form(actor, 0);
        } else if ((load_buffer & (1u << SWORD_GUARD)) && frame >= 90.f) {
            load_actor = 0;
            request_action(actor, 32, 0);
        } else if (load_buffer & (1u << SWORD_SHEATHE)) {
            load_actor = 0;
            request_action(actor, 1, blade_sheathe_action(actor));
        } else {
            return false;
        }
    }
    return true;
}

/* A tap never waits for the hold decision. Only the directional path
   plays EX60, beginning at F20 after the common loading startup. */
static struct { bool released, kept, x, combo, entry_a; float shield, slash, x_time; } boost_input;
static struct BladeEntryTurn boost_turn;
static bool boost_jet;
static bool boost_leap_exhaust(float frame)
{
    return frame>=46.f && frame<94.f;
}

static void steer_boost_leap(Word actor, float frame)
{
    /* EX60 AimTurn ends at F108. Preserve the initial ten-frame turn
       and anchor relative controls to entry, not the rotating stance. */
    if (frame < 108.f && boost_turn.delta) {
        step_blade_entry_turn(actor,&boost_turn,frame);
        return;
    }
    if (frame < 30.f || frame >= 108.f || weapon_commands_suppressed(actor) ||
        FIELD(uint16_t,actor,STICK_MAGNITUDE)<50) return;
    float dt = FIELD(float,actor,0x1c);
    if (!(dt>0.f && dt<=4.f)) return;
    uint16_t facing = FIELD(uint16_t,actor,HEADING);
    int delta = (int16_t)(action_input_heading_from(actor,boost_turn.from)-facing);
    /* GU stick adaptation: a quarter turn in 0.4 s. */
    /* EX60 touches down around F90. Settle the final aim before the
       weapon closes at F115, without changing the airborne turn. */
    float settle=frame<=88.f ? 1.f : (108.f-frame)/20.f;
    int limit = (int)(dt*(16384.f/24.f)*settle+.5f);
    if (delta) face_heading(actor,facing+limit_blade_turn(delta,limit));
}

static bool boost_chord(Word actor)
{
    unsigned mask=weapon_button()|BUTTON_A|BUTTON_B;
    return expansion_enabled(actor) && !weapon_commands_suppressed(actor) &&
        (FIELD(uint16_t,actor,HUNTER_PRESSED)&mask) &&
        (FIELD(uint16_t,actor,HUNTER_HELD)&(mask|BUTTON_X))==mask;
}

static bool boost_sword_update(Word actor,float frame)
{
    if (!(FIELD(uint16_t,actor,HUNTER_HELD)&BUTTON_A)) boost_input.entry_a=false;
    if (load_phase==BOOST_DRAW) {
        if (blade_exit_due(actor,frame,76)) return stage_load(actor,BOOST_FEED);
        return true;
    }
    bool leap = load_phase==BOOST_LEAP;
    float t=leap ? frame : frame+75.f;
    if (leap) steer_boost_leap(actor,frame);
    if (leap && !boost_jet && boost_leap_exhaust(t)) {
        emit_blade_steam_fx(actor,false);
        boost_jet=true;
    }
    if (t>=115.f && !load_committed) {
        load_committed=true;
        boost_loaded = full_release_load(actor)!=0;
        if (boost_loaded) play_blade_rumble(actor,rumble_windup);
    }
    bool blocked=weapon_commands_suppressed(actor);
    if (blocked) boost_input=(__typeof__(boost_input)){0};
    unsigned held=blocked?0:FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned press=blocked?0:FIELD(uint16_t,actor,HUNTER_PRESSED);
    unsigned xa=BUTTON_X|BUTTON_A;
    if (t>=114.f && (press&BUTTON_B) && FIELD(float,actor,ROLL_STAMINA)>=150.f && can_rise_roll(actor)) {
        load_actor=0;
        request_rise_roll(actor,action_input_heading(actor));
        return true;
    }
    /* An uninterrupted entry hold still opens the shield, but isn't a new X+A. */
    if (boost_input.entry_a && (held&BUTTON_X)) held&=~BUTTON_A;
    if (t>=110.f) {
        if ((held&xa)==xa && (press&xa)) boost_input.combo=true;
        if (held&BUTTON_X) {
            boost_input.x=true;
            boost_input.x_time+=cb_passive_step(actor);
        }
    }
    if (!(held&BUTTON_A)) {
        if (t>=144.f && boost_input.kept && boost_input.released && !(held&BUTTON_X) && !boost_input.combo) {
            set_blade_form(actor,0);
            return stage_load(actor,LOAD_TO_AXE);
        }
        boost_input.released=true;
        boost_input.kept=false;
        boost_input.shield=boost_input.slash=0.f;
    } else if (!(held&BUTTON_X)) {
        if (t>=115.f) boost_input.kept=true;
        if (t>=115.f && t<144.f) boost_input.shield+=cb_passive_step(actor);
        if (t>=160.f) boost_input.slash+=cb_passive_step(actor);
    }
    if (t>=130.f) {
        if (boost_input.combo || (held&xa)==xa) return stage_load(actor,LOAD_TO_SHIELD);
        if (held&BUTTON_X) {
            /* A short X or the first half of X+A must not enter charge. */
            if (boost_input.x_time<7.f && t<173.f) return true;
            return load_x_follow(actor,true);
        }
        if (boost_input.x) {
            load_actor=0;
            next_sword_at_blended(actor,SWORD_VERTICAL,0.f,6);
            return true;
        }
        if (boost_input.shield>18.f && expansion_count(actor)) {
            load_actor=0;
            if (!start_ground_release(actor,RELEASE_SHIELD_CUE)) request_action(actor,1,0);
            return true;
        }
        if (boost_input.slash>18.f || (blade_exit_due(actor,frame,leap ? 175 : 100) && (held&BUTTON_A))) {
            load_actor=0;
            next_sword_at_blended(actor,SWORD_CHARGE_START,0.f,6);
            return true;
        }
    }
    if (blade_exit_due(actor,frame,leap ? 175 : 100)) {
        load_actor=0;
        request_action(actor,1,0);
    }
    return true;
}

static bool start_direct_sword_boost(Word actor,unsigned action)
{
    load_actor=actor;
    load_action=action;
    load_committed=boost_loaded=false;
    boost_input=(__typeof__(boost_input)){.entry_a=true};
    load_buffer=0;
    load_link=(struct InputLink){0};
    load_art_slot=NO_ART_SLOT;
#ifdef CB_BOOST_LEAP
    unsigned slot=CB_BOOST_LEAP;
    if (FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50 && contains_motion_set(actor,&slot,1)) {
        uint16_t heading=action_input_heading(actor);
        if (play_blade_motion_blended(actor,private_motion_slot(actor,slot),0.f,1.f,10)) {
            uint16_t from=FIELD(uint16_t,actor,HEADING);
            boost_turn=(struct BladeEntryTurn){from,(int16_t)(heading-from)};
            boost_jet=false;
            load_phase=BOOST_LEAP;
            boost_loaded=false;
            start_entry_boost(actor);
            return true;
        }
    }
#endif
    if (!stage_load(actor,BOOST_DRAW)) return false;
    start_entry_boost(actor);
    return true;
}

static bool update_load(Word actor)
{
    if (!load_bound(actor)) {
        unsigned action = FIELD(uint16_t, actor, ACTION_NO);
        if ((action != 3 && action != 35 && action != 36) || !FIELD(Word, actor, CB_FORM) ||
            FIELD(uint8_t, actor, PHYSICS_MODE) || !(FIELD(uint8_t, actor, DRAWN) & 1) ||
            !contains_load_motions(actor)) return false;
        if (boost_chord(actor)) return start_direct_sword_boost(actor,action);
        load_action = action;
        load_committed = false;
        boost_input=(__typeof__(boost_input)){.entry_a=true};
        return stage_load(actor, action == 36 ? LOAD_DRY_START : LOAD_NORMAL);
    }

    float frame = FIELD(float, actor, MAIN_FRAME);
    bool x_held = FIELD(uint16_t, actor, HUNTER_HELD) & BUTTON_X;
    if (load_phase==BOOST_DRAW || load_phase==BOOST_FEED || load_phase==BOOST_LEAP)
        return boost_sword_update(actor,frame);
    if (load_phase == LOAD_NORMAL && !load_committed && blade_exit_due(actor, frame, 40)) {
        expansion_charge(actor, load_action == 35);
        load_committed = true;
    }
    if (load_phase == LOAD_DRY_START) {
        if (x_held && !weapon_commands_suppressed(actor) && frame >= 10.f) load_buffer |= 1u << SWORD_X;
        if (frame >= LOAD_DRY_START_END && (load_buffer & (1u << SWORD_X)))
            return load_x_follow(actor, x_held);
    }
    /* Fresh A takes priority over the guard shortcut during sword charge. */
    if (load_phase == PRESSURE_START && frame < 15.f && x_held && expansion_enabled(actor) &&
        !(FIELD(uint16_t,actor,HUNTER_PRESSED)&BUTTON_A) &&
        weapon_pressed(actor) && !weapon_commands_suppressed(actor) && contains_saw_motions(actor)) {
        uint16_t yaw = FIELD(uint16_t,actor,HEADING);
        int turn = limit_blade_turn((int16_t)(action_input_heading(actor)-yaw),5461);
        if (!stage_load(actor,LOAD_SAW_START)) return false;
        load_manual_saw=true;
        face_heading(actor,yaw+turn);
        set_blade_form(actor,0);
        return true;
    }
    if ((load_phase == PRESSURE_START || load_phase == PRESSURE_LOOP) && x_held &&
        FIELD(Word,actor,CB_FORM) && !weapon_commands_suppressed(actor) &&
        ((FIELD(uint16_t, actor, HUNTER_PRESSED) & BUTTON_A) ||
         (load_phase==PRESSURE_START && frame>=15.f && !scroll_selects_saw(actor) && boost_routes_active(actor))) &&
        expansion_start(actor,641)) return true;
    if (load_phase == PRESSURE_START && !x_held) {
        if (frame >= 88.f) start_pressure_slash(actor);
        else return stage_load(actor, LOAD_TO_UP);
        return true;
    }
    if (load_phase == PRESSURE_LOOP && !x_held) {
        /* The failure edge 7077 is tested before success edge 7078 at F49. */
        if (frame < 49.f) start_pressure_slash(actor);
        else return stage_load(actor, LOAD_TO_UP);
        return true;
    }
    if (load_phase == LOAD_SAW_START && !x_held) {
        if (frame < 40.f) {
            set_blade_form(actor, 1);
            return stage_load(actor, LOAD_TO_UP);
        }
        load_actor = 0;
        next_axe_at_blended(actor, AXE_SAW_CUT, 1.f, 6);
        return true;
    }
    if (load_phase == LOAD_SAW_LOOP && (!x_held && frame <= 49.f)) {
        load_actor = 0;
        next_axe_at_blended(actor, AXE_SAW_CUT, 1.f, 10);
        return true;
    }
    if ((load_phase == LOAD_NORMAL || load_phase == LOAD_DRY || load_phase == LOAD_DRY_END) &&
        update_loading_commands(actor, frame)) return true;
    if (!blade_exit_due(actor, frame, load_motions[load_phase].length)) return true;

    switch (load_phase) {
    case LOAD_DRY_START: return stage_load(actor, LOAD_DRY);
    case LOAD_DRY: return stage_load(actor, LOAD_DRY_END);
    case PRESSURE_START: return stage_load(actor, PRESSURE_LOOP);
    case PRESSURE_LOOP: return stage_load(actor, LOAD_TO_UP);
    case LOAD_SAW_START: return stage_load(actor, LOAD_SAW_LOOP);
    default: break;
    }
    load_actor = 0;
    switch (load_phase) {
    case LOAD_TO_UP: next_sword_at(actor, SWORD_UP_FROM_LOAD, 6.f); break;
    case LOAD_TO_AXE: next_transform_axe(actor, AXE_ELEMENT_ONE, 38.f); break;
    case LOAD_TO_SHIELD: next_sword_at(actor, SWORD_SHIELD, 10.f); break;
    case PRESSURE_TO_CHARGE: next_sword_at(actor, SWORD_CHARGE_START, 28.f); break;
    case PRESSURE_TO_ROUND: next_sword_at_blended(actor, SWORD_ROUND, 25.f, 10); break;
    case PRESSURE_TO_LOAD: request_action(actor, 16, sword_load_action(actor)); break;
    case LOAD_SAW_LOOP: next_axe_at_blended(actor, AXE_SAW_CUT, 0.f, 10); break;
    default: request_action(actor, 1, 0); break;
    }
    return true;
}
