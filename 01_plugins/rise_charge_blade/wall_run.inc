/* 1:30 is GU's attached climb action. Its wall collision pass refreshes
 * the contact bit and the surface normal on every simulation step. */
enum WallDirection { WALL_UP, WALL_LEFT, WALL_RIGHT, WALL_UP_LEFT, WALL_UP_RIGHT };
static Call native_wall_climb;
static Word wall_release_actor;
#ifndef RISE_LS_ITEMS
static Word wall_pose_actor;
#endif
static struct {
    Word actor;
    unsigned area, alias, source;
    enum WallDirection direction;
    float previous, origin_x, origin_z, intended_x, intended_z, blocked_time;
    bool roll_buffer;
} wall_runner;

static bool climbable_contact(Word actor)
{
    return (FIELD(Word, actor, 0x2770) & 0x40) != 0;
}

static bool wall_run_carries_weapon(Word actor)
{
    if (!actor || (FIELD(uint8_t, actor, DRAWN) & 1) ||
        FIELD(uint8_t, actor, ROLL_AREA) != wall_runner.area) return false;
#ifndef RISE_LS_ITEMS
    /* The native vine grab can take over the action a frame before it
       replaces the private wall motion. Keep that motion's back mount. */
    if (actor == wall_pose_actor && FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + wall_runner.alias &&
        (is_action(actor, 1, 9) || is_action(actor, 1, 10) || is_action(actor, 1, 11)))
        return true;
#endif
    /* The private wall clips reuse weapon-mode carrier IDs, while the
     * source wall actions carry both parts on the hunter's back. */
    return actor == wall_runner.actor && wall_runner.source &&
        (is_action(actor, 1, 30) || is_action(actor, 1, 140));
}

static bool wall_loop_active(Word actor)
{
    return actor && wall_runner.actor == actor && is_action(actor, 1, 30) &&
        wall_runner.source >= 407 && wall_runner.source <= 415 && (wall_runner.source & 1);
}

static enum WallDirection wall_direction(Word actor)
{
    int angle = (int16_t)(input_heading(actor) - FIELD(uint16_t, actor, HEADING));
    if (angle > 12288) return WALL_LEFT;
    if (angle < -12288) return WALL_RIGHT;
    if (angle > 4096) return WALL_UP_LEFT;
    if (angle < -4096) return WALL_UP_RIGHT;
    return WALL_UP;
}

static bool wall_motion(Word actor, unsigned source)
{
    if (!contains_motion_set(actor, &source, 1)) return false;
    unsigned slot = private_motion_slot(actor, source);
    /* Blend the grip into the wall entry and the running stride into a turn. */
    unsigned blend = source >= 416 && source <= 424 ? (source <= 417 ? 6 : 8) : 0;
#ifndef RISE_LS_ITEMS
    if ((wall_runner.source == 416 || wall_runner.source == 417) &&
        source >= 408 && source <= 414 && !(source & 1))
        blend = 6;
    if ((wall_runner.source == 421 && source == 411) ||
        (wall_runner.source == 422 && source == 409))
        blend = 6;
#endif
    if (!play_blade_motion_blended(actor, slot, 0.f, 1.f, blend)) return false;
    wall_runner.alias = slot;
    wall_runner.previous = 0.f;
    wall_runner.source = source;
#ifndef RISE_LS_ITEMS
    wall_pose_actor = actor;
#endif
    return true;
}

static float wall_sample(const struct WallRunRoot *clip, float frame, unsigned axis)
{
    if (!(frame > 0.f)) frame = 0.f;
    if (frame >= clip->end) return wall_run_root[clip->offset + clip->end][axis];
    unsigned whole = (unsigned)frame;
    const float (*points)[2] = wall_run_root + clip->offset + whole;
    return points[0][axis] + (points[1][axis] - points[0][axis]) * (frame - whole);
}

static bool wall_travel(Word actor, float frame)
{
    float x = FIELD(float, actor, 0x40), z = FIELD(float, actor, 0x48);
    float want_x = wall_runner.intended_x, want_z = wall_runner.intended_z;
    float distance_sq = want_x * want_x + want_z * want_z;
    /* At an inside corner GU may still see the vine straight ahead while
     * clipping all lateral travel. Hand back to the vine at that boundary. */
    if (distance_sq > 1.f && (x - wall_runner.origin_x) * want_x +
            (z - wall_runner.origin_z) * want_z < .15f * distance_sq)
        wall_runner.blocked_time += FIELD(float, actor, 0x1c);
    else wall_runner.blocked_time = 0.f;
    if (wall_runner.blocked_time >= 5.f) return false;
    const struct WallRunRoot *clip = &wall_run_clips[wall_runner.source - 406];
    float before = wall_runner.previous, delta[2];
    for (unsigned axis = 0; axis < 2; ++axis) {
        delta[axis] = wall_sample(clip, frame, axis) - wall_sample(clip, before, axis);
        if (frame < before) delta[axis] += wall_sample(clip, clip->end, axis);
    }
    wall_runner.previous = frame;
    wall_runner.origin_x = x;
    wall_runner.origin_z = z;
    wall_runner.intended_x = -FIELD(float, actor, 0x2e98) * delta[0];
    wall_runner.intended_z = FIELD(float, actor, 0x2e90) * delta[0];
    FIELD(float, actor, 0x40) = x + wall_runner.intended_x;
    FIELD(float, actor, 0x44) += delta[1];
    FIELD(float, actor, 0x48) = z + wall_runner.intended_z;
    return true;
}

static struct {
    uint16_t outward;
    uint8_t area;
    bool straight, left_surface;
} wall_kick;

static bool wall_kick_commands_open(Word actor)
{
    return dash_bound(actor) && wiredash.phase == DASH_WALL_KICK &&
        wall_kick.area == FIELD(uint8_t, actor, ROLL_AREA) &&
        extended_source[wiredash.slot] != WALL_KICK_UP;
}

static float kick_root_at(float frame, unsigned axis)
{
    const unsigned end = sizeof(wall_kick_root) / sizeof(*wall_kick_root) - 1;
    if (!(frame > 0.f)) return 0.f;
    if (frame >= end) return wall_kick_root[end][axis];
    unsigned i = (unsigned)frame;
    return wall_kick_root[i][axis] + (frame - i) * (wall_kick_root[i + 1][axis] - wall_kick_root[i][axis]);
}

static void abort_wall_kick(Word actor)
{
    wiredash.actor = 0;
    FIELD(float, actor, GRAVITY) = wiredash.gravity;
    request_action(actor, 4, 0);
}

static void update_wall_kick(Word actor, float frame, float step, unsigned pressed)
{
    if (FIELD(uint8_t, actor, ROLL_AREA) != wall_kick.area) {
        abort_wall_kick(actor);
        return;
    }
    unsigned slot = extended_source[wiredash.slot];
    if (slot == WALL_KICK_UP) {
        /* Node 446 plays MOT34 all the way to MotionEnd before 447 reads the stick.
         * Feed its local root translation to GU physics in the wall's outward basis. */
        /* GU advances the displayed pose after this action callback. */
        apply_root_turn(actor, find_root_turn(WALL_KICK_UP), wall_kick.outward, frame + step);
        if (frame < wall_run_clips[WALL_KICK_UP - 406].end) {
            if (step > 0.f) {
                float delta[3];
                for (unsigned i = 0; i < 3; ++i)
                    delta[i] = (kick_root_at(frame + step, i) - kick_root_at(frame, i)) / step;
                float s = hopper_sine(wall_kick.outward), c = hopper_sine(wall_kick.outward + 16384u);
                FIELD(float, actor, VELOCITY) = c * delta[0] + s * delta[2];
                FIELD(float, actor, VELOCITY + 4) = delta[1];
                FIELD(float, actor, VELOCITY + 8) = c * delta[2] - s * delta[0];
            }
            return;
        }
        bool neutral = FIELD(uint16_t, actor, STICK_MAGNITUDE) < FIELD_STICK_MIN;
        /* 395/2278 rebind the ended MOT34 with NotResetWhenSameID; 2279 starts MOT56. */
        if (!dash_stage_blended(actor, DASH_WALL_KICK, neutral ? WIRE_HANG_RELEASE : WALL_KICK_RIGHT_FALL, 8)) {
            abort_wall_kick(actor);
            return;
        }
        hopper_impulse(actor, 10.f, neutral ? 2.f : 8.f, -.4f);
        return;
    }
    wiredash.release_time += step;
    bool ground = hopper_grounded(actor);
    /* 395/448 test ground before drawing; 399/401 test drawing before ground. */
    if ((!wall_kick.straight || !ground) && wall_kick_air_attack(actor, pressed)) return;
    if (ground) {
        /* Node 425 only selects middle or large. Preserve the existing GU large
         * threshold until the source CountTimer condition is measured in a hunt. */
        wire_touchdown(actor, wiredash.release_time + .001f >= 110.f ? TOUCH_LARGE : TOUCH_MIDDLE);
        return;
    }
    unsigned next = 0;
    if (slot == WALL_KICK_LEFT || slot == WALL_KICK_RIGHT) {
        if (frame >= wall_run_clips[slot - 406].end)
            next = slot == WALL_KICK_LEFT ? WIREFALL_LOOP_SLOT : WALL_KICK_RIGHT_FALL;
    } else if (slot == WIRE_HANG_RELEASE && frame >= 153.f) next = WIRE_HANG_FALL;
    if (next && !dash_stage_blended(actor, DASH_WALL_KICK, next, 8)) abort_wall_kick(actor);
}

static void leave_wall(Word actor)
{
    enum WallDirection dir = wall_runner.direction;
    uint16_t facing = FIELD(uint16_t, actor, HEADING);
    bool left = dir == WALL_LEFT || dir == WALL_UP_LEFT;
    bool neutral = FIELD(uint16_t, actor, STICK_MAGNITUDE) < FIELD_STICK_MIN;
    unsigned slot = dir == WALL_UP ? WALL_KICK_UP : neutral ? WIRE_HANG_RELEASE :
        left ? WALL_KICK_LEFT : WALL_KICK_RIGHT;
    wall_runner.actor = 0;
    request_action(actor, 16, SCROLL_ACTION);
    if (!is_action(actor, 16, SCROLL_ACTION)) return;
    wiredash.actor = actor;
    wiredash.airborne = true;
    wiredash.kind = DASH_LOW;
    wiredash.release_time = 0.f;
    wiredash.gravity = -1.f;
    wall_kick.straight = dir == WALL_UP;
    wall_kick.outward = facing + 32768u;
    wall_kick.area = FIELD(uint8_t, actor, ROLL_AREA);
    wall_kick.left_surface = false;
    unsigned blend = 8;
#ifndef RISE_LS_ITEMS
    if (!wall_kick.straight) blend = WIRE_AIR_TURN_BLEND;
#endif
    if (!dash_stage_blended(actor, DASH_WALL_KICK, slot, blend)) {
        abort_wall_kick(actor);
        return;
    }
    if (wall_kick.straight) {
        apply_root_turn(actor, find_root_turn(WALL_KICK_UP), wall_kick.outward, 0.f);
        hopper_impulse(actor, 0.f, 0.f, 0.f);
    } else {
        uint16_t heading = facing + (left ? 24576u : 40960u);
#ifdef RISE_LS_ITEMS
        face_heading(actor, heading);
        hopper_impulse(actor, neutral ? 6.f : 10.f, neutral ? 2.f : 8.f, neutral ? -.4f : -.44f);
#else
        start_wire_air_turn(actor, heading, neutral ? 6.f : 10.f, neutral ? 2.f : 8.f, neutral ? -.4f : -.44f);
#endif
    }
}

static void hold_vine(Word actor)
{
    wall_release_actor = field_sprint_held() ? actor : 0;
    wall_runner.actor = 0;
    original_action(actor, 1, 9, 0);
}

static Word wall_climb(Word actor, Word weapon, Word moving, Word d)
{
    if (wall_runner.actor != actor || weapon || !moving || !is_action(actor, 1, 30) ||
        FIELD(uint8_t, actor, ROLL_AREA) != wall_runner.area || !combat_active(actor))
        return native_wall_climb(actor, weapon, moving, d);
    if (!wall_runner.source) {
        Word result = native_wall_climb(actor, weapon, moving, d);
        if (!is_action(actor, 1, 30) || !climbable_contact(actor)) return result;
        wall_runner.direction = wall_direction(actor);
        if (!wall_motion(actor, wall_runner.direction == WALL_LEFT || wall_runner.direction == WALL_UP_LEFT ? 417 : 416))
            wall_runner.actor = 0;
        return result;
    }
    if (!climbable_contact(actor) || FIELD(uint16_t, actor, MAIN_MOTION) != 0x500 + wall_runner.alias) {
        wall_runner.actor = 0;
        return native_wall_climb(actor, weapon, moving, d);
    }
    Call set_flag = (Call)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x260);
    set_flag(actor, 0x20000000, 0, 0);
    typedef Word (__attribute__((pcs("aapcs-vfp"))) *CheckLip)(Word, Word, Word, float, float);
    if (((CheckLip)(uintptr_t)(base + 0x2a8384))(actor, 0, 0, 180.f, 60.f)) {
        return native_wall_climb(actor, weapon, moving, d);
    }
    unsigned source = wall_runner.source;
    float frame = FIELD(float, actor, MAIN_FRAME);
    bool loop = source <= 415 && (source & 1);
    Word pad = gameplay_pad();
    if (pad && (FIELD(Word, pad, PAD_PRESSED) & PAD_B) && (loop || frame >= 17.f))
        wall_runner.roll_buffer = true;
    if (loop && (!field_sprint_held() || FIELD(float, actor, ROLL_STAMINA) <= 0.f)) {
        hold_vine(actor);
        return 0;
    }
    if (wall_runner.roll_buffer && (loop || frame >= 32.f)) {
        leave_wall(actor);
        return 0;
    }
#ifndef RISE_LS_ITEMS
    /* The native stick angle can outlive its magnitude. Stop adding wall
       root motion at neutral, while still honoring an accepted wall kick. */
    if (FIELD(uint16_t, actor, STICK_MAGNITUDE) < FIELD_STICK_MIN) {
        if (!wall_runner.roll_buffer) hold_vine(actor);
        return 0;
    }
#endif
    if (!wall_travel(actor, frame)) { hold_vine(actor); return 0; }
    if (loop) {
        /* GU scales the continuous debit by the simulation step in f_4a3e50. */
        native_run_stamina(actor, -6.4f);
        if (FIELD(float, actor, ROLL_STAMINA) <= 0.f) { hold_vine(actor); return 0; }
    }
    unsigned next = 0;
    enum WallDirection desired = wall_direction(actor);
    if (source == 416 || source == 417) {
        if (frame >= 6.f) {
            wall_runner.direction = desired;
            next = 406 + 2 * desired;
        }
    } else if (desired != wall_runner.direction && ((loop && frame >= 15.f) || (!loop && frame >= 40.f))) {
        static const unsigned turn[] = {418, 419, 420, 423, 424};
        next = turn[desired];
        if (desired == WALL_RIGHT && wall_runner.direction == WALL_LEFT) next = 421;
        if (desired == WALL_LEFT && wall_runner.direction == WALL_RIGHT) next = 422;
        wall_runner.direction = desired;
    } else if (!loop && frame >= wall_run_clips[source - 406].end) {
        if (!field_sprint_held()) { hold_vine(actor); return 0; }
        next = 407 + 2 * wall_runner.direction;
    }
    if (next && !wall_motion(actor, next)) leave_wall(actor);
    return 0;
}

static void update_wall_entry(Word actor)
{
#ifndef RISE_LS_ITEMS
    if (wall_pose_actor && (actor != wall_pose_actor ||
            FIELD(uint8_t, actor, ROLL_AREA) != wall_runner.area ||
            (wall_runner.actor != actor &&
            FIELD(uint16_t, actor, MAIN_MOTION) != 0x500 + wall_runner.alias)))
        wall_pose_actor = 0;
#endif
    if (dash_bound(actor) && wiredash.phase == DASH_WALL_KICK) {
        if (!climbable_contact(actor)) wall_kick.left_surface = true;
        if (!wall_kick_commands_open(actor) || !wall_kick.left_surface) return;
    }
    if (!field_sprint_held() || !climbable_contact(actor) || actor != wall_release_actor)
        wall_release_actor = 0;
    if (wall_runner.actor && (actor != wall_runner.actor || FIELD(uint8_t, actor, ROLL_AREA) != wall_runner.area ||
        (!is_action(actor, 1, 8) && !is_action(actor, 1, 30) && !is_action(actor, 1, 140))))
        wall_runner.actor = 0;
    if (!native_wall_climb || !native_run_stamina || wall_release_actor == actor || !climbable_contact(actor) ||
        FIELD(uint8_t, actor, DRAWN) & 1 || FIELD(float, actor, ROLL_STAMINA) <= 0.f ||
        scroll_menu_open() || forge_graphics_isMenuOpen() || radial_owns_input(actor)) return;
    if (!wall_runner.actor) {
        bool wire = dash_airborne(actor);
        if (!(wire || is_action(actor, 2, FIELD_DASH_ACTION) || is_action(actor, 1, 8) ||
              is_action(actor, 1, 30))) return;
        if (!wire && (!field_sprint_held() || FIELD(uint16_t, actor, STICK_MAGNITUDE) < FIELD_STICK_MIN)) return;
        if (is_action(actor, 2, FIELD_DASH_ACTION)) {
            uint16_t heading = input_heading(actor);
            float outward = FIELD(float, actor, 0x2e90) * hopper_sine(heading) +
                FIELD(float, actor, 0x2e98) * hopper_sine(heading + 16384u);
            if (outward > .1f) return;
        }
        static const unsigned ends[] = {406, WALL_KICK_RIGHT_FALL};
        if (!contains_motion_set(actor, ends, 2)) return;
        if (!is_action(actor, 1, 8) && !is_action(actor, 1, 30)) {
            original_action(actor, 1, 8, 12);
            if (!is_action(actor, 1, 8)) return;
            if (wire) {
                FIELD(float, actor, GRAVITY) = wiredash.gravity;
                wiredash.actor = 0;
            }
        }
        wall_runner.actor = actor;
        wall_runner.area = FIELD(uint8_t, actor, ROLL_AREA);
        wall_runner.source = 0;
        wall_runner.intended_x = wall_runner.intended_z = wall_runner.blocked_time = 0.f;
        wall_runner.roll_buffer = false;
    }
    if (is_action(actor, 1, 8) && FIELD(uint16_t, actor, MAIN_MOTION) == 36)
        original_action(actor, 1, 30, 0);
}

static void install_wall_run(void)
{
    if (morph_weapon_entry(0x2d0ab8, 0xe92d48f0, 0xe1a04000))
        forge_hook_create((void *)(uintptr_t)(base + 0x2d0ab8), (void *)wall_climb, (void **)&native_wall_climb);
}
