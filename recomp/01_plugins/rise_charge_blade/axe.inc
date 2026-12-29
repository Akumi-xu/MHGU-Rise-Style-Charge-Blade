/* Ground axe attacks from ChargeAxe.motfsm2.43. */
enum AxeMove {
    AXE_UP, AXE_DOWN, AXE_RUSH, AXE_SMASH, AXE_ELEMENT_ONE, AXE_RUSH_CUE, AXE_ELEMENT_TWO,
    AXE_RELEASE, AXE_SAW_CUT, AXE_MOVE_COUNT,
};
enum AxeCommand { AXE_EVADE, AXE_MORPH, AXE_X, AXE_RUSH_X, AXE_A, AXE_AED, AXE_LATE_X, AXE_SHEATHE };
enum { AXE_JUMP_RECOVERY_START = 128 };

/* The authored exit can precede the end of the source clip. Blending into
 * the bridge and blending out of it are independent FSM transitions. */
struct AxeTransition { enum AxeMove target; uint8_t slot, length, start, enter_blend, exit_blend; bool advancing; };
struct AxeMotion {
    uint8_t action, slot, length;
    struct WeaponHit hits[2];
};

/* Slots, lengths and hit work belong to the GU adapter. */
static const struct AxeMotion axe_motions[AXE_MOVE_COUNT] = {
    [AXE_UP]          = { 8, 129, 175, {{45, 73, 35,  5}}},
    [AXE_DOWN]        = { 8, 124, 142, {{30, 41, 37, 15}}},
    [AXE_RUSH]        = {48, 123, 185, {{67, 79, 45,  4}}},
    [AXE_SMASH]       = {48, 117, 174, {{66, 84, 37,  4}}},
    [AXE_ELEMENT_ONE] = {20, 114, 132, {{40, 49, 21, 18}}},
    [AXE_RUSH_CUE]    = {39, 102,  34},
    [AXE_ELEMENT_TWO] = { 7, 101, 206, {{42, 60, 30, 19}, {78, 97, 46, 20}}},
    [AXE_RELEASE]     = {40},
    [AXE_SAW_CUT]     = {48,  40, 204, {{43, 74, 30, 12}}},
};
static uint16_t cb_axe_node;
static bool cb_axe_travel, cb_axe_route_turn;
static float cb_axe_turn_first;
static struct AxeTransition cb_axe_bridge;
static Word axe_actor;
static enum AxeMove axe_move;
static struct InputLink axe_link;
static int16_t axe_release_turn;
static const struct AxeTransition *axe_transition;
static unsigned axe_slot, axe_commands, axe_art_slot, axe_next_hit;
static unsigned axe_move_direction, axe_exit_step;
static float axe_exit_frame, axe_full_exit;

/* Integrated 18-frame step with four-frame ramps. Differencing the
   cumulative curve preserves total travel across hitstop and 30/60 fps. */
static float blade_step_progress(float f)
{
    if (f<=0.f) return 0.f;
    if (f>=18.f) return 18.f;
    float x=f<9.f ? f : 18.f-f;
    float d=(x<4.f ? x*x*.125f : x-2.f)*(18.f/14.f);
    return f<9.f ? d : 18.f-d;
}
static uint16_t axe_hit_id, axe_evade_heading;
static struct BladeEntryTurn axe_turn;
static bool axe_hit_live, axe_loaded, axe_phial_pending, axe_jump_recovery;

/* The carrier is shared. Resolve the source before the first phial is
 * consumed and keep its identity through hitstop and the entire clip. */
static bool cb_axe_first_pose(enum AxeMove move)
{
    return move == AXE_UP || move == AXE_ELEMENT_ONE || move == AXE_ELEMENT_TWO || move == AXE_SAW_CUT;
}

static uint16_t cb_axe_origin(enum AxeMove move, bool loaded, float start)
{
    switch (move) {
    case AXE_UP: return 4126;
    case AXE_DOWN: return 4131;
    case AXE_RUSH: return 4135;
    case AXE_SMASH:
        /* A 30 Hz landing may already be partway into the F128 tail. */
        if (start >= AXE_JUMP_RECOVERY_START) return 4371;
        return start == 21.f ? 4372 : 4368;
    case AXE_ELEMENT_ONE: return loaded ? 4235 : 4240;
    case AXE_RUSH_CUE: return loaded ? 4284 : 4291;
    case AXE_ELEMENT_TWO: return loaded ? 4243 : 4251;
    case AXE_SAW_CUT: return start == 21.f ? 4312 : 4303;
    default: return 0;
    }
}

static enum AxeMove cb_axe_target(unsigned to)
{
    switch (to) {
    case 4002: return AXE_UP;
    case 4003: return AXE_DOWN;
    case 4004: return AXE_RUSH;
    case 4006: return AXE_ELEMENT_ONE;
    case 4007: return AXE_ELEMENT_TWO;
    case 4011: return AXE_RUSH_CUE;
    case 4020: return AXE_SMASH;
    case 4021: case 4244: return AXE_RELEASE;
    default: return AXE_MOVE_COUNT;
    }
}

/* Only GU slots and uncut clip lengths are local. A pair of edges supplies
 * both blends, the actual cut and the entry frame on the destination. */
static bool cb_axe_transition(const struct CbFsmEdge *edge, struct AxeTransition *t)
{
    if (!edge) return false;
    *t = (struct AxeTransition){.enter_blend=edge->blend};
    switch (edge->to) {
    case 4127: t->slot=98; break;
    case 4132: t->slot=100; t->length=40; break;
    case 4236: case 4289: t->slot=99; t->length=41; break;
    case 4237: case 4288: t->slot=97; break;
    case 4247: t->slot=94; t->length=60; break;
    case 4248: t->slot=93; t->length=46; break;
    case 4308: case 4309: t->slot=39; t->length=50; break;
    default: break;
    }
    if (t->slot) {
        edge = cb_end(edge->to);
        if (!edge) return false;
        if (edge->cut) t->length = edge->cut;
        if (!t->length) return false;
    }
    t->target = cb_axe_target(edge->to);
    t->start = edge->entry;
    t->exit_blend = edge->blend;
    return t->target != AXE_MOVE_COUNT;
}

static const struct CbFsmEdge *cb_axe_x(bool late)
{
    if (axe_move == AXE_ELEMENT_TWO)
        return cb_route(cb_axe_node,CB_FSM_CMD,2,late ? 4248 : 4247);
    return late ? 0 : cb_command(cb_axe_node,2);
}

static bool contains_saw_motions(Word actor)
{
    static const unsigned slots[] = {39, 40, 41, 42, SAW_PREP_SLOT};
    return contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots));
}

static bool axe_active(Word actor)
{
    return actor && axe_actor == actor && is_action(actor, 16, axe_motions[axe_move].action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + axe_slot;
}

static void close_axe_primary_hit(Word actor)
{
    if (axe_hit_live && FIELD(uint16_t, actor, HIT_ID) == axe_hit_id)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    axe_hit_live = axe_phial_pending = false;
}

static void close_axe_hit(Word actor)
{
    close_saw_attack(actor);
    close_axe_primary_hit(actor);
}

static void finish_axe(Word actor, unsigned group, unsigned action)
{
    close_axe_hit(actor);
    axe_actor = 0;
    request_action(actor, group, action);
}

static bool bind_axe_blended(Word actor, enum AxeMove move, float start, unsigned blend)
{
    unsigned slot = axe_motions[move].slot;
    if (!slot || !contains_motion_set(actor, &slot, 1)) return false;
    unsigned previous = current_blade_slot(actor);
    if (!blend && ((previous == 294 && move == AXE_UP) ||
        (previous == axe_motions[AXE_UP].slot && move == AXE_DOWN))) blend = 10;
    if (!start && cb_axe_first_pose(move)) start = 1.f;
    if (!play_blade_motion_blended(actor, slot, start, 1.f, blend)) return false;
    if (move == AXE_SAW_CUT) cb_transform(actor, true);
    axe_actor = actor;
    axe_turn.delta = 0;
    cb_axe_travel = cb_axe_route_turn = false;
    axe_move = move;
    axe_slot = slot;
    axe_transition = 0;
    axe_commands = axe_next_hit = 0;
    axe_move_direction = axe_exit_step = 0;
    axe_exit_frame = axe_full_exit = 0.f;
    axe_link = (struct InputLink){0};
    axe_release_turn = 0;
    axe_art_slot = NO_ART_SLOT;
    axe_hit_live = axe_phial_pending = false;
    bool stocked = FIELD(uint8_t, actor, 0x2b82) != 0;
    cb_axe_node = cb_axe_origin(move, stocked, start);
    axe_jump_recovery = cb_axe_node == 4371;
    cb_axe_turn_first = -1.f;
    axe_loaded = (move == AXE_ELEMENT_ONE || move == AXE_ELEMENT_TWO) && stocked;
    axe_over=axe_loaded && change_phials(actor,-1);
    if (axe_move == AXE_SAW_CUT) {
        if (FIELD(Word, actor, CB_FORM)) set_blade_form(actor, 0);
        set_saw_buff(actor);
        emit_blade_steam_fx(actor, false);
    }
    return true;
}

static bool bind_axe(Word actor, enum AxeMove move, float start)
{
    return bind_axe_blended(actor, move, start, 0);
}

static void update_axe_hit(Word actor, const struct AxeMotion *motion, float frame);


static void next_axe_at_blended(Word actor, enum AxeMove move, float start, unsigned blend)
{
    unsigned action = axe_motions[move].action;
    if (move == AXE_RELEASE) {
        finish_axe(actor, 16, action);
        return;
    }
    if (!blend && axe_move == AXE_DOWN && !axe_transition && move == AXE_ELEMENT_ONE) blend = 10;
    /* Direct land/morph/smash entries first present MOT129 F1. Explicit
       offsets (36/42/47) must open their hit work on the binding tick. */
    if (move == AXE_ELEMENT_TWO && start == 0.f) start = 1.f;
    if (!is_action(actor, 16, action)) finish_axe(actor, 16, action);
    else close_axe_hit(actor);
    if (is_action(actor, 16, action)) {
        if (!bind_axe_blended(actor, move, start, blend)) axe_actor = 0;
        else if (start > 0.f) update_axe_hit(actor, &axe_motions[move], start);
    }
}

/* Only CPP -> Smash and reload -> ED I carry T8/T9. Neither
 * entry opens a hit until after the binding tick (F21 and F38). */
static void next_transform_axe(Word actor, enum AxeMove move, float start)
{
    next_axe_at_blended(actor, move, start, 0);
    if (axe_active(actor) && axe_move == move) cb_transform(actor, true);
}

static void next_axe_turning(Word actor, enum AxeMove move, uint16_t target)
{
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    next_axe_at_blended(actor, move, 0.f, BLADE_ENTRY_TURN_FRAMES);
    if (axe_active(actor) && axe_move == move) {
        /* Turn to the reserved lever direction over the source's blend. */
        axe_turn = (struct BladeEntryTurn){heading, (int16_t)(target - heading)};
        face_heading(actor, heading);
    }
}

static void next_axe_at(Word actor, enum AxeMove move, float start)
{
    next_axe_at_blended(actor, move, start, 0);
}

static void follow_axe(Word actor, const struct AxeTransition *link)
{
    if (link->target == AXE_RELEASE) {
        close_axe_hit(actor);
        axe_actor = 0;
        follow_ground_release(actor, axe_move == AXE_ELEMENT_TWO ? RELEASE_ED2_CUE : RELEASE_AXE_CUE,
                              axe_release_turn);
        return;
    }
    unsigned slot = link->slot;
    /* FSM 4127/4237/4288/4309. MOT324 F1 -> exit F34 takes 33 updates,
       while the two branches sharing MOT333 have different exits. */
    float first = 1.f;
    if (slot && contains_motion_set(actor, &slot, 1) &&
            play_blade_motion_blended(actor, slot, first, 1.f, link->enter_blend)) {
        close_axe_hit(actor);
        axe_slot = slot;
        axe_transition = link;
        return;
    }
    next_axe_at_blended(actor, link->target, link->start, link->exit_blend);
}

static void update_axe_hit(Word actor, const struct AxeMotion *motion, float frame)
{
    /* The native spawner waits for a real contact in the active hit work.
     * It returns zero when this hit's phial has been handled. */
    if (axe_phial_pending && FIELD(uint16_t, actor, HIT_ID) == axe_hit_id &&
        FIELD(uint8_t, actor, HIT_ENABLE) && paid_attached(actor,axe_over,false,false))
        axe_phial_pending = false;

    if (axe_next_hit) {
        const struct WeaponHit *previous = &motion->hits[axe_next_hit - 1];
        unsigned button = axe_move == AXE_ELEMENT_ONE || axe_move == AXE_ELEMENT_TWO ? BUTTON_A : BUTTON_X;
        update_saw_hit(actor, axe_hit_id, axe_hit_live, previous->row, button, false);
        if (axe_hit_live && frame >= previous->end) close_axe_primary_hit(actor);
    }
    if (axe_next_hit >= 2) return;
    const struct WeaponHit *hit = &motion->hits[axe_next_hit];
    if (!hit->end || frame < hit->start) return;
    ++axe_next_hit;
    if (frame >= hit->end) return;
    close_saw_attack(actor);
    axe_hit_id = start_weapon_hit(actor, hit, 3, frame);
    if (hit->row == 12) cb_ground_axe_kind(actor, 0);
    axe_hit_live = true;
    axe_phial_pending = axe_loaded;
}


static bool cb_in_front(Word actor,uint16_t heading,int limit)
{
    int turn = (int16_t)(heading - FIELD(uint16_t, actor, HEADING));
    return FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50 && turn >= -limit && turn <= limit;
}

static bool forward_attack_heading(Word actor,uint16_t heading)
{
    /* Keep the chosen strict diagonal on roll and the existing attacks.
     * The observed morph and scroll exits include an aligned 45 degrees. */
    return cb_in_front(actor,heading,8191);
}

/* Cmd 61 is a forward X, unlike the unbounded movement Cmd 139.
 * Reserve the attack on the press. The transition's angle option uses
 * the current stick, including a release or reversal during pre-input. */
static int16_t cb_axe_entry_delta(Word actor, const struct CbFsmEdge *edge)
{
    return cb_route_turn(actor,edge).delta;
}

static void cb_axe_entry(Word actor, const struct CbFsmEdge *edge, enum AxeMove target,
                         bool bridge)
{
    uint16_t from = FIELD(uint16_t,actor,HEADING);
    int16_t delta = cb_axe_entry_delta(actor,edge);
    if (!bridge) next_axe_at_blended(actor,target,edge->entry,cb_blend(edge));
    if (axe_actor != actor || axe_move != target) return;
    cb_axe_route_turn = delta != 0;
    axe_turn = (struct BladeEntryTurn){from,delta};
    if (delta) face_heading(actor,from);
}

static void read_axe_commands(Word actor, float frame)
{
    if (!cb_ground_sample_valid(actor)) {
        axe_commands = 0;
        axe_link = (struct InputLink){0};
        axe_art_slot = NO_ART_SLOT;
        return;
    }
    if (cb_open(cb_command(cb_axe_node,196),frame))
        buffer_hunter_art(actor, &axe_art_slot);
    if (axe_jump_recovery && axe_art_slot == 1 && !radial_owns_input(actor) && weapon_action_sample(true))
        axe_commands |= 1u << AXE_MORPH;
    if (weapon_commands_suppressed(actor)) {
        consume_link(&axe_link, &axe_commands);
        return;
    }
    unsigned pressed = cb_ground_press(actor);
    unsigned chord = BUTTON_X | BUTTON_A;
    if (cb_open(cb_command(cb_axe_node,24),frame)) {
        if (pressed & BUTTON_B) {
            axe_commands |= 1u << AXE_EVADE;
            axe_evade_heading = action_input_heading(actor);
        }
        /* Radiant also permits sheathing at the evade window. */
        if (sheathe_requested(actor)) axe_commands |= 1u << AXE_SHEATHE;
    }
    if (weapon_pressed(actor) && cb_open(cb_command(cb_axe_node,8),frame))
        axe_commands |= 1u << AXE_MORPH;
    unsigned before = axe_commands;
    if (cb_open(cb_command(cb_axe_node,4),frame)) {
        unsigned fresh = pressed & chord;
        if (link_keys(actor, &axe_link, fresh, 0) == chord) {
            consume_link(&axe_link, &axe_commands);
            axe_commands |= 1u << AXE_AED;
            axe_release_turn = release_input_turn(actor);
            return;
        }
        link_single(&axe_link, fresh, 0);
    } else if (axe_move == AXE_ELEMENT_TWO) {
        /* MOT129 judges the single after its 90 ms chord. At 60 Hz the
         * last observed F80..126 taps enter 325, F127..192 enter 326.
         * Test the upcoming source sample when the timer settles. A later
         * reservation must not win while the uppercut is still legal. */
        if (axe_link.chord.first)
            recent_chord_press(actor,&axe_link.chord,axe_link.chord.first);
        /* A kept down for saw contact is not another A command. */
        if ((pressed & chord) == BUTTON_X)
            link_single(&axe_link,BUTTON_X,0);
        if (axe_link.chord.first && !waiting_for_chord(actor,&axe_link.chord)) {
            float sample = frame + FIELD(float,actor,0x1c);
            if (cb_open(cb_axe_x(false),sample)) axe_commands |= 1u << AXE_X;
            else if (cb_open(cb_axe_x(true),sample)) axe_commands |= 1u << AXE_LATE_X;
            axe_link = (struct InputLink){0};
        }
    } else axe_link = (struct InputLink){0};

    if (!(pressed & chord)) return;

    if ((pressed & BUTTON_A) && cb_open(cb_command(cb_axe_node,1),frame)) {
        axe_move_direction = expansion_direction(actor);
        axe_commands |= 1u << AXE_A;

        if (axe_move == AXE_ELEMENT_TWO) axe_release_turn = release_input_turn(actor);
    }
    if ((pressed & BUTTON_X) && axe_move != AXE_ELEMENT_TWO) {
        if (cb_open(cb_command(cb_axe_node,61),frame) &&
                   forward_attack_heading(actor,action_input_heading(actor))) {
            axe_commands |= 1u << AXE_RUSH_X;
        } else if (cb_open(cb_axe_x(false),frame)) axe_commands |= 1u << AXE_X;
    }
    if (axe_move != AXE_ELEMENT_TWO && axe_link.chord.first) axe_link.provisional |= axe_commands & ~before;
}

static bool cb_follow_axe(Word actor, const struct CbFsmEdge *e)
{
    if (!cb_axe_transition(e, &cb_axe_bridge)) return false;
    struct BladeEntryTurn turn = cb_route_turn(actor,e);
    follow_axe(actor, &cb_axe_bridge);
    if (turn.delta && axe_actor == actor && cb_axe_bridge.target != AXE_RELEASE) {
        axe_turn = turn;
        cb_axe_route_turn = true;
        cb_axe_turn_first = cb_axe_bridge.slot || (!cb_axe_bridge.start && cb_axe_first_pose(cb_axe_bridge.target))
            ? 1.f : cb_axe_bridge.start;
        face_heading(actor,turn.from);
    }
    return true;
}

/* Preserve the exact edge which accepted each tap. ED II has two X
 * edges with overlapping reservation windows, but A is checked before
 * either one. The other axe attacks check X before A. */
static const struct CbFsmEdge *cb_pick_axe(unsigned commands,float frame)
{
    unsigned count;
    const struct CbFsmEdge *e = cb_fsm_find(cb_axe_node,&count);
    for (unsigned i=0; i<count; ++i,++e) {
        if (e->kind != CB_FSM_CMD) continue;
        unsigned bit;
        switch (e->cmd) {
        case 4: bit = AXE_AED; break;
        case 61: bit = AXE_RUSH_X; break;
        case 2: bit = e->to == 4248 ? AXE_LATE_X : AXE_X; break;
        case 1: bit = AXE_A; break;
        default: continue;
        }
        if (!(commands & (1u << bit))) continue;

        if (cb_queued_due(e,frame)) return e;
    }
    return 0;
}

static bool commit_axe_command(Word actor, float frame)
{
    if (!cb_queued_due(cb_command(cb_axe_node,24),frame)) return false;
    unsigned commands = axe_commands;
    if (commands & (1u << AXE_EVADE)) {
        axe_commands &= ~(1u << AXE_EVADE);
        if (FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
            if (expansion_step(actor, axe_evade_heading)) return true;
            close_axe_hit(actor);
            axe_actor = 0;
            cb_evade(actor,cb_command(cb_axe_node,24),axe_evade_heading);
            return true;
        }
    }
    struct HunterArtAction art = {.node=cb_axe_node};
    const struct CbFsmEdge *skill = cb_silk_edge(cb_axe_node,axe_art_slot,
        axe_art_slot < 2 ? current_skill(axe_art_slot) : 0);
    const struct CbFsmEdge *morph = cb_command(cb_axe_node,8);
    bool competing_morph = (commands & (1u << AXE_MORPH)) && skill && morph;
    bool morph_before_art = competing_morph && morph < skill;
    if (competing_morph && !morph_before_art && axe_art_slot < 2 &&
        scroll_waits_for_face(actor, axe_art_slot))
        return true;
    if (!morph_before_art && cb_queued_due(skill,frame) && prepare_hunter_art(actor, &axe_art_slot, &art)) {
        close_axe_hit(actor);
        axe_actor = 0;
        perform_hunter_art(actor, &art);
    } else if (commands & (1u << AXE_MORPH)) {
        unsigned slot = 0;
        bool normal = scroll_selects_normal_morph(actor);
        if (axe_move == AXE_ELEMENT_TWO || (axe_move == AXE_SAW_CUT && !normal))
            slot = normal ? MORPH_ED2_NORMAL : MORPH_ED2_COUNTER;
        close_axe_hit(actor);
        axe_actor = 0;
        cb_combo_morph(actor,MORPH_TO_SWORD,slot,morph);
    } else if ((commands & (1u << AXE_SHEATHE)) && axe_move == AXE_SAW_CUT) {
        finish_axe(actor, 1, blade_sheathe_action(actor));
    } else if (!(commands & (1u << AXE_AED)) && link_waiting(actor, &axe_link, commands) &&
               (commands & ((1u << AXE_X) | (1u << AXE_RUSH_X) | (1u << AXE_A)))) {
        return true;
    } else if (commands & ((1u << AXE_AED) | (1u << AXE_X) | (1u << AXE_LATE_X) |
                           (1u << AXE_RUSH_X) | (1u << AXE_A))) {
        const struct CbFsmEdge *e = cb_pick_axe(commands,frame);
        if (!e) {
            if (!(commands & (1u << AXE_SHEATHE)) || (commands & (1u << AXE_AED))) return false;
            finish_axe(actor,1,blade_sheathe_action(actor));
        } else if (e->cmd == 61) cb_axe_entry(actor,e,AXE_RUSH,false);
        else return cb_follow_axe(actor,e);
    } else if (commands & (1u << AXE_SHEATHE)) {
        finish_axe(actor, 1, blade_sheathe_action(actor));
    } else {
        return false;
    }
    return true;
}

static bool update_axe(Word actor)
{
    if (!axe_active(actor)) {
        if (FIELD(Word, actor, CB_FORM) || FIELD(uint8_t, actor, PHYSICS_MODE) != 0 ||
            !(FIELD(uint8_t, actor, DRAWN) & 1)) return false;
        unsigned action = FIELD(uint16_t, actor, ACTION_NO);
        const struct CbFsmEdge *entry = 0;
        if (cb_ground_entry.actor == actor) {
            cb_ground_entry.actor = 0;
            if (cb_ground_entry.area == FIELD(uint8_t,actor,ROLL_AREA)) entry = cb_ground_entry.edge;
        }
        /* GU already chooses the advancing carrier on direction+A. Bypass
           its rush cue as well as the expansion's directional discharge. */
        if (action == 39 && !book_slide_enabled(actor) && !weapon_commands_suppressed(actor)) {
            next_axe_at_blended(actor,AXE_ELEMENT_ONE,0.f,8);
            return true;
        }
        if ((action == 20 || action == 39) && !weapon_commands_suppressed(actor) &&
            expansion_move(actor,0,0.f,expansion_direction(actor))) return true;
        if (entry) {
            enum AxeMove target = cb_axe_target(entry->to);
            if (target != AXE_MOVE_COUNT && axe_motions[target].action == action) {
                uint16_t from = FIELD(uint16_t,actor,HEADING);
                if (!bind_axe_blended(actor,target,entry->entry,entry->blend)) return false;
                if (cb_ground_entry.steer) {
                    axe_turn = (struct BladeEntryTurn){from,(int16_t)(cb_ground_entry.heading-from)};
                    cb_axe_travel = target == AXE_RUSH || target == AXE_RUSH_CUE;
                }
                return true;
            }
        }
        for (unsigned i = 0; i < AXE_RELEASE; ++i) {
            if (action == axe_motions[i].action) {
                if (i == AXE_RUSH || i == AXE_RUSH_CUE) face_heading(actor, input_heading(actor));
                return bind_axe(actor, (enum AxeMove)i, 0.f);
            }
        }
        return false;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    /* The directional X exit never starts an element discharge or spends
       a phial. Integrate the first 18 motion frames once through GU. */
    if (axe_exit_step && axe_move==AXE_DOWN && !axe_transition && frame>axe_exit_frame) {
        typedef void (__attribute__((pcs("aapcs-vfp"))) *ExitMove)(Word,float,float);
        float until = frame<18.f ? frame : 18.f;
        if (!FIELD(uint8_t,actor,PHYSICS_MODE))
            ((ExitMove)(uintptr_t)(base+(axe_exit_step==2 ? 0x280310 : 0x280254)))(
                actor,axe_exit_step==4 ? 4.f : -4.f,blade_step_progress(until)-blade_step_progress(axe_exit_frame));
        axe_exit_frame=until;
        if (until>=18.f) axe_exit_step=0;
    }
    if (cb_axe_route_turn) cb_step_route_turn(actor,&axe_turn,
        cb_axe_turn_first < 0.f ? frame : cb_next_pose(actor,frame) - cb_axe_turn_first);
    else step_blade_entry_turn(actor, &axe_turn, frame);
    if (axe_transition) {
        if (blade_exit_due(actor,frame,axe_transition->length)) {
            bool advancing = axe_transition->advancing;
            float start = axe_transition->start + cb_splice_carry(actor,frame,axe_transition->length);
            next_axe_at_blended(actor, axe_transition->target, start, axe_transition->exit_blend);
            if (advancing && axe_active(actor) && axe_move == AXE_ELEMENT_ONE)
                cb_axe_node = axe_loaded ? 4285 : 4290;
        }
        return true;
    }
    const struct AxeMotion *motion = &axe_motions[axe_move];
    if (axe_move == AXE_RUSH_CUE) {
        if (frame >= motion->length) {
            const struct CbFsmEdge *end = cb_end(cb_axe_node);
            if (end && (end->to == 4285 || end->to == 4290)) {
                next_axe_at_blended(actor, AXE_ELEMENT_ONE, end->entry, end->blend);
                if (axe_active(actor) && axe_move == AXE_ELEMENT_ONE)
                    cb_axe_node = axe_loaded ? 4285 : 4290;
            } else finish_axe(actor,1,0);
        }
        return true;
    }
    update_axe_hit(actor, motion, frame);
    read_axe_commands(actor, frame);
    if (expansion_axe_input(actor, frame)) return true;
    bool measured = cb_axe_first_pose(axe_move);
    float pose = measured ? cb_next_pose(actor,frame) : frame;
    if (commit_axe_command(actor,pose)) return true;
    unsigned attack = measured ? cb_exit_attack(actor,cb_axe_node,frame,motion->length,
        !axe_commands && axe_art_slot == NO_ART_SLOT) : 0;
    if (pose + .001f >= motion->length) {
        const struct CbFsmEdge *end = cb_end(cb_axe_node);
        close_axe_hit(actor);
        axe_actor = 0;
        if (axe_commands || !cb_finish_form(actor,cb_ready_node(end),attack)) request_action(actor,1,0);
    }
    return true;
}
