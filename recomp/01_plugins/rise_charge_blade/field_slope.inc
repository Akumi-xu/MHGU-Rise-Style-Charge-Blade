/* Bank 50 run and dash trees use the same two slope leaves. */
#include "field_slope_data.h"

enum {
    FIELD_SLOPE_UP_SLOT = 392, FIELD_SLOPE_DOWN_SLOT = 393,
    FIELD_SLOPE_TRACKS = 21, FIELD_SLOPE_TRACK_SIZE = 0x24,
    FIELD_SKELETON_JOINTS = 0x490, FIELD_SKELETON_CACHE = 0x5e0,
    FIELD_JOINT_CACHE_SIZE = 0x34, FIELD_DRAW_FRAME = 0x514, FIELD_ROOT_CURSOR = 0x590,
    FIELD_PREVIOUS_ROOT = 0x560,
};

struct FieldTrackCursor { Word row; float frame; Word key, reserved; };
struct FieldTrackValue { float axes[4]; };
typedef struct FieldTrackValue (__attribute__((pcs("aapcs-vfp"))) *FieldTrackSample)(
    struct FieldTrackCursor *, float);

static FieldTrackSample sample_field_track;
static Call original_field_root;
static struct {
    Word actor, bank, root_row;
    float angle, rate, root_side, root_frame;
    unsigned area;
} field_slope;

static float field_limit(float value, float limit)
{
    if (value > limit) return limit;
    return value < -limit ? -limit : value;
}

static float field_atan(float ratio)
{
    /* Reduce atan to |x| <= sqrt(2)-1 before evaluating its series. */
    float magnitude = ratio < 0.f ? -ratio : ratio;
    bool outside = magnitude > 1.f;
    float x = outside ? 1.f / magnitude : magnitude;
    float offset = 0.f;
    if (x > .414213562f) {
        x = (x - 1.f) / (x + 1.f);
        offset = .785398163f;
    }
    float sq = x * x;
    float angle = offset + x * (1.f + sq * (-1.f / 3.f + sq * (.2f + sq * (-1.f / 7.f + sq / 9.f))));
    if (outside) angle = 1.570796327f - angle;
    return ratio < 0.f ? -angle : angle;
}

static Word field_slope_track_table(Word bank, unsigned slot)
{
    if (!bank || FIELD(uint16_t, bank, 6) <= slot) return 0;
    Word clip = FIELD(Word, bank, 8 + 4 * slot);
    if (!clip || FIELD(Word, clip, 4) != FIELD_SLOPE_TRACKS ||
        FIELD(Word, clip, 8) != FIELD_SLOPE_ROOT_CYCLE + 1) return 0;
    return FIELD(Word, clip, 0);
}

static Word field_actor_bank(Word actor)
{
    Word resource = FIELD(Word, actor, 0xf18);
    return resource ? FIELD(Word, resource, 0x64) : 0;
}

/* The pure 90- and 180-degree leaves already carry their own root yaw.
   The forward leaf, and the normalized view used below, start with root XYZ. */
static Word field_start_track_table(Word bank, unsigned slot, unsigned end)
{
    if (!bank || FIELD(uint16_t, bank, 6) <= slot) return 0;
    Word clip = FIELD(Word, bank, 8 + 4 * slot);
    if (!clip || FIELD(Word, clip, 8) != end + 1) return 0;
    unsigned count = FIELD(Word, clip, 4);
    if (count != FIELD_SLOPE_TRACKS && count != FIELD_SLOPE_TRACKS + 1) return 0;
    Word table = FIELD(Word, clip, 0);
    if (!table) return 0;
    if (count == FIELD_SLOPE_TRACKS + 1) {
        if (FIELD(uint8_t, table, 1) != 3 || FIELD(uint8_t, table, 3) != 255) return 0;
        table += FIELD_SLOPE_TRACK_SIZE;
    }
    return FIELD(uint8_t, table, 1) == 4 && FIELD(uint8_t, table, 3) == 255 ? table : 0;
}

static bool field_start_blend_ready(Word actor, unsigned family)
{
    if (!sample_field_track || !original_field_root) return false;
    Word bank = field_actor_bank(actor);
    unsigned base_slot = FIELD_DIRECTION_START + 4 * family;
    unsigned end = family < 2 ? 30 : 40;
    return field_start_track_table(bank, field_forward_starts[family], end) &&
        field_start_track_table(bank, base_slot + 1, end) &&
        field_start_track_table(bank, base_slot + 3, end);
}

struct FieldTrackBlend {
    Word bound, first, second;
    float weight;
    unsigned end;
};

static bool field_start_mix(Word actor, struct FieldTrackBlend *mix)
{
    if (!field_gait.continuous_start || !field_gait_bound(actor)) return false;
    unsigned family = field_start_family(field_gait.source);
    if (family >= 4) return false;
    Word bank = field_actor_bank(actor);
    unsigned base_slot = FIELD_DIRECTION_START + 4 * family;
    unsigned end = family < 2 ? 30 : 40;
    int heading = field_gait.start_angle;
    unsigned magnitude = heading < 0 ? -heading : heading;
    bool past_side = magnitude > 16384;
    mix->bound = field_start_track_table(bank, field_gait.alias, end);
    Word side = field_start_track_table(bank, base_slot + 1, end);
    mix->first = past_side ? side : mix->bound;
    mix->second = past_side ? field_start_track_table(bank, base_slot + 3, end) : side;
    mix->weight = (magnitude - (past_side ? 16384 : 0)) / 16384.f;
    mix->end = end;
    return mix->bound && mix->first && mix->second;
}

static float field_loop_rate(Word actor)
{
    float speed = field_gait.source == FIELD_ESCAPE_LOOP ? 1.35f :
        field_gait.source == FIELD_DASH_LOOP ? 1.25f : 1.f;
    bool loop = field_run_loop_bound(actor) && field_gait.source != FIELD_ESCAPE_LOOP;
    Word bank = loop ? field_actor_bank(actor) : 0;
    bool slope_ready = loop && sample_field_track && original_field_root &&
        ((field_slope.actor == actor && field_slope.bank == bank) ||
         (field_slope_track_table(bank, FIELD_SLOPE_UP_SLOT) &&
          field_slope_track_table(bank, FIELD_SLOPE_DOWN_SLOT)));
    if (!slope_ready) {
        field_slope.actor = 0;
    } else {
        unsigned area = FIELD(uint8_t, actor, ROLL_AREA);
        if (field_slope.actor != actor || field_slope.area != area || field_slope.bank != bank) {
            field_slope.actor = actor;
            field_slope.area = area;
            field_slope.bank = bank;
            field_slope.root_row = 0;
            field_slope.root_side = 0.f;
            field_slope.angle = 0.f;
            field_slope.rate = .5f;
        }
        float dt = FIELD(float, actor, 0x1c) / 60.f;
        float angle = 0.f, ny = FIELD(float, actor, 0x1084);
        float nx = FIELD(float, actor, 0x1080), nz = FIELD(float, actor, 0x1088);
        if ((nx != 0.f || nz != 0.f) && ny > .01f &&
            !FIELD(uint8_t, actor, 0x2ed4) && !FIELD(uint8_t, actor, 0x1062)) {
            uint16_t heading = FIELD(uint16_t, actor, HEADING);
            float along = nx * hopper_sine(heading) + nz * hopper_sine(heading + 16384u);
            /* Positive means descending. Sunbreak uses sin(40 degrees) as the range. */
            angle = field_atan(along / ny);
        }
        if (dt > 0.f && (angle != field_slope.angle || field_slope.rate != .5f || angle != 0.f)) {
            field_slope.angle += field_limit(angle - field_slope.angle, 3.141592654f * dt);
            float target = .5f + field_limit(field_slope.angle / (2.f * .64278761f), .5f);
            field_slope.rate += field_limit(target - field_slope.rate, dt);
        }
        if (field_gait.source == FIELD_RUN_LOOP && field_slope.rate > 1.f / 1.3f)
            speed = 1.3f * field_slope.rate;
    }
    if (slope_ready || field_dash_loop(field_gait.source) || field_gait.source == FIELD_TIRED_LOOP) {
        /* GU multiplies this requested rate by its slope coefficient later. */
        float native_slope = FIELD(float, actor, WALK_MOTION_RATE_SCALE);
        if (native_slope > 0.f) speed /= native_slope;
    }
    return speed;
}

static struct FieldTrackValue field_sample_track(Word row, float frame)
{
    struct FieldTrackCursor cursor = {row, 0.f, FIELD(Word, row, 0xc), 0};
#ifdef CB_RELINK_PILOT
    struct { struct FieldTrackCursor cursor; float frame; struct FieldTrackValue result; } req={cursor,frame,{{0}}};
    static unsigned checked;
    static bool incompatible;
    if (!incompatible && cb_native(CB_TRACK,field_slope.actor,(Word)(uintptr_t)&req,0)==1) {
        // On a new host verify a small sample against the original read-only
        // cursor before relying on the four-register return convention.
        if (checked<16) {
            struct FieldTrackValue ref=sample_field_track(&cursor,frame);
            for (unsigned i=0;i<4;i++) if (ref.axes[i]!=req.result.axes[i]) {
                incompatible=true;
                forge_log(2,"[rise-cb] RM track mismatch, restoring guest sampler");
                return ref;
            }
            if (++checked==16) forge_log(1,"[rise-cb] RM track 16 samples matched");
        }
        return req.result;
    }
#endif
    return sample_field_track(&cursor, frame);
}

static float field_sine_radians(float x)
{
    float sq = x * x;
    return x * (1.f + sq * (-1.f / 6.f + sq * (1.f / 120.f +
        sq * (-1.f / 5040.f + sq * (1.f / 362880.f - sq / 39916800.f)))));
}

static struct FieldTrackValue field_blend_track(
    struct FieldTrackValue center, struct FieldTrackValue edge, float weight, bool rotation, bool spherical)
{
    float dot = 0.f, norm = 0.f;
    if (rotation)
        for (unsigned i = 0; i < 4; ++i) dot += center.axes[i] * edge.axes[i];
    float sign = dot < 0.f ? -1.f : 1.f;
    float from = 1.f - weight, to = weight;
    float cosine = sign * dot;
    if (rotation && spherical && cosine < .9995f) {
        float sine;
        __asm__("vsqrt.f32 %0, %1" : "=t"(sine) : "t"(1.f - cosine * cosine));
        float angle = cosine > .000001f ? field_atan(sine / cosine) : 1.570796327f;
        from = field_sine_radians(from * angle) / sine;
        to = field_sine_radians(to * angle) / sine;
    }
    for (unsigned i = 0; i < 4; ++i) {
        center.axes[i] = center.axes[i] * from + edge.axes[i] * (sign * to);
        norm += center.axes[i] * center.axes[i];
    }
    if (rotation && norm > 0.f) {
        float length;
        __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(norm));
        for (unsigned i = 0; i < 4; ++i) center.axes[i] /= length;
    }
    return center;
}

struct FieldSlopeRow { Word type, flags[3]; struct FieldTrackValue value; };

struct FieldRootKey { float axes[3]; Word duration; };

static bool capture_field_gait_step(Word actor, float end, float rate)
{
    Word row = FIELD(Word, actor, FIELD_ROOT_CURSOR);
    float frame = FIELD(float, actor, FIELD_DRAW_FRAME), step = FIELD(float, actor, 0x1c) * rate;
    if (!sample_field_track || !row || FIELD(uint8_t, row, 0) != 3 || FIELD(uint8_t, row, 1) != 4 ||
        !(frame >= 0.f && frame <= end && step > 0.f && step <= end)) return false;
    if (frame + step > end) frame = end - step;
    struct FieldTrackValue first = field_sample_track(row, frame);
    struct FieldTrackValue next = field_sample_track(row, frame + step);
    field_gait.carry_step[0] = next.axes[0] - first.axes[0];
    field_gait.carry_step[1] = next.axes[2] - first.axes[2];
    field_gait.carry_heading = FIELD(uint16_t, actor, HEADING);
    return true;
}

/* A new GU motion starts its root cursor at its initial sample. Preserve the
   outgoing stride across that bind, before the usual world/terrain solve. */
static bool capture_drawn_step(Word actor, enum DrawnGait next_gait, float start)
{
    Word row = FIELD(Word, actor, FIELD_ROOT_CURSOR);
    const struct DrawnWalkMotion *clips = drawn_walk_motions[drawn_walk.sword];
    float end = clips[drawn_walk.gait].length;
    float frame = FIELD(float, actor, FIELD_DRAW_FRAME), step = FIELD(float, actor, 0x1c);
    bool looping = drawn_walk.gait == DRAWN_WALK_LOOP;
    if (drawn_walk.sword && drawn_walk.gait == DRAWN_STEP_FORWARD && next_gait == DRAWN_WALK_LOOP) {
        /* MOT5 and MOT4 overlap at the forward step. Use the incoming
           stride on both sides of the seam, including fractional ticks. */
        end = clips[DRAWN_WALK_LOOP].length;
        row = field_start_track_table(field_actor_bank(actor), clips[DRAWN_WALK_LOOP].slot, (unsigned)end);
        frame = start - step;
        if (frame < 0.f) frame += end;
        looping = true;
    }
    if (!sample_field_track || !row || FIELD(uint8_t, row, 0) != 3 || FIELD(uint8_t, row, 1) != 4)
        return false;
    if (!(frame >= 0.f && frame <= end && step > 0.f && step <= end)) return false;
    float next = frame + step;
    bool wrap = looping && next > end;
    if (!wrap && next > end) {
        next = end;
        frame = end - step;
    }
    struct FieldTrackValue a = field_sample_track(row, frame);
    struct FieldTrackValue b = field_sample_track(row, wrap ? next - end : next);
    struct FieldTrackValue cycle = wrap ? field_sample_track(row, end) : (struct FieldTrackValue){{0}};
    for (unsigned axis = 0; axis < 3; ++axis)
        drawn_walk.step_delta[axis] = b.axes[axis] - a.axes[axis] + cycle.axes[axis];
    if (drawn_walk.turn) {
        /* The outgoing solver removes the clip's root yaw. Once the loop
           is bound, express that last translation in its facing basis. */
        uint16_t yaw = (uint16_t)(int)root_turn_at(drawn_walk.turn, frame);
        float sine = hopper_sine(yaw), cosine = hopper_sine(yaw + 16384u);
        float x = drawn_walk.step_delta[0], z = drawn_walk.step_delta[2];
        drawn_walk.step_delta[0] = x * cosine - z * sine;
        drawn_walk.step_delta[2] = x * sine + z * cosine;
    }
    return true;
}

/* GU idle suppresses root translation for two ticks after changing action.
   These authored clips already displace the hunter during those ticks. */
static Word apply_starting_root(Word actor, Word b, Word c, Word d)
{
    FIELD(Word, actor, 0x4bc) &= ~1u;
    Word result = original_field_root(actor, b, c, d);
    FIELD(Word, actor, 0x4bc) |= 1u;
    return result;
}

static Word evaluate_field_root(Word actor, Word b, Word c, Word d)
{
#ifndef RISE_LS_ITEMS
    /* The advancing axe swing travels on the reserved stick from F0 while
     * the pose turns. GU still solves collision once. */
    const struct BladeEntryTurn *travel = 0;
    if (cb_axe_travel && axe_turn.delta && actor == axe_actor && !axe_transition && axe_active(actor))
        travel = &axe_turn;

    if (travel && !FIELD(uint8_t,actor,PHYSICS_MODE) && combat_active(actor)) {
        Word row = FIELD(Word,actor,FIELD_ROOT_CURSOR);
        float frame = FIELD(float,actor,FIELD_DRAW_FRAME);
        if (row && sample_field_track && FIELD(uint8_t,row,0) == 3 && FIELD(uint8_t,row,1) == 4 &&
            frame > 0.f && frame <= BLADE_ENTRY_TURN_FRAMES + 2.f && !(FIELD(Word,actor,0x4bc)&0x2028)) {
            /* GU converts to world space after this callback. Rotate only
             * the horizontal difference, leaving its vertical solve intact. */
            struct FieldTrackValue sample = field_sample_track(row,frame);
            float x = sample.axes[0] - FIELD(float,actor,FIELD_PREVIOUS_ROOT);
            float z = sample.axes[2] - FIELD(float,actor,FIELD_PREVIOUS_ROOT+8);
            uint16_t yaw = travel->from + travel->delta - FIELD(uint16_t,actor,HEADING);
            float sine = hopper_sine(yaw), cosine = hopper_sine(yaw+16384u);
            FIELD(float,actor,FIELD_PREVIOUS_ROOT) = sample.axes[0] - (x*cosine + z*sine);
            FIELD(float,actor,FIELD_PREVIOUS_ROOT+8) = sample.axes[2] - (z*cosine - x*sine);
        }
        Word result = original_field_root(actor,b,c,d);
        return result;
    }
#endif
    if (actor == hopper_actor && (hopper_phase == HOPPER_MORPH || hopper_phase == HOPPER_START) &&
        FIELD(float, actor, FIELD_DRAW_FRAME) < 3.f && (FIELD(Word, actor, 0x4bc) & 1u) &&
        hopper_weapon_bound(actor) && !FIELD(uint8_t, actor, PHYSICS_MODE) && combat_active(actor))
        return apply_starting_root(actor, b, c, d);
    if (actor == wiredash.actor && wiredash.phase == DASH_CAST && !wiredash.airborne &&
        FIELD(float, actor, FIELD_DRAW_FRAME) < 3.f && (FIELD(Word, actor, 0x4bc) & 1u) &&
        dash_bound(actor) && combat_active(actor))
        return apply_starting_root(actor, b, c, d);
    if (has_drawn_walk(actor)) {
        float frame = FIELD(float, actor, FIELD_DRAW_FRAME);
        bool start_moves = drawn_walk.gait <= DRAWN_TURN_RIGHT && frame < 3.f &&
            (FIELD(Word, actor, 0x4bc) & 1u);
        if ((!start_moves && !drawn_walk.carry_step) || FIELD(uint8_t, actor, PHYSICS_MODE) || !combat_active(actor))
            return original_field_root(actor, b, c, d);
        if (drawn_walk.carry_step) {
            drawn_walk.carry_step = false;
            Word row = FIELD(Word, actor, FIELD_ROOT_CURSOR);
            if (row && sample_field_track) {
                struct FieldTrackValue first = field_sample_track(row, frame);
                for (unsigned axis = 0; axis < 3; ++axis)
                    FIELD(float, actor, FIELD_PREVIOUS_ROOT + 4 * axis) = first.axes[axis] - drawn_walk.step_delta[axis];
            }
        }
        if (start_moves) return apply_starting_root(actor, b, c, d);
        return original_field_root(actor, b, c, d);
    }
    if (!field_gait_bound(actor) || FIELD(uint8_t, actor, PHYSICS_MODE))
        return original_field_root(actor, b, c, d);
    if (field_gait.carry_step_actor == actor && field_gait.entering != actor) {
        field_gait.carry_step_actor = 0;
        Word row = FIELD(Word, actor, FIELD_ROOT_CURSOR);
        if (row && sample_field_track && (field_gait_loop(field_gait.source)
#ifndef RISE_LS_ITEMS
            || cb_roll_run_node(field_gait.source)
#endif
            ) && combat_active(actor)) {
            /* The first sample after binding a new gait has no preceding
               position. Express the outgoing step in the new facing basis,
               then let the native solver advance and collide as usual. */
            struct FieldTrackValue first = field_sample_track(row, FIELD(float, actor, FIELD_DRAW_FRAME));
            uint16_t turn = field_gait.carry_heading - FIELD(uint16_t, actor, HEADING);
            float sine = hopper_sine(turn), cosine = hopper_sine(turn + 16384u);
            float x = field_gait.carry_step[0], z = field_gait.carry_step[1];
            FIELD(float, actor, FIELD_PREVIOUS_ROOT) = first.axes[0] - (x * cosine + z * sine);
            FIELD(float, actor, FIELD_PREVIOUS_ROOT + 8) = first.axes[2] - (z * cosine - x * sine);
            if (FIELD(Word, actor, 0x4bc) & 1u) return apply_starting_root(actor, b, c, d);
            return original_field_root(actor, b, c, d);
        }
    }
    struct FieldTrackBlend start;
    bool turning = field_start_mix(actor, &start);
    float side = 2.f * field_slope.rate - 1.f;
    if ((!turning && (actor != field_slope.actor || !field_run_loop_bound(actor) ||
            (side == 0.f && field_slope.root_side == 0.f))) || !combat_active(actor))
        return original_field_root(actor, b, c, d);
    unsigned end = turning ? start.end : FIELD_SLOPE_ROOT_CYCLE;
    Word expected = turning ? start.bound : field_slope_track_table(field_actor_bank(actor), field_gait.alias);
    struct FieldTrackCursor *cursor = (struct FieldTrackCursor *)(uintptr_t)(actor + FIELD_ROOT_CURSOR);
    if (!expected || cursor->row != expected || FIELD(uint8_t, expected, 0) != 3 ||
        (FIELD(Word, actor, 0x4bc) & (turning ? 0x2028 : 0x202c)) ||
        FIELD(Word, expected, 8) != sizeof(struct FieldRootKey) * (end + 1))
        return original_field_root(actor, b, c, d);

    struct FieldRootKey keys[FIELD_SLOPE_ROOT_CYCLE + 1];
    if (turning) {
        if (FIELD(uint8_t, start.first, 0) != 3 || FIELD(uint8_t, start.second, 0) != 3 ||
            FIELD(Word, start.first, 8) != sizeof(struct FieldRootKey) * (end + 1) ||
            FIELD(Word, start.second, 8) != sizeof(struct FieldRootKey) * (end + 1))
            return original_field_root(actor, b, c, d);
        const struct FieldRootKey *first = (const void *)(uintptr_t)FIELD(Word, start.first, 0xc);
        const struct FieldRootKey *second = (const void *)(uintptr_t)FIELD(Word, start.second, 0xc);
        uint16_t yaw = FIELD(uint16_t, actor, HEADING) - field_gait.origin;
        float sin_yaw = hopper_sine(yaw), cos_yaw = hopper_sine(yaw + 16384u);
        for (unsigned i = 0; i <= end; ++i) {
            float xyz[3];
            for (unsigned axis = 0; axis < 3; ++axis)
                xyz[axis] = first[i].axes[axis] + (second[i].axes[axis] - first[i].axes[axis]) * start.weight;
            /* The start tree blends in entry space. The GU root solver
               will turn this displacement into world space at today's yaw. */
            keys[i] = (struct FieldRootKey){{xyz[0] * cos_yaw - xyz[2] * sin_yaw, xyz[1],
                                            xyz[0] * sin_yaw + xyz[2] * cos_yaw}, i < end};
        }
    } else {
        unsigned center = field_gait.source == FIELD_DASH_LOOP ? FIELD_SLOPE_ROOT_DASH : FIELD_SLOPE_ROOT_RUN;
        unsigned edge = side < 0.f ? FIELD_SLOPE_ROOT_12 : FIELD_SLOPE_ROOT_13;
        float weight = side < 0.f ? -side : side;
        for (unsigned i = 0; i <= end; ++i) {
            for (unsigned axis = 0; axis < 3; ++axis) {
                float from = field_slope_root[center][i][axis];
                keys[i].axes[axis] = from + (field_slope_root[edge][i][axis] - from) * weight;
            }
            keys[i].duration = i < end;
        }
    }
    /* Use one blended curve for both root sample times. The native solver
       still differences the samples, blends with its next layer and turns
       the step into world space before collision. */
    Word row[FIELD_SLOPE_TRACK_SIZE / 4];
    for (unsigned i = 0; i < FIELD_SLOPE_TRACK_SIZE / 4; ++i) row[i] = FIELD(Word, expected, 4 * i);
    row[3] = (Word)(uintptr_t)keys;
    struct FieldTrackCursor saved = *cursor;
    *cursor = (struct FieldTrackCursor){(Word)(uintptr_t)row, 0.f, row[3], 0};
    if (turning) {
        /* Both ends of the step must use the same basis. GU's
           non-looping carrier also references the previous translation. */
        struct FieldTrackValue before = field_sample_track(cursor->row, field_gait.start_root_frame);
        for (unsigned axis = 0; axis < 3; ++axis)
            FIELD(float, actor, FIELD_PREVIOUS_ROOT + 4 * axis) = before.axes[axis];
        field_gait.start_root_frame = FIELD(float, actor, FIELD_DRAW_FRAME);
    } else {
        float previous = FIELD(float, actor, MAIN_FRAME);
        bool wrapped = (FIELD(uint16_t, actor, 0x4b6) & 4) != 0;
        if (field_slope.root_row == expected && previous == field_slope.root_frame &&
            (wrapped || side != field_slope.root_side)) {
            /* GU has already subtracted the bound flat clip's full displacement
               on wrap. Sample both ends of this step against the current slope. */
            struct FieldTrackValue before = field_sample_track(cursor->row, previous);
            for (unsigned axis = 0; axis < 3; ++axis)
                FIELD(float, actor, FIELD_PREVIOUS_ROOT + 4 * axis) = before.axes[axis] -
                    (wrapped ? keys[end].axes[axis] - keys[0].axes[axis] : 0.f);
        }
        field_slope.root_row = expected;
        field_slope.root_frame = FIELD(float, actor, FIELD_DRAW_FRAME);
        field_slope.root_side = side;
    }
    Word result = original_field_root(actor, b, c, d);
    *cursor = saved;
    return result;
}

static Word evaluate_field_pose(Call native, Word actor, Word b, Word c, Word d)
{
    if (!field_gait_bound(actor) || FIELD(uint8_t, actor, PHYSICS_MODE))
        return native(actor, b, c, d);
    struct FieldTrackBlend mix;
    bool turning = field_start_mix(actor, &mix);
    if (!turning) {
        float side = 2.f * field_slope.rate - 1.f;
        if (field_slope.actor != actor || !field_run_loop_bound(actor) || side == 0.f)
            return native(actor, b, c, d);
        Word bank = field_actor_bank(actor);
        mix.bound = mix.first = field_slope_track_table(bank, field_gait.alias);
        mix.second = field_slope_track_table(bank, side < 0.f ? FIELD_SLOPE_UP_SLOT : FIELD_SLOPE_DOWN_SLOT);
        mix.weight = side < 0.f ? -side : side;
    }
    if (!combat_active(actor)) return native(actor, b, c, d);
    unsigned joints = FIELD(Word, actor, FIELD_SKELETON_JOINTS);
    Word cache = FIELD(Word, actor, FIELD_SKELETON_CACHE);
    if (!mix.bound || !mix.first || !mix.second || joints != FIELD_SLOPE_TRACKS - 2 || !cache)
        return native(actor, b, c, d);
    float frame = FIELD(float, actor, FIELD_DRAW_FRAME);
    struct FieldSlopeRow rows[FIELD_SLOPE_TRACKS];
    Word cursors[FIELD_SLOPE_TRACKS] = {0};
    for (unsigned joint = 0; joint < joints; ++joint) {
        for (unsigned usage = 0; usage < 2; ++usage) {
            Word cursor = cache + joint * FIELD_JOINT_CACHE_SIZE + 0x10 * usage;
            Word row = FIELD(Word, cursor, 0);
            if (row <= mix.bound || row >= mix.bound + FIELD_SLOPE_TRACK_SIZE * FIELD_SLOPE_TRACKS) continue;
            unsigned index = (row - mix.bound) / FIELD_SLOPE_TRACK_SIZE;
            if (row != mix.bound + index * FIELD_SLOPE_TRACK_SIZE) continue;
            Word first = mix.first + index * FIELD_SLOPE_TRACK_SIZE;
            Word second = mix.second + index * FIELD_SLOPE_TRACK_SIZE;
            Word track_id = FIELD(Word, row, 0) >> 8;
            if (track_id != FIELD(Word, first, 0) >> 8 || track_id != FIELD(Word, second, 0) >> 8)
                continue;
            const bool rotation = usage == 0;
            cursors[index] = cursor;
            rows[index].type = rotation ? 2 : 1;
            rows[index].value = field_blend_track(field_sample_track(first, frame),
                field_sample_track(second, frame), mix.weight, rotation, turning);
            FIELD(Word, cursor, 0) = (Word)(uintptr_t)&rows[index];
        }
    }
    Word result = native(actor, b, c, d);
    for (unsigned i = 1; i < FIELD_SLOPE_TRACKS; ++i)
        if (cursors[i]) FIELD(Word, cursors[i], 0) = mix.bound + FIELD_SLOPE_TRACK_SIZE * i;
    return result;
}

static void install_field_slope(void)
{
    if (!morph_weapon_entry(0xafe6d4, 0xe92d47f0, 0xed2d8b02) ||
        !morph_weapon_entry(0x954a68, 0xe92d4ff0, 0xe24dd004) ||
        FIELD(Word, base, 0x951a24) != 0xeb000c0f) return;
    sample_field_track = (FieldTrackSample)(uintptr_t)(base + 0xafe6d4);
    forge_hook_create((void *)(uintptr_t)(base + 0x954a68), (void *)evaluate_field_root,
        (void **)&original_field_root);
}
