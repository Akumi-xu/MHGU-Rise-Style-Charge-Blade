static void update_wirefall_flight(Word actor, float frame, unsigned pressed, unsigned held)
{
    bool looping = wiredash.phase == DASH_WIREFALL_LOOP;
    bool ground_loop = looping && wiredash.ground_wirefall;
    bool grounded = hopper_grounded(actor);
    wiredash.release_time += FIELD(float, actor, 0x1c);
    if ((!ground_loop || !grounded) && dash_airborne(actor) &&
        !weapon_commands_suppressed(actor) && !scroll_menu_open()) {
        /* MOT 131 buffers both draws to F30, axe first. Stand MOT 55 checks
           touchdown first, then sword and axe from F0. Air MOT 55 buffers axe F20–40. */
        bool delay_axe = looping && !ground_loop;
        if (wire_air_spirit_or_axe_pressed(pressed, held) && (!delay_axe || frame >= 20.f)) {
            wiredash.follow |= WIRE_FOLLOW_AXE;
            wiredash.wirefall_weapon_yaw = input_heading(actor);
        }
        if (pressed & PAD_X) {
            wiredash.follow |= WIRE_FOLLOW_SWORD;
            wiredash.wirefall_sword_yaw = input_heading(actor);
        }
        bool sword = (wiredash.follow & WIRE_FOLLOW_SWORD) && (looping || frame >= 30.f);
        bool axe = (wiredash.follow & WIRE_FOLLOW_AXE) && frame >= (delay_axe ? 40.f : looping ? 0.f : 30.f);
        unsigned action = 0;
        if (ground_loop && sword) action = AIR_SWORD_SLASH;
        else if (axe) action = AIR_SHEATHED_AXE_ACTION;
        else if (sword) action = AIR_SWORD_SLASH;
        /* A buffered X and weapon draw can have different stick directions.
           Prefer the live stick at dispatch, retaining the tap on release. */
        bool attack_started = false;
        if (action) {
            bool weapon = action != AIR_SWORD_SLASH;
            uint16_t yaw = weapon ? wiredash.wirefall_weapon_yaw : wiredash.wirefall_sword_yaw;
            if (FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50) yaw = input_heading(actor);
            uint16_t old = FIELD(uint16_t, actor, HEADING);
            uint16_t target = FIELD(uint16_t, actor, ADVANCE_TARGET_HEADING);
            face_heading(actor, yaw);
#ifdef RISE_LS_ITEMS
            attack_started = ml_ls_common_jump(actor, weapon);
#else
            attack_started = start_air_follow_from(actor, action, false, true);
#endif
            if (!attack_started) {
                face_heading(actor, old);
                FIELD(uint16_t, actor, ADVANCE_TARGET_HEADING) = target;
            }
        }
        if (attack_started) {
            wiredash.actor = 0;
            return;
        }
    }
    if (grounded) {
        /* Ground 1077/1079 and air 1069/1073 count from the start of MOT 131. */
        float heavy_after = wiredash.ground_wirefall ? 70.f : 80.f;
        wire_touchdown(actor, wiredash.release_time >= heavy_after - .001f ? TOUCH_LARGE : TOUCH_MIDDLE);
    } else if (!looping && frame >= 87.f) {
        dash_stage_blended(actor, DASH_WIREFALL_LOOP, WIREFALL_LOOP_SLOT, wiredash.ground_wirefall ? 10 : 0);
    }
}
