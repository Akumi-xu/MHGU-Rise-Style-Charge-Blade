/* Observe the GU damage carrier, never request a transition out of it.
 * The final pose can be shared by unrelated actions. Only a known group,
 * phase, clip, physics and (for normal get-up) previous action may carry a key. */
enum { CB_NATIVE_GETUP = 0xffff, CB_RECENT_INPUT = 4 };
struct CbHitTail {
    Word actor, held_edge, pressed_down, weapon;
    unsigned action, motion, node, sample;
    uint8_t area, phase, physics;
    bool drawn, sword, shared, sampled, saw_x;
    float age[4], frame;
};
static struct CbHitTail cb_tail;
static Word cb_hit_owner;

static unsigned cb_recovery_node(unsigned action, unsigned phase, unsigned physics,
    unsigned motion, bool drawn, unsigned previous)
{
    if (physics == 4) {
        if (phase == 3 && ((action == 25 && motion == 285) || (action == 36 && motion == 287)))
            return CB_NATIVE_GETUP;
        if (phase != 1) return 0;
        if (action == 119 && previous == 4 && motion == 263) return drawn ? 378 : 377;
        if (action == 120 && previous == 5 && motion == 272) return drawn ? 387 : 386;
        return 0;
    }
    if (physics) return 0;
    if (phase == 1) {
        if (action == 0 && (motion == 256 || motion == 257 || (drawn && motion == 0x5c9)))
            return drawn ? 328 : 327;
        if (action == 1 && (motion == 257 || (drawn && motion == 0x5c9)))
            return drawn ? 329 : 334;
        if ((action == 21 || action == 22) && motion == 26 && !drawn) return CB_NATIVE_GETUP;
        if (action == 18 && motion == 283) return CB_NATIVE_GETUP;
    }
    if (phase == 2) {
        if (action == 2 && motion == 272) return drawn ? 581 : 578;
        if (action == 3 && motion == 263) return drawn ? 586 : 583;
        if ((action == 80 || (action >= 12 && action <= 15)) && motion == 268)
            return drawn ? 1132 : 1131;
    }
    if (phase == 3 && motion == 282) {
        if (action == 16) return drawn ? 1139 : 1138;
        if (action == 17) return drawn ? 1149 : 1147;
    }
    return 0;
}

/* Time each physical edge independently. A late second button must not
 * refresh an old press or inherit its remaining fraction of a frame. */
static void cb_recovery_sample(struct CbHitTail *tail, Word buttons, Word press, Word weapon, float dt)
{
    const Word pads[] = { PAD_X, PAD_A, PAD_B, weapon };
    /* A repeated pad report cannot give a held edge a second lifetime.
     * Age and release are independent, including the fractional last step. */
    Word down = buttons & press & ~tail->pressed_down;
    tail->pressed_down = (tail->pressed_down | press) & buttons;
    if (down & PAD_X) tail->saw_x = true;
    for (unsigned i = 0; i < 4; ++i) {
        Word key = pads[i];
        if (down & key) {
            tail->age[i] = 0.f;
            tail->held_edge |= key;
        } else if (tail->held_edge & key) {
            tail->age[i] += dt;
            if (!(buttons & key) || tail->age[i] >= CB_RECENT_INPUT) tail->held_edge &= ~key;
        }
    }
}

/* Some GU damage phases omit the weapon reader. Use the pose as well as
 * the hunter sample, so an advancing recovery still spends simulation time. */
static void cb_hit_tail_tick(struct CbHitTail *tail, unsigned sample, float frame,
                             Word held, Word fresh, float dt)
{
    if (tail->sampled && tail->sample == sample && tail->frame == frame) return;
    tail->sampled = true;
    tail->sample = sample;
    tail->frame = frame;
    cb_recovery_sample(tail,held,fresh,tail->weapon,dt);
}

/* GU may have accepted a held guard before the last attack or evade was
 * pressed. Only that confirmed sword Raise can supply a guard modifier.
 * A preceding face button still needs its own unexpired, held edge. */
static Word cb_recovery_keys(const struct CbHitTail *tail, Word held, Word fresh, bool raise)
{
    Word mask = PAD_X | PAD_A | PAD_B | tail->weapon;
    Word keys = (tail->held_edge | (fresh & ~tail->pressed_down)) & held & mask;
    if (raise && keys && tail->drawn && tail->sword) keys |= held & tail->weapon;
    return keys;
}

static unsigned cb_recovery_frames(unsigned action, unsigned phase, unsigned physics,
    unsigned motion, bool drawn, unsigned previous)
{
    unsigned node = cb_recovery_node(action,phase,physics,motion,drawn,previous);
    const struct CbFsmEdge *end = cb_end(node);
    return end && end->to == 360 ? end->cut : 0;
}

static const struct CbFsmEdge *cb_recovery_pick(Word keys, Word weapon, unsigned source,
                                                bool shared, bool moving, bool roll)
{
    if (source == 1) {
        /* The sheathed node checks the two draws before a roll. */
        if ((keys & weapon) && (!shared || (keys & (PAD_X|PAD_A)) == (PAD_X|PAD_A)))
            return cb_command(1,22);
        if (keys & PAD_X) return cb_command(1,21);
        return roll && (keys & PAD_B) ? cb_command(1,24) : 0;
    }
    unsigned normalized = (keys & PAD_X ? BUTTON_X : 0) | (keys & PAD_A ? BUTTON_A : 0) |
        (keys & PAD_B ? BUTTON_B : 0) | (keys & weapon ? HUNTER_R : 0);
    return cb_ground_pick(source,normalized,normalized,HUNTER_R,moving,roll);
}

/* GU may transfer a held weapon button straight to 32:0 before the
 * ground reader can see the rest of a fresh chord. Only pass commands
 * also legal on the first pose of the Raise. Never repeat the raise. */
static const struct CbFsmEdge *cb_raise_follow(Word keys,Word weapon,bool roll)
{
    if (!(keys & weapon)) return 0;
    const struct CbFsmEdge *e = cb_recovery_pick(keys,weapon,241,false,false,roll);
    if (!e || (e->cmd != 6 && e->cmd != 5 && e->cmd != 24)) return 0;
    return cb_due(cb_command(231,e->cmd),0.f) ? e : 0;
}

static void cb_abandon_links(Word actor)
{
    /* Effect clocks, released shells, charges and damage are owned elsewhere.
     * Drop only decisions which have not crossed an action boundary. */
    if (cb_ground_entry.actor == actor) cb_ground_entry.actor = 0;
    if (cb_guard_entry.actor == actor) cb_guard_entry.actor = 0;
    cb_stow.actor = 0;
    cb_field_pending.actor = 0;
    if (drawn_walk.entry_actor == actor) {
        drawn_walk.entry_actor = 0;
        drawn_walk.walk_entry = 0;
    }
    if (roll_pending_actor == actor) roll_pending_actor = 0;
    if (guard_link.actor == actor) guard_link.actor = 0;
    if (scroll_pair_actor == actor) {
        scroll_pair_actor = 0;
        scroll_idle_art = NO_ART_SLOT;
    }
    if (airdash_combo_actor == actor) airdash_combo_actor = 0;
    reset_guard_boost(actor);
    saed_chord_age = 0.f;
    dash_sheathe = false;
    if (cb_sample.actor == actor) cb_sample.used = true;
}

static bool cb_resume_from_hit(Word actor, const struct CbHitTail *tail, Word keys)
{
    if (tail->node != CB_NATIVE_GETUP) {
        const struct CbFsmEdge *end = cb_end(tail->node);
        if (!end || end->to != 360 || !cb_route(360,CB_FSM_AUTO,-1,345)) return false;
    }
    bool drawn = tail->drawn, sword = tail->sword, moving = FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50;
    unsigned source = !drawn ? 1 : sword ? 241 : moving ? 3989 : 3987;
    bool roll = FIELD(float,actor,ROLL_STAMINA) >= 150.f && can_rise_roll(actor);
    const struct CbFsmEdge *e = cb_recovery_pick(keys,cb_weapon_pad(),source,shared_weapon_r,moving,roll);
    if (!e) {
        if (!drawn) return moving && cb_field_resume(actor,1,0.f);
        if (!cb_can_walk(actor)) return false;
        cb_request_walk(actor,cb_walk(sword ? 241 : 3987));
        return true;
    }
    if (!cb_due(e,0.f)) return false;
    if (e->cmd == 24 && !drawn) {
        request_rise_roll(actor,action_input_heading(actor));
    } else if (!drawn) {
        return begin_ground_draw(actor,e->cmd == 22 ? ROLL_DRAW_AXE :
            moving ? ROLL_DRAW_SWORD : ROLL_DRAW_READY,input_heading(actor));
    } else return cb_ready_action(actor,source,e);
    return true;
}

static void cb_end_inputs(void)
{
    cb_tail = (struct CbHitTail){0};
    cb_hit_owner = 0;
    ordinary_guard.stale_hit_x = false;
    cb_wire_request.remaining = 0.f;
    cb_field_pending.actor = 0;
    cb_fall.actor = cb_stow.actor = cb_sample.actor = cb_ground_entry.actor = cb_kan.actor = 0;
    cb_guard_entry.actor = 0;
    boost_window = (struct BoostWindow){0};
    input_actor = 0;
    dash_sheathe = false;
    saed_chord_age = 0.f;
    scroll_pair_actor = 0;
    scroll_idle_art = NO_ART_SLOT;
}

/* Called once after GU has updated the actor. A direct transition to an item,
 * guard, wirefall, ailment, move or new hit has priority over this handoff. */
static void cb_hit_update(Word actor)
{
    unsigned group = FIELD(uint16_t,actor,ACTION_GROUP);
    unsigned action = FIELD(uint16_t,actor,ACTION_NO);
    unsigned area = FIELD(uint8_t,actor,ROLL_AREA);
    Word stage = FIELD(Word,base,0x188ca48);
    if (area == 0xff || group >= 512 || (group == 1 && (action == 112 || action == 113)) ||
        (stage && FIELD(uint8_t,stage,0x4a) != 0xff && !(FIELD(Word,actor,0xc) & 0x800))) {
        cb_end_inputs();
        return;
    }
    if (group != 64 && !cb_hit_owner) return;
    bool first = group == 64 && cb_hit_owner != actor;
    if (first) cb_abandon_links(actor);
    cb_hit_owner = group == 64 ? actor : 0;
    Word pad = gameplay_pad();
    Word held = pad ? FIELD(Word,pad,PAD_HELD) : 0;
    Word fresh = pad ? FIELD(Word,pad,PAD_PRESSED) : 0;
    float dt = cb_passive_step(actor);
    if (!pad || !dt || (held & (PAD_L | PAD_ZL | PAD_Y)) ||
        scroll_menu_open() || forge_graphics_isMenuOpen() || radial_owns_input(actor) ||
        FIELD(uint8_t,actor,0x31e0)) {
        cb_tail.actor = 0;
        return;
    }
    bool drawn = (FIELD(uint8_t,actor,DRAWN) & 1) != 0, sword = FIELD(Word,actor,CB_FORM) != 0;
    Word weapon = cb_weapon_pad();
    bool same = cb_tail.actor == actor && cb_tail.area == area && cb_tail.drawn == drawn &&
        cb_tail.sword == sword && cb_tail.weapon == weapon && cb_tail.shared == shared_weapon_r;
    unsigned physics = FIELD(uint8_t,actor,PHYSICS_MODE);
    float frame = FIELD(float,actor,MAIN_FRAME);
    if (group != 64) {
        cb_tail.actor = 0;
        if (!same || (group != 1 && group != 32) || action || physics || frame > dt + .01f ||
            FIELD(uint16_t,actor,PREVIOUS_ACTION_GROUP) != 64 ||
            FIELD(uint16_t,actor,PREVIOUS_ACTION_NO) != cb_tail.action ||
            (FIELD(Word,actor,0x2514) & 0x400) || (drawn && (held & cb_boost_pad()))) return;
        Word mask = PAD_X | PAD_A | PAD_B | weapon;
        Word keys = cb_recovery_keys(&cb_tail,held,fresh,group == 32);
#ifdef CB_TRACE_FSM
        obs_line(actor,'j',cb_tail.node,keys,frame);
#endif
        if (group == 32) {
            if (!drawn || !sword || !(held & weapon) || !ordinary_guard_bound(actor) ||
                ordinary_guard.phase != GUARD_RAISE) return;
            /* GU table 49 can still request the pre-guard X a few updates
             * later. Mark just this Raise if the original X was discarded. */
            ordinary_guard.stale_hit_x = cb_tail.saw_x && !(keys & PAD_X);
            if (!(keys & weapon)) return;
            bool roll = FIELD(float,actor,ROLL_STAMINA) >= 150.f && can_rise_roll(actor);
            const struct CbFsmEdge *e = cb_raise_follow(keys,weapon,roll);
            if (e && cb_ready_action(actor,241,e) && !is_action(actor,32,0)) {
                ordinary_guard.actor = 0;
                cb_sample.used = true;
            } else cb_aim_raise(actor,cb_route_turn(actor,cb_command(241,31)));
            return;
        }
        /* While sheathed, R by itself can be a sprint. An old attack
         * must neither turn into a draw nor be renewed by that sprint. */
        if (!keys && (held & (drawn ? mask : mask & ~cb_dash_pad()))) return;
        if (cb_resume_from_hit(actor,&cb_tail,keys)) {
            cb_sample.used = true;
            forge_log(1,"[rise-cb] recovery input accepted");
        }
        return;
    }
    unsigned motion = FIELD(uint16_t,actor,MAIN_MOTION);
    unsigned phase = FIELD(uint8_t,actor,DAMAGE_ACTION_PHASE);
    unsigned prev = FIELD(uint16_t,actor,PREVIOUS_ACTION_GROUP) == 64 ?
        FIELD(uint16_t,actor,PREVIOUS_ACTION_NO) : 0;
    unsigned node = cb_recovery_node(action,phase,physics,motion,drawn,prev);
    if (!node) {
        cb_tail.actor = 0;
        return;
    }
    if (!same || first || cb_tail.node != node || cb_tail.action != action || cb_tail.motion != motion ||
        cb_tail.phase != phase || cb_tail.physics != physics || frame + .01f < cb_tail.frame)
        cb_tail = (struct CbHitTail){.actor=actor,.action=action,.motion=motion,.node=node,
            .area=area,.phase=phase,.physics=physics,.drawn=drawn,.sword=sword,
            .weapon=weapon,.shared=shared_weapon_r};
    cb_hit_tail_tick(&cb_tail,cb_sample.serial,frame,held,first ? 0 : fresh,dt);
}
