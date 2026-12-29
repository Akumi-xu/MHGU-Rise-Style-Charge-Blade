/* ChargeAxe.motfsm2.43 airborne branches and RCOL hit windows. */
enum AirMove { AIR_SWORD, AIR_AXE, AIR_AED, AIR_SAED };
enum AirPhase { AIR_CHANGE, AIR_ATTACK, AIR_LOOP, AIR_LAND, AIR_RECOVER };
enum { AIR_SWORD_CUE = 268, AIR_AXE_FROM_SWORD_CUE = 269, AIR_SHEATHED_AXE_ACTION = 50 };
enum { AIR_HIT_FLAGS = 0x3050, HIT_CANCEL_ON_MOTION_CHANGE = 0x100 };

struct AirMotion {
    unsigned action, change, change_end, attack, attack_end, loop, loop_end;
    unsigned land, land_end, recover, recover_end;
    unsigned hit_start, hit_end, early_start, early_end, power, empty_power, row, mode;
};

static const struct AirMotion air_motions[] = {
    [AIR_SWORD] = {AIR_SWORD_SLASH, 260, 18, 256, 64, 257, 52, 258, 58, 0, 0,
        2, 14, 0, 14, 22, 22, 2, 0},
    [AIR_AXE] = {AXE_SLASH, 259, 10, 261, 50, 262, 52, 263, 54, 0, 0,
        3, 12, 0, 12, 46, 46, 12, 3},
    [AIR_AED] = {AIR_DISCHARGE, 0, 0, 264, 80, 265, 40, 86, 114, 85, 90,
        36, 96, 56, 86, 100, 60, 21, 6},
    [AIR_SAED] = {AIR_SUPER_DISCHARGE, 0, 0, 266, 91, 267, 54, 84, 142, 83, 116,
        56, 122, 108, 118, 150, 100, 24, 6},
};

static bool air_is_transform;
static bool air_silkbind_steering, air_from_back_mount, air_from_dash_morph;
static struct BladeEntryTurn air_entry_turn;
static float air_turn_elapsed;
static Word air_actor, ledge_actor;
static const struct AirMotion *air_motion;
static enum AirPhase air_phase;
static unsigned air_index, air_action, air_slot, air_change_end, air_commands, air_art;
static struct InputLink air_link;
static uint16_t air_hit_id, air_evade_heading, air_discharge_heading;
static bool air_hit_live, air_hit_started, air_early, air_has_phials, air_burst_done, air_shell_pending, air_rumbled;
static enum SwordMove air_slide;

static bool air_follow_bound(Word actor)
{
    return actor && actor == air_actor && is_action(actor, 16, air_action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + air_slot;
}

/* This follows the bound action, independent of armor and phial count.
   Touchdown can start as late as F110. Keep the slam steady through the
   last hit, then restore separation before the shared recovery clip. */
static float saed_body_push_weight(Word actor)
{
    if (actor && actor == air_actor && air_index == AIR_SAED && air_follow_bound(actor)) {
        if (air_phase == AIR_ATTACK || air_phase == AIR_LOOP) return 0.f;
        if (air_phase != AIR_LAND) return 1.f;
    } else if (!actor || actor != release_actor || release_stage != RELEASE_SAED || !release_active(actor)) {
        return full_push_weight(actor);
    }
    float frame = FIELD(float,actor,MAIN_FRAME);
    return frame <= 122.f ? 0.f : (frame - 122.f) / 18.f;
}

/* Never infer protection from a shared motion slot alone. Axe Hopper
   joins the ground stroke at F53 or later, with its own hit end. */
static enum CbDischargePhase discharge_phase(Word actor)
{
    if (!actor || (actor != release_actor && actor != air_actor) ||
        !cb_skill_level(CB_DISCHARGE_GUARD)) return CB_DG_NONE;
    if (release_active(actor)) {
        switch (release_stage) {
        case RELEASE_AXE_CUE: case RELEASE_SWORD_CUE: case RELEASE_ED2_CUE: case RELEASE_WINDUP:
            return CB_DG_START;
        case RELEASE_AED: case RELEASE_SAED: {
            bool super = release_stage == RELEASE_SAED;
            return cb_discharge_strike(FIELD(float, actor, MAIN_FRAME),
                super ? CB_SAED_HIT_END : CB_AED_HIT_END,
                release_hit_live || release_phial_pending || (super && !release_slam_done));
        }
        case RELEASE_AED_END: case RELEASE_SAED_END:
            return CB_DG_END;
        default: return CB_DG_NONE; /* Shield charge / scroll bridge. */
        }
    }
    if ((air_index == AIR_AED || air_index == AIR_SAED) && air_follow_bound(actor)) {
        if (air_phase == AIR_RECOVER) return CB_DG_END;
        if (air_phase == AIR_LAND)
            return cb_discharge_strike(FIELD(float, actor, MAIN_FRAME),
                air_early ? air_motion->early_end : air_motion->hit_end,
                air_hit_live || air_shell_pending || (air_index == AIR_SAED && !air_burst_done));
    }
    return CB_DG_NONE;
}

static bool discharge_guard_window(Word actor)
{
    enum CbDischargePhase phase = discharge_phase(actor);
    return phase == CB_DG_START || phase == CB_DG_END;
}

static bool air_follow_in_flight(Word actor)
{
    return air_follow_bound(actor) && air_phase < AIR_LAND;
}

static bool back_air_mount_active(Word actor)
{
    return air_from_back_mount && air_follow_bound(actor);
}

static bool airdash_morph_mount_active(Word actor)
{
    return air_from_dash_morph && air_phase == AIR_CHANGE && air_follow_bound(actor);
}

static bool back_air_draws_axe(Word actor)
{
    return back_air_mount_active(actor) && air_index == AIR_AXE && air_phase == AIR_CHANGE;
}

static bool air_weapon_joined(Word actor)
{
    return !FIELD(Word, actor, CB_FORM) || (air_index == AIR_SAED && air_phase == AIR_LAND);
}

static unsigned air_length(void)
{
    switch (air_phase) {
    case AIR_CHANGE: return air_change_end;
    case AIR_ATTACK: return air_motion->attack_end;
    case AIR_LOOP: return air_motion->loop_end;
    case AIR_LAND: return air_motion->land_end;
    case AIR_RECOVER: return air_motion->recover_end;
    }
    return 0;
}

static bool stage_air(Word actor, enum AirPhase phase, unsigned slot, float start, unsigned blend)
{
    unsigned bound = private_motion_slot(actor, slot);
    if (!play_blade_motion_blended(actor, bound, start, 1.f, blend)) return false;
    /* T5 (136 -> 122/124) and T12 (121 -> 137/138/139).
       Same-form jumps, sword loop 123 and discharges have no tag. */
    if (air_is_transform && !(air_index == AIR_SWORD && phase == AIR_LOOP))
        cb_transform(actor, phase != AIR_CHANGE);
    air_slot = bound;
    air_phase = phase;
    return true;
}

/* Field jump and drop share ChargeAxe's two draw edges. The actual
 * airborne GU carrier, never a fixed six-frame delay, authorizes them. */
enum { LEDGE_NATIVE_JUMP = 0, LEDGE_NATIVE_DROP = 1, LEDGE_NATIVE_ROLL_JUMP = 14 };
static unsigned cb_jump_node(unsigned carrier)
{
    const struct CbFsmEdge *start = cb_edge(15,CB_FSM_START,-1);
    return carrier == LEDGE_NATIVE_DROP ? 165 : start ? start->to : 0;
}

static unsigned sheathed_jump_attack(unsigned node, float frame, Word pad_pressed)
{
    if (sheathed_axe_pressed(pad_pressed) && cb_due(cb_command(node,22),frame))
        return AIR_SHEATHED_AXE_ACTION;
    if ((pad_pressed & PAD_X) && cb_due(cb_command(node,2),frame)) return AIR_SWORD_SLASH;
    return 0;
}

static bool start_air_follow_from(Word actor, unsigned action, bool from_axe, bool from_back_mount)
{
    unsigned move_action = action == AIR_SHEATHED_AXE_ACTION ? AXE_SLASH : action;
    if (action == AIR_SHEATHED_AXE_ACTION) from_axe = false;
    for (unsigned i = 0; i < sizeof(air_motions) / sizeof(*air_motions); ++i) {
        const struct AirMotion *motion = &air_motions[i];
        if (motion->action != move_action) continue;
        unsigned change = motion->change, change_end = motion->change_end;
        if (!from_axe && i == AIR_SWORD) {
            change = AIR_SWORD_CUE;
            change_end = 10;
        } else if (!from_axe && i == AIR_AXE) {
            change = AIR_AXE_FROM_SWORD_CUE;
            change_end = 12;
        }
        const unsigned slots[] = {change ? change : motion->attack,
            motion->attack, motion->loop, motion->land, motion->recover ? motion->recover : motion->land};
        if (!contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots))) return false;
        float velocity[3];
        for (unsigned axis = 0; axis < 3; ++axis)
            velocity[axis] = FIELD(float, actor, VELOCITY + 4 * axis);
        float gravity = FIELD(float, actor, GRAVITY);
        bool from_hopper = hopper_weapon_bound(actor) && hopper_phase == HOPPER_AIR;
        bool from_airdash = airdash_in_flight(actor);
        bool dash_morph = from_airdash && i == AIR_SWORD;
        bool steer_from_silkbind = from_hopper || from_airdash;
        const struct CbFsmEdge *edge = from_hopper ? cb_hopper_attack(action) : 0;
        if (from_airdash && (i == AIR_SWORD || i == AIR_AXE)) {
            unsigned node = FIELD(uint8_t,actor,LOADED_PHIALS) ? 4648 : 4654;
            edge = cb_command(node,i == AIR_SWORD ? 8 : 2);
        }
        struct BladeEntryTurn aim = cb_route_turn(actor,edge);
        if (from_back_mount || dash_morph) snapshot_air_equipment(actor);
        if (!is_action(actor, 16, action)) request_action(actor, 16, action);
        air_is_transform = (from_axe && i == AIR_SWORD) || (!from_axe && i == AIR_AXE);
        unsigned blend = from_hopper ? 10 :
            from_back_mount || dash_morph || (from_airdash && i == AIR_SAED) ? 8 : 0;
        if (!is_action(actor, 16, action) ||
            !stage_air(actor, change ? AIR_CHANGE : AIR_ATTACK, slots[0], edge ? 1 : 0, blend))
            return false;
        air_actor = actor;
        air_silkbind_steering = steer_from_silkbind;
        air_entry_turn = aim;
        air_turn_elapsed = 0.f;
        if (aim.delta) face_heading(actor,aim.from);
        air_from_back_mount = from_back_mount;
        air_from_dash_morph = dash_morph;
        if (from_back_mount) back_air_axe_join.actor = 0;
        air_index = i;
        air_action = action;
        air_motion = motion;
        air_change_end = change_end;
        air_commands = 0;
        air_link = (struct InputLink){0};
        air_art = NO_ART_SLOT;
        air_hit_live = air_hit_started = air_early = air_burst_done = air_shell_pending = false;
        air_rumbled = false;
        air_has_phials = FIELD(uint8_t, actor, LOADED_PHIALS) != 0;
        if (!(FIELD(uint8_t, actor, DRAWN) & 1)) call(0x2a2560, actor, 1, 0, 0);
        set_blade_form(actor, i == AIR_SWORD);
        FIELD(uint8_t, actor, PHYSICS_MODE) = 2;
        FIELD(uint8_t, actor, JUMP_FLAG) = 1;
        for (unsigned axis = 0; axis < 3; ++axis)
            FIELD(float, actor, VELOCITY + 4 * axis) = velocity[axis];
        FIELD(float, actor, GRAVITY) = gravity;
        forge_log(1, "[rise-cb] aerial action %u started (slot %u, bottle %u)", action, slots[0], air_has_phials);
        return true;
    }
    return false;
}

static bool start_air_follow(Word actor, unsigned action, bool from_axe)
{
    return start_air_follow_from(actor, action, from_axe, false);
}

static void close_air_hit(Word actor)
{
    if (air_hit_live && FIELD(uint16_t, actor, HIT_ID) == air_hit_id)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    air_hit_live = air_shell_pending = false;
}

static void air_hit(Word actor, float frame)
{
    bool own_hit = air_hit_live && FIELD(uint16_t, actor, HIT_ID) == air_hit_id;
    Word target = own_hit ? FIELD(Word, actor, WEAPON_HIT_TARGET) : 0;
    if (target) {
        if (!air_rumbled && (air_index == AIR_SAED || (air_index == AIR_AED && !air_early))) {
            air_rumbled = true;
            play_blade_rumble(actor, rumble_discharge);
        }
        if (air_index == AIR_SWORD && air_shell_pending && resolve_sword_phial(actor))
            air_shell_pending = false;
        if (air_index == AIR_AED && air_shell_pending && paid_attached(actor,air_over,true,false))
            air_shell_pending = false;
    }
    unsigned end = air_early ? air_motion->early_end : air_motion->hit_end;
    if (air_phase == AIR_LAND && frame >= end) {
        close_air_hit(actor);
        return;
    }
    unsigned start = air_phase == AIR_LAND ? air_motion->early_start : air_motion->hit_start;
    if (air_hit_started || frame < start) return;
    struct WeaponHit hit = {start, air_phase == AIR_LAND ? end : 255,
        air_has_phials ? air_motion->power : air_motion->empty_power, air_motion->row};
    air_hit_id = start_weapon_hit(actor, &hit, air_motion->mode, frame);
    /* Classify the blade once, where it opens. A falling attack retains
       its type through the landing join. A new early-land hit is grounded.
       W14 jump sword/axe (11/12), loaded 33/35 and empty 34/37. */
    if (air_phase == AIR_LAND) {
        if (hit.row == 12) cb_ground_axe_kind(actor, 0);
    } else if (FIELD(uint8_t, actor, CB_HIT_KIND) == CB_GROUND_CUT) {
        bool empty = (air_index == AIR_AED || air_index == AIR_SAED) && !air_has_phials;
        FIELD(uint8_t, actor, CB_HIT_KIND) = empty ? CB_JUMP_EMPTY : CB_JUMP_CUT;
    }
    if (air_index == AIR_SAED && air_has_phials) scale_weapon_hit_element(actor, 5, 2);
    /* f_36919c normally closes this work when its starting motion changes.
     * The source tracks one hit across the descent and the landing. */
    FIELD(Word, actor, AIR_HIT_FLAGS) &= ~HIT_CANCEL_ON_MOTION_CHANGE;
    FIELD(float, actor, WEAPON_HIT_DELAY) = 0.f;
    air_hit_live = air_hit_started = true;
    air_shell_pending = air_index == AIR_SWORD && sword_buff_active(actor);
    if (air_index == AIR_AED && air_has_phials && FIELD(uint8_t, actor, LOADED_PHIALS)) {
        air_over=change_phials(actor,-1)!=0;
        air_shell_pending = true;
    }
}

static void stop_air_motion(Word actor)
{
    FIELD(uint8_t, actor, PHYSICS_MODE) = 0;
    FIELD(uint8_t, actor, JUMP_FLAG) = 0;
    for (unsigned i = 0; i < 3; ++i) FIELD(float, actor, VELOCITY + 4 * i) = 0.f;
    FIELD(float, actor, GRAVITY) = 0.f;
}

static void reset_air_inputs(void)
{
    air_commands = 0;
    air_link = (struct InputLink){0};
    air_art = NO_ART_SLOT;
    air_slide = SWORD_CHARGE_START;
}

static bool cb_air_open(unsigned node, enum AirFollow action, bool sword, float frame)
{
    int cmd = cb_land_cmd(action,sword,cb_slide_cmd(air_slide),air_art);
    return cb_open(cb_command(node,cmd),frame);
}

static void read_air_commands(Word actor, float frame, unsigned node, enum AirLanding landing)
{
    bool sword = landing == AIR_SWORD_LAND || landing == LEDGE_SWORD_LAND;
    bool dash = landing == DASH_AXE_LAND;
    unsigned art = air_art;
    buffer_hunter_art(actor,&art);
    if (art != NO_ART_SLOT && cb_open(cb_command(node,cb_land_cmd(AIR_ART,sword,-1,art)),frame))
        air_art = art;
    if (weapon_commands_suppressed(actor)) {
        consume_link(&air_link,&air_commands);
        return;
    }
    unsigned pressed = cb_ground_press(actor);
#ifdef CB_TRACE_FSM
    if (pressed) obs_line(actor,'E',node,pressed,frame);
#endif
    unsigned held = FIELD(uint16_t,actor,HUNTER_HELD);
    if ((pressed & BUTTON_B) && cb_air_open(node,AIR_EVADE,sword,frame)) {
        air_commands |= 1u << AIR_EVADE;
        air_evade_heading = action_input_heading(actor);
    }
    if (landing == AIR_RELEASE_LAND) return;
    unsigned weapon = weapon_button();
    const unsigned combo = BUTTON_X | BUTTON_A;
    bool direction = FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50;
    uint16_t heading = action_input_heading(actor);
    bool forward = !sword && forward_attack_heading(actor,heading);
    unsigned fresh = pressed & (combo | (sword ? weapon : 0));
    unsigned paired = link_keys(actor,&air_link,fresh,sword ? held & weapon : 0);
    unsigned before = air_commands;
    unsigned morph = weapon | BUTTON_X, load = weapon | BUTTON_A;
    bool morph_pair = sword && (fresh & morph) && (paired & morph) == morph;
    bool load_pair = sword && (fresh & load) && (paired & load) == load;
    bool attack_pair = (fresh & combo) && (paired & combo) == combo;
    bool paired_rush = attack_pair && (air_link.provisional & (1u << AIR_RUSH));
    if (sword && (pressed & weapon) && !(held & combo) && cb_air_open(node,AIR_GUARD,true,frame))
        air_commands |= 1u << AIR_GUARD;
    if (morph_pair || load_pair) {
        enum AirFollow move = morph_pair ? AIR_MORPH : AIR_LOAD;
        if (cb_air_open(node,move,true,frame)) {
            consume_link(&air_link,&air_commands);
            air_commands &= ~(1u<<AIR_GUARD);
            air_commands |= 1u << move;
        }
    } else if (attack_pair) {
        if (cb_air_open(node,AIR_COMBO,sword,frame)) {
            consume_link(&air_link,&air_commands);
            air_commands |= 1u << AIR_COMBO;
        }
    } else if (pressed & BUTTON_X) {
        enum AirFollow move = forward && cb_air_open(node,AIR_RUSH,false,frame) ? AIR_RUSH : AIR_X;
        if (cb_air_open(node,move,sword,frame)) air_commands |= 1u << move;
    } else if (pressed & BUTTON_A) {
        bool advancing = (landing == LEDGE_AXE_LAND || (dash && forward_attack_heading(actor,heading))) &&
            direction && book_slide_enabled(actor);
        enum AirFollow move = advancing ? AIR_ADVANCING_ED : AIR_A;
        enum SwordMove slide = landing == AIR_SWORD_LAND && direction && book_slide_enabled(actor) ?
            sword_slide_move(actor) : SWORD_CHARGE_START;
        int cmd = cb_land_cmd(move,sword,cb_slide_cmd(slide),air_art);
        if (cb_open(cb_command(node,cmd),frame)) {
            air_slide = slide;
            air_discharge_heading = heading;
            air_commands |= 1u << move;
        }
    }
    if (!sword && (pressed & weapon) && cb_air_open(node,AIR_MORPH,false,frame))
        air_commands |= 1u << AIR_MORPH;
    /* 4106 tests forward X before X+A. 4102 tests the chord first.
     * A side/back direction never supplies the forward command. */
    if (landing == LEDGE_AXE_LAND && (paired_rush || (forward && (pressed & BUTTON_X))) &&
        cb_air_open(node,AIR_RUSH,false,frame)) air_commands |= 1u << AIR_RUSH;
    if (!morph_pair && !load_pair && !attack_pair &&
        (cb_air_open(node,AIR_COMBO,sword,frame) || (sword &&
        (cb_air_open(node,AIR_MORPH,true,frame) || cb_air_open(node,AIR_LOAD,true,frame)))))
        link_single(&air_link,fresh,(air_commands & ~before) & ~((1u<<AIR_EVADE)|(1u<<AIR_MORPH)));
}

static void finish_air(Word actor)
{
    if (air_actor == actor) close_air_hit(actor);
    air_actor = 0;
    ledge_actor = 0;
    if (airdash_actor == actor) airdash_actor = 0;
}

static bool air_ground_follow(Word actor, float frame, unsigned node, enum AirLanding landing,
    unsigned length)
{
    read_air_commands(actor,frame,node,landing);
    bool sword = landing == AIR_SWORD_LAND || landing == LEDGE_SWORD_LAND;
    /* Keep B through the source pre-input window. At the first legal
     * frame a failed roll expires, even across a terrain settle. Do not
     * consume any simultaneous sword or axe command with it. */
    if ((air_commands & (1u << AIR_EVADE)) && cb_due(cb_command(node,24),frame) &&
        (!can_rise_roll(actor) || !(FIELD(float,actor,ROLL_STAMINA) >= 150.f)))
        air_commands &= ~(1u << AIR_EVADE);
    unsigned commands = air_commands;
    if (air_art != NO_ART_SLOT) commands |= 1u << AIR_ART;
    enum AirFollow chosen;
    const struct CbFsmEdge *edge = cb_land_pick(node,commands,frame,sword,cb_slide_cmd(air_slide),air_art,&chosen);
    if (chosen == AIR_ART) {
        struct HunterArtAction art = {.node=node};
        if (prepare_hunter_art(actor,&air_art,&art)) {
            finish_air(actor);
            perform_hunter_art(actor,&art);
            return true;
        }
        commands &= ~(1u << AIR_ART);
        edge = cb_land_pick(node,commands,frame,sword,cb_slide_cmd(air_slide),air_art,&chosen);
    }
    if (!edge) return false;
    if (!(air_commands & (1u << AIR_COMBO)) &&
        (chosen == AIR_X || chosen == AIR_A || chosen == AIR_RUSH ||
         chosen == AIR_ADVANCING_ED || chosen == AIR_GUARD) &&
        link_waiting(actor,&air_link,1u<<chosen) && !blade_exit_due(actor,frame,length)) return true;
    finish_air(actor);
    switch (chosen) {
    case AIR_EVADE:
        cb_evade(actor,edge,air_evade_heading);
        break;
    case AIR_MORPH:
        cb_combo_morph(actor,sword ? MORPH_TO_AXE : MORPH_TO_SWORD,0,edge);
        break;
    case AIR_LOAD:
        request_action(actor,16,sword_load_action(actor));
        break;
    case AIR_GUARD:
        cb_enter_guard(actor,edge);
        break;
    case AIR_COMBO:
        if (sword) cb_follow_sword(actor,edge,0.f);
        else if (!start_ground_release(actor,RELEASE_AXE_CUE)) request_action(actor,16,GROUND_RELEASE_ACTION);
        break;
    case AIR_RUSH:
        if (landing == AIR_AXE_LAND && air_silkbind_steering)
            next_axe_at_blended(actor,AXE_RUSH,edge->entry,cb_blend(edge));
        else cb_axe_entry(actor,edge,AXE_RUSH,false);
        break;
    case AIR_X: case AIR_A:
        if (sword) cb_follow_sword(actor,edge,0.f);
        else cb_axe_entry(actor,edge,cb_axe_target(edge->to),false);
        break;
    case AIR_ADVANCING_ED:
        if (!expansion_move(actor,0,frame,ex_direction_from(actor,air_discharge_heading)))
            next_axe_turning(actor,AXE_RUSH_CUE,air_discharge_heading);
        break;
    default: break;
    }
    return true;
}

/* Run once after motion advance, AFTER ticking already spawned shells.
 * A pre-advance parent and post-advance child could be logged as F110
 * and F111 while both appeared on the very same rendered frame. */
static void commit_saed_slam(Word actor)
{
    if (FIELD(float, actor, MAIN_FRAME) < 110.f) return;
    if (release_stage == RELEASE_SAED && !release_slam_done && release_active(actor)) {
        release_slam_done = true;
        release_phials(actor, true);
    } else if (air_index == AIR_SAED && air_phase == AIR_LAND && !air_burst_done && air_follow_bound(actor)) {
        air_burst_done = true;
        unsigned phials = expansion_count(actor);
        if (phials) {
            unsigned over=change_phials(actor,-(int)phials);
            start_saed_phials(actor, phials, SAED_AIR, over, air_hit_started ? air_hit_id : 0x10000u);
        }
    }
}

static bool land_air_follow(Word actor, float frame)
{
    air_early = !air_hit_started;
    const struct CbFsmEdge *join;
    if (air_index == AIR_SWORD) join = cb_route(4221,CB_FSM_OTHER,-1,4222);
    else if (air_index == AIR_AXE) join = cb_route(air_phase == AIR_LOOP ? 4228 : 4227,CB_FSM_OTHER,-1,4229);
    else {
        bool loop = air_phase == AIR_LOOP || (air_index == AIR_SAED && !air_has_phials &&
            frame >= air_motion->attack_end);
        join = cb_air_release_land(air_index == AIR_SAED,air_has_phials,loop,air_early,frame);
    }
    if (!join) return false;
    unsigned start = join->entry, blend = air_from_back_mount ? 8 : join->blend;
    /* MOT124 and 139 begin at F1 on ground contact. Discharges use
     * their own entry to preserve the shared falling/landing hit. */
    if (air_silkbind_steering && !start && (air_index == AIR_SWORD || air_index == AIR_AXE)) start = 1;
    /* GU wrist correction after the long fall changes only the body blend.
     * Weapon placement, hit windows and phial consumption use the actual join. */
    if (air_index == AIR_SAED && start >= 108) blend = 6;
    reset_air_inputs();
    if (air_from_back_mount) snapshot_air_equipment(actor);
    stop_air_motion(actor);
    if (!stage_air(actor, AIR_LAND, air_motion->land, start, blend)) return false;
    if (start) air_hit(actor, (float)start);
    return true;
}

static void update_air_follow(Word actor)
{
    float frame = FIELD(float, actor, MAIN_FRAME);
    unsigned length = air_length();
    bool airborne = air_follow_in_flight(actor);
    float carry = air_silkbind_steering ? cb_splice_carry(actor,frame,length) : 0.f;
    if (air_silkbind_steering && airborne && !hopper_grounded(actor)) {
        /* MOT135/136 consume the switch direction at 0.2 rad/frame.
         * Finish the reserved yaw even across the short axe cue, then
         * give steering back for the rest of the jump. */
        if (air_entry_turn.delta && !weapon_commands_suppressed(actor)) {
            air_turn_elapsed += FIELD(float,actor,0x1c) * cb_segment_step(actor);
            cb_air_aim(actor,&air_entry_turn,air_turn_elapsed);
        } else {
            air_entry_turn.delta = 0;
            steer_silkbind_heading(actor,true);
        }
    }
    if (airborne) {
        if (air_phase != AIR_CHANGE) air_hit(actor, frame);
        /* A low ledge can end even the morph before its first attack. */
        if (hopper_grounded(actor)) {
            if (land_air_follow(actor, frame)) return;
        } else if (air_silkbind_steering ?
                   !blade_exit_due(actor,frame,length) : frame < length) {
            return;
        } else if (air_phase == AIR_CHANGE) {
            /* Ease the airborne sword's weapon mount into the hit pose before F2. */
            unsigned blend = air_from_back_mount ? 4 : air_index == AIR_SWORD && air_silkbind_steering ? 2 : 0;
            if (air_from_back_mount) snapshot_air_equipment(actor);
            if (stage_air(actor, AIR_ATTACK, air_motion->attack, carry, blend)) return;
        } else if (stage_air(actor, AIR_LOOP, air_motion->loop, carry, 0)) {
            return;
        }
    } else if (air_phase == AIR_LAND) {
        air_hit(actor, frame);
        if (!air_motion->recover && air_ground_follow(actor,frame,air_index == AIR_SWORD ? 4222 : 4229,
            air_index == AIR_SWORD ? AIR_SWORD_LAND : AIR_AXE_LAND,length)) return;
        if ((air_silkbind_steering || air_index == AIR_SAED) ?
            !blade_exit_due(actor,frame,length) : frame < length) return;
        if (air_index == AIR_AXE) {
            /* FSM 4229 -> 4371 joins MOT 119 after its F66–84 hit window. */
            finish_air(actor);
            const struct CbFsmEdge *exit = cb_end(4229);
            next_axe_at_blended(actor,AXE_SMASH,exit->entry + carry,exit->blend);
            return;
        }
        unsigned blend = air_index == AIR_AED && air_has_phials && !air_early ? 10 : 0;
        if (air_motion->recover && stage_air(actor, AIR_RECOVER, air_motion->recover, carry, blend)) {
            release_from_full = false;
            release_follow = 0;
            release_art = NO_ART_SLOT;
            release_evade = false;
            set_blade_form(actor, 1);
            return;
        }
    } else if (expansion_release_input(actor, air_index == AIR_SAED, frame) ||
        air_ground_follow(actor,frame,air_index == AIR_SAED ? 4355 : 4345,AIR_RELEASE_LAND,length) ||
        frame < length) return;
    unsigned node = air_phase == AIR_RECOVER ? (air_index == AIR_SAED ? 4355 : 4345) :
                    air_phase == AIR_LAND && air_index == AIR_SWORD ? 4222 : 0;
    bool clean_end = node && !air_commands;
    finish_air(actor);
    if (clean_end && cb_finish_ready(actor,cb_end(node))) return;
    if (cb_can_walk(actor)) cb_request_walk(actor,cb_walk(241));
    else request_action(actor, 1, 0);
}
