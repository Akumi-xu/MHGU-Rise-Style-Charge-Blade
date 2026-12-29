/* MOT10 -> 278 -> MOT14 / MOT15. Keep the current roll action and
 * change only the body clip. Starting another action 1:6 here would debit
 * stamina twice and re-arm the roll's invulnerability. */
static struct {
    unsigned area;
    uint16_t from, facing;
    bool repeat;
} cb_stride;

static bool cb_begin_roll_step(Word actor,float frame)
{
    if (roll_follow_frame < 0.f || frame < 35.f || roll_follow_frame >= 36.f ||
        !cb_can_walk(actor) || roll_pending_actor == actor) return false;
    uint16_t facing = FIELD(uint16_t,actor,HEADING);
    unsigned node = cb_roll_path(roll_follow_frame,frame,(int16_t)(input_heading(actor)-facing));
    if (!node) return false;
    unsigned slot = node == 277 ? CB_ROLL_REVERSE : CB_ROLL_STEP;
    if (!contains_motion_set(actor,&slot,1) || (node == 277 && !find_root_turn(slot))) return false;
    const struct CbFsmEdge *edge = cb_route(245,CB_FSM_STICK,3,278);
    unsigned alias = private_motion_slot(actor,slot);
    float first = frame > edge->begin ? frame-edge->begin : 0.f;
    if (!play_blade_motion_blended(actor,alias,first,1.f,edge->blend)) return false;
    roll_slot = alias;
    cb_stride.area = FIELD(uint8_t,actor,ROLL_AREA);
    cb_stride.from = cb_stride.facing = facing;
    cb_stride.repeat = false;
    roll_follow_frame = 0.f;
    /* Switching nodes invalidates the old queue. An X tapped and released
     * on MOT10 F26 did not survive the pivot in the original recording.
     * Read this tick once on the new node so a load on F0 is not lost. */
    roll_commands = 0;
    roll_link = (struct InputLink){0};
    roll_art = NO_ART_SLOT;
    read_roll_commands(actor,cb_roll_windows(true,node == 277 ? 5 : 4),first,true);
    return true;
}

/* Apply the original root deltas at the blend weight of each source
 * sample. Steam MOT15 is at -169.2 degrees on F24 when the stick is
 * released, despite a raw curve ending at -180. Steering resumes at
 * F26 on the pivot and F10 on the straight step. */
static void cb_steer_roll_step(Word actor,unsigned node,float frame)
{
    float unlock = node == 277 ? 26.f : 10.f;
    if (node == 277 && roll_follow_frame < unlock) {
        const struct RootTurnTrack *track = find_root_turn(CB_ROLL_REVERSE);
        float turn = root_turn_at(track,frame);
        for (unsigned i=1; i<10 && frame>i-1; ++i) {
            float t=i*.1f;
            float end=frame<i ? frame : i;
            turn -= (root_turn_at(track,end)-root_turn_at(track,i-1))*(1.f-t*t*(3.f-2.f*t));
        }
        cb_stride.facing = cb_stride.from + (int)(turn < 0.f ? turn-.5f : turn+.5f);
    }
    float since = roll_follow_frame > unlock ? roll_follow_frame : unlock;
    if (frame > since && cb_can_walk(actor)) {
        int turn = (int16_t)(input_heading(actor)-cb_stride.facing);
        /* 0.09 rad per source frame, including fractional simulation steps. */
        cb_stride.facing += limit_blade_turn(turn,(int)((frame-since)*938.734f+.5f));
    }
    face_heading(actor,cb_stride.facing);
}

static void cb_update_roll_step(Word actor,const struct RollFollowWindows *w,float frame)
{
    if (cb_stride.area != FIELD(uint8_t,actor,ROLL_AREA) || frame < roll_follow_frame) {
        roll_actor = 0;
        return;
    }
    cb_steer_roll_step(actor,w->node,frame);
    roll_follow_frame = frame;
    const struct CbFsmEdge *repeat = cb_command(w->node,24);
    bool enabled = cb_ground_sample_valid(actor) && !weapon_commands_suppressed(actor) &&
        !scroll_menu_open() && !forge_graphics_isMenuOpen();
    if (!enabled) cb_stride.repeat = false;
    else if ((FIELD(uint16_t,actor,HUNTER_PRESSED)&BUTTON_B) && cb_open(repeat,frame))
        cb_stride.repeat = true;
    if (cb_stride.repeat && cb_due(repeat,frame)) {
        cb_stride.repeat = false;
        if (FIELD(float,actor,ROLL_STAMINA)>=150.f && roll_pending_actor!=actor) {
            uint16_t target = input_heading(actor);
            roll_actor = 0;
            prepare_rise_roll(actor,target,false);
            roll_pending_repeat = true;
            request_action(actor,1,6);
            return;
        }
    }
    read_roll_commands(actor,w,frame,true);
    /* Do not turn back to the heading from the middle of MOT15 when a
     * short X was queued and the player has released the stick. */
    roll_attack_heading = action_input_heading(actor);
    if (commit_roll_follow(actor,w,frame,true)) return;
    const struct CbFsmEdge *loop = cb_end(w->node);
    if (frame + .015625f < loop->cut) return;
    roll_actor = 0;
    cb_request_walk(actor,loop);
}
