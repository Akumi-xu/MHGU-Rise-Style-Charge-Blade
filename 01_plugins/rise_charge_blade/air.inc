/* ChargeAxe.motfsm2.43 airborne branches and RCOL hit windows. */
enum AirMove { AIR_SWORD, AIR_AXE, AIR_AED, AIR_SAED };
enum AirPhase { AIR_CHANGE, AIR_ATTACK, AIR_LOOP, AIR_LAND, AIR_RECOVER };
enum AirLanding { AIR_SWORD_LAND, AIR_AXE_LAND, AIR_RELEASE_LAND, LEDGE_SWORD_LAND, LEDGE_AXE_LAND };
enum AirFollow { AIR_EVADE, AIR_MORPH, AIR_LOAD, AIR_COMBO, AIR_X, AIR_A, AIR_RUSH, AIR_GUARD, AIR_ADVANCING_ED };
enum LedgeFollowOrder { NO_LEDGE_ORDER, LEDGE_SMALL_STILL, LEDGE_STILL, LEDGE_MOVING, LEDGE_BIG_MOVING, LEDGE_AXE_BIG_MOVING_DROP, LEDGE_SWORD_JUMP_STOP, LEDGE_SWORD_SMALL_JUMP };
enum { SWORD_JUMP_STOP_LOAD = 10, SWORD_JUMP_STOP_RUSH = 30, SWORD_JUMP_STOP_RUSH_PRE = 20 };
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
static Word air_actor, ledge_actor;
static const struct AirMotion *air_motion;
static enum AirPhase air_phase;
static unsigned air_index, air_action, air_slot, air_change_end, air_commands, air_art;
static struct CommandChord air_chord;
static uint16_t air_hit_id, air_evade_heading, air_attack_heading, air_discharge_heading;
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
        case RELEASE_QUICK: case RELEASE_AXE_CUE: case RELEASE_SWORD_CUE: case RELEASE_ED2_CUE: case RELEASE_WINDUP:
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

static bool stage_air(Word actor, enum AirPhase phase, unsigned slot, unsigned start, unsigned blend)
{
    unsigned bound = private_motion_slot(actor, slot);
    if (!play_blade_motion_blended(actor, bound, (float)start, 1.f, blend)) return false;
    /* T5 (136 -> 122/124) and T12 (121 -> 137/138/139).
       Same-form jumps, sword loop 123 and discharges have no tag. */
    if (air_is_transform && !(air_index == AIR_SWORD && phase == AIR_LOOP))
        cb_transform(actor, phase != AIR_CHANGE);
    air_slot = bound;
    air_phase = phase;
    return true;
}

/* Sheathed CmdType 22 precedes CmdType 2 on both ledges and wall kicks.
 * GU maps the sprint shoulder to its weapon key while sheathed. */
static unsigned sheathed_jump_attack(unsigned pad_pressed)
{
    if (sheathed_axe_pressed(pad_pressed)) return AIR_SHEATHED_AXE_ACTION;
    if (pad_pressed & PAD_X) return AIR_SWORD_SLASH;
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
        if (from_back_mount || dash_morph) snapshot_air_equipment(actor);
        if (!is_action(actor, 16, action)) request_action(actor, 16, action);
        air_is_transform = (from_axe && i == AIR_SWORD) || (!from_axe && i == AIR_AXE);
        unsigned blend = from_hopper ? 10 :
            from_back_mount || dash_morph || (from_airdash && i == AIR_SAED) ? 8 : 0;
        if (!is_action(actor, 16, action) ||
            !stage_air(actor, change ? AIR_CHANGE : AIR_ATTACK, slots[0], 0, blend))
            return false;
        air_actor = actor;
        air_silkbind_steering = steer_from_silkbind;
        air_from_back_mount = from_back_mount;
        air_from_dash_morph = dash_morph;
        if (from_back_mount) back_air_axe_join.actor = 0;
        air_index = i;
        air_action = action;
        air_motion = motion;
        air_change_end = change_end;
        air_commands = 0;
        air_chord = (struct CommandChord){0};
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

static void read_air_commands(Word actor, float frame, unsigned start, unsigned pre,
    enum AirLanding landing, enum LedgeFollowOrder order)
{
    if (frame < start - pre) return;
    buffer_hunter_art(actor, &air_art);
    if (weapon_commands_suppressed(actor)) {
        air_chord = (struct CommandChord){0};
        return;
    }
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    if (pressed & BUTTON_B) {
        air_commands |= 1u << AIR_EVADE;
        air_evade_heading = action_input_heading(actor);
    }
    if (landing == AIR_RELEASE_LAND) return;
    bool sword = landing == AIR_SWORD_LAND || landing == LEDGE_SWORD_LAND;
    bool ordinary = landing >= LEDGE_SWORD_LAND;
    unsigned weapon = weapon_button();
    const unsigned combo = BUTTON_X | BUTTON_A;
    bool direction = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    unsigned fresh = pressed & held & (combo | (sword ? weapon : 0));
    unsigned recent = recent_chord_press(actor, &air_chord, held);
    unsigned paired = held & (fresh | recent | (sword ? weapon : 0));
    unsigned morph = weapon | BUTTON_X;
    unsigned load = weapon | BUTTON_A;
    bool morph_pair = sword && (fresh & morph) && (paired & morph) == morph;
    bool load_pair = sword && (fresh & load) && (paired & load) == load;
    bool attack_pair = (fresh & combo) && (paired & combo) == combo;
    if (sword && (ordinary || frame >= 27.f) && (pressed & weapon) && !(held & combo))
        air_commands |= 1u << AIR_GUARD;
    if (morph_pair || load_pair) {
        air_commands |= 1u << (morph_pair ? AIR_MORPH : AIR_LOAD);
        if ((fresh | recent) & weapon) air_commands &= ~(1u << AIR_GUARD);
        if (load_pair && !morph_pair && order == LEDGE_SWORD_JUMP_STOP)
            air_commands &= ~(1u << AIR_A);
    } else if (!sword && (pressed & weapon)) {
        air_commands |= 1u << AIR_MORPH;
    } else if (attack_pair) {
        if (order != LEDGE_SWORD_JUMP_STOP) {
            air_commands |= 1u << AIR_COMBO;
        } else if (frame >= SWORD_JUMP_STOP_RUSH - SWORD_JUMP_STOP_RUSH_PRE) {
            /* A confirmed buffered chord owns its two button presses. */
            air_commands &= ~((1u << AIR_X) | (1u << AIR_A));
            air_commands |= 1u << AIR_COMBO;
        }
    } else if ((pressed & BUTTON_X) && (landing != AIR_SWORD_LAND || frame >= 22.f)) {
        air_attack_heading = input_heading(actor);
        bool rush = landing == AIR_AXE_LAND ? forward_attack_heading(actor, air_attack_heading) : direction;
        air_commands |= 1u << (!sword && rush ? AIR_RUSH : AIR_X);
    } else if (pressed & BUTTON_A) {
        if (landing == LEDGE_AXE_LAND && direction && book_slide_enabled(actor)) {
            air_discharge_heading = input_heading(actor);
            air_commands |= 1u << AIR_ADVANCING_ED;
        } else {
            air_commands |= 1u << AIR_A;
        }
        air_slide = landing == AIR_SWORD_LAND && direction && book_slide_enabled(actor) ?
            sword_slide_move(actor) : SWORD_CHARGE_START;
    }
    if (morph_pair || load_pair || attack_pair)
        air_chord = (struct CommandChord){0};
    else
        remember_chord_press(&air_chord, fresh);
    /* The ledge graph can test the directional X branch before the
       X+A branch. Keep both candidates until that node resolves them. */
    if (landing == LEDGE_AXE_LAND && direction && (pressed & BUTTON_X)) {
        air_commands |= 1u << AIR_RUSH;
        air_attack_heading = input_heading(actor);
    }
}

static void finish_air(Word actor)
{
    close_air_hit(actor);
    air_actor = 0;
    ledge_actor = 0;
}

static unsigned ledge_follow_command(Word actor, bool sword, enum LedgeFollowOrder order, float frame)
{
    static const enum AirFollow sword_orders[][7] = {
        [LEDGE_SMALL_STILL] = {AIR_MORPH, AIR_LOAD, AIR_COMBO, AIR_A, AIR_X, AIR_EVADE, AIR_GUARD},
        [LEDGE_SWORD_SMALL_JUMP] = {AIR_MORPH, AIR_LOAD, AIR_COMBO, AIR_X, AIR_A, AIR_EVADE, AIR_GUARD},
        [LEDGE_STILL] = {AIR_MORPH, AIR_LOAD, AIR_COMBO, AIR_A, AIR_X, AIR_GUARD, AIR_EVADE},
        [LEDGE_MOVING] = {AIR_MORPH, AIR_LOAD, AIR_COMBO, AIR_X, AIR_A, AIR_GUARD, AIR_EVADE},
        [LEDGE_BIG_MOVING] = {AIR_MORPH, AIR_LOAD, AIR_COMBO, AIR_X, AIR_A, AIR_GUARD, AIR_EVADE},
    };
    static const enum AirFollow axe_orders[][7] = {
        [LEDGE_SMALL_STILL] = {AIR_MORPH, AIR_COMBO, AIR_ADVANCING_ED, AIR_RUSH, AIR_A, AIR_X, AIR_EVADE},
        [LEDGE_STILL] = {AIR_MORPH, AIR_COMBO, AIR_RUSH, AIR_ADVANCING_ED, AIR_A, AIR_X, AIR_EVADE},
        [LEDGE_MOVING] = {AIR_MORPH, AIR_COMBO, AIR_ADVANCING_ED, AIR_RUSH, AIR_A, AIR_X, AIR_EVADE},
        [LEDGE_BIG_MOVING] = {AIR_MORPH, AIR_COMBO, AIR_RUSH, AIR_ADVANCING_ED, AIR_A, AIR_X, AIR_EVADE},
        [LEDGE_AXE_BIG_MOVING_DROP] = {AIR_MORPH, AIR_RUSH, AIR_COMBO, AIR_ADVANCING_ED, AIR_A, AIR_X, AIR_EVADE},
    };
    unsigned ready = air_commands;
    if (order == LEDGE_SWORD_JUMP_STOP) {
        if (frame < SWORD_JUMP_STOP_LOAD) ready &= ~(1u << AIR_LOAD);
        if (frame < SWORD_JUMP_STOP_RUSH) ready &= ~(1u << AIR_COMBO);
        order = LEDGE_MOVING; /* Sword stop, like moving land, evaluates X before A. */
    }
    const enum AirFollow *priority = sword ? sword_orders[order] : axe_orders[order];
    for (unsigned i = 0; i < 7; ++i) {
        unsigned mask = 1u << priority[i];
        if ((ready & mask) && (priority[i] != AIR_EVADE || FIELD(float, actor, ROLL_STAMINA) >= 150.f))
            return mask;
    }
    return 0;
}

static bool air_ground_follow(Word actor, float frame, unsigned start, unsigned pre,
    enum AirLanding landing, enum LedgeFollowOrder order, unsigned length)
{
    read_air_commands(actor, frame, start, pre, landing, order);
    bool sword = landing == AIR_SWORD_LAND || landing == LEDGE_SWORD_LAND;
    if (landing == AIR_SWORD_LAND && !weapon_commands_suppressed(actor) &&
        (FIELD(uint16_t, actor, HUNTER_PRESSED) & BUTTON_B) && frame >= 8.f) {
        air_commands |= 1u << AIR_EVADE;
        air_evade_heading = action_input_heading(actor);
    }
    if (!order && (air_commands & (1u << AIR_EVADE)) && frame >= (landing == AIR_SWORD_LAND ? 16.f : start) &&
        FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
        finish_air(actor);
        request_rise_roll(actor, air_evade_heading);
        return true;
    }
    if (frame < start) return false;
    unsigned commands = order ? ledge_follow_command(actor, sword, order, frame) : air_commands;
    struct HunterArtAction art = {0};
    if (prepare_hunter_art(actor, &air_art, &art)) {
        finish_air(actor);
        perform_hunter_art(actor, &art);
    } else if (commands & (1u << AIR_EVADE) && order) {
        finish_air(actor);
        request_rise_roll(actor, air_evade_heading);
    } else if (commands & (1u << AIR_MORPH)) {
        finish_air(actor);
        request_action(actor, 16, sword ? MORPH_TO_AXE : MORPH_TO_SWORD);
    } else if (commands & (1u << AIR_LOAD)) {
        finish_air(actor);
        request_action(actor, 16, sword_load_action(actor));
    } else if (!(air_commands & (1u << AIR_COMBO)) &&
               (commands & ((1u << AIR_X) | (1u << AIR_A) | (1u << AIR_RUSH) |
                            (1u << AIR_ADVANCING_ED) | (1u << AIR_GUARD))) &&
               waiting_for_chord(actor, &air_chord) && frame + FIELD(float, actor, 0x1c) < length) {
        return true;
    } else if ((commands & (1u << AIR_GUARD)) && (landing != AIR_SWORD_LAND || frame >= 45.f)) {
        finish_air(actor);
        request_action(actor, 32, 0);
    } else if (commands & (1u << AIR_COMBO)) {
        finish_air(actor);
        if (sword) next_sword_at_blended(actor, landing == LEDGE_SWORD_LAND ? SWORD_RUSH : SWORD_SHIELD, 0.f, 8);
        else if (!start_ground_release(actor, RELEASE_AXE_CUE)) request_action(actor, 16, GROUND_RELEASE_ACTION);
    } else if (commands & (1u << AIR_RUSH)) {
        finish_air(actor);
        if (order || !air_silkbind_steering)
            next_axe_turning(actor, AXE_RUSH, air_attack_heading);
        else
            next_axe_at_blended(actor, AXE_RUSH, 0.f, 8);
    } else if (commands & (1u << AIR_X)) {
        finish_air(actor);
        if (sword) next_sword_at_blended(actor, landing == LEDGE_SWORD_LAND ? SWORD_VERTICAL : SWORD_ROUND, 0.f, 8);
        else next_axe_at_blended(actor, AXE_UP, 0.f, 8);
    } else if (commands & (1u << AIR_A)) {
        finish_air(actor);
        if (sword) next_sword_at_blended(actor, air_slide, 0.f, 8);
        else next_axe_at_blended(actor, landing == LEDGE_AXE_LAND ? AXE_ELEMENT_ONE : AXE_ELEMENT_TWO, 0.f, 8);
    } else if (commands & (1u << AIR_ADVANCING_ED)) {
        finish_air(actor);
        if (!expansion_move(actor,0,frame,ex_direction_from(actor,air_discharge_heading)))
            next_axe_turning(actor, AXE_RUSH_CUE, air_discharge_heading);
    } else return false;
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
            start_saed_phials(actor,phials,SAED_AIR,over);
        }
    }
}

static bool land_air_follow(Word actor, float frame)
{
    /* Sword 4221 -> 4222 uses four frames. Axe 4227/4228 -> 4229 uses six. */
    unsigned start = 0, blend = air_from_back_mount ? 8 : air_index == AIR_AXE ? 6 : 4;
    if (air_index == AIR_AED) {
        /* MOT166 tests F28. Its descent loop always joins MOT131 at F64. */
        start = air_phase == AIR_LOOP || frame >= 28.f ? 64 : 53;
    } else if (air_index == AIR_SAED) {
        /* The empty start checks MotionEnd before IsGround, then its loop
           uses F110. The other late branches enter MOT133 at F108. */
        if (!air_has_phials && (air_phase == AIR_LOOP || frame >= air_motion->attack_end)) start = 110;
        else if (air_phase == AIR_LOOP || frame >= 54.f) start = 108;
        else if (frame >= 38.f) start = 100;
        else start = 70;
        /* The fall loop and the post-slam pose have different wrist positions
           on the GU rig. Ease the body across touchdown while the ground
           motion, blade and phials enter their authored frames immediately. */
        blend = start >= 108 ? 6 : start == 70 ? 4 : 2;
    }
    air_early = !air_hit_started;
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
    if (air_silkbind_steering && airborne) steer_silkbind_heading(actor, true);
    if (airborne) {
        if (air_phase != AIR_CHANGE) air_hit(actor, frame);
        if (air_phase == AIR_CHANGE && frame < length) return;
        if (hopper_grounded(actor)) {
            if (land_air_follow(actor, frame)) return;
        } else if (frame < length) {
            return;
        } else if (air_phase == AIR_CHANGE) {
            /* Ease the airborne sword's weapon mount into the hit pose before F2. */
            unsigned blend = air_from_back_mount ? 4 : air_index == AIR_SWORD && air_silkbind_steering ? 2 : 0;
            if (air_from_back_mount) snapshot_air_equipment(actor);
            if (stage_air(actor, AIR_ATTACK, air_motion->attack, 0, blend)) return;
        } else if (stage_air(actor, AIR_LOOP, air_motion->loop, 0, 0)) {
            return;
        }
    } else if (air_phase == AIR_LAND) {
        air_hit(actor, frame);
        if (!air_motion->recover && air_ground_follow(actor, frame, 20, air_index == AIR_SWORD ? 12 : 7,
            air_index == AIR_SWORD ? AIR_SWORD_LAND : AIR_AXE_LAND, NO_LEDGE_ORDER, length)) return;
        if (air_index == AIR_SAED ? !blade_exit_due(actor, frame, length) : frame < length) return;
        if (air_index == AIR_AXE) {
            /* FSM 4229 -> 4371 joins MOT 119 after its F66–84 hit window. */
            finish_air(actor);
            next_axe_at(actor, AXE_SMASH, AXE_JUMP_RECOVERY_START);
            return;
        }
        unsigned blend = air_index == AIR_AED && air_has_phials && !air_early ? 10 : 0;
        if (air_motion->recover && stage_air(actor, AIR_RECOVER, air_motion->recover, 0, blend)) {
            release_from_full = release_extra_buffer = false;
            release_follow = 0;
            release_art = NO_ART_SLOT;
            release_evade = false;
            set_blade_form(actor, 1);
            return;
        }
    } else if (expansion_release_input(actor, air_index == AIR_SAED, frame) ||
        air_ground_follow(actor, frame, air_index == AIR_SAED ? 106 : 80, 10, AIR_RELEASE_LAND, NO_LEDGE_ORDER, length) ||
        frame < length) return;
    finish_air(actor);
    request_action(actor, 1, 0);
}
