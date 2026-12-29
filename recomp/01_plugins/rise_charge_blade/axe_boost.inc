/* Ascendance wpEX09_00_040. GU action 16:37 hosts the pose only. A new
   press after the early window belongs to the axe, never sword node 4335. */
static void boost_axe_x(Word actor, unsigned direction, uint16_t heading)
{
    if (!direction) next_axe_at_blended(actor,AXE_UP,0.f,8);
    else if (direction == 1) next_axe_turning(actor,AXE_RUSH,heading);
    else {
        next_axe_at_blended(actor,AXE_DOWN,0.f,8);
        if (axe_active(actor) && axe_move==AXE_DOWN) axe_exit_step=direction;
    }
}

/* Keep the selected scroll's four-way moving ED I. Directional X is a
   different, unpaid follow-up and never consults this scroll option. */
static void boost_axe_a(Word actor, unsigned direction, uint16_t heading, float frame)
{
    if (!direction || !expansion_move(actor,0,frame,direction))
        next_axe_turning(actor,AXE_ELEMENT_ONE,heading);
}

/* A successful EX40 guard uses EX44 for both the A and uncharged X+A
   routes. Each can be delayed by keeping A down. Normal guard-load
   retains its separate Radiant counter behavior. */
static bool boost_gp_wait(Word actor)
{
    if (!expansion_start(actor,659)) return false;
    ex.boost_wait=true;
    ex.release_queued=!(FIELD(uint16_t,actor,HUNTER_HELD)&BUTTON_A);
    return true;
}

static void boost_axe_hits(Word actor, float frame)
{
    /* wp09_attack 901/902. Each swing has one GU ID for both capsules.
       No charge, attached paid phial or Rapid Morph multiplier. */
    static const struct WeaponHit swings[] = {{80,92,65,19},{114,121,78,20}};
    if (morph_hit_live && boost_axe.hits) {
        const struct WeaponHit *last=swings+boost_axe.hits-1;
        if (frame>=last->end) close_morph_hit(actor);
        else if (frame>=103.f && saw_buff_active(actor))
            update_saw_hit(actor,morph_hit_id,true,last->row,BUTTON_A,false);
    }
    while (boost_axe.hits<2 && frame>=swings[boost_axe.hits].start) {
        const struct WeaponHit *hit=swings+boost_axe.hits++;
        if (frame>=hit->end) continue;
        close_morph_hit(actor);
        morph_hit_id=start_weapon_hit(actor,hit,3,frame);
        Word sizes=FIELD(Word,actor,0x30a4);
        if (sizes && FIELD(Word,sizes,0x54)==CB_AXE_BOOST_HTS_SIZE)
            FIELD(Word,actor,0x30a8)=19;
        FIELD(float,actor,WEAPON_HIT_DELAY)=0.f;
        FIELD(uint8_t,actor,HIT_ENABLE)=1;
        morph_hit_live=true;
    }
}

static void end_boost_axe(Word actor)
{
    close_morph_hit(actor);
    morph_actor=0;
    morph_buffer=0;
    morph_link=(struct InputLink){0};
    morph_art_slot=NO_ART_SLOT;
}

static void read_boost_axe_commands(Word actor, float frame)
{
    /* ZL suppresses the weapon buttons, but owns a valid Switch Skill
       Swap / Silkbind request. L, menus and dead slots own neither. */
    if (!cb_wire_input_open(actor)) {
        morph_link=(struct InputLink){0};
        morph_buffer=0;
        morph_art_slot=NO_ART_SLOT;
        return;
    }
    if (frame<98.f) return;
    if (frame>=99.f) buffer_hunter_art(actor,&morph_art_slot);
    if (cb_sample.blocked || weapon_commands_suppressed(actor)) {
        morph_link=(struct InputLink){0};
        morph_buffer=0;
        return;
    }
    unsigned pressed=cb_ground_press(actor);
    if (pressed&BUTTON_B) {
        morph_evade_heading=action_input_heading(actor);
        morph_buffer|=1u<<MORPH_EVADE;
    }
    if (frame<99.f) return;
    if (pressed&weapon_button()) morph_buffer|=1u<<MORPH_REVERSE;
    if (frame>=189.f && sheathe_requested(actor)) morph_buffer|=1u<<MORPH_SHEATHE;
    unsigned edge=pressed&EXP_XA;
    unsigned paired=link_keys(actor,&morph_link,edge,0);
    if (edge && (paired&EXP_XA)==EXP_XA) {
        consume_link(&morph_link,&morph_buffer);
        morph_buffer&=~((1u<<MORPH_X)|(1u<<MORPH_A));
        morph_buffer|=1u<<MORPH_COMBO;
        morph_release_turn=release_input_turn(actor);
        return;
    }
    if (edge && !(morph_buffer&(1u<<MORPH_COMBO))) {
        unsigned single=1u<<((edge&BUTTON_X) ? MORPH_X : MORPH_A);
        morph_buffer&=~((1u<<MORPH_X)|(1u<<MORPH_A));
        morph_buffer|=single;
        link_single(&morph_link,edge,single);
        boost_axe.pressed=frame;
        boost_axe.heading=FIELD(uint16_t,actor,HEADING);
        boost_axe.direction=0;
    }
    if (frame<=boost_axe.pressed+4.f && FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50) {
        boost_axe.heading=action_input_heading(actor);
        boost_axe.direction=ex_direction_from(actor,boost_axe.heading);
    }
}

static bool commit_boost_axe_command(Word actor, float frame)
{
    unsigned pending=morph_buffer;
    if (frame>=140.f && (pending&(1u<<MORPH_EVADE)) && FIELD(float,actor,ROLL_STAMINA)>=150.f) {
        end_boost_axe(actor);
        request_rise_roll(actor,morph_evade_heading);
        return true;
    }
    if (frame>=133.f && (pending&(1u<<MORPH_REVERSE))) {
        /* This is the same GU carrier. Bind the new clip explicitly so
           neither scroll can accidentally continue on EX40's timeline. */
        end_boost_axe(actor);
        if (!bind_morph(actor,MORPH_TO_SWORD,initial_morph_slot(actor,true),8))
            request_action(actor,1,0);
        return true;
    }
    if (frame>=134.f && (pending&(1u<<MORPH_COMBO))) {
        end_boost_axe(actor);
        if (!expansion_red(actor) || !start_aimed_full_release(actor,morph_release_turn))
            follow_ground_release(actor,RELEASE_AXE_CUE,morph_release_turn);
        return true;
    }
    if (frame<140.f) return false;
    struct HunterArtAction art={0};
    if (prepare_hunter_art(actor,&morph_art_slot,&art)) {
        end_boost_axe(actor);
        perform_hunter_art(actor,&art);
        return true;
    }
    if (pending&((1u<<MORPH_X)|(1u<<MORPH_A))) {
        if (link_waiting(actor,&morph_link,pending) && !blade_exit_due(actor,frame,BOOST_AXE_END))
            return false;
        end_boost_axe(actor);
        if (pending&(1u<<MORPH_X)) boost_axe_x(actor,boost_axe.direction,boost_axe.heading);
        else boost_axe_a(actor,boost_axe.direction,boost_axe.heading,frame);
        return true;
    }
    if (pending&(1u<<MORPH_SHEATHE)) {
        end_boost_axe(actor);
        request_action(actor,1,blade_sheathe_action(actor));
        return true;
    }
    return false;
}

static void update_axe_boost(Word actor, float frame)
{
    bool blocked=weapon_commands_suppressed(actor) || !cb_ground_sample_valid(actor) || cb_sample.blocked;
    if (!blocked && frame<119.f && FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50) {
        uint16_t facing=FIELD(uint16_t,actor,HEADING);
        uint16_t goal=action_input_heading_from(actor,boost_axe.entry);
        int speed=(int)(cb_passive_step(actor)*(16384.f/24.f)+.5f);
        face_heading(actor,facing+limit_blade_turn((int16_t)(goal-facing),speed));
    }
    boost_axe_hits(actor,frame);
    read_boost_axe_commands(actor,frame);
    if (commit_boost_axe_command(actor,frame)) return;
    if (blade_exit_due(actor,frame,BOOST_AXE_END) ||
        (!blocked && frame>=189.f && FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50)) {
        end_boost_axe(actor);
        if (!cb_finish_form(actor,3987,0)) request_action(actor,1,0);
    }
}
