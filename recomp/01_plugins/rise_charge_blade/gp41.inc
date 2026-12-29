/* Ascendance wpEX09_00_041. All gates use animation time, not wall time.
 * Keep GU axe damage rows separate from the donor's collision set IDs. */
static bool gp41_update(Word actor, float frame)
{
    static const struct WeaponHit contacts[] = {
        {45,54,30,19}, {74,84,21,18}, {119,130,46,20}
    };
    ex_hits(actor,frame,contacts,3,3);
    if (frame<154.f && !weapon_commands_suppressed(actor) && FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50) {
        uint16_t facing=FIELD(uint16_t,actor,HEADING);
        uint16_t goal=action_input_heading_from(actor,ex.entry_yaw);
        int speed=(int)(cb_passive_step(actor)*(16384.f/24.f)+.5f);
        face_heading(actor,facing+limit_blade_turn((int16_t)(goal-facing),speed));
    }
    if (frame<20.f) return false;
    bool first=frame<114.f, second=frame>=158.f;
    if (!first && !second) ex.keys &= EXP_XA;
    ex_commands(actor,frame,20,0);
    if (weapon_commands_suppressed(actor)) {
        ex.art=NO_ART_SLOT;
        return false;
    }
    if (!first && !second) ex.keys &= EXP_XA;
    if (frame<65.f) ex.keys &= ~BUTTON_B;
    if (FIELD(uint16_t,actor,HUNTER_PRESSED)&BUTTON_X) ex.follow_frame=frame;
    unsigned attack=ex.keys&EXP_XA;
    if (frame<105.f || (attack==BUTTON_A && frame<143.f) || (attack==BUTTON_X && frame<158.f))
        ex.keys &= ~EXP_XA;
    if (frame<105.f) ex.chord=(struct CommandChord){0};
    if (frame<201.f) ex.art=NO_ART_SLOT;
    struct HunterArtAction art={0};
    if (frame>=213.f && prepare_hunter_art(actor,&ex.art,&art)) {
        ex_leave(actor);
        ex_turn_art(actor,&art);
        perform_hunter_art(actor,&art);
        return true;
    }
    if (((first && frame>=106.f) || frame>=173.f) && (ex.keys&BUTTON_B) &&
            FIELD(float,actor,ROLL_STAMINA)>=150.f) {
        ex_leave(actor);
        request_rise_roll(actor,ex.heading);
        return true;
    }
    if (((first && frame>=88.f) || frame>=173.f) && (ex.keys&weapon_button())) {
        ex_leave(actor);
        request_action(actor,16,MORPH_TO_SWORD);
        return true;
    }
    if (frame<160.f) return false;
    attack=ex.keys&EXP_XA;
    if (attack==EXP_XA) {
        face_heading(actor,ex.heading);
        if (!expansion_red(actor)) return expansion_start(actor,631);
        if (five_guard_release(actor,0)) return true;
        ex_leave(actor);
        follow_ground_release(actor,RELEASE_SAED,0);
        return true;
    }
    if (waiting_for_chord(actor,&ex.chord)) return false;
    if (attack==BUTTON_A) {
        if (frame<213.f) return start_a_followup(actor);
        ex_leave(actor);
        next_axe_turning(actor,AXE_ELEMENT_ONE,ex.heading);
        return true;
    }
    if (attack==BUTTON_X) {
        bool rush=ex.direction==1 && ex.follow_frame>=162.f;
        if (frame<(rush ? 177.f : 183.f)) return false;
        ex_leave(actor);
        next_axe_turning(actor,rush ? AXE_RUSH : AXE_UP,ex.heading);
        return true;
    }
    if (frame>=213.f && FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50) {
        ex_leave(actor);
        request_action(actor,1,0);
        return true;
    }
    return false;
}
