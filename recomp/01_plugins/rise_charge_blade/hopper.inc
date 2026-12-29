/* Axe Hopper uses the stock 16:84 action carrier. */
enum {
    LIMIT_BREAK_ACTION = 84, HOPPER_MORPH_SLOT = 251, HOPPER_START_SLOT = 242,
    HOPPER_AIR_SLOT = 243, HOPPER_LAND_SLOT = 239, HOPPER_STOP_SLOT = 238,
    HOPPER_LIFT_FRAME = 93, HOPPER_START_END = 112,
    PHYSICS_MODE = 0x2505, JUMP_FLAG = 0x2ed3,
    POSITION_Y = 0x44, FLOOR_Y = 0x10f0, VELOCITY = 0x1010, GRAVITY = 0x1024,

    AXE_SLASH = 23, AIR_SWORD_SLASH = 90, AIR_DISCHARGE = 81, AIR_SUPER_DISCHARGE = 82,
    SHIELD_CHARGE = 0x3344, RED_SHIELD = 2,
    HOPPER_SLAM_START = 74, HOPPER_SLAM_END = 90, HOPPER_SLAM_MV = 40,
    HIT_ENABLE = 0x3025, HIT_ID = 0x3054, HIT_MOTION_VALUE = 0x3058, HIT_ELEMENT = 0x3070,
};

/* W14 rows 12 and 13 have the jump and ground axe types respectively.
   Keep the borrowed row's collision, hitstop, motion and element fields.
   Do not set +40 bit 31: GU also uses that bit to replace mounting power. */
enum { CB_HIT_KIND = 0x305a, CB_GROUND_CUT = 1, CB_JUMP_EMPTY = 35, CB_JUMP_CUT = 36 };
static void cb_ground_axe_kind(Word actor, unsigned extra)
{
    if (FIELD(uint8_t, actor, CB_HIT_KIND + extra) == CB_JUMP_CUT)
        FIELD(uint8_t, actor, CB_HIT_KIND + extra) = CB_GROUND_CUT;
}

enum HopperPhase { HOPPER_MORPH, HOPPER_START, HOPPER_AIR, HOPPER_LAND, HOPPER_STOP };
static const unsigned hopper_slots[] = {
    [HOPPER_MORPH] = HOPPER_MORPH_SLOT, [HOPPER_START] = HOPPER_START_SLOT,
    [HOPPER_AIR] = HOPPER_AIR_SLOT, [HOPPER_LAND] = HOPPER_LAND_SLOT, [HOPPER_STOP] = HOPPER_STOP_SLOT,
};
static Word hopper_actor;
static Call original_hopper_floor;
static bool hopper_ready;
static enum HopperPhase hopper_phase;
static bool hopper_lifted, hopper_hit_live;
static uint16_t hopper_hit_id;
static uint8_t hopper_ground_mode, hopper_ground_jump;
static float hopper_ground_gravity, hopper_swap_left;
static struct CommandChord hopper_chord;
static unsigned hopper_air_attack;

static bool contains_hopper_motions(Word actor)
{
    return contains_motion_set(actor, hopper_slots, sizeof(hopper_slots) / sizeof(*hopper_slots));
}

static bool hopper_weapon_bound(Word actor)
{
    return actor && actor == hopper_actor && is_action(actor, 16, LIMIT_BREAK_ACTION) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + hopper_slots[hopper_phase];
}

static bool stage_hopper(Word actor, enum HopperPhase phase, float start, unsigned blend)
{
    if (!play_blade_motion_blended(actor, hopper_slots[phase], start, 1.f, blend)) return false;
    hopper_phase = phase;
    if (phase == HOPPER_AIR) {
        hopper_chord = (struct CommandChord){0};
        hopper_air_attack = 0;
    }
    return true;
}

static bool hopper_grounded(Word actor)
{
    return FIELD(float, actor, POSITION_Y) <= FIELD(float, actor, FLOOR_Y) + 1.f &&
        FIELD(float, actor, VELOCITY + 4) <= 0.f;
}

static void close_hopper_hit(Word actor)
{
    if (hopper_hit_live && FIELD(uint16_t, actor, HIT_ID) == hopper_hit_id)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    hopper_hit_live = false;
}

static Word hopper_floor(Word actor, Word b, Word c, Word d)
{
    bool owned = (actor == hopper_actor && hopper_lifted && is_action(actor, 16, LIMIT_BREAK_ACTION)) ||
        dash_airborne(actor) || air_follow_in_flight(actor) || airdash_in_flight(actor) || ledge_in_flight(actor) ||
        field_dive_in_flight(actor);
    if (!owned || !combat_active(actor) || FIELD(uint8_t, actor, PHYSICS_MODE) != 2)
        return original_hopper_floor(actor, b, c, d);
    /* Skip the 350-unit ledge-drop transition during this vault. Movement
     * still sees the native jump bit outside the floor query. */
    uint8_t jump = FIELD(uint8_t, actor, JUMP_FLAG);
    FIELD(uint8_t, actor, JUMP_FLAG) = 0;
    Word result = original_hopper_floor(actor, b, c, d);
    FIELD(uint8_t, actor, JUMP_FLAG) = jump;
    return result;
}

static void install_hopper(void)
{
    const Word floor = 0x2e846c;
    Word first = FIELD(Word, base, floor), second = FIELD(Word, base, floor + 4);
    if (!((first == 0xe92d4df0 && second == 0xe28db018) ||
          (first == 0xe51ff004 && second && !(second & 3)))) return;
    forge_hook_create((void *)(uintptr_t)(base + floor), (void *)hopper_floor,
        (void **)&original_hopper_floor);
    hopper_ready = original_hopper_floor != 0;
    if (hopper_ready) forge_log(1, "[rise-cb] Axe Hopper terrain callback ready");
}

static void hopper_on_ground(Word actor)
{
    FIELD(uint8_t, actor, PHYSICS_MODE) = hopper_ground_mode;
    FIELD(uint8_t, actor, JUMP_FLAG) = hopper_ground_jump;
    for (unsigned i = 0; i < 3; ++i) FIELD(float, actor, VELOCITY + i * 4) = 0.f;
    FIELD(float, actor, GRAVITY) = hopper_ground_gravity;
}

static bool hopper_start_swap(Word actor)
{
    if (hopper_swap_left <= 0.f && !scroll_chord(actor, true)) return false;
    hopper_swap_left = 0.f;
    if (!start_scroll(actor)) return false;
    hopper_actor = 0;
    return true;
}

static float hopper_sine(uint16_t heading)
{
    int angle = (int16_t)heading;
    if (angle > 16384) angle = 32768 - angle;
    if (angle < -16384) angle = -32768 - angle;
    float x = (float)angle * (3.14159265f / 32768.f);
    float x2 = x * x;
    return x * (1.f + x2 * (-1.f / 6.f + x2 * (1.f / 120.f - x2 / 5040.f)));
}

static void hopper_impulse_toward(Word actor, uint16_t heading, float up, float forward, float gravity)
{
    FIELD(uint8_t, actor, PHYSICS_MODE) = 2;
    FIELD(uint8_t, actor, JUMP_FLAG) = 1;
    FIELD(float, actor, VELOCITY) = hopper_sine(heading) * forward;
    FIELD(float, actor, VELOCITY + 4) = up;
    FIELD(float, actor, VELOCITY + 8) = hopper_sine(heading + 16384u) * forward;
    FIELD(float, actor, GRAVITY) = gravity;
}

static void hopper_impulse(Word actor, float up, float forward, float gravity)
{
    hopper_impulse_toward(actor, FIELD(uint16_t, actor, HEADING), up, forward, gravity);
}

static void rotate_silkbind_velocity(Word actor, int turn)
{
    /* Rotate the horizontal impulse with the hunter. Keep vertical motion
       and the speed set by the current phase. */
    float sine = hopper_sine(turn);
    float half_sine = hopper_sine(turn / 2);
    float cosine = 1.f - 2.f * half_sine * half_sine;
    float x = FIELD(float, actor, VELOCITY);
    float z = FIELD(float, actor, VELOCITY + 8);
    FIELD(float, actor, VELOCITY) = cosine * x + sine * z;
    FIELD(float, actor, VELOCITY + 8) = cosine * z - sine * x;
}

static void cb_air_aim(Word actor, struct BladeEntryTurn *turn, float elapsed)
{
    uint16_t heading = FIELD(uint16_t,actor,HEADING);
    cb_step_route_turn(actor,turn,elapsed);
    int delta = (int16_t)(FIELD(uint16_t,actor,HEADING)-heading);
    if (delta) rotate_silkbind_velocity(actor,delta);
}

static void steer_silkbind_axis(Word actor, bool airborne, unsigned offset)
{
    if ((airborne && FIELD(uint8_t, actor, PHYSICS_MODE) != 2) ||
        FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50 || weapon_commands_suppressed(actor)) return;
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    int turn = (int16_t)(input_heading(actor) + offset - heading);
    /* Use MOT 86's AngleSpeed.Run as the continuous turning rate. */
    float step = FIELD(float, actor, 0x1c);
    int limit = step > 0.f ? (int)(step * 938.7347f + .5f) : 0;
    if (turn > limit) turn = limit;
    if (turn < -limit) turn = -limit;
    if (!turn) return;
    face_heading(actor, heading + turn);
    if (airborne) rotate_silkbind_velocity(actor,turn);
}

static void steer_silkbind_heading(Word actor, bool airborne)
{
    steer_silkbind_axis(actor,airborne,0);
}

/* Integrate 3 + 12*t^3 over the 19 lift frames. The mean stays 6,
   while the end speed matches MOT165's 15 GU units per frame. */
static float hopper_lift_speed(float frame, float dt)
{
    float span = HOPPER_START_END - HOPPER_LIFT_FRAME;
    float a = (frame-HOPPER_LIFT_FRAME)/span;
    float b = a + dt/span;
    if (b > 1.f) b = 1.f;
    return 3.f + 3.f*(a+b)*(a*a+b*b);
}

/* Node 4324 uses the bow-command condition only for the shoulder
 * transform. Match that specific route after the actual weapon press. */
static const struct CbFsmEdge *cb_hopper_attack(unsigned action)
{
    switch (action) {
    case AIR_SUPER_DISCHARGE: return cb_route(4324,CB_FSM_CMD,16,4019);
    case AIR_DISCHARGE: return cb_route(4324,CB_FSM_CMD,1,4018);
    case AIR_SWORD_SLASH: return cb_route(4324,CB_FSM_OTHER,8,4220);
    case AXE_SLASH: return cb_route(4324,CB_FSM_CMD,2,4005);
    default: return 0;
    }
}

/* MOT165 waits for the single even after a tap is released. Both buttons
 * must still be down for the red-shield branch. A wins over X if two
 * separate taps settle together. The A that launched the hop is not fresh. */
static unsigned cb_hopper_input(Word actor, unsigned pressed, bool grounded)
{
    const unsigned combo = BUTTON_X | BUTTON_A;
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned fresh = pressed & combo;
    unsigned recent = recent_chord_press(actor, &hopper_chord, hopper_chord.first);
    if (fresh && (held & (recent | fresh)) == combo &&
        FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD)
        return AIR_SUPER_DISCHARGE;
    if (!(pressed & BUTTON_A) && (pressed & weapon_button())) return AIR_SWORD_SLASH;
    if (!hopper_air_attack) remember_chord_press(&hopper_chord, fresh);
    if (fresh & BUTTON_A) hopper_air_attack = AIR_DISCHARGE;
    else if (!hopper_air_attack && (fresh & BUTTON_X)) hopper_air_attack = AXE_SLASH;
    return grounded || !waiting_for_chord(actor, &hopper_chord) ? hopper_air_attack : 0;
}

static bool update_hopper(Word actor)
{
    if (actor != hopper_actor) {
        bool sword = FIELD(Word, actor, CB_FORM) != 0;
        uint16_t heading = input_heading(actor);
        hopper_ground_mode = FIELD(uint8_t, actor, PHYSICS_MODE);
        hopper_ground_jump = FIELD(uint8_t, actor, JUMP_FLAG);
        hopper_ground_gravity = FIELD(float, actor, GRAVITY);
        if (!stage_hopper(actor, sword ? HOPPER_MORPH : HOPPER_START, 1.f, 10))
            return false;
        face_heading(actor, heading);
        hopper_actor = actor;
        hopper_lifted = false;
        hopper_hit_live = false;
        hopper_swap_left = 0.f;
        forge_log(1, "[rise-cb] Axe Hopper started in %s form", sword ? "sword" : "axe");
        return true;
    }

    float frame = FIELD(float, actor, MAIN_FRAME);
    switch (hopper_phase) {
    case HOPPER_MORPH: {
        const struct CbFsmEdge *join = cb_end(4323);
        if (!blade_exit_due(actor,frame,join->entry)) return true;
        float entry = join->entry + cb_splice_carry(actor,frame,join->entry);
        set_blade_form(actor, 0);
        /* Node 4323 joins the shared slam at the same F50 in MOT163. */
        if (stage_hopper(actor, HOPPER_START, entry, join->blend)) return true;
        break;
    }
    case HOPPER_START:
        if (hopper_lifted) steer_silkbind_heading(actor, true);
        if (frame >= HOPPER_SLAM_START && frame < HOPPER_SLAM_END && !hopper_hit_live) {
            /* Reuse GU axe collision and supply the Rise slam's physical MV. */
            call(0x2b7240, actor, 0, 12, 3);
            cb_ground_axe_kind(actor, 0); /* F74..89, before the F93 lift. */
            arm_pin_axe_hit(actor, 0);
            FIELD(uint16_t, actor, HIT_MOTION_VALUE) = HOPPER_SLAM_MV;
            hopper_hit_id = FIELD(uint16_t, actor, HIT_ID);
            hopper_hit_live = true;
        }
        if (frame >= HOPPER_SLAM_END) close_hopper_hit(actor);
        if (frame >= HOPPER_LIFT_FRAME && frame < HOPPER_START_END) {
            float speed = hopper_lift_speed(frame, FIELD(float,actor,0x1c));
            if (!hopper_lifted) {
                hopper_lifted = true;
                hopper_impulse(actor, speed, 0.f, 0.f);
            } else FIELD(float, actor, VELOCITY+4) = speed;
        }
        if (!blade_exit_due(actor,frame,HOPPER_START_END)) return true;
        if (stage_hopper(actor,HOPPER_AIR,cb_splice_carry(actor,frame,HOPPER_START_END),0)) {
            /* Source aerial acceleration parameters converted from metres to GU units. */
            hopper_impulse(actor, 15.f, 3.f, -.3f);
            return true;
        }
        break;
    case HOPPER_AIR: {
        if (scroll_chord_edge(actor)) hopper_swap_left = cb_command(4325,196)->pre;
        else if (hopper_swap_left > 0.f) hopper_swap_left -= FIELD(float, actor, 0x1c);
        bool grounded = hopper_grounded(actor);
        if (!weapon_commands_suppressed(actor)) {
            unsigned pressed = cb_ground_press(actor);
            if (!hopper_air_attack && !(pressed & (BUTTON_A | BUTTON_X | weapon_button())))
                steer_silkbind_heading(actor,true);
            unsigned follow = cb_hopper_input(actor, pressed, grounded);
            if (cb_due(cb_hopper_attack(follow),frame)) {
                hopper_air_attack = 0;
                hopper_chord = (struct CommandChord){0};
                if (start_air_follow(actor, follow, true)) {
                    hopper_actor = 0;
                    return true;
                }
            }
        } else {
            hopper_air_attack = 0;
            hopper_chord = (struct CommandChord){0};
        }
        if (!grounded) return true;
        const struct CbFsmEdge *land = cb_route(4324,CB_FSM_OTHER,-1,4325);
        hopper_on_ground(actor);
        hopper_air_attack = 0;
        hopper_chord = (struct CommandChord){0};
        if (land && stage_hopper(actor, HOPPER_LAND, land->entry, land->blend)) {
            hopper_start_swap(actor);
            return true;
        }
        break;
    }
    case HOPPER_LAND: {
        if (hopper_start_swap(actor)) return true;
        steer_silkbind_heading(actor, false);
        const struct CbFsmEdge *walk = cb_walk(4325), *stop = cb_end(4325);
        if (cb_due(walk,frame) && cb_can_walk(actor)) {
            hopper_actor = 0;
            cb_request_walk(actor,walk);
            return true;
        }
        if (frame < stop->cut) return true;
        if (stage_hopper(actor,HOPPER_STOP,stop->entry,stop->blend)) return true;
        break;
    }
    case HOPPER_STOP: {
        if (hopper_start_swap(actor)) return true;
        const struct CbFsmEdge *stop = cb_end(4327);
        if (!blade_exit_due(actor,frame,stop->cut)) return true;
        hopper_actor = 0;
        cb_request_walk(actor,stop);
        return true;
    }
    }
    close_hopper_hit(actor);
    hopper_actor = 0;
    request_action(actor, 1, 0);
    return true;
}
