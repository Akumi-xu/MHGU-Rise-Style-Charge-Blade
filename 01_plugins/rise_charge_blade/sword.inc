#include "input_link.inc"

/* ChargeAxe.motfsm2.43 sword routes and RCOL 20 attack windows. The GU
 * actions provide the state group, collision families and native reactions. */
enum SwordMove {
    SWORD_VERTICAL, SWORD_UP, SWORD_ROUND, SWORD_RUSH, SWORD_SHIELD,
    SWORD_SLIDE_FORWARD, SWORD_SLIDE_BACK, SWORD_SLIDE_LEFT, SWORD_SLIDE_RIGHT,
    SWORD_CHARGE_CUE, SWORD_CHARGE_START, SWORD_CHARGE_HOLD, SWORD_DOUBLE, SWORD_SHORT, SWORD_ELEMENT_ROUND,
    SWORD_PRESSURE, SWORD_UP_FROM_LOAD, SWORD_TO_SHIELD, SWORD_TO_CHARGE,
    SWORD_TO_ROUND, SWORD_TO_VERTICAL, SWORD_MOVE_COUNT,
};

enum SwordCommand {
    SWORD_EVADE, SWORD_MORPH, SWORD_LOAD, SWORD_GUARD, SWORD_COMBO, SWORD_SLIDE,
    SWORD_X, SWORD_A, SWORD_SHEATHE,
};

enum {
    AXE_SHEATHE_ACTION = 2, SWORD_SHEATHE_ACTION = 161,
    SWORD_CHARGE_ACTION = 52, SWORD_GAUGE = 0x2780,
    WEAPON_HIT_TIME_LEFT = 0x3080, ART_SLOT = 0x2754, NO_ART_SLOT = 3,
    SWORD_BUFF_LENGTH = 3600, SCROLL_ART_SLOT = 4,
};

struct WeaponHit {
    uint8_t start, end, power, row;
};

struct SwordMotion {
    uint16_t action, slot;
    uint8_t length, follow_start, follow_end, pre;
    uint8_t evade_pre, guard_start, guard_pre, point_start, point_end;
    struct WeaponHit hits[2];
};

/* HitEndDelay is relative to HitStartDelay in the Rise request. */
static const struct SwordMotion sword_motions[SWORD_MOVE_COUNT] = {
    [SWORD_VERTICAL]      = { 4, 210,  82,  36,  66, 18, 18,  36, 18,  0,   0, {{22, 30, 12,  2}}},
    [SWORD_UP]            = { 2, 209,  80,  28,  60, 10, 10,  28, 18,  0,   0, {{ 8, 20, 15,  1}}},
    [SWORD_ROUND]         = {13, 208, 114,  58,  90, 20, 18, 100, 20, 48,  86, {{30, 44, 28,  6}}},
    [SWORD_RUSH]          = { 1, 207, 106,  44,  80,  5,  5,  80, 18,  0,   0, {{33, 45, 20,  3}}},
    [SWORD_SHIELD]        = {72, 206, 104,  40,   0, 16, 10,  85, 18,  0,   0, {{16, 19, 12, 27}, {26, 27, 8, 28}}},
    [SWORD_SLIDE_FORWARD] = {13, 205, 182, 106,   0, 20, 10, 143, 18, 95, 143, {{73, 89, 25,  6}}},
    [SWORD_SLIDE_BACK]    = {13, 204, 135,  68,   0, 20, 10, 109, 18, 70, 109, {{50, 61, 25,  6}}},
    [SWORD_SLIDE_LEFT]    = {13, 203, 185, 106,   0, 20, 10, 144, 18, 87, 144, {{72, 86, 25,  6}}},
    [SWORD_SLIDE_RIGHT]   = {13, 200, 185, 106,   0, 20, 10, 144, 18, 87, 144, {{72, 86, 25,  6}}},
    [SWORD_TO_SHIELD]     = {72, 285, 6},
    [SWORD_TO_CHARGE]     = {SWORD_CHARGE_ACTION, 286, 26},
    [SWORD_TO_ROUND]      = {13, 287, 16},
    [SWORD_TO_VERTICAL]   = {4, 291, 11},
    [SWORD_CHARGE_CUE]    = {SWORD_CHARGE_ACTION, 199, 26},
    [SWORD_CHARGE_START]  = {SWORD_CHARGE_ACTION, 193, 50},
    [SWORD_CHARGE_HOLD]   = {SWORD_CHARGE_ACTION, 168, 40},
    [SWORD_DOUBLE]       = {34, 167, 114,  48, 100,  5,  5,  90, 18,  0,   0, {{14, 20, 27,  6}, {32, 42, 18, 7}}},
    [SWORD_SHORT]        = {51, 132,  82,  56,   0, 10, 10,  70, 18,  0,   0, {{28, 37, 13,  8}}},
    [SWORD_ELEMENT_ROUND]= {13, 208, 114,  58,  90, 15,  5, 100, 20, 48,  86, {{30, 44, 28,  6}}},
    [SWORD_PRESSURE]      = {51,  49, 195,  74, 114, 10, 10, 145, 20,  0,   0, {{59, 68, 75,  6}}},
    [SWORD_UP_FROM_LOAD]  = { 2, 209,  80,  28,  60, 10, 10,  28, 18,  0,   0, {{ 8, 20, 15,  1}}},
};

static Word sword_actor;
static unsigned sword_slot;
static enum SwordMove sword_move;
static unsigned sword_buffer, sword_hits_started, sword_art_slot;
static enum SwordMove sword_slide;
static struct InputLink sword_link;
static int16_t sword_release_turn;
static int16_t release_input_turn(Word actor);
static void follow_shield_release(Word actor, int16_t turn);
static uint16_t sword_heading, sword_hit_id;
static bool sword_hit_live;
static bool sword_phial_pending, sword_rumbled;
static Word sword_buff_actor;
static float sword_buff_left;
static struct BladeEntryTurn sword_pressure_turn;
static bool pressure_burst_pending;
static bool charge_flash_pending, shield_paid;
static bool emit_sword_charge_flash(Word actor);
static void red_edge_contact(Word actor);

enum { SWORD_CHARGE_READY = 37 };
static unsigned sword_load_action(Word actor);
static bool pressure_follow(Word actor, unsigned follow);

static bool blade_sheathe_request(unsigned action)
{
    return action == AXE_SHEATHE_ACTION || action == AXE_SHEATHE_ACTION + 1 ||
        action == SWORD_SHEATHE_ACTION || action == SWORD_SHEATHE_ACTION + 1;
}

static unsigned blade_sheathe_action(Word actor)
{
    unsigned action = FIELD(Word, actor, CB_FORM) ? SWORD_SHEATHE_ACTION : AXE_SHEATHE_ACTION;
    return action + (FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50);
}

static bool expansion_red(Word actor)
{
    return FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f;
}

static bool sword_buff_active(Word actor)
{
    return actor && actor == sword_buff_actor && sword_buff_left > 0.f;
}

static bool charge_stage(enum SwordMove move)
{
    return move >= SWORD_CHARGE_CUE && move <= SWORD_CHARGE_HOLD;
}

static bool sword_active(Word actor)
{
    return actor && actor == sword_actor && is_action(actor, 16, sword_motions[sword_move].action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + sword_slot;
}

static bool sword_guard_window(Word actor)
{
    const struct SwordMotion *motion = &sword_motions[sword_move];
    float frame = FIELD(float, actor, MAIN_FRAME);
    if ((sword_move == SWORD_CHARGE_CUE || sword_move == SWORD_CHARGE_START) &&
        expansion_enabled(actor)) return frame <= (sword_move == SWORD_CHARGE_CUE ? 31.f : 61.f);
    return frame >= motion->point_start && frame < motion->point_end;
}

static void close_sword_hit(Word actor)
{
    if (sword_hit_live && FIELD(uint16_t, actor, HIT_ID) == sword_hit_id)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    sword_hit_live = sword_phial_pending = false;
}

static bool bind_sword_blended(Word actor, enum SwordMove move, float start, unsigned blend)
{
    unsigned slot = sword_motions[move].slot;
    if (!contains_motion_set(actor, &slot, 1)) return false;
    if (!blend) {
        unsigned previous = current_blade_slot(actor);
        if ((previous == 293 && move == SWORD_VERTICAL) ||
            ((previous == sword_motions[SWORD_UP].slot || previous == sword_motions[SWORD_DOUBLE].slot) &&
             move == SWORD_ROUND)) blend = 10;
        else if (previous == sword_motions[SWORD_VERTICAL].slot) {
            if (move == SWORD_UP) blend = 2;
            if (move == SWORD_CHARGE_START) blend = 8;
        }
    }
    unsigned bound = private_motion_slot(actor, slot);
    if (!play_blade_motion_blended(actor, bound, slot < 256 ? start : 0.f, 1.f, blend)) return false;
    if (move == SWORD_ELEMENT_ROUND) cb_transform(actor, true);
    if (move >= SWORD_SLIDE_FORWARD && move <= SWORD_SLIDE_RIGHT && expansion_enabled(actor)) {
        /* Only MOT112..115. Read GU's active Evasion tier, once at entry.
           Do not truncate an existing, longer invulnerability timer. */
        int tier=(int)call(0x2a69dc,actor,0,0,0);
        float duration=20.f+4.f*(tier>0 && tier<=3 ? tier : 0);
        if (FIELD(float,actor,ROLL_INVULNERABILITY)<duration)
            FIELD(float,actor,ROLL_INVULNERABILITY)=duration;
    }
    sword_slot = bound;
    sword_actor = actor;
    sword_move = move;
    charge_flash_pending = move == SWORD_CHARGE_START;
    shield_paid = false;
    sword_buffer = 0;
    sword_link = (struct InputLink){0};
    sword_hits_started = 0;
    sword_rumbled = false;
    sword_hit_live = sword_phial_pending = false;
    sword_art_slot = NO_ART_SLOT;
    sword_pressure_turn = (struct BladeEntryTurn){0};
    pressure_burst_pending = move == SWORD_PRESSURE && expansion_red(actor);
    if (move == SWORD_PRESSURE && !FIELD(Word, actor, CB_FORM)) set_blade_form(actor, 1);
    if (pressure_burst_pending) {
        sword_buff_actor = actor;
        sword_buff_left = cb_power_time(SWORD_BUFF_LENGTH);
        forge_log(1, "[rise-cb] sword powered for %u frames", (unsigned)sword_buff_left);
    }
    return true;
}

static void finish_sword(Word actor, unsigned group, unsigned action)
{
    close_sword_hit(actor);
    sword_actor = 0;
    request_action(actor, group, action);
}

static void next_sword_at_blended(Word actor, enum SwordMove move, float start, unsigned blend)
{
    /* Morph, landing and roll can carry a buffered direction across frames. */
    if (move >= SWORD_SLIDE_FORWARD && move <= SWORD_SLIDE_RIGHT && !book_slide_enabled(actor)) {
        move = SWORD_CHARGE_START;
        start = 0.f;
    }
    unsigned action = sword_motions[move].action;
    /* Rise nodes 4052/4053 request feedback on the successful Lv2 branch.
       They name no PadType, so use the short Sunbreak tap for this cue. */
    bool charged = move == SWORD_DOUBLE && (sword_move == SWORD_CHARGE_START || sword_move == SWORD_CHARGE_HOLD);
    /* Keep the target clocks and the shield bridge's dedicated source clip.
       Blend the incoming pose while their first attack windows are still closed. */
    unsigned previous = current_blade_slot(actor);
    if (!blend) {
        if (charged || (move == SWORD_SHORT && charge_stage(sword_move)) || move == SWORD_CHARGE_HOLD)
            blend = 10;
        else if ((move >= SWORD_SLIDE_FORWARD && move <= SWORD_SLIDE_RIGHT) ||
            move == SWORD_TO_CHARGE || move == SWORD_TO_ROUND) blend = 8;
        else if (move == SWORD_TO_SHIELD && previous == sword_motions[SWORD_RUSH].slot) blend = 10;
        else if (move == SWORD_TO_SHIELD || move == SWORD_TO_VERTICAL) blend = 6;
        else if (move == SWORD_SHIELD && previous == sword_motions[SWORD_TO_SHIELD].slot)
            blend = FIELD(float, actor, 0x510) > 0.f ? 6 : 4;
        else if ((move == SWORD_CHARGE_START && previous == sword_motions[SWORD_TO_CHARGE].slot) ||
                 (move == SWORD_ROUND && previous == sword_motions[SWORD_TO_ROUND].slot)) blend = 4;
    }
    if (!is_action(actor, 16, action)) finish_sword(actor, 16, action);
    else close_sword_hit(actor);
    if (is_action(actor, 16, action)) {
        if (!bind_sword_blended(actor, move, start, blend)) sword_actor = 0;
        else if (charged) play_blade_rumble(actor, rumble_charge_confirm);
    }
}

static void next_sword_at(Word actor, enum SwordMove move, float start)
{
    next_sword_at_blended(actor, move, start, 0);
}

static void next_sword(Word actor, enum SwordMove move)
{
    next_sword_at(actor, move, 0.f);
}

static bool update_sword_charge(Word actor, float frame)
{
    bool held = FIELD(uint16_t, actor, HUNTER_HELD) & BUTTON_A;
    if (sword_move == SWORD_CHARGE_CUE) {
        if (frame >= 26.f) next_sword_at(actor, SWORD_CHARGE_START, 28.f);
    } else if (sword_move == SWORD_CHARGE_START) {
        if (charge_flash_pending && frame >= SWORD_CHARGE_READY && emit_sword_charge_flash(actor))
            charge_flash_pending = false;
        if (!held && frame >= 10.f)
            next_sword(actor, frame >= SWORD_CHARGE_READY ? SWORD_DOUBLE : SWORD_SHORT);
        else if (frame >= 50.f)
            next_sword(actor, SWORD_CHARGE_HOLD);
    } else if (frame >= 40.f) {
        next_sword(actor, SWORD_SHORT);
    } else if (!held) {
        next_sword(actor, SWORD_DOUBLE);
    }
    return true;
}

static struct { Word actor; unsigned slot, factor; } ex_bonus;
static uint16_t start_weapon_hit(Word actor, const struct WeaponHit *hit, unsigned mode, float frame)
{
    call(0x2b7240, actor, 0, hit->row, mode);
    if (mode == 3 || mode == 6) arm_pin_axe_hit(actor, 0);
    unsigned multiplier = ex_bonus.actor == actor && ex_bonus.slot == current_blade_slot(actor) ?
        ex_bonus.factor : 1;
    FIELD(uint16_t, actor, HIT_MOTION_VALUE) = hit->power * multiplier;
    float remaining = hit->end - frame;
    if (FIELD(float, actor, WEAPON_HIT_TIME_LEFT) < remaining)
        FIELD(float, actor, WEAPON_HIT_TIME_LEFT) = remaining;
    cb_arm_transform_hit(actor, FIELD(uint16_t, actor, HIT_ID));
    return FIELD(uint16_t, actor, HIT_ID);
}

static void scale_weapon_hit_element(Word actor, unsigned numerator, unsigned denominator)
{
    unsigned element = FIELD(uint16_t, actor, HIT_ELEMENT);
    element = (element * numerator + denominator / 2) / denominator;
    FIELD(uint16_t, actor, HIT_ELEMENT) = element > INT16_MAX ? INT16_MAX : element;
}

static void update_sword_hit(Word actor, const struct SwordMotion *motion, float frame)
{
    if (sword_move == SWORD_PRESSURE && sword_hit_live && !sword_rumbled &&
            FIELD(uint16_t, actor, HIT_ID) == sword_hit_id && FIELD(Word, actor, WEAPON_HIT_TARGET)) {
        sword_rumbled = true;
        play_blade_rumble(actor, rumble_condensed);
    }
    if (sword_phial_pending && FIELD(uint16_t, actor, HIT_ID) == sword_hit_id &&
        FIELD(uint8_t, actor, HIT_ENABLE) && resolve_sword_phial(actor)) {
        sword_phial_pending = false;
        if (sword_buff_active(actor) && sword_move!=SWORD_SHIELD) red_edge_contact(actor);
    }
    for (unsigned i = 0; i < 2; ++i) {
        const struct WeaponHit *hit = &motion->hits[i];
        unsigned bit = 1u << i;
        /* GU installs collision before the next sampled pose. A one-frame
         * request needs that setup tick before its contact frame. */
        unsigned start = hit->end == hit->start + 1u ? hit->start - 1u : hit->start;
        if (!hit->end || frame < start) continue;
        if (frame >= hit->end) {
            if ((sword_hits_started & bit) && !(sword_hits_started & (bit << 1)))
                close_sword_hit(actor);
            continue;
        }
        if (!(sword_hits_started & bit)) {
            /* These windows do not overlap. Allocate a new native hit ID
             * for each swing in the primary sword collision work. */
            sword_hit_id = start_weapon_hit(actor, hit, 0, frame);
            sword_hits_started |= bit;
            sword_hit_live = true;
            sword_phial_pending = (sword_buff_active(actor) && sword_move != SWORD_SHIELD) ||
                (((sword_move == SWORD_SHIELD && i == 1) || sword_move == SWORD_ELEMENT_ROUND) &&
                 expansion_red(actor));
        }
    }
}

static bool in_input_window(float frame, unsigned start, unsigned end, unsigned pre)
{
    /* Substeps can put the F66 sample near 66.010. Keep nominal endpoints inclusive. */
    const float tolerance = 1.f / 64.f;
    return frame >= (int)start - (int)pre - tolerance && (!end || frame <= end + tolerance);
}

static void buffer_hunter_art(Word actor, unsigned *slot)
{
    if (*slot == SCROLL_ART_SLOT) return;
    if (scroll_chord(actor, true)) *slot = SCROLL_ART_SLOT;
    if (scroll_chord(actor, false)) return;
    if (scroll_single_art_edge(0)) *slot = 0;
    if (scroll_single_art_edge(1)) *slot = 1;
}

struct HunterArtAction { uint16_t action; enum SilkSkill skill; unsigned bug; bool swap; };

static void remember_airdash_entry(Word actor);

static void perform_hunter_art(Word actor, const struct HunterArtAction *art)
{
    if (art->swap) {
        if (!start_scroll(actor)) request_action(actor, 1, 0);
    } else {
        if (art->skill == SILK_DASH) remember_airdash_entry(actor);
        active_silk = art->skill;
        original_action(actor, 16, art->action, 0);
        if (is_action(actor, 16, art->action)) spend_bug(art->bug, art->skill);
        else if (art->skill == SILK_DASH) remember_airdash_entry(0);
    }
}

static bool prepare_hunter_art(Word actor, unsigned *slot, struct HunterArtAction *art)
{
    if (*slot == SCROLL_ART_SLOT) {
        *slot = NO_ART_SLOT;
        art->swap = true;
        return true;
    }
    if (*slot >= NO_ART_SLOT) return false;
    if (scroll_waits_for_face(actor, *slot)) return false;
    unsigned selection = *slot;
    *slot = NO_ART_SLOT;
    if (selection > 1 || !(FIELD(uint8_t, actor, DRAWN) & 1) || scroll_menu_open()) return false;
    art->bug = available_bug();
    art->skill = current_skill(selection);
    if (art->bug >= WIREBUG_COUNT || !silk_motion_available(actor, art->skill)) return false;
    static const unsigned actions[] = {ENERGY_BLADE_ACTION, LIMIT_BREAK_ACTION,
        HEALING_PHIAL_ACTION, LIMIT_BREAK_ACTION, 102};
    art->action = actions[art->skill];
    return true;
}

static bool commit_sword_art(Word actor)
{
    struct HunterArtAction art = {0};
    if (!prepare_hunter_art(actor, &sword_art_slot, &art)) return false;
    close_sword_hit(actor);
    sword_actor = 0;
    perform_hunter_art(actor, &art);
    return true;
}

static enum SwordMove sword_slide_move(Word actor)
{
    int delta = (int16_t)(action_input_heading(actor) - FIELD(uint16_t, actor, HEADING));
    if (delta >= 24576 || delta <= -24576) return SWORD_SLIDE_BACK;
    if (delta >= 8192) return SWORD_SLIDE_LEFT;
    if (delta <= -8192) return SWORD_SLIDE_RIGHT;
    return SWORD_SLIDE_FORWARD;
}

static void read_sword_commands(Word actor, const struct SwordMotion *motion, float frame)
{
    if (weapon_commands_suppressed(actor)) {
        consume_link(&sword_link, &sword_buffer);
        return;
    }
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned weapon = weapon_button();
    unsigned chord = BUTTON_X | BUTTON_A;
    if ((pressed & BUTTON_B) &&
        in_input_window(frame, motion->follow_start, 0, motion->evade_pre)) {
        sword_buffer |= 1u << SWORD_EVADE;
        sword_heading = action_input_heading(actor);
    }
    if (sheathe_requested(actor) && frame >= motion->follow_start - motion->pre)
        sword_buffer |= 1u << SWORD_SHEATHE;
    unsigned before = sword_buffer;
    if ((held & weapon) && !(held & chord) &&
        ((pressed & weapon) || !(sword_buffer & ((1u << SWORD_MORPH) | (1u << SWORD_LOAD)))) &&
        in_input_window(frame, motion->guard_start, 0, motion->guard_pre))
        sword_buffer |= 1u << SWORD_GUARD;
#ifdef RISE_CB_TRACE_FEEDBACK
    if (pressed & (chord | weapon))
        forge_log(1, "[rise-cb] sword input slot %u F%.3f held %04x pressed %04x",
            motion->slot, (double)frame, held, pressed);
#endif
    if (!in_input_window(frame, motion->follow_start, motion->follow_end, motion->pre)) {
        sword_link = (struct InputLink){0};
        return;
    }

    unsigned fresh = pressed & (chord | weapon);
    unsigned paired = link_keys(actor, &sword_link, fresh, held & weapon);
    bool can_morph = sword_move != SWORD_SHIELD || frame >= 30.f;
    bool combo = (paired & chord) == chord && (fresh & chord);
    bool morph = can_morph && (paired & (weapon | BUTTON_X)) == (weapon | BUTTON_X) &&
        (fresh & (weapon | BUTTON_X)) && !combo;
    bool load = (paired & (weapon | BUTTON_A)) == (weapon | BUTTON_A) &&
        (fresh & (weapon | BUTTON_A)) && !combo;
    if (morph || load || combo) {
        consume_link(&sword_link, &sword_buffer);
        if (morph || load) sword_buffer &= ~(1u << SWORD_GUARD);
        if (morph) sword_buffer |= 1u << SWORD_MORPH;
        if (load) sword_buffer |= 1u << SWORD_LOAD;
        if (combo) {
            sword_buffer |= 1u << SWORD_COMBO;
            if (sword_move == SWORD_SHIELD) sword_release_turn = release_input_turn(actor);
        }
        return;
    } else if ((pressed & BUTTON_X) && sword_move != SWORD_ROUND && can_morph) {
        sword_buffer |= 1u << SWORD_X;
    } else if ((pressed & BUTTON_A) || ((sword_buffer & (1u << SWORD_A)) &&
               !(sword_buffer & (1u << SWORD_SLIDE)) && (held & BUTTON_A) && !(held & weapon))) {
        if (book_slide_enabled(actor) && FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50 &&
            (sword_move < SWORD_SLIDE_FORWARD || sword_move > SWORD_SLIDE_RIGHT)) {
            sword_slide = sword_slide_move(actor);
            sword_buffer |= 1u << SWORD_SLIDE;
        } else if ((pressed & BUTTON_A) && sword_move != SWORD_DOUBLE && sword_move != SWORD_SHORT) {
            sword_buffer |= 1u << SWORD_A;
        }
    }
    /* Both moving draw and X+A enter MOT 103. A held through the draw
     * or the hit can predate F39. Accept that hold only when the follow-up
     * opens, without synthesizing an edge for shield thrust or load. */
    if (sword_move == SWORD_RUSH && !sword_buffer && !fresh && frame >= motion->follow_start &&
        (held & (chord | weapon | BUTTON_B | BUTTON_Y)) == BUTTON_A &&
        (!book_slide_enabled(actor) || FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50))
        sword_buffer |= 1u << SWORD_A;
    link_single(&sword_link, fresh, sword_buffer & ~before);
}

static bool commit_sword_command(Word actor, const struct SwordMotion *motion, float frame)
{
    if (frame < motion->follow_start) return false;
    bool shield_or_slide = sword_move == SWORD_SHIELD ||
        (sword_move >= SWORD_SLIDE_FORWARD && sword_move <= SWORD_SLIDE_RIGHT);
    /* Keep the dodge queued while the single silkbind can still become a scroll swap. */
    if (shield_or_slide && sword_art_slot < 2 && scroll_waits_for_face(actor, sword_art_slot))
        return true;
    if ((shield_or_slide ||
        (!(sword_buffer & (1u << SWORD_EVADE)) || FIELD(float, actor, ROLL_STAMINA) < 150.f)) &&
        commit_sword_art(actor)) return true;
    unsigned buffer = sword_buffer;
    if ((buffer & (1u << SWORD_SLIDE)) && !book_slide_enabled(actor)) {
        buffer &= ~(1u << SWORD_SLIDE);
        if (sword_move != SWORD_DOUBLE && sword_move != SWORD_SHORT) buffer |= 1u << SWORD_A;
    }
    /* Shield thrust (4159) and the four sliding slashes (4164/4168/4176/4180)
       check load and an available guard before morph. Shield thrust also checks sliding slash first. */
    if (shield_or_slide) {
        unsigned before_morph = 1u << SWORD_LOAD;
        if (frame >= motion->guard_start) before_morph |= 1u << SWORD_GUARD;
        if (sword_move == SWORD_SHIELD) before_morph |= 1u << SWORD_SLIDE;
        if (buffer & before_morph) buffer &= ~(1u << SWORD_MORPH);
    }
    if ((buffer & (1u << SWORD_COMBO)) && sword_move == SWORD_SHIELD) {
        close_sword_hit(actor);
        sword_actor = 0;
        follow_shield_release(actor, sword_release_turn);
    } else if (buffer & (1u << SWORD_EVADE)) {
        sword_buffer &= ~(1u << SWORD_EVADE);
        if (FIELD(float, actor, ROLL_STAMINA) < 150.f) return false;
        close_sword_hit(actor);
        sword_actor = 0;
        request_rise_roll(actor, sword_heading);
    } else if (link_waiting(actor, &sword_link, buffer) &&
               !(buffer & ((1u << SWORD_MORPH) | (1u << SWORD_LOAD) | (1u << SWORD_COMBO))) &&
               (buffer & ((1u << SWORD_X) | (1u << SWORD_A) | (1u << SWORD_SLIDE) | (1u << SWORD_GUARD)))) {
        return true;
    } else if (buffer & (1u << SWORD_MORPH)) {
        if (sword_move == SWORD_PRESSURE && scroll_selects_normal_morph(actor)) {
            close_sword_hit(actor);
            sword_actor = 0;
            start_combo_morph(actor, MORPH_TO_AXE, MORPH_PRESSURE);
        } else finish_sword(actor, 16, MORPH_TO_AXE);
    } else if (buffer & (1u << SWORD_LOAD)) {
        if (sword_move == SWORD_PRESSURE && pressure_follow(actor, SWORD_LOAD)) return true;
        finish_sword(actor, 16, sword_load_action(actor));
    } else if ((buffer & (1u << SWORD_GUARD)) && frame >= motion->guard_start) {
        bool thrust = sword_move == SWORD_SHIELD;
        finish_sword(actor, 32, 0);
        if (thrust) arm_guard_link(actor, false);
    } else if (buffer & (1u << SWORD_COMBO)) {
        next_sword(actor, sword_move == SWORD_VERTICAL || sword_move == SWORD_RUSH ? SWORD_TO_SHIELD : SWORD_SHIELD);
    } else if (buffer & (1u << SWORD_SLIDE)) {
        next_sword(actor, sword_slide);
    } else if (buffer & (1u << SWORD_X)) {
        if (sword_move == SWORD_PRESSURE && pressure_follow(actor, SWORD_X)) return true;
        enum SwordMove next = SWORD_VERTICAL;
        if (sword_move == SWORD_VERTICAL || sword_move == SWORD_RUSH) next = SWORD_UP;
        if (sword_move == SWORD_SHORT) next = SWORD_TO_ROUND;
        if (sword_move == SWORD_UP || sword_move == SWORD_UP_FROM_LOAD || sword_move == SWORD_DOUBLE)
            next = SWORD_ROUND;
        next_sword(actor, next);
    } else if (buffer & (1u << SWORD_A)) {
        if (sword_move == SWORD_PRESSURE && pressure_follow(actor, SWORD_A)) return true;
        bool cue = sword_move == SWORD_UP || sword_move == SWORD_SHIELD || sword_move == SWORD_UP_FROM_LOAD;
        next_sword(actor, cue ? SWORD_TO_CHARGE : SWORD_CHARGE_START);
    } else if (buffer & (1u << SWORD_SHEATHE)) {
        finish_sword(actor, 1, blade_sheathe_action(actor));
    } else {
        return false;
    }
    return true;
}

static bool update_sword(Word actor)
{
    if (!sword_active(actor)) {
        if (!FIELD(Word, actor, CB_FORM) || FIELD(uint8_t, actor, PHYSICS_MODE) != 0 ||
            !(FIELD(uint8_t, actor, DRAWN) & 1)) return false;
        unsigned action = FIELD(uint16_t, actor, ACTION_NO);
        for (unsigned i = 0; i < SWORD_MOVE_COUNT; ++i) {
            if (action == sword_motions[i].action) {
                unsigned blend = i == SWORD_CHARGE_CUE || i == SWORD_RUSH ? 8 : 0;
                return bind_sword_blended(actor, (enum SwordMove)i, 0.f, blend);
            }
        }
        return false;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    if (sword_move >= SWORD_TO_SHIELD) {
        if (frame >= sword_motions[sword_move].length) {
            switch (sword_move) {
            case SWORD_TO_SHIELD: next_sword_at(actor, SWORD_SHIELD, 10.f); break;
            case SWORD_TO_CHARGE: next_sword_at(actor, SWORD_CHARGE_START, 28.f); break;
            case SWORD_TO_ROUND: next_sword_at(actor, SWORD_ROUND, 18.f); break;
            case SWORD_TO_VERTICAL: next_sword_at(actor, SWORD_VERTICAL, 7.f); break;
            default: break;
            }
        }
        return true;
    }
    if (charge_stage(sword_move)) return update_sword_charge(actor, frame);
    const struct SwordMotion *motion = &sword_motions[sword_move];
    if (sword_move == SWORD_PRESSURE) step_blade_entry_turn(actor, &sword_pressure_turn, frame);
    update_sword_hit(actor, motion, frame);
    unsigned art_pre = sword_move == SWORD_SHIELD ? 10 : motion->pre;
    if (in_input_window(frame, motion->follow_start, 0, art_pre))
        buffer_hunter_art(actor, &sword_art_slot);
    read_sword_commands(actor, motion, frame);
    if (!commit_sword_command(actor, motion, frame) && frame >= motion->length)
        finish_sword(actor, 1, 0);
    return true;
}

/* The blade is active from F59. Shell002 and its discharge sound use
 * the same post-motion clock as the release click and the F85 cue. */
static void commit_pressure_phial(Word actor)
{
    if (pressure_burst_pending && sword_move == SWORD_PRESSURE && sword_active(actor) &&
            FIELD(float, actor, MAIN_FRAME) >= 64.f) {
        pressure_burst_pending = false;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] Shell002 MOT118 F%.2f", (double)FIELD(float, actor, MAIN_FRAME));
#endif
        spawn_positioned_phial(actor, 100.f, 150.f, PHIAL_HIGH_PRESSURE);
    }
}
