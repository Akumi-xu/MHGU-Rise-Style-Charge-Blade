static bool start_wirefall(Word actor, bool ground, bool front_hit);

static bool try_wirefall(Word actor)
{
    if (FIELD(uint16_t, actor, ACTION_GROUP) != 64) return false;
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    unsigned physics = FIELD(uint8_t, actor, PHYSICS_MODE);
    bool ground = physics != 2;
    bool front_hit = action == 2 || action == 4 || action == 119;
    if (action == 4 || action == 5) {
        if (ground) {
            if (physics != 4 || FIELD(uint8_t, actor, DAMAGE_ACTION_PHASE) != 2 ||
                FIELD(uint16_t, actor, MAIN_MOTION) != (front_hit ? 0x106 : 0x109)) return false;
        } else {
            if (hopper_grounded(actor)) return false;
            /* Rise nodes 380/388 open at air-loop F0, after the launch.
               GU also switches clips inside the same damage action. */
            if (FIELD(uint8_t, actor, DAMAGE_ACTION_PHASE) != 1 ||
                FIELD(uint16_t, actor, MAIN_MOTION) != (front_hit ? 0x10e : 0x114)) return false;
        }
    } else if (action == 25) {
        /* Arzuros's running hit selects GU's travelling knockdown. Its
           launch is still MOT5, followed by the tumble and get-up carriers. */
        unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
        unsigned phase = FIELD(uint8_t, actor, DAMAGE_ACTION_PHASE);
        if (!rise_tumble_window(physics, phase, motion)) return false;
        front_hit = true;
    } else {
        const struct WireRecoveryMotion *motion = wirefall_recovery_motion(actor);
        if (!motion) return false;
        float frame = FIELD(float, actor, MAIN_FRAME);
        if (frame < motion->first_frame || frame >= motion->end_frame) return false;
    }
#ifdef RISE_WIREFALL_SELECT
    if (!RISE_WIREFALL_SELECT(actor,action,physics,&ground,&front_hit)) return false;
#endif
    return start_wirefall(actor, ground, front_hit);
}

static bool start_wirefall(Word actor, bool ground, bool front_hit)
{
#ifdef RISE_LS_ITEMS
    unsigned bug = ml_ls_common_bug(actor) ? 0 : WIREBUG_COUNT;
#else
    unsigned bug = available_bug();
#endif
    static const unsigned clips[] = {WIREFALL_CAST_SLOT, WIREFALL_FLIGHT_SLOT, WIREFALL_LOOP_SLOT,
        314, 315, 316, 317, 318};
    if (bug >= WIREBUG_COUNT || !contains_motion_set(actor, clips, sizeof(clips) / sizeof(*clips))) return false;
    /* With a neutral stick, escape away from the blow in both variants. */
    uint16_t heading = input_heading(actor);
    wiredash.wirefall_wait_stick = FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50;
    if (front_hit && FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50) heading += 32768u;
    stop_wirefall_recovery_clock(actor);
    wiredash.gravity = FIELD(float, actor, GRAVITY);
    request_action(actor, 16, SCROLL_ACTION);
    if (!is_action(actor, 16, SCROLL_ACTION)) return false;
    wiredash.actor = actor;
    wiredash.airborne = true;
    wiredash.ground_wirefall = ground;
    wiredash.release_time = 0.f;
    if (!dash_stage(actor, DASH_WIREFALL_CAST, WIREFALL_CAST_SLOT) || !dash_bound(actor)) {
        wiredash.actor = 0;
        return false;
    }
    call(0x2a2560, actor, 0, 0, 0);
    face_heading(actor, heading);
    /* Stand and air MOT 130 share their costs but have distinct start impulses. */
    if (ground) hopper_impulse(actor, 1.f, 5.f, -.1f);
    else hopper_impulse(actor, 5.f, 7.f, -.3f);
    /* EscapeMutekiTimer type 1 is 24 frames in PlayerUserDataQuestCommon. */
    typedef void (__attribute__((pcs("aapcs-vfp"))) *SetInvulnerability)(Word, Word, float);
    ((SetInvulnerability)(uintptr_t)(base + 0x2a6760))(actor, 1, 24.f);
    /* One successful wirefall pays once, even at a fractional action step. */
    typedef void (__attribute__((pcs("aapcs-vfp"))) *EscapeCost)(Word, Word, float);
    ((EscapeCost)(uintptr_t)(base + 0x2a5ebc))(actor, 0, -150.f);
#ifdef RISE_LS_ITEMS
    ml_ls_common_spend(actor, 960, 1);
#else
    book_session.wirefall_mask |= 1u << bug;
    book_session.remaining[bug] = book_session.duration[bug] = 960.f;
#endif
#ifdef RISE_LS_ITEMS
    forge_log(1, "[rise-ls] wirefall %s", ground ? "ground" : "air");
#else
    forge_log(1, "[rise-cb] wirefall %s bug %u", ground ? "ground" : "air", bug);
#endif
    return true;
}

static void wirefall_cast_steer(Word actor, float frame)
{
    /* ZL+B is read before GU updates the hunter's stick. Catch a
       simultaneous tilt without reopening steering throughout MOT130. */
    if (wiredash.wirefall_wait_stick && frame <= 2.f &&
        FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50) {
        wiredash.wirefall_wait_stick = false;
        uint16_t yaw = input_heading(actor);
        face_heading(actor, yaw);
        float speed = wire_length(FIELD(float, actor, VELOCITY), 0.f, FIELD(float, actor, VELOCITY + 8));
        FIELD(float, actor, VELOCITY) = hopper_sine(yaw) * speed;
        FIELD(float, actor, VELOCITY + 8) = hopper_sine(yaw + 16384u) * speed;
    }
}
