/* Sheathed Hunter Wire in Bank 4. Linear pulls use the same GU collision
 * controller as Axe Hopper. Distances are converted from metres to GU units. */
#include "wire_wait_data.h"
enum DashPhase {
    DASH_CAST, DASH_PULL, DASH_FALL, DASH_HANG, DASH_EVADE, DASH_DROP, DASH_LAND,
    DASH_WIREFALL_CAST, DASH_WIREFALL_FLIGHT, DASH_WIREFALL_LOOP,
};
enum DashKind { DASH_HIGH, DASH_LOW, DASH_AIM };
enum { WIRE_WAIT_HIGH = 430, WIRE_WAIT_LOW };
enum { WIREFALL_CAST_SLOT = 311, WIREFALL_FLIGHT_SLOT, WIREFALL_LOOP_SLOT };
enum { WIRE_HANG_START = 306, WIRE_HANG_LOOP, WIRE_HANG_RELEASE, WIRE_DODGE = 324, WIRE_HANG_FALL };
enum WireHeading { WIRE_FRONT, WIRE_BACK, WIRE_LEFT, WIRE_RIGHT };
enum WireLanding {
    WIRE_LIGHT_WAIT, WIRE_LIGHT_RUN, WIRE_MIDDLE_WAIT, WIRE_MIDDLE_RUN,
    WIRE_LARGE_WAIT, WIRE_LARGE_RUN, WIRE_LARGE_TURN, WIRE_SLIDE_FRONT,
    WIRE_SLIDE_BACK, WIRE_SLIDE_LEFT, WIRE_SLIDE_RIGHT, WIRE_SLIDE_RUN,
};
enum WireTouchdown { TOUCH_LIGHT, TOUCH_MIDDLE, TOUCH_LARGE, TOUCH_SLIDE };
enum { WIRE_FOLLOW_SWORD = 1, WIRE_FOLLOW_AXE = 2, WIRE_FOLLOW_ROLL = 4 };
enum { DAMAGE_ACTION_PHASE = 5 };

struct WireRecoveryMotion {
    uint16_t action, motion;
    uint8_t physics, phase, previous, first_frame, end_frame, source_frames;
};

/* End is exclusive. Rise middle front/back exits at F56/F50 and large at F70. */
static const struct WireRecoveryMotion wire_recovery_motions[] = {
    {  2, 0x110, 0, 2, 0, 34, 76, 56},
    {  3, 0x107, 0, 2, 0, 58, 92, 50},
    {119, 0x107, 4, 1, 4,  0, 92, 70},
    {120, 0x110, 4, 1, 5,  0, 76, 70},
};

static struct {
    Word actor;
    const struct WireRecoveryMotion *motion;
    float main_rate, player_rate, applied_main, applied_player;
} wire_recovery_clock;

struct WirePullMotion { unsigned start, length, loop; };
/* Bank 4 start and loop for ground and air launches, from the Charge Axe FSM. */
static const struct WirePullMotion wire_pull_motions[2][3] = {
    {{301, 208, 319}, {302, 204, 320}, {303, 223, 321}},
    {{304, 228, 322}, {305,  90, 323}, {303, 223, 321}},
};

struct WireTrajectory { float reach, speed, lift_fraction, elevation; };
static const struct WireTrajectory wire_trajectories[2][3] = {
    {{800,40,.25f,42}, {1000,55,.32f,5}, {800,40,.4f,0}},
    {{1500,55,.32f,5}, {1500,55,.32f,-20}, {1000,40,.8f,0}},
};

struct WireDropRule { unsigned threshold; enum WireTouchdown early, late; };
/* Nodes 497/514/838 and 1061/1082/1111 can remap the generic timer result. */
static const struct WireDropRule wire_drop_rules[2][3] = {
    {{60, TOUCH_MIDDLE, TOUCH_LARGE}, {40, TOUCH_SLIDE, TOUCH_LARGE}, {24, TOUCH_SLIDE, TOUCH_MIDDLE}},
    {{40, TOUCH_SLIDE,  TOUCH_LARGE}, {40, TOUCH_MIDDLE, TOUCH_LARGE}, {40, TOUCH_MIDDLE, TOUCH_LARGE}},
};

struct WireLandMotion {
    uint16_t slot, length;
    uint8_t draw, draw_pre, wire, wire_pre, swap_pre, roll, roll_pre, move, item, pivot;
    bool run;
};
/* Landing nodes 1890–1895, 1898–1921. The running branches inherit the
   current landing momentum until the source permits sprint or ordinary run. */
static const struct WireLandMotion wire_land_motions[] = {
    [WIRE_LIGHT_WAIT]  = {326, 86,  0, 0, 10,  5,  5, 20,  5,  8,  0,  0, false},
    [WIRE_LIGHT_RUN]   = {327, 30,  8, 5,  8,  5,  5,  8,  5,  8,  8,  0, true},
    [WIRE_MIDDLE_WAIT] = {314, 46,  0, 0, 10,  5,  5, 20,  0, 20,  0,  0, false},
    [WIRE_MIDDLE_RUN]  = {315, 52, 10, 5, 10,  5,  5, 10,  5, 10, 14,  0, true},
    [WIRE_LARGE_WAIT]  = {316,140, 80, 0, 80,  5, 20,  0,  0, 80,  0,  0, false},
    [WIRE_LARGE_RUN]   = {317, 59, 50, 5, 50,  5,  5,  0,  0, 50,  0,  0, true},
    [WIRE_LARGE_TURN]  = {318, 60, 36, 5, 36,  5,  5,  0,  0, 36,  0,  0, true},
    [WIRE_SLIDE_FRONT] = {309, 96, 20,20, 40, 20, 20,  0,  0, 60,  0, 30, false},
    [WIRE_SLIDE_BACK]  = {328, 96, 20,20, 40, 20, 20,  0,  0, 80,  0, 32, false},
    [WIRE_SLIDE_LEFT]  = {329, 90, 20,20, 40, 20, 20,  0,  0, 60,  0, 32, false},
    [WIRE_SLIDE_RIGHT] = {330, 90, 20,20, 40, 20, 20,  0,  0, 60,  0, 32, false},
    [WIRE_SLIDE_RUN]   = {  0,  0,  0, 0,  0,  0,  0, 30, 10, 20,  0,  0, true},
};

/* Continuation of each of the four entry slides, in forward/left/right order. */
static const struct { uint16_t slot, length; } wire_slide_runs[4][3] = {
    {{331,45}, {332,51}, {333,44}},
    {{334,52}, {335,49}, {336,54}},
    {{337,58}, {338,53}, {339,55}},
    {{340,49}, {341,55}, {342,48}},
};

static struct {
    Word actor;
    enum DashPhase phase;
    enum DashKind kind;
    enum WireLanding landing;
    unsigned slot, land_length;
    float age, camera_age, gravity, anchor[3], pull_x, pull_z, cast_range, release_range, pull_time, release_time, release_dv;
    unsigned attack, follow, pending_wire;
    uint16_t evade_heading, land_heading, land_basis;
#ifndef RISE_LS_ITEMS
    uint16_t air_turn_start, air_turn_target;
#endif
    uint16_t wirefall_sword_yaw, wirefall_weapon_yaw;
    bool wirefall_wait_stick;
    bool evade, pending_swap, pivot_checked;
    bool airborne, ground_wirefall, wait_cast, aim_lifted, natural_land, recovery_land;
} wiredash;

#ifndef RISE_LS_ITEMS
enum { WIRE_AIR_TURN_BLEND = 12 };

static void start_wire_air_turn(Word actor, uint16_t heading, float up, float forward, float gravity)
{
    /* Launch along the input immediately. Turn the hunter and back mount
       during the pose blend so they do not jump through the old pose. */
    wiredash.air_turn_start = FIELD(uint16_t, actor, HEADING);
    wiredash.air_turn_target = heading;
    hopper_impulse_toward(actor, heading, up, forward, gravity);
}

static void update_wire_air_turn(Word actor, float frame)
{
    if (frame >= WIRE_AIR_TURN_BLEND) {
        face_heading(actor, wiredash.air_turn_target);
        wiredash.air_turn_start = wiredash.air_turn_target;
        return;
    }
    int turn = (int16_t)(wiredash.air_turn_target - wiredash.air_turn_start);
    face_heading(actor, wiredash.air_turn_start + (int)(turn * frame / WIRE_AIR_TURN_BLEND));
}
#endif

static bool dash_bound(Word actor)
{
    return actor && actor == wiredash.actor && is_action(actor, 16, SCROLL_ACTION) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + wiredash.slot;
}

static bool wire_air_carries_back_mount(Word actor)
{
    return dash_bound(actor) && (
        wiredash.phase == DASH_WIREFALL_FLIGHT || wiredash.phase == DASH_WIREFALL_LOOP);
}

static bool dash_airborne(Word actor)
{
    return dash_bound(actor) && wiredash.phase != DASH_LAND &&
        FIELD(uint8_t, actor, PHYSICS_MODE) == 2;
}


#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
static bool cb_wire_route(Word actor,unsigned kind,bool early);
#endif
static bool wiredash_chain_window(Word actor)
{
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    return dash_airborne(actor) && cb_wire_route(actor,DASH_HIGH,true);
#else
    return dash_airborne(actor) && (wiredash.phase == DASH_FALL || wiredash.phase == DASH_HANG ||
        wiredash.phase == DASH_EVADE || wiredash.phase == DASH_DROP || wiredash.phase == DASH_WIREFALL_FLIGHT ||
        wiredash.phase == DASH_WIREFALL_LOOP
    );
#endif
}

static bool wire_landing_active(Word actor)
{
    return dash_bound(actor) && wiredash.phase == DASH_LAND;
}

static bool leaving_wire_landing_for_gait(Word actor)
{
    if (field_gait.entering != actor || !is_action(actor, 2, field_gait.entry_action)) return false;
    unsigned source = current_blade_slot(actor);
    for (unsigned i = 0; i < WIRE_SLIDE_RUN; ++i)
        if (source == wire_land_motions[i].slot) return true;
    return source >= wire_slide_runs[0][0].slot && source <= wire_slide_runs[3][2].slot;
}

static bool wire_uses_fast_landing(Word actor)
{
    return actor == wiredash.actor && wiredash.phase == DASH_LAND &&
        wiredash.landing == WIRE_LARGE_WAIT;
}

static void finish_wire_landing(Word actor)
{
    if (wire_uses_fast_landing(actor)) set_main_motion_rate(actor, 1.f);
    wiredash.actor = 0;
}

static bool dash_stage_from(Word actor, enum DashPhase phase, unsigned slot, unsigned blend, unsigned start)
{
    slot = private_motion_slot(actor, slot);
    if (!play_blade_motion_blended(actor, slot, (float)start, 1.f, blend)) return false;
    wiredash.slot = slot;
    if (wire_uses_fast_landing(actor)) set_main_motion_rate(actor, 1.f);
    wiredash.phase = phase;
    if (phase != DASH_LAND) wiredash.natural_land = wiredash.recovery_land = false;
    wiredash.age = 0.f;
#ifndef RISE_LS_ITEMS
    wiredash.air_turn_start = wiredash.air_turn_target = FIELD(uint16_t, actor, HEADING);
#endif
    wiredash.attack = 0;
    wiredash.follow = 0;
    wiredash.pending_wire = 0;
    wiredash.pending_swap = false;
    wiredash.evade = false;
    wiredash.pivot_checked = false;
    return true;
}

static bool dash_stage_blended(Word actor, enum DashPhase phase, unsigned slot, unsigned blend)
{
    return dash_stage_from(actor, phase, slot, blend, 0);
}

static bool dash_stage(Word actor, enum DashPhase phase, unsigned slot)
{
    return dash_stage_blended(actor, phase, slot, 0);
}

static float field_atan(float ratio);

static float wire_wait_height(float frame)
{
    float t = frame - WIRE_WAIT_LIFT_START;
    unsigned end = sizeof(wire_wait_lift) / sizeof(*wire_wait_lift) - 1;
    if (t <= 0.f) return 0.f;
    if (t >= end) return wire_wait_lift[end];
    unsigned i = (unsigned)t;
    return wire_wait_lift[i] + (wire_wait_lift[i + 1] - wire_wait_lift[i]) * (t - i);
}

static uint16_t wire_aim_heading(float x, float z, uint16_t fallback)
{
    if (z == 0.f) return x > 0.f ? 16384 : x < 0.f ? 49152 : fallback;
    float angle = field_atan(x / z);
    return (int)(angle * (32768.f / 3.14159265f)) + (z < 0.f ? 32768 : 0);
}

static float wire_length(float x, float y, float z)
{
    float square = x*x + y*y + z*z, length;
    __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(square));
    return length;
}

/* Rebuild the measured Sunbreak reticle ray around the hunter. GU's camera
   has its own boom and pivot. The reference settings use a 6.37 m boom,
   0.30 m camera-up offset and a reticle 2.69638 degrees below centre. */
static void wire_reticle_direction(Word actor, bool airborne, float reach, uint16_t heading,
                                   float *dx, float *dy, float *dz)
{
    float horizontal = wire_length(*dx, 0.f, *dz);
    float fx = horizontal > .001f ? *dx / horizontal : hopper_sine(heading);
    float fz = horizontal > .001f ? *dz / horizontal : hopper_sine(heading + 16384);
    float pitch_y = *dy;
    /* Ground-level high aim was sampled with the source camera against the
       floor. At optical +55.02 degrees the equivalent free boom is +49.53.
       Interpolate that observed correction above the +19.98 sample. */
    if (!airborne && pitch_y > .34169f) {
        float range = (pitch_y - .34169f) / (.81933f - .34169f);
        if (range > 1.f) range = 1.f;
        uint16_t adjust = (uint16_t)(range * (5.49f * 65536.f / 360.f));
        float sine = hopper_sine(adjust), cosine = hopper_sine(adjust + 16384);
        float corrected = pitch_y * cosine - horizontal * sine;
        horizontal = horizontal * cosine + pitch_y * sine;
        pitch_y = corrected;
    }
    uint16_t facing = FIELD(uint16_t, actor, HEADING);
    float sx = hopper_sine(facing), sz = hopper_sine(facing + 16384);
    float eye_forward = -637.f * horizontal - 30.f * pitch_y;
    float eye[3] = {eye_forward * fx - 17.f * sx - .5f * sz,
                    170.f + 30.f * horizontal - 637.f * pitch_y,
                    eye_forward * fz - 17.f * sz + .5f * sx};
    if (airborne && dash_bound(actor) && (wiredash.phase == DASH_PULL || wiredash.phase == DASH_FALL)) {
        /* lat_wire_cam[_groundstart]: ease the aim pivot 0.75 m down and
           0.25 m back over 30 source frames. Half a frame of camera follow
           lag approximates the residual seen in the airborne reticle rays. */
        float age = wiredash.camera_age;
        float weight = age <= 0.f ? 0.f : age >= 30.f ? 1.f :
            hopper_sine((uint16_t)(age * (16384.f / 30.f)));
        eye[0] -= 25.f * weight * fx + .5f * FIELD(float, actor, VELOCITY);
        eye[1] -= 75.f * weight + .5f * FIELD(float, actor, VELOCITY + 4);
        eye[2] -= 25.f * weight * fz + .5f * FIELD(float, actor, VELOCITY + 8);
    }
    float ray_flat = horizontal * .9988929f + pitch_y * .0470426f;
    float ray[3] = {fx * ray_flat, pitch_y * .9988929f - horizontal * .0470426f,
                    fz * ray_flat};
    float dot = eye[0]*ray[0] + eye[1]*ray[1] + eye[2]*ray[2];
    float square = dot*dot + reach*reach - eye[0]*eye[0] - eye[1]*eye[1] - eye[2]*eye[2];
    float root;
    __asm__("vsqrt.f32 %0, %1" : "=t"(root) : "t"(square));
    float t = root - dot;
    *dx = (eye[0] + ray[0]*t) / reach;
    *dy = (eye[1] + ray[1]*t) / reach;
    *dz = (eye[2] + ray[2]*t) / reach;
}

static float wire_anchor_vector(Word actor, float delta[3])
{
    for (unsigned i = 0; i < 3; ++i)
        delta[i] = wiredash.anchor[i] - FIELD(float, actor, POSITION_Y - 4 + 4*i);
    return wire_length(delta[0], delta[1], delta[2]);
}

static void wire_pull_velocity(Word actor, const float delta[3], float range, float speed)
{
    float scale = range > .001f ? speed / range : 0.f;
    for (unsigned i = 0; i < 3; ++i)
        FIELD(float, actor, VELOCITY + 4*i) = delta[i] * scale;
    wiredash.pull_x = delta[0] * scale;
    wiredash.pull_z = delta[2] * scale;
}

/* On a tick spanning detachment, only the remaining fraction feels gravity.
   GU integrates a whole tick with trapezoidal displacement. Restore its end
   velocity at the next boundary so both displacement and speed stay exact. */
static void wire_pull_gravity(Word actor, float step)
{
    const float gravity = -1.5f;
    float elapsed = wiredash.age - wiredash.pull_time;
    if (elapsed >= 0.f) {
        FIELD(float, actor, VELOCITY + 4) += wiredash.release_dv;
        FIELD(float, actor, GRAVITY) = gravity;
        wiredash.phase = DASH_FALL;
        wiredash.release_time = elapsed > 0.f ? elapsed : 0.f;
    } else if (step > 0.f && elapsed + step > 0.f) {
        float part = elapsed + step;
        float fraction = part / step;
        FIELD(float, actor, GRAVITY) = gravity * fraction * fraction;
        wiredash.release_dv = gravity * part * (1.f - fraction);
    }
}

static bool start_wiredash(Word actor, unsigned kind)
{
    bool chain = wiredash_chain_window(actor);
    bool from_land = wire_landing_active(actor);
#ifdef RISE_LS_ITEMS
    bool from_drink = medicine_wire_window(actor, 10.f);
#else
    const bool from_drink = false;
#endif
#ifdef RISE_LS_ITEMS
    bool after_swap = ml_ls_common_after_swap(actor);
#else
    bool after_swap = scroll_sheathed(actor) && scroll_pose == SCROLL_SHEATHED &&
        FIELD(float, actor, MAIN_FRAME) >= 70.f;
#endif
    bool air = chain || FIELD(uint8_t, actor, PHYSICS_MODE) == 2;
    unsigned group = FIELD(uint16_t, actor, ACTION_GROUP);
    bool wait_cast = !air && kind != DASH_AIM &&
        (is_action(actor, 1, 0) || is_action(actor, 2, FIELD_STOP_ACTION));
    unsigned cast_slot = wait_cast ? WIRE_WAIT_HIGH + kind : (air ? 298 : 295) + kind;
    if ((FIELD(uint8_t, actor, DRAWN) & 1) || scroll_menu_open() ||
        !(chain || after_swap || from_land || from_drink || scroll_idle(actor) ||
          (air && group == 4))) return false;
#ifdef RISE_LS_ITEMS
    if (from_drink && !medicine_wire_window(actor, 0.f)) {
        reserve_medicine_wire(kind);
        return true;
    }
#endif
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    if (!cb_wire_route(actor,kind,false)) return false;
#else
    if (from_land && FIELD(float, actor, MAIN_FRAME) < wire_land_motions[wiredash.landing].wire) return false;
#endif
#ifdef RISE_LS_ITEMS
    unsigned bug = ml_ls_common_bug(actor) ? 0 : WIREBUG_COUNT;
#else
    unsigned bug = available_bug();
#endif
    const unsigned clips[] = {295,296,297,298,299,300,301,302,303,304,305,306,307,308,309,
        319,320,321,322,323,WIRE_DODGE,WIRE_HANG_FALL};
    if (bug >= WIREBUG_COUNT || !contains_motion_set(actor, clips, sizeof(clips)/sizeof(*clips)) ||
        !contains_motion_set(actor, &cast_slot, 1)) return false;
    unsigned heading = from_land && FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50 ?
        wiredash.land_heading : input_heading(actor);
    float dx = hopper_sine(heading), dz = hopper_sine(heading+16384);
    const struct WireTrajectory *trajectory = &wire_trajectories[air][kind];
    float elevation = trajectory->elevation;
    float ny = FIELD(float, actor, 0x1084);
    if (!air && kind != DASH_AIM && ny > .01f) {
        float rise = -(dx * FIELD(float, actor, 0x1080) + dz * FIELD(float, actor, 0x1088));
        elevation += field_atan(rise / ny) * (180.f / 3.14159265f);
        float minimum = kind == DASH_HIGH ? 0.f : -45.f;
        if (elevation < minimum) elevation = minimum;
        if (elevation > 45.f) elevation = 45.f;
    }
    uint16_t pitch = (int)(elevation * (65536.f / 360.f));
    float horizontal = hopper_sine(pitch+16384), dy = hopper_sine(pitch);
    dx *= horizontal;
    dz *= horizontal;
    if (kind == DASH_AIM) {
        Word manager = FIELD(Word, base, 0x184d750);
        Word cam = manager ? FIELD(Word, manager, 0x54) : 0;
        if (!cam) return false;
        dx = FIELD(float, cam, 0x60) - FIELD(float, cam, 0x40);
        dy = FIELD(float, cam, 0x64) - FIELD(float, cam, 0x44);
        dz = FIELD(float, cam, 0x68) - FIELD(float, cam, 0x48);
        float length = wire_length(dx, dy, dz);
        if (!(length > 0.f)) return false;
        dx /= length; dy /= length; dz /= length;
        heading = wire_aim_heading(dx, dz, heading);
        wire_reticle_direction(actor, air, trajectory->reach, heading, &dx, &dy, &dz);
    }
    float anchor[3] = {
        FIELD(float, actor, POSITION_Y - 4) + dx * trajectory->reach,
        FIELD(float, actor, POSITION_Y) + dy * trajectory->reach,
        FIELD(float, actor, POSITION_Y + 4) + dz * trajectory->reach,
    };
    if (!chain) {
        wiredash.gravity = FIELD(float, actor, GRAVITY);
        #ifdef RISE_LS_ITEMS
        if (!from_land) request_action(actor, 16, SCROLL_ACTION);
#else
        if (!after_swap && !from_land) request_action(actor, 16, SCROLL_ACTION);
#endif
        if (!is_action(actor, 16, SCROLL_ACTION)) return false;
    }
    wiredash.actor = actor;
    wiredash.kind = kind;
    wiredash.airborne = air;
    wiredash.wait_cast = wait_cast;
    wiredash.camera_age = wait_cast ? -40.f : 0.f;
    wiredash.aim_lifted = false;
    wiredash.release_time = 0.f;
    for (unsigned i = 0; i < 3; ++i) wiredash.anchor[i] = anchor[i];
    wiredash.cast_range = trajectory->reach;
    wiredash.release_dv = 0.f;
    if (!dash_stage_from(actor, DASH_CAST, cast_slot, 10, air ? 1 : 0) || !dash_bound(actor)) {
        wiredash.actor = 0;
        return false;
    }
    if (after_swap) scroll_actor = 0;
    face_heading(actor, heading);
    /* Source AccelSet moves at the initial speed for the first tick.
       GU integrates velocity at the midpoint of the tick. */
    float step = FIELD(float, actor, 0x1c);
    if (air && kind == DASH_AIM) hopper_impulse(actor, 10.f + .24f * step, .8f, -.48f);
    else if (air) hopper_impulse(actor, 18.f + .4f * step, 8.f, -.8f);
#ifdef RISE_LS_ITEMS
    ml_ls_common_spend(actor, kind == DASH_AIM ? 480 : 350);
#else
    book_session.wirefall_mask &= ~(1u << bug);
    book_session.remaining[bug] = book_session.duration[bug] = kind == DASH_AIM ? 480.f : 350.f;
#endif
    forge_log(1,"[rise-cb] wiredash %u air %u bug %u",kind,air,bug);
    return true;
}

static const struct WireRecoveryMotion *wirefall_recovery_motion(Word actor)
{
    if (!actor || FIELD(uint16_t, actor, ACTION_GROUP) != 64) return 0;
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    for (unsigned i = 0; i < sizeof(wire_recovery_motions) / sizeof(*wire_recovery_motions); ++i) {
        const struct WireRecoveryMotion *motion = &wire_recovery_motions[i];
        if (motion->action != action) continue;
        if (FIELD(uint8_t, actor, PHYSICS_MODE) != motion->physics ||
            FIELD(uint8_t, actor, DAMAGE_ACTION_PHASE) != motion->phase ||
            FIELD(uint16_t, actor, MAIN_MOTION) != motion->motion) return 0;
        if (motion->previous && (FIELD(uint16_t, actor, PREVIOUS_ACTION_GROUP) != 64 ||
            FIELD(uint16_t, actor, PREVIOUS_ACTION_NO) != motion->previous)) return 0;
        return motion;
    }
    return 0;
}

static void stop_wirefall_recovery_clock(Word actor)
{
    if (actor && wire_recovery_clock.actor == actor) {
        if (FIELD(float, actor, MAIN_MOTION_RATE) == wire_recovery_clock.applied_main)
            FIELD(float, actor, MAIN_MOTION_RATE) = wire_recovery_clock.main_rate;
        if (FIELD(float, actor, PLAYER_MOTION_RATE) == wire_recovery_clock.applied_player)
            FIELD(float, actor, PLAYER_MOTION_RATE) = wire_recovery_clock.player_rate;
    }
    wire_recovery_clock.actor = 0;
    wire_recovery_clock.motion = 0;
}

#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
static unsigned cb_recovery_frames(unsigned action, unsigned phase, unsigned physics,
    unsigned motion, bool drawn, unsigned previous);

/* 30237, 64:12..15 MOT268 and 64:17 MOT282 finish at 116/74.
 * Use the ChargeAxe recovery cut for the last phase only. The short
 * roar has a fixed GU cutoff. Small wind and flinches already end sooner.
 * Keep these OUT of wire_recovery_motions: try_wirefall uses that list. */
static const struct WireRecoveryMotion *cb_stagger_clock(unsigned action,unsigned phase,
                                                         unsigned physics,unsigned motion)
{
    static const struct WireRecoveryMotion phases[] = {
        {12,268,0,2,0,0,116,0}, {13,268,0,2,0,0,116,0},
        {14,268,0,2,0,0,116,0}, {15,268,0,2,0,0,116,0},
        {17,282,0,3,0,0, 74,0},
    };
    for (unsigned i=0; i<sizeof(phases)/sizeof(*phases); ++i) {
        const struct WireRecoveryMotion *p = phases+i;
        if (action == p->action && phase == p->phase && motion == p->motion && physics == p->physics)
            return p;
    }
    return 0;
}
#endif

static void update_wirefall_recovery_clock(Word actor)
{
    const struct WireRecoveryMotion *motion = wirefall_recovery_motion(actor);
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    if (!motion && actor && FIELD(uint16_t,actor,ACTION_GROUP) == 64)
        motion = cb_stagger_clock(FIELD(uint16_t,actor,ACTION_NO),FIELD(uint8_t,actor,DAMAGE_ACTION_PHASE),
                                  FIELD(uint8_t,actor,PHYSICS_MODE),FIELD(uint16_t,actor,MAIN_MOTION));
#endif
    if (wire_recovery_clock.actor == actor && wire_recovery_clock.motion == motion) return;
    stop_wirefall_recovery_clock(actor);
    if (!motion) return;

    unsigned frames = motion->source_frames;
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    frames = cb_recovery_frames(motion->action,motion->phase,motion->physics,motion->motion,
        (FIELD(uint8_t,actor,DRAWN)&1) != 0,motion->previous);
    if (!frames) return;
#endif
    wire_recovery_clock.actor = actor;
    wire_recovery_clock.motion = motion;
    float scale = (float)(motion->end_frame - motion->first_frame) / frames;
    wire_recovery_clock.main_rate = FIELD(float, actor, MAIN_MOTION_RATE);
    wire_recovery_clock.player_rate = FIELD(float, actor, PLAYER_MOTION_RATE);
    wire_recovery_clock.applied_main = wire_recovery_clock.main_rate * scale;
    wire_recovery_clock.applied_player = wire_recovery_clock.player_rate * scale;
    FIELD(float, actor, MAIN_MOTION_RATE) = wire_recovery_clock.applied_main;
    FIELD(float, actor, PLAYER_MOTION_RATE) = wire_recovery_clock.applied_player;
}

#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
static bool cb_select_wirefall(Word actor,unsigned action,unsigned physics,bool *ground,bool *front_hit)
{
    unsigned node = cb_wirefall_route(action,physics,FIELD(uint8_t,actor,DRAWN)&1);
    bool neutral = FIELD(uint16_t,actor,STICK_MAGNITUDE) < FIELD_STICK_MIN;
    unsigned cast = cb_wirefall_cast(node,neutral,front_hit);
    if ((cast != 1072 && cast != 1078) || (cast == 1078) != *ground) return false;
#ifdef CB_TRACE_FSM
    obs_line(actor,'w',node,neutral ? 4 : 0,FIELD(float,actor,MAIN_FRAME));
#endif
    return true;
}
#define RISE_WIREFALL_SELECT cb_select_wirefall
#endif
#include "../rise_shared_wire/wirefall_start.inc"
#undef RISE_WIREFALL_SELECT

#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
#include "cb_wire.inc"
#endif

static const struct WireLandMotion *active_wire_land_motion(void)
{
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    return &cb_wire_land;
#else
    return &wire_land_motions[wiredash.landing];
#endif
}

static bool wire_landing_wire_window(Word actor)
{
    if (!wire_landing_active(actor)) return false;
    const struct WireLandMotion *motion = active_wire_land_motion();
    return FIELD(float, actor, MAIN_FRAME) >= (float)motion->wire - motion->wire_pre;
}

static bool queue_wiredash_input(Word actor, unsigned kind)
{
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    if (!cb_wire_route(actor,kind,true)) return false;
    if (cb_roll_run_bound(actor) && !cb_wire_route(actor,kind,false)) {
        field_gait.join_wire = kind + 1;
        return true;
    }
#endif
    if (!wire_landing_active(actor)) return start_wiredash(actor, kind);
    if (!wire_landing_wire_window(actor)) return false;
    wiredash.pending_wire = kind + 1;
    return true;
}

static bool stage_wire_landing(Word actor, enum WireLanding landing, unsigned slot, unsigned length, unsigned blend)
{
    if (!contains_motion_set(actor, &slot, 1) || !dash_stage_blended(actor, DASH_LAND, slot, blend)) return false;
    wiredash.landing = landing;
    wiredash.land_length = length;
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    cb_bind_wire_land(landing,slot);
#endif
    if (landing == WIRE_LARGE_WAIT) set_main_motion_rate(actor, 1.3f);
    return true;
}

static bool play_wire_landing(Word actor, enum WireLanding landing)
{
    const struct WireLandMotion *motion = &wire_land_motions[landing];
    unsigned blend = 0;
    if (wiredash.phase == DASH_FALL || wiredash.phase == DASH_WIREFALL_FLIGHT ||
        wiredash.phase == DASH_WIREFALL_LOOP) {
        /* Wirefall flight keeps the two weapons on the back until touchdown. */
        blend = 10;
    } else if (landing == WIRE_LARGE_TURN) {
        blend = 8;
    } else if (wiredash.phase == DASH_DROP) {
        blend = 6;
    }
#ifndef RISE_LS_ITEMS
    if (wiredash.phase == DASH_EVADE) blend = 10;
#endif
    return stage_wire_landing(actor, landing, motion->slot, motion->length, blend);
}

static enum WireHeading wire_steer(Word actor, uint16_t facing)
{
    int turn = (int16_t)(input_heading(actor) - facing);
    if (turn >= 24576 || turn <= -24576) return WIRE_BACK;
    if (turn >= 8192) return WIRE_LEFT;
    if (turn <= -8192) return WIRE_RIGHT;
    return WIRE_FRONT;
}

static uint16_t wire_steered_heading(uint16_t facing, enum WireHeading turn)
{
    static const uint16_t turns[] = {0, 32768, 16384, 49152};
    return facing + turns[turn];
}

static enum WireLanding wire_level_landing(enum WireTouchdown strength, bool moving)
{
    static const enum WireLanding landings[][2] = {
        [TOUCH_LIGHT] = {WIRE_LIGHT_WAIT, WIRE_LIGHT_RUN},
        [TOUCH_MIDDLE] = {WIRE_MIDDLE_WAIT, WIRE_MIDDLE_RUN},
        [TOUCH_LARGE] = {WIRE_LARGE_WAIT, WIRE_LARGE_RUN},
    };
    return landings[strength][moving];
}

static void wire_touchdown(Word actor, enum WireTouchdown strength)
{
    bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    uint16_t facing = FIELD(uint16_t, actor, HEADING);
    enum WireHeading turn = moving && strength == TOUCH_SLIDE ? wire_steer(actor, facing) : WIRE_FRONT;
    enum WireLanding landing = strength == TOUCH_SLIDE ? WIRE_SLIDE_FRONT + turn : wire_level_landing(strength, moving);
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    if (wiredash.phase == DASH_WIREFALL_FLIGHT || wiredash.phase == DASH_WIREFALL_LOOP) {
        const struct CbFsmEdge *e = cb_wirefall_land(cb_wire_source(),strength == TOUCH_LARGE,moving);
        for (unsigned i=WIRE_MIDDLE_WAIT; e && i<=WIRE_LARGE_RUN; ++i) {
            if (cb_wire_land_node(i,0) != e->to) continue;
            landing = (enum WireLanding)i;
            wiredash.recovery_land = true;
            break;
        }
    }
#endif
    wiredash.land_basis = facing;
    wiredash.land_heading = wire_steered_heading(facing, turn);
    FIELD(float, actor, POSITION_Y) = FIELD(float, actor, FLOOR_Y);
    stop_air_motion(actor);
    if (play_wire_landing(actor, landing)) {
        forge_log(1, "[rise-cb] wire land %u after %.1f release frames",
            wire_land_motions[landing].slot, (double)wiredash.release_time);
    } else {
        wiredash.actor = 0;
        request_action(actor, 1, 0);
    }
}

static bool __attribute__((unused)) wire_air_spirit_or_axe_pressed(unsigned pressed, unsigned held)
{
#ifdef RISE_LS_ITEMS
    return ls_sheathed_spirit_pressed(pressed, held);
#else
    (void)held;
    return sheathed_axe_pressed(pressed);
#endif
}

#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
/* 1079 tests contact before a draw. The other three nodes can draw on
 * their last airborne update. Keep the game's ground test and wire cost. */
static void update_wirefall_flight(Word actor,float frame,unsigned pressed,unsigned held)
{
    (void)held;
    unsigned node = cb_wire_source();
    bool ground = hopper_grounded(actor);
    wiredash.release_time += cb_passive_step(actor);
    if ((!ground || node != 1079) && dash_airborne(actor) &&
        !weapon_commands_suppressed(actor) && !scroll_menu_open()) {
        unsigned action = cb_wire_draw(actor,node,frame,pressed,&wiredash.follow);
        if (action && cb_launch_wire_attack(actor,action,true)) return;
    }
    if (ground) {
        float heavy = wiredash.ground_wirefall ? 70.f : 80.f;
        wire_touchdown(actor,wiredash.release_time >= heavy-.001f ? TOUCH_LARGE : TOUCH_MIDDLE);
    } else if (wiredash.phase == DASH_WIREFALL_FLIGHT && frame >= 87.f) {
        const struct CbFsmEdge *end = cb_end(node);
        if (end && end->to == cb_wirefall_node(wiredash.ground_wirefall,true))
            dash_stage_blended(actor,DASH_WIREFALL_LOOP,WIREFALL_LOOP_SLOT,end->blend);
    }
}
#else
#include "../rise_shared_wire/wirefall_flight.inc"
#endif

static void leave_wire_landing(Word actor, bool moving, bool sprint)
{
    const struct WireLandMotion *motion = active_wire_land_motion();
    unsigned slot = current_blade_slot(actor);
    finish_wire_landing(actor);
    if (!moving) {
        request_action(actor, 1, 0);
        return;
    }

    /* Rise lands directly in its run/dash loops. Match the planted foot at
       the end of each running clip. Early dash phases are sampled at the
       source's first allowed exit, and walk uses the same half-stride. */
    static const uint8_t run_phase[] = {
        [WIRE_MIDDLE_RUN] = 26, [WIRE_LARGE_TURN] = 26,
        [WIRE_SLIDE_FRONT] = 26, [WIRE_SLIDE_LEFT] = 26, [WIRE_SLIDE_RIGHT] = 26,
        [WIRE_SLIDE_RUN] = 26,
    };
    static const uint8_t dash_phase[] = {
        [WIRE_LIGHT_WAIT] = 28, [WIRE_MIDDLE_WAIT] = 5, [WIRE_LARGE_WAIT] = 3,
        [WIRE_LIGHT_RUN] = 23, [WIRE_MIDDLE_RUN] = 6,
        [WIRE_LARGE_RUN] = 37, [WIRE_LARGE_TURN] = 36,
        [WIRE_SLIDE_FRONT] = 18, [WIRE_SLIDE_BACK] = 18, [WIRE_SLIDE_LEFT] = 35, [WIRE_SLIDE_RIGHT] = 47,
        [WIRE_SLIDE_RUN] = 0,
    };
    static const uint8_t slide_dash_phase[] = {35, 29, 35, 2, 8, 0, 32, 29, 2, 30, 0, 36};
    unsigned first = sprint ? dash_phase[wiredash.landing] : run_phase[wiredash.landing];
    if (wiredash.landing == WIRE_SLIDE_RUN) {
        if (sprint && slot >= 331 && slot <= 342) first = slide_dash_phase[slot - 331];
        else if ((slot >= 334 && slot <= 336) || slot == 339) first = 0;
    }
    bool walk = !sprint && FIELD(uint16_t, actor, STICK_MAGNITUDE) < FIELD_STICK_RUN;
    unsigned action = sprint ? FIELD_DASH_ACTION : walk ? FIELD_LIGHT_WALK_ACTION : FIELD_RUN_ACTION;
    if (walk && first) first = 36;
    bool carry = capture_field_gait_step(actor, wiredash.land_length, 1.f);
    if (carry && find_root_turn(slot)) field_gait.carry_heading = wiredash.land_basis;
    unsigned blend = sprint ? 10 : walk ? 12 : motion->run ? 6 : 16;
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
    if ((wiredash.natural_land || wiredash.recovery_land) && !walk) {
        unsigned node = cb_wire_land_node(wiredash.landing,slot);
        const struct CbFsmEdge *exit = motion->run && !sprint ? cb_end(node) :
            cb_edge(node,CB_FSM_STICK,motion->run ? 1 : 2);
        if (exit && exit->to == (sprint ? 1859 : 1856)) {
            first = exit->entry;
            blend = exit->blend;
        }
    }
#endif
    enter_field_gait(actor, action, first, blend);
    if (carry && field_gait.entering == actor) field_gait.carry_step_actor = actor;
}

static void update_wire_landing(Word actor, float frame, unsigned pressed, unsigned held)
{
#ifndef RISE_LS_ITEMS
    (void)held;
#endif
    const struct WireLandMotion *motion = active_wire_land_motion();
    bool moving = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    bool sprint = field_sprint_held() && FIELD(float, actor, ROLL_STAMINA) > RISE_RUN_STAMINA_LIMIT;
    bool commands = !weapon_commands_suppressed(actor) && !scroll_menu_open();
    /* The root solver removes the authored yaw from displacement. Carry
       that yaw in the actor basis shared by the landing and gait poses. */
    apply_root_turn(actor, find_root_turn(current_blade_slot(actor)), wiredash.land_basis, frame);
    if (frame >= (float)motion->wire - motion->swap_pre && scroll_chord(actor, true))
        wiredash.pending_swap = true;
    if (commands && frame >= (float)motion->draw - motion->draw_pre) {
        if (sheathed_axe_pressed(pressed)) wiredash.follow |= WIRE_FOLLOW_AXE;
        if (pressed & PAD_X) wiredash.follow |= WIRE_FOLLOW_SWORD;
    }
    if (commands && motion->roll && frame >= (float)motion->roll - motion->roll_pre && (pressed & PAD_B)) {
        wiredash.follow |= WIRE_FOLLOW_ROLL;
        wiredash.evade_heading = input_heading(actor);
    }
    if (commands && motion->roll && frame >= motion->roll && (wiredash.follow & WIRE_FOLLOW_ROLL)) {
        wiredash.follow &= ~WIRE_FOLLOW_ROLL;
        if (motion->run && FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
            finish_wire_landing(actor);
            request_rise_roll(actor, wiredash.evade_heading);
            return;
        }
        if (!motion->run && !moving) {
            finish_wire_landing(actor);
            request_action(actor, 1, 24);
            return;
        }
    }
    if (wiredash.pending_swap && frame >= motion->wire && !radial_owns_input(actor)) {
        wiredash.pending_swap = false;
        wiredash.pending_wire = 0;
        if (start_scroll(actor)) {
            finish_wire_landing(actor);
            return;
        }
    }
    if (wiredash.pending_wire && frame >= motion->wire && !radial_owns_input(actor)) {
        unsigned kind = wiredash.pending_wire - 1;
        wiredash.pending_wire = 0;
        if (start_wiredash(actor, kind)) return;
    }
#ifdef RISE_LS_ITEMS
    if (wiredash.landing == WIRE_LARGE_RUN && moving && frame >= 30.f && frame <= 34.f) {
#else
    if (moving && cb_due(cb_wire_reverse,frame)) {
#endif
        if (wire_steer(actor, FIELD(uint16_t, actor, HEADING)) == WIRE_BACK &&
            play_wire_landing(actor, WIRE_LARGE_TURN)) {
            wiredash.land_heading = input_heading(actor);
            return;
        }
    }
#ifdef RISE_LS_ITEMS
    if (!motion->run && !motion->pivot && moving && frame >= motion->move) {
        leave_wire_landing(actor, true, sprint);
        return;
    }
#endif
    if (commands && frame >= motion->draw && (wiredash.follow & (WIRE_FOLLOW_AXE | WIRE_FOLLOW_SWORD))) {
        enum RollDraw draw = wiredash.follow & WIRE_FOLLOW_AXE ? ROLL_DRAW_AXE :
            (moving ? ROLL_DRAW_SWORD : ROLL_DRAW_READY);
        wiredash.follow &= ~(WIRE_FOLLOW_AXE | WIRE_FOLLOW_SWORD);
        if (begin_ground_draw(actor, draw, moving ? input_heading(actor) : wiredash.land_heading)) {
            finish_wire_landing(actor);
            return;
        }
    }
    /* Check the authored frame once, including when the preceding step crossed it. */
    const bool pivot = motion->pivot && !wiredash.pivot_checked && frame >= motion->pivot;
    if (pivot) wiredash.pivot_checked = true;
#ifndef RISE_LS_ITEMS
    /* Binding the continuation clears the pending command fields. A
       buffered second wire/swap must survive the slide's pivot. */
    bool buffered = wiredash.pending_wire || wiredash.pending_swap || wiredash.follow;
    if (pivot && moving && !buffered) {
#else
    if (pivot && moving) {
#endif
        enum WireHeading turn = wire_steer(actor, wiredash.land_heading);
        unsigned direction = turn == WIRE_LEFT ? 1 : turn == WIRE_RIGHT ? 2 : 0;
        unsigned entry = wiredash.landing - WIRE_SLIDE_FRONT;
        if (stage_wire_landing(actor, WIRE_SLIDE_RUN, wire_slide_runs[entry][direction].slot,
                wire_slide_runs[entry][direction].length, direction ? 4 : 10)) {
            if (direction) wiredash.land_heading = wire_steered_heading(wiredash.land_heading, turn);
            return;
        }
    }
#ifndef RISE_LS_ITEMS
    /* Ordinary movement shares the sprint exit. A stick first pushed
       after a medium touchdown uses the same step as one held in air.
       Keep the heavier landing, slide entry and command windows intact. */
    unsigned move = motion->move;
    bool ready = motion->pivot ? wiredash.pivot_checked : frame >= move;
#if defined(CB_FSM_DATA_H)
    /* The Field landing uses separate stick and motion-end exits. Wire
     * skills retain Radiant's earlier ordinary run on the sprint window. */
    if (wiredash.natural_land) {
        unsigned node = cb_wire_source();
        const struct CbFsmEdge *edge = cb_edge(node,CB_FSM_STICK,motion->run ? 1 : 2);
        const struct CbFsmEdge *end = cb_end(node);
        ready = moving && (!motion->run || sprint) && cb_due(edge,frame);
        if (!ready && motion->run && end && end->cut && blade_exit_due(actor,frame,end->cut)) {
            ready = true;
            sprint = false;
        }
    }
#endif
    if (!buffered && !scroll_menu_open() && !radial_owns_input(actor) && !forge_graphics_isMenuOpen()) {
        if (wiredash.landing == WIRE_SLIDE_RUN && moving && frame >= 5.f &&
            wire_steer(actor, wiredash.land_heading) == WIRE_BACK)
            ready = true;
        if (ready && (moving || motion->run)) {
            leave_wire_landing(actor, moving, moving && sprint);
            return;
        }
    }
#else
    if (motion->pivot && moving && frame >= motion->move) {
        leave_wire_landing(actor, true, sprint);
    } else if (motion->run && moving && frame >= motion->move && sprint) {
        leave_wire_landing(actor, true, true);
    } else if (commands && motion->item && frame >= motion->item &&
        (pressed & PAD_Y) && !(held & PAD_L) && begin_selected_item(actor)) {
        finish_wire_landing(actor);
        return;
    } else
#endif
    if (frame >= wiredash.land_length ||
            (motion->run && moving && frame + FIELD(float, actor, 0x1c) >= wiredash.land_length)) {
        if (!moving && wiredash.landing >= WIRE_SLIDE_FRONT) face_heading(actor, wiredash.land_heading);
        leave_wire_landing(actor, moving, false);
    }
}

static bool start_wire_dodge(Word actor, uint16_t heading)
{
#ifdef RISE_LS_ITEMS
    const unsigned blend = 0;
#else
    /* Release the outgoing pose before the fast roll around MOT20 F8. */
    const unsigned blend = 6;
#endif
    if (FIELD(float, actor, ROLL_STAMINA) < 150.f || !dash_stage_blended(actor, DASH_EVADE, WIRE_DODGE, blend))
        return false;
    wiredash.release_time = 0.f;
#ifdef RISE_LS_ITEMS
    face_heading(actor, heading);
    hopper_impulse(actor, 15.f, 20.f, -.8f);
#else
    start_wire_air_turn(actor, heading, 15.f, 20.f, -.8f);
#endif
    typedef void (__attribute__((pcs("aapcs-vfp"))) *SetInvulnerability)(Word, Word, float);
    ((SetInvulnerability)(uintptr_t)(base + 0x2a6760))(actor, 1, rise_roll_invulnerability);
    /* Use the fixed evasion cost so GU applies Constitution on this bind only. */
    typedef void (__attribute__((pcs("aapcs-vfp"))) *EscapeCost)(Word, Word, float);
    ((EscapeCost)(uintptr_t)(base + 0x2a5ebc))(actor, 0, -150.f);
    /* Air Escape is an F0 event. Only a bound dodge reaches this point.
       GU 1.4.0 handles blights, blast and the hunter's skills in one call. */
    if (FIELD(Word, base, 0x2a645c) == 0xe92d4830u &&
        FIELD(Word, base, 0x2a6460) == 0xed2d8b02u)
        call(0x2a645c, actor, 0, 0, 0);
    return true;
}

static bool release_wire_hang(Word actor, bool timed_out)
{
    if (!dash_stage(actor, DASH_DROP, WIRE_HANG_RELEASE)) return false;
    wiredash.release_time = 0.f;
    hopper_impulse(actor, timed_out ? 1.8f : 10.f, timed_out ? 1.f : 5.f, timed_out ? -1.f : -1.2f);
    return true;
}

static bool update_wire_air_commands(Word actor, float frame, unsigned pressed, unsigned held,
                                     const struct WirePullMotion *pull)
{
    bool hanging = wiredash.phase == DASH_HANG;
    bool travelling = wiredash.phase == DASH_PULL || wiredash.phase == DASH_FALL;
    bool steering = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
#ifdef RISE_LS_ITEMS
    bool hang_start = hanging && extended_source[wiredash.slot] == WIRE_HANG_START;
    unsigned start = hang_start ? 30 : wiredash.phase == DASH_EVADE ? 40 :
        wiredash.phase == DASH_PULL && !wiredash.airborne && extended_source[wiredash.slot] == pull->start ? 6 : 0;
    unsigned pre = hang_start ? 10 : wiredash.phase == DASH_EVADE ? 20 : start;
    if (in_input_window(frame, start, 0, pre)) {
        if (wire_air_spirit_or_axe_pressed(pressed, held)) wiredash.attack |= WIRE_FOLLOW_AXE;
        if (pressed & PAD_X) wiredash.attack |= WIRE_FOLLOW_SWORD;
    }
    bool ready = frame >= start;
    /* Hover buffers a directional evade before its own draw window. */
    if (hanging && (pressed & PAD_B)) {
        if (steering) {
            wiredash.evade = true;
            wiredash.evade_heading = input_heading(actor);
        } else if ((!hang_start || frame >= 30.f) && release_wire_hang(actor, false)) return true;
    }
    if (wiredash.evade && wiredash.age >= 10.f) {
        if (start_wire_dodge(actor, wiredash.evade_heading)) return true;
        wiredash.evade = false;
    }
    if (wiredash.attack && !wiredash.evade && ready) {
        unsigned action = (wiredash.attack & WIRE_FOLLOW_AXE) ? AIR_SHEATHED_AXE_ACTION : AIR_SWORD_SLASH;
        float gravity = FIELD(float, actor, GRAVITY);
        FIELD(float, actor, GRAVITY) = -1.5f;
        if (start_air_follow(actor, action, false)) {
            wiredash.actor = 0;
            return true;
        }
        wiredash.attack = 0;
        FIELD(float, actor, GRAVITY) = gravity;
    }
#else
    unsigned node = cb_wire_air_node(pull);
    unsigned action = cb_wire_draw(actor,node,frame,pressed,&wiredash.attack);
    (void)held;
    if (hanging && (pressed & PAD_B)) {
        if (steering && cb_open(cb_command(node,29),frame)) {
            wiredash.evade = true;
            wiredash.evade_heading = input_heading(actor);
        } else if (!steering && cb_due(cb_command(node,40),frame) &&
                   release_wire_hang(actor,false)) return true;
    }
    if (wiredash.evade && cb_due(cb_command(node,29),frame)) {
        if (start_wire_dodge(actor,wiredash.evade_heading)) return true;
        wiredash.evade = false;
    }
    if (action && !wiredash.evade) {
        if (cb_launch_wire_attack(actor,action,false)) return true;
        wiredash.attack = 0;
    }
    if (travelling) {
        if (!cb_due(cb_command(node,24),frame)) pressed &= ~PAD_B;
        if (!cb_due(cb_command(node,1),frame)) pressed &= ~PAD_A;
    }
#endif
    if (travelling && steering && (pressed & PAD_B) && start_wire_dodge(actor, input_heading(actor))) return true;
    if (!travelling || !(pressed & PAD_A) || !dash_stage(actor, DASH_HANG, WIRE_HANG_START))
        return false;
    FIELD(float, actor, GRAVITY) = 0.f;
    for (unsigned i = 0; i < 3; ++i) FIELD(float, actor, VELOCITY + i * 4) = 0.f;
    return true;
}


static void update_wiredash(Word actor)
{
    if (!dash_bound(actor)) return;
    Word pad = gameplay_pad();
    unsigned pressed = pad ? FIELD(Word,pad,PAD_PRESSED) : 0;
    unsigned held = pad ? FIELD(Word,pad,PAD_HELD) : 0;
#ifdef RISE_LS_ITEMS
    if(ls_wire_edge_actor==actor){
        pressed |= ls_wire_edges;
        held = ls_wire_held;
    }
    ls_wire_edge_actor=0;
    ls_wire_edges=0;
#endif
    float frame = FIELD(float,actor,MAIN_FRAME);
    float step = FIELD(float, actor, 0x1c);
    wiredash.age += step;
#ifndef RISE_LS_ITEMS
    if (wiredash.air_turn_start != wiredash.air_turn_target)
        update_wire_air_turn(actor, frame);
#endif
    if (wiredash.phase == DASH_CAST || wiredash.phase == DASH_PULL || wiredash.phase == DASH_FALL)
        wiredash.camera_age += step;
    if (wiredash.phase == DASH_WIREFALL_CAST) {
        wirefall_cast_steer(actor, frame);
        /* MOT 130 has no command or landing transitions before completion. */
#if defined(CB_FSM_DATA_H) && !defined(RISE_LS_ITEMS)
        const struct CbFsmEdge *flight = cb_end(wiredash.ground_wirefall ? 1078 : 1072);
        if (frame >= 29.f && flight && flight->to == cb_wirefall_node(wiredash.ground_wirefall,false) &&
            dash_stage_blended(actor,DASH_WIREFALL_FLIGHT,WIREFALL_FLIGHT_SLOT,flight->blend))
#else
        if (frame >= 29.f && dash_stage_blended(actor, DASH_WIREFALL_FLIGHT, WIREFALL_FLIGHT_SLOT,
                wiredash.ground_wirefall ? 10 : 0))
#endif
            hopper_impulse(actor, 15.f, 20.f, -.8f);
        return;
    }
    if (wiredash.phase == DASH_WIREFALL_FLIGHT || wiredash.phase == DASH_WIREFALL_LOOP) {
        update_wirefall_flight(actor, frame, pressed, held);
        return;
    }
    if (wiredash.phase == DASH_LAND) {
        update_wire_landing(actor, frame, pressed, pad ? FIELD(Word, pad, PAD_HELD) : 0);
        return;
    }
    if (wiredash.phase == DASH_FALL || wiredash.phase == DASH_DROP || wiredash.phase == DASH_EVADE)
        wiredash.release_time += step;
    const struct WirePullMotion *pull = &wire_pull_motions[wiredash.airborne][wiredash.kind];
    if (wiredash.phase != DASH_CAST && dash_airborne(actor) &&
        !weapon_commands_suppressed(actor) && !scroll_menu_open() &&
        update_wire_air_commands(actor, frame, pressed, held, pull)) return;
    if (wiredash.phase == DASH_CAST) {
        /* MotionEnd controls the launch. The earlier CreateForJump marker
           only tells the thread when to reach its anchor. */
        static const unsigned ends[2][3] = {{36, 39, 37}, {33, 33, 36}};
        if (wiredash.wait_cast && wiredash.kind == DASH_HIGH && frame < 48.f &&
            frame + step > WIRE_WAIT_LIFT_START && step > 0.f) {
            /* Pass only vertical root travel to GU jump physics. The body ARC
               retains the horizontal keys, which GU already integrates. */
            float lift = wire_wait_height(frame + step) - wire_wait_height(frame);
            hopper_impulse(actor, lift / step, 0.f, 0.f);
        }
        if (!wiredash.airborne && wiredash.kind == DASH_AIM && !wiredash.aim_lifted && frame >= 6.f) {
            /* Source AccelSet applies the first 6.5 GU before acceleration. */
            hopper_impulse(actor, 6.5f + .14f * step, .6f, -.28f);
            wiredash.aim_lifted = true;
        }
        if (wiredash.aim_lifted && frame < 37.f && frame + step > 36.f && step > 0.f) {
            /* The final root key still runs. The cast impulse stops at F36,
               when the source takes its last range sample for the throw. */
            float active = frame < 36.f ? 36.f - frame : 0.f;
            float fraction = active / step;
            for (unsigned i = 0; i < 3; ++i) FIELD(float, actor, VELOCITY + 4*i) *= fraction;
            FIELD(float, actor, GRAVITY) *= fraction * fraction;
        }
        float delta[3];
        float range = wire_anchor_vector(actor, delta);
        if (frame < (wiredash.wait_cast ? 48 : ends[wiredash.airborne][wiredash.kind])) {
            wiredash.cast_range = range;
            return;
        }
        unsigned blend = wiredash.wait_cast ? 0 : wiredash.kind == DASH_AIM ? 10 : 2;
        unsigned start = wiredash.wait_cast ? (wiredash.kind == DASH_HIGH ? 7 : 5) : 0;
        if (!dash_stage_from(actor, DASH_PULL, pull->start, blend, start)) return;
        const struct WireTrajectory *trajectory = &wire_trajectories[wiredash.airborne][wiredash.kind];
        /* For an airborne cast the handoff runs at the last visible cast
           frame. Ground casts already sampled the range before the final key. */
        float cast_range = wiredash.airborne ? range : wiredash.cast_range;
        wiredash.pull_time = cast_range * trajectory->lift_fraction / trajectory->speed;
        wiredash.release_range = cast_range * (1.f - trajectory->lift_fraction);
        FIELD(uint8_t, actor, PHYSICS_MODE) = 2;
        FIELD(uint8_t, actor, JUMP_FLAG) = 1;
        FIELD(float, actor, GRAVITY) = 0.f;
        wire_pull_velocity(actor, delta, range, trajectory->speed);
        face_heading(actor, wire_aim_heading(delta[0], delta[2], FIELD(uint16_t, actor, HEADING)));
        if (wiredash.pull_time < step) wire_pull_gravity(actor, step);
        return;
    }
    if (wiredash.phase == DASH_PULL) {
        if (wiredash.airborne && wiredash.age < wiredash.pull_time && !hopper_grounded(actor)) {
            /* MOT77 adds root motion on top of the wire. The next pull step
               points from the new position to the fixed anchor. If the root
               has already reached the release distance, keep the last speed. */
            float delta[3];
            float range = wire_anchor_vector(actor, delta);
            if (range <= wiredash.release_range) wiredash.pull_time = wiredash.age;
            else wire_pull_velocity(actor, delta, range, wire_trajectories[1][wiredash.kind].speed);
        }
        wire_pull_gravity(actor, step);
        /* Steep downward aim touches the floor during the pull. The source
           continues horizontally until its fall node is active for a tick. */
        if (hopper_grounded(actor)) {
            /* GU clears the jump velocity on contact. Keep feeding the
               active wire's horizontal movement through its collision pass. */
            FIELD(uint8_t, actor, PHYSICS_MODE) = 2;
            FIELD(uint8_t, actor, JUMP_FLAG) = 1;
            FIELD(float, actor, VELOCITY) = wiredash.pull_x;
            FIELD(float, actor, VELOCITY + 8) = wiredash.pull_z;
            if (wiredash.phase == DASH_FALL) return;
        }
    }
    if (wiredash.phase != DASH_PULL && hopper_grounded(actor)) {
        enum WireTouchdown strength = TOUCH_LIGHT;
        float time = wiredash.release_time + .001f;
        if (wiredash.phase == DASH_FALL) {
            const struct WireDropRule *rule = &wire_drop_rules[wiredash.airborne][wiredash.kind];
            strength = time >= rule->threshold ? rule->late : rule->early;
        } else if (wiredash.phase == DASH_EVADE) {
            strength = time >= 80.f ? TOUCH_LARGE : TOUCH_MIDDLE;
        } else if (wiredash.phase == DASH_DROP) {
            strength = time >= 110.f ? TOUCH_LARGE : time >= 50.f ? TOUCH_MIDDLE : TOUCH_LIGHT;
        }
        wire_touchdown(actor, strength);
    } else if (wiredash.phase == DASH_HANG && wiredash.age >= 600.f) {
        release_wire_hang(actor, true);
    } else if (wiredash.phase == DASH_HANG && extended_source[wiredash.slot] == WIRE_HANG_START && frame >= 404.f) {
        play_private_motion(actor, WIRE_HANG_LOOP, &wiredash.slot);
    } else if (wiredash.phase == DASH_DROP && extended_source[wiredash.slot] == WIRE_HANG_RELEASE && frame >= 153.f) {
        play_private_motion(actor, WIRE_HANG_FALL, &wiredash.slot);
    } else if ((wiredash.phase == DASH_PULL || wiredash.phase == DASH_FALL) &&
        extended_source[wiredash.slot] == pull->start && frame >= pull->length) {
        play_private_motion(actor, pull->loop, &wiredash.slot);
    }
}

