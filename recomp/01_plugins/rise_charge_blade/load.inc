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

/* One slot represents three distinct reload phases. Keep the input node
 * independent of the gauge, which is already cleared at the commit tick. */
static uint16_t cb_load_origin(enum LoadPhase phase, unsigned action)
{
    switch (phase) {
    case LOAD_NORMAL: return action == 3 ? 4139 : 4145;
    case LOAD_DRY_START: return 4151;
    case LOAD_DRY: return 4152;
    case LOAD_DRY_END: return 4153;
    case PRESSURE_START: return 4194;
    case PRESSURE_LOOP: return 4195;
    case LOAD_SAW_START: return 4301;
    case LOAD_SAW_LOOP: return 4302;
    case LOAD_TO_UP: return 4189;
    case LOAD_TO_AXE: return action == 3 ? 4142 : action == 36 ? 4156 : 4148;
    case LOAD_TO_SHIELD: return action == 3 ? 4143 : action == 36 ? 4157 : 4149;
    case PRESSURE_TO_CHARGE: return 4198;
    case PRESSURE_TO_ROUND: return 4199;
    case PRESSURE_TO_LOAD: return 4202;
    default: return 0; /* Radiant's boost phases own their separate timeline. */
    }
}

static const struct CbFsmEdge *cb_pressure_exit(unsigned node, float frame, bool held)
{
    if (!held) {
        const struct CbFsmEdge *e = cb_command_at(node,18,frame);
        if (e) return e;
    }
    if (node == 4195 && frame >= load_motions[PRESSURE_LOOP].length)
        return cb_route(node,CB_FSM_OTHER,-1,4197);
    if (node == 4302 && frame >= load_motions[LOAD_SAW_LOOP].length)
        return cb_route(node,CB_FSM_OTHER,-1,4304);
    return 0;
}

static Word load_actor;
static enum LoadPhase load_phase;
static unsigned load_action, load_buffer, load_art_slot;
static struct InputLink load_link;
static uint16_t load_heading;
static struct BladeEntryTurn load_entry_turn;
static float load_turn_first;
static bool load_committed;
static bool load_manual_saw, boost_loaded;

static unsigned sword_load_action(Word actor)
{
#ifdef CB_RELINK_PILOT
    unsigned selected=cb_native(CB_TIER,actor,0,0);
    if (selected!=CB_UNHANDLED) return selected;
#endif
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
    if (morph_loaded && morph_load_guard &&
        (morph_slot==MORPH_SWORD_MAIN_SLOT || morph_slot==MORPH_BOOST_AXE) &&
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
    struct BladeEntryTurn turn = {0};
    if (load_actor == actor) {
        unsigned from = cb_load_origin(load_phase,load_action);
        bool from_x = load_phase == LOAD_NORMAL &&
            (phase == LOAD_TO_UP || phase == PRESSURE_START || phase == LOAD_SAW_START);
        const struct CbFsmEdge *e = from_x ? cb_command(from,2) :
            phase == LOAD_TO_AXE ? cb_command(from,1) :
            phase == LOAD_TO_SHIELD ? cb_command(from,4) : cb_end(from);
        /* X enters a page selector. Its turn precedes either charge,
         * including a tap released before the refill finishes. Empty
         * reload uses command 15 and has no such correction. */
        if (from_x || phase == LOAD_TO_AXE || phase == LOAD_TO_SHIELD)
            turn = cb_route_turn(actor,e);
        if (e && e->to == cb_load_origin(phase,load_action)) {
            blend = e->blend;
            if (e->entry) start = e->entry;
        }
    }
    if (!play_blade_motion_blended(actor, load_motions[phase].slot, start, 1.f, blend)) {
        load_actor = 0;
        return false;
    }
    if (phase == LOAD_TO_AXE || phase == LOAD_SAW_START || phase == LOAD_SAW_LOOP)
        cb_transform(actor, false);
    load_entry_turn = turn;
    load_turn_first = start;
    if (turn.delta) face_heading(actor,turn.from);
    load_actor = actor;
    load_phase = phase;
    load_buffer = 0;
    load_link = (struct InputLink){0};
    load_art_slot = NO_ART_SLOT;
    return true;
}

static void start_pressure_slash(Word actor,float carry)
{
    /* Nodes 4194/4195 -> 4196 use the lever on release and a 40 degree limit. */
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    bool counter = current_blade_slot(actor) == SWORD_PREP_SLOT;
    const struct CbFsmEdge *release = cb_route(load_phase == PRESSURE_LOOP ? 4195 : 4194,CB_FSM_CMD,18,4196);
    const struct CbFsmEdge *edge = counter ? cb_end(4318) : release;
    /* CPP has already spent the turn on MOT337. A normal release uses
     * type 4: the 40 degree correction is visible on MOT118 F1. */
    int turn = counter || !release || release->turn != 4 ? 0 :
        limit_blade_turn((int16_t)(action_input_heading(actor)-heading),release->limit);
    load_actor = 0;
    float entry = edge && edge->entry ? edge->entry : 1.f;
    next_sword_at_blended(actor,SWORD_PRESSURE,entry + carry,edge ? edge->blend : 10);
    if (sword_actor == actor && sword_move == SWORD_PRESSURE) {
        if (edge) cb_sword_node = edge->to;
        face_heading(actor,heading + turn);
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
    unsigned node = cb_load_origin(load_phase,load_action);
    const struct CbFsmEdge *evade = cb_command(node,24), *guard = cb_command(node,31);
    const struct CbFsmEdge *combo = cb_command(node,4);
    if (!cb_ground_sample_valid(actor)) {
        load_buffer = 0;
        load_art_slot = NO_ART_SLOT;
        load_link = (struct InputLink){0};
        return false;
    }
    unsigned press = cb_ground_press(actor);
    unsigned held = cb_sample.held;
    unsigned chord = BUTTON_X | BUTTON_A;
    if (cb_open(cb_command(node,196),frame))
        buffer_hunter_art(actor, &load_art_slot);
    if (!weapon_commands_suppressed(actor)) {
        if ((press & BUTTON_B) && cb_open(evade,frame)) {
            load_buffer |= 1u << SWORD_EVADE;
            load_heading = action_input_heading(actor);
        }
        if (sheathe_requested(actor) && cb_open(evade,frame))
            load_buffer |= 1u << SWORD_SHEATHE;
        if (!failed && (held & weapon_button()) && !(held & chord) &&
            cb_open(guard,frame))
            load_buffer |= 1u << SWORD_GUARD;
        bool combo_open = cb_open(combo,frame);
        bool x_open = cb_open(cb_command(node,failed ? 15 : 2),frame);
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
        } else if ((press & BUTTON_A) && !(held & weapon_button()) && cb_open(cb_command(node,1),frame)) {
            load_buffer |= 1u << SWORD_A;
        }
        if (!failed && x_open && !paired)
            link_single(&load_link, fresh, load_buffer & ~before);
    } else {
        consume_link(&load_link, &load_buffer);
    }
    if (!cb_queued_due(evade,frame)) return false;
    if ((load_buffer & (1u << SWORD_EVADE)) && FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
        load_actor = 0;
        cb_evade(actor,evade,load_heading);
    } else if (failed && (load_buffer & (1u << SWORD_X))) {
        return load_x_follow(actor, held & BUTTON_X);
    } else {
        struct HunterArtAction art = {.node=node};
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
                   cb_due(combo,frame + FIELD(float, actor, 0x1c))) {
            return true;
        } else if (load_buffer & (1u << SWORD_X)) {
            return load_x_follow(actor, held & BUTTON_X);
        } else if (load_buffer & (1u << SWORD_A)) {
            if (!stage_load(actor, LOAD_TO_AXE)) return false;
            set_blade_form(actor, 0);
        } else if ((load_buffer & (1u << SWORD_GUARD)) && cb_due(guard,frame)) {
            load_actor = 0;
            cb_enter_guard(actor,guard);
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
   plays EX60 from F0. The stationary feed joins at F20 on its own clip. */
static struct {
    unsigned entry;
    bool released, kept, x, combo, morph, guard, evade;
    float shield, slash, x_time;
} boost_input;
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

static bool boost_sword_update(Word actor,float frame)
{
    const unsigned xa=BUTTON_X|BUTTON_A;
    unsigned held=FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned press=FIELD(uint16_t,actor,HUNTER_PRESSED);
    boost_input.entry&=held;
    if (weapon_commands_suppressed(actor)) {
        boost_input=(__typeof__(boost_input)){0};
        load_link=(struct InputLink){0};
        held=press=0;
    }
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
    /* EX60 opens the evade buffer at F114. Keep the faster GU roll,
       but apply the single F115 load before handing the actor to it. */
    if (t>=114.f && (press&BUTTON_B) && FIELD(float,actor,ROLL_STAMINA)>=150.f && can_rise_roll(actor)) {
        boost_input.evade=true;
        load_heading=action_input_heading(actor);
    }
    if (boost_input.evade && t>=115.f && FIELD(float,actor,ROLL_STAMINA)>=150.f && can_rise_roll(actor)) {
        load_actor=0;
        request_rise_roll(actor,load_heading);
        return true;
    }
    /* Keeping both entry buttons is deliberate. Keeping only A and
       later pressing X is the existing charge shortcut, not a new pair. */
    if (boost_input.entry==BUTTON_A && (held&BUTTON_X)) held&=~BUTTON_A;
    unsigned weapon=weapon_button();
    if (t>=109.f) {
        unsigned fresh=press&(xa|weapon);
        unsigned pair=link_keys(actor,&load_link,fresh,held&weapon);
        if (t>=110.f && (fresh&xa) && ((pair&xa)==xa || (held&xa)==xa)) {
            boost_input.combo=true;
            load_link=(struct InputLink){0};
        } else if (!(held&BUTTON_A) && ((pair&(weapon|BUTTON_X))==(weapon|BUTTON_X) ||
                   ((fresh&weapon) && (held&BUTTON_X)))) {
            boost_input.morph=true;
            load_link=(struct InputLink){0};
        } else link_single(&load_link,fresh,0);
        if (t>=114.f && (held&weapon) && !(held&xa)) boost_input.guard=true;
    }
    if (t>=130.f && (boost_input.combo || (held&xa)==xa)) return stage_load(actor,LOAD_TO_SHIELD);
    if (boost_input.morph) {
        if (t>=142.f) {
            load_actor=0;
            request_action(actor,16,MORPH_TO_AXE);
        }
        return true;
    }
    if (t>=110.f && (held&xa)==BUTTON_X) {
        boost_input.x=true;
        boost_input.x_time+=cb_passive_step(actor);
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
        if (held&BUTTON_X) {
            /* A short X or the first half of X+A must not enter charge. */
            if (boost_input.x_time<7.f && t<173.f) return true;
            return load_x_follow(actor,true);
        }
        if (boost_input.x) {
            if (t<173.f && waiting_for_chord(actor,&load_link.chord)) return true;
            load_actor=0;
            next_sword_at_blended(actor,SWORD_VERTICAL,0.f,6);
            return true;
        }
        if (boost_input.shield>18.f && expansion_count(actor)) {
            load_actor=0;
            if (!start_ground_release(actor,RELEASE_SHIELD_CUE)) request_action(actor,1,0);
            return true;
        }
        if (t>=149.f && boost_input.guard && !(held&xa)) {
            load_actor=0;
            request_action(actor,32,0);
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
    boost_input=(__typeof__(boost_input)){.entry=BUTTON_X|BUTTON_A};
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

static bool bind_normal_load(Word actor)
{
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    if ((action != 3 && action != 35 && action != 36) || !FIELD(Word, actor, CB_FORM) ||
        FIELD(uint8_t, actor, PHYSICS_MODE) || !(FIELD(uint8_t, actor, DRAWN) & 1) ||
        !contains_load_motions(actor)) return false;
    load_action = action;
    load_committed = false;
    boost_input=(__typeof__(boost_input)){0};
    return stage_load(actor, action == 36 ? LOAD_DRY_START : LOAD_NORMAL);
}

/* Only the turn after a forward roll and the sword scroll change give
 * command 5 a turn. Resolve the magazine once, then aim its first pose. */
static void cb_combo_load(Word actor,const struct CbFsmEdge *edge)
{
    unsigned action = sword_load_action(actor);
    struct BladeEntryTurn turn = cb_route_turn(actor,edge);
    request_action(actor,16,action);
    if (!turn.delta || !is_action(actor,16,action) || !bind_normal_load(actor)) return;
    load_entry_turn = turn;
    face_heading(actor,turn.from);
}

static bool update_load(Word actor)
{
    if (!load_bound(actor)) return bind_normal_load(actor);

    float frame = FIELD(float, actor, MAIN_FRAME);
    cb_step_route_turn(actor,&load_entry_turn,cb_next_pose(actor,frame) - load_turn_first);
    bool x_held = FIELD(uint16_t, actor, HUNTER_HELD) & BUTTON_X;
    if (load_phase==BOOST_DRAW || load_phase==BOOST_FEED || load_phase==BOOST_LEAP)
        return boost_sword_update(actor,frame);
    if (load_phase == LOAD_NORMAL && !load_committed && blade_exit_due(actor, frame, 40)) {
        expansion_charge(actor, load_action == 35);
        load_committed = true;
    }
    unsigned node = cb_load_origin(load_phase,load_action);
    const struct CbFsmEdge *end = cb_end(node);
    if (load_phase == LOAD_DRY_START) {
        const struct CbFsmEdge *x = cb_command(node,15);
        if (x_held && !weapon_commands_suppressed(actor) && cb_open(x,frame)) load_buffer |= 1u << SWORD_X;
        /* The F30 cut is executed on GU's preceding update. Resolve a
         * reserved X there, before the empty reload steals its carrier. */
        if (x && blade_exit_due(actor,frame,x->begin) && (load_buffer & (1u << SWORD_X)))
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
    if (load_phase == PRESSURE_START || load_phase == PRESSURE_LOOP ||
        load_phase == LOAD_SAW_START || load_phase == LOAD_SAW_LOOP) {
        const struct CbFsmEdge *e = cb_pressure_exit(node,frame,x_held);
        if (e && e->to == 4196) {
            start_pressure_slash(actor,0.f);
            return true;
        }
        if (e && (e->to == 4190 || e->to == 4197)) {
            if (load_phase == LOAD_SAW_START) set_blade_form(actor,1);
            return stage_load(actor,LOAD_TO_UP);
        }
        if (e && (e->to == 4303 || e->to == 4304)) {
            const struct CbFsmEdge *cut = e->to == 4304 ? cb_edge(4304,CB_FSM_AUTO,-1) : e;
            struct BladeEntryTurn turn = cb_route_turn(actor,cut);
            float start = e->to == 4303 ? 1.f : 0.f;
            load_actor = 0;
            next_axe_at_blended(actor,AXE_SAW_CUT,start,cut ? cut->blend : e->blend);
            if (turn.delta && axe_active(actor) && axe_move == AXE_SAW_CUT) {
                axe_turn = turn;
                cb_axe_route_turn = true;
                cb_axe_turn_first = start;
                face_heading(actor,turn.from);
            }
            return true;
        }
    }
    if ((load_phase == LOAD_NORMAL || load_phase == LOAD_DRY || load_phase == LOAD_DRY_END) &&
        update_loading_commands(actor, frame)) return true;
    unsigned cut = end && end->cut ? end->cut : load_motions[load_phase].length;
    if (!blade_exit_due(actor,frame,cut)) return true;

    switch (load_phase) {
    case LOAD_DRY_START: return stage_load(actor, LOAD_DRY);
    case LOAD_DRY: return stage_load(actor, LOAD_DRY_END);
    case PRESSURE_START: return stage_load(actor, PRESSURE_LOOP);
    case PRESSURE_LOOP: return stage_load(actor, LOAD_TO_UP);
    case LOAD_SAW_START: return stage_load(actor, LOAD_SAW_LOOP);
    default: break;
    }
    load_actor = 0;
    if (!end && load_phase != LOAD_SAW_LOOP) {
        request_action(actor,1,0);
        return true;
    }
    float entry = end ? end->entry + cb_splice_carry(actor,frame,cut) : 0.f;
    switch (load_phase) {
    case LOAD_TO_UP: next_sword_at(actor,SWORD_UP_FROM_LOAD,entry); break;
    case LOAD_TO_AXE: next_transform_axe(actor,AXE_ELEMENT_ONE,entry); break;
    case LOAD_TO_SHIELD: next_sword_at(actor,SWORD_SHIELD,entry); break;
    case PRESSURE_TO_CHARGE: next_sword_at(actor,SWORD_CHARGE_START,entry); break;
    case PRESSURE_TO_ROUND: next_sword_at_blended(actor,SWORD_ROUND,entry,end->blend); break;
    case PRESSURE_TO_LOAD: request_action(actor, 16, sword_load_action(actor)); break;
    case LOAD_SAW_LOOP: next_axe_at_blended(actor, AXE_SAW_CUT, 0.f, 10); break;
    default:
        if (load_buffer || !cb_finish_ready(actor,end)) request_action(actor,1,0);
        break;
    }
    return true;
}
