enum {
    DRINK_POSE_TRACKS = 20, DRINK_GAIT_TRACKS = 8, DRINK_PELVIS_POSITION = 1,
    DRINK_SPINE = 2, DRINK_FIRST_LEG = 14, DRINK_RENDER_FRAME = 0x514, DRINK_BOUNDARY_FRAMES = 10,
};
struct DrinkPose { float track[DRINK_POSE_TRACKS][4]; };
struct DrinkGaitPose { float track[DRINK_GAIT_TRACKS][4]; };
#include "medicine_pose_data.h"
#ifdef RISE_LS_ITEMS
#define DRINK_POSE_SLOT 81
#endif

static Call native_drink_skeleton, native_drink_skeleton_secondary;
static bool drink_pose_ready;

static void drink_blend(float out[4], const float a[4], const float b[4], float weight, bool rotation)
{
    float dot = 0.f, norm = 0.f;
    for (unsigned i = 0; i < 4; ++i) dot += a[i] * b[i];
    float sign = rotation && dot < 0.f ? -1.f : 1.f;
    for (unsigned i = 0; i < 4; ++i) {
        out[i] = a[i] + (sign * b[i] - a[i]) * weight;
        norm += out[i] * out[i];
    }
    if (rotation) {
        float length;
        __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(norm));
        for (unsigned i = 0; i < 4; ++i) out[i] /= length;
    }
}

static void drink_sample(float out[4], const struct DrinkPose *keys, unsigned end, float frame, unsigned track)
{
    if (frame < 0.f) frame = 0.f;
    if (frame >= end) frame = end;
    unsigned index = (unsigned)frame;
    unsigned next = index < end ? index + 1 : end;
    drink_blend(out, keys[index].track[track], keys[next].track[track],
        frame - index, track != DRINK_PELVIS_POSITION);
}

static void drink_sample_gait(float out[4], const struct DrinkGaitPose *keys, unsigned end, float frame, unsigned track)
{
    if (frame >= end) frame = end;
    unsigned index = (unsigned)frame;
    unsigned next = index < end ? index + 1 : end;
    drink_blend(out, keys[index].track[track], keys[next].track[track],
        frame - index, track != DRINK_PELVIS_POSITION);
}

#include "medicine_gait.inc"

static unsigned drink_landing_duration(void)
{
    if (medicine.fall_elapsed >= DRINK_MEDIUM_FALL)
        return medicine.landed_moving ? DRINK_LAND_MEDIUM_MOVE_END : DRINK_LAND_MEDIUM_END;
    return medicine.landed_moving ? DRINK_LAND_SMALL_MOVE_END : DRINK_LAND_SMALL_END;
}

static void drink_lower_pose(float pose[4], unsigned track)
{
    unsigned index = track < DRINK_FIRST_LEG ? track : track - DRINK_FIRST_LEG + 2;
    if (medicine.in_fall) {
        float frame = medicine.fall_elapsed;
        if (frame <= DRINK_FALL_START_END)
            drink_sample_gait(pose, drink_fall_start_keys, DRINK_FALL_START_END, frame, index);
        else {
            frame -= DRINK_FALL_START_END;
            frame -= (unsigned)(frame / DRINK_FALL_LOOP_END) * DRINK_FALL_LOOP_END;
            drink_sample_gait(pose, drink_fall_loop_keys, DRINK_FALL_LOOP_END, frame, index);
        }
        return;
    }
    sample_drink_gait_pose(pose, index);
    if (medicine.land_frame >= 0.f) {
        float mix[4];
        const struct DrinkGaitPose *keys;
        if (medicine.fall_elapsed >= DRINK_MEDIUM_FALL)
            keys = medicine.landed_moving ? drink_land_medium_move_keys : drink_land_medium_keys;
        else keys = medicine.landed_moving ? drink_land_small_move_keys : drink_land_small_keys;
        unsigned end = drink_landing_duration();
        float weight = (end - medicine.land_frame) / 10.f;
        drink_sample_gait(mix, keys, end, medicine.land_frame, index);
        drink_blend(pose, pose, mix, weight < 1.f ? weight : 1.f, index != DRINK_PELVIS_POSITION);
    }
}

static void drink_quat_mul(float out[4], const float a[4], const float b[4])
{
    out[0] = a[3]*b[0] + a[0]*b[3] + a[1]*b[2] - a[2]*b[1];
    out[1] = a[3]*b[1] - a[0]*b[2] + a[1]*b[3] + a[2]*b[0];
    out[2] = a[3]*b[2] + a[0]*b[1] - a[1]*b[0] + a[2]*b[3];
    out[3] = a[3]*b[3] - a[0]*b[0] - a[1]*b[1] - a[2]*b[2];
}

struct DrinkClipSample {
    const struct DrinkPose *keys;
    unsigned end;
    float frame;
};

static void sample_drink_upper(float pose[4], struct DrinkClipSample current,
    struct DrinkClipSample previous, float weight, unsigned track)
{
    drink_sample(pose, current.keys, current.end, current.frame, track);
    if (weight < 1.f) {
        float outgoing[4];
        drink_sample(outgoing, previous.keys, previous.end, previous.frame, track);
        drink_blend(pose, outgoing, pose, weight, true);
    }
}

static void build_drink_pose(Word actor, struct FieldSlopeRow rows[DRINK_POSE_TRACKS])
{
    bool take = medicine.dose->take;
    float frame = medicine.raise_elapsed;
    struct DrinkClipSample upper = {take ? drink_take_start_keys : drink_raise_keys,
        take ? DRINK_TAKE_START_END : DRINK_RAISE_END, frame};
    struct DrinkClipSample previous = upper;
    float weight = 1.f;
    if (medicine.dose->sprinkle) {
        upper = (struct DrinkClipSample){drink_sprinkle_keys, DRINK_SPRINKLE_END, medicine.raise_elapsed};
    } else if (medicine.unneeded) {
        upper.keys = take ? drink_take_unused_keys : drink_unused_keys;
        upper.end = take ? DRINK_TAKE_UNUSED_END : DRINK_UNUSED_END;
    } else if (take || medicine.dose->single_drink ? medicine.sip_started : is_action(actor, 1, MEDICINE_FINISH)) {
        previous.frame = (float)previous.end;
        float age = medicine.elapsed;
        bool preend = false;
        if (take) {
            upper = (struct DrinkClipSample){drink_take_finish_keys, DRINK_TAKE_FINISH_END, age};
        } else if (medicine.recovery_end < 0.f) {
            upper = (struct DrinkClipSample){drink_drink_keys, DRINK_DRINK_END, age};
            if (medicine.preend_start >= 0.f) {
                previous = (struct DrinkClipSample){drink_drink_keys, DRINK_DRINK_END, medicine.elapsed};
                age -= medicine.preend_start;
                upper.frame = HEAL_FULL_HP_FRAME + age;
                preend = true;
            }
        } else {
            previous = (struct DrinkClipSample){drink_drink_keys, DRINK_DRINK_END, DRINK_DRINK_END};
            age -= medicine.recovery_end;
            upper = (struct DrinkClipSample){drink_put_away_keys, DRINK_PUT_AWAY_END, age};
        }
        /* MOT103→105→107 and MOT119→121 use the FSM's 10-frame Smooth
           interpolation. Only the full-health re-entry uses 20-frame Linear. */
        weight = age / (medicine.rate * (preend ? 20.f : 10.f));
        if (weight > 1.f) weight = 1.f;
        if (!preend) {
            weight = weight * weight * (3.f - 2.f * weight);
        }
    }
    float upper_waist[4], waist[4];
    sample_drink_upper(upper_waist, upper, previous, weight, 0);
    for (unsigned track = 0; track < DRINK_POSE_TRACKS; ++track) {
        float *pose = rows[track].value.axes;
        if (track <= DRINK_PELVIS_POSITION || track >= DRINK_FIRST_LEG) {
            drink_lower_pose(pose, track);
            if (track == 0) for (unsigned i = 0; i < 4; ++i) waist[i] = pose[i];
        } else {
            sample_drink_upper(pose, upper, previous, weight, track);
            if (track == DRINK_SPINE) {
                float upper_spine[4];
                float inverse[4] = {-waist[0], -waist[1], -waist[2], waist[3]};
                drink_quat_mul(upper_spine, upper_waist, pose);
                drink_quat_mul(pose, inverse, upper_spine);
            }
        }
        rows[track].type = track == DRINK_PELVIS_POSITION ? 1 : 2;
    }
}

#if !defined(RISE_LS_ITEMS) && !defined(RISE_ITEMS_STANDALONE)
static bool wall_crest_active(Word actor);
static Word evaluate_wall_crest_pose(Call native, Word actor, Word b, Word c, Word d);
#endif

enum {
    DRINK_JOINT_COUNT = DRINK_POSE_TRACKS - 1,
    DRINK_JOINT_RECORDS = 0x494, DRINK_JOINT_SIZE = 0xa0,
    DRINK_JOINT_ROTATION = 0x60, DRINK_JOINT_POSITION = 0x80,
};

static struct {
    Word actor, bank;
    unsigned area;
    float age;
    bool drinking, has_sample;
    float pose[DRINK_JOINT_COUNT][2][4];
    float sampled[DRINK_JOINT_COUNT][2][4];
} drink_boundary;

static bool sample_drink_locals(Word actor, float pose[DRINK_JOINT_COUNT][2][4])
{
    Word records = FIELD(Word, actor, DRINK_JOINT_RECORDS);
    if (!records) return false;
    for (unsigned joint = 0; joint < DRINK_JOINT_COUNT; ++joint) {
        Word record = records + joint * DRINK_JOINT_SIZE;
        for (unsigned axis = 0; axis < 4; ++axis) {
            pose[joint][0][axis] = FIELD(float, record, DRINK_JOINT_ROTATION + 4 * axis);
            pose[joint][1][axis] = FIELD(float, record, DRINK_JOINT_POSITION + 4 * axis);
        }
    }
    return true;
}

static void tick_drink_boundary(Word actor, float step)
{
    if (actor != drink_boundary.actor) drink_boundary.actor = 0;
    else if (step > 0.f && drink_boundary.age < DRINK_BOUNDARY_FRAMES)
        drink_boundary.age += step;
}

static float drink_boundary_weight(Word actor, Word bank, unsigned area, bool drinking)
{
    if (drink_boundary.actor != actor || drink_boundary.drinking != drinking) {
        if (!drinking && drink_boundary.actor == actor && drink_boundary.has_sample) {
            /* GU may reevaluate its stock pose while committing the exit.
               Keep the last fully composed modified pose instead. */
            for (unsigned joint = 0; joint < DRINK_JOINT_COUNT; ++joint)
                for (unsigned usage = 0; usage < 2; ++usage)
                    for (unsigned axis = 0; axis < 4; ++axis)
                        drink_boundary.pose[joint][usage][axis] = drink_boundary.sampled[joint][usage][axis];
        } else if (!sample_drink_locals(actor, drink_boundary.pose)) {
            return 1.f;
        }
        drink_boundary.actor = actor;
        drink_boundary.bank = bank;
        drink_boundary.area = area;
        drink_boundary.drinking = drinking;
        drink_boundary.has_sample = false;
        drink_boundary.age = 0.f;
    }
    if (drink_boundary.age >= DRINK_BOUNDARY_FRAMES) return 1.f;
    float t = drink_boundary.age / DRINK_BOUNDARY_FRAMES;
    return t * t * (3.f - 2.f * t);
}

static Word evaluate_drink_pose(Call native, Word actor, Word b, Word c, Word d)
{
#if !defined(RISE_LS_ITEMS) && !defined(RISE_ITEMS_STANDALONE)
    if (wall_crest_active(actor)) {
        if (actor == drink_boundary.actor) drink_boundary.actor = 0;
        return evaluate_wall_crest_pose(native, actor, b, c, d);
    }
#endif
    if (!actor || (actor != medicine.actor && actor != drink_boundary.actor))
        return evaluate_field_pose(native, actor, b, c, d);
    unsigned area = FIELD(uint8_t, actor, ROLL_AREA);
    unsigned group = FIELD(uint16_t, actor, ACTION_GROUP);
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
    Word bank = field_actor_bank(actor);
    if (!combat_active(actor)) {
        if (actor == drink_boundary.actor) drink_boundary.actor = 0;
        return evaluate_field_pose(native, actor, b, c, d);
    }
    if (actor == drink_boundary.actor &&
        (drink_boundary.bank != bank || drink_boundary.area != area))
        drink_boundary.actor = 0;
    bool item_action = group == 1 && (action == MEDICINE_START || action == MEDICINE_FINISH);
    bool drinking = item_action && actor == medicine.actor && medicine.drink_pose && area == medicine.area;
    if (item_action && (!drinking || (motion != MEDICINE_RAISE_MOTION && motion != MEDICINE_USE_MOTION)))
        return native(actor, b, c, d);
    if (!drinking) {
        bool exit = !FIELD(uint8_t, actor, PHYSICS_MODE) &&
            ((group == 1 && (action == 0 || roll_action(action))) || group == 2);
        if (actor != drink_boundary.actor || !exit) {
            if (actor == drink_boundary.actor) drink_boundary.actor = 0;
            return evaluate_field_pose(native, actor, b, c, d);
        }
    }
#ifndef RISE_ITEMS_STANDALONE
    if (!bank || FIELD(uint16_t, bank, 6) <= DRINK_POSE_SLOT) return native(actor, b, c, d);
    Word clip = FIELD(Word, bank, 8 + 4 * DRINK_POSE_SLOT);
    if (!clip || FIELD(Word, clip, 4) != DRINK_POSE_TRACKS + 1 || motion >= 0x600)
        return native(actor, b, c, d);

#else
    if (motion >= 0x600) return native(actor, b, c, d);
#endif
    Word common = FIELD(Word, actor, 0xf04 + 4 * (motion >> 8));
    Word common_bank = common ? FIELD(Word, common, 0x64) : 0;
    unsigned native_slot = motion & 0xff;
    unsigned joints = FIELD(Word, actor, FIELD_SKELETON_JOINTS);
    Word cache = FIELD(Word, actor, FIELD_SKELETON_CACHE);
    if (!common_bank || FIELD(uint16_t, common_bank, 6) <= native_slot || !cache ||
        joints != DRINK_JOINT_COUNT) return native(actor, b, c, d);
    Word native_clip = FIELD(Word, common_bank, 8 + 4 * native_slot);
    if (!native_clip) return native(actor, b, c, d);
    Word table = FIELD(Word, native_clip, 0);
    Word table_end = table + FIELD(Word, native_clip, 4) * FIELD_SLOPE_TRACK_SIZE;
    if (!table) return native(actor, b, c, d);
#ifndef RISE_ITEMS_STANDALONE
    Word donor = FIELD(Word, clip, 0);
    if (!donor) return native(actor, b, c, d);
#endif

    float weight = drink_boundary_weight(actor, bank, area, drinking);
    if (!drinking && (weight >= 1.f || !sample_field_track)) {
        drink_boundary.actor = 0;
        return evaluate_field_pose(native, actor, b, c, d);
    }
    float sample_frame = FIELD(float, actor, DRINK_RENDER_FRAME);
    float main_frame = FIELD(float, actor, MAIN_FRAME);
    if (!(sample_frame >= 0.f) || sample_frame - main_frame > 2.f)
        sample_frame = main_frame;

    /* GU caches the active clip's rows when the item action binds. Override
       their values only inside skeletal evaluation, leaving the item clock
       and events on the native clip. */
    struct FieldSlopeRow pose[DRINK_POSE_TRACKS] = {0};
    Word cursors[DRINK_POSE_TRACKS] = {0};
    struct FieldTrackCursor original[DRINK_POSE_TRACKS];
    if (drinking) {
        build_drink_pose(actor, pose);
#ifdef MOBILE_ITEM_RENDERER
        adjust_item_pose(actor, pose);
#endif
    }
    for (unsigned joint = 0; joint < joints; ++joint) {
        for (unsigned usage = 0; usage < 2; ++usage) {
            Word cursor = cache + joint * FIELD_JOINT_CACHE_SIZE + usage * 0x10;
            Word row = FIELD(Word, cursor, 0);
            if (row < table || row >= table_end || (row - table) % FIELD_SLOPE_TRACK_SIZE) continue;
            Word id = FIELD(Word, row, 0) >> 8;
            for (unsigned track = 0; track < DRINK_POSE_TRACKS; ++track) {
#ifdef RISE_ITEMS_STANDALONE
                Word track_id = drink_track_ids[track];
#else
                Word source = donor + (track + 1) * FIELD_SLOPE_TRACK_SIZE;
                Word track_id = FIELD(Word, source, 0) >> 8;
#endif
                if (cursors[track] || track_id != id) continue;
                if (!drinking) {
                    pose[track].type = usage ? 1 : 2;
                    pose[track].value = field_sample_track(row, sample_frame);
                }
                if (weight < 1.f)
                    drink_blend(pose[track].value.axes, drink_boundary.pose[joint][usage],
                        pose[track].value.axes, weight, usage == 0);
                cursors[track] = cursor;
                original[track] = FIELD(struct FieldTrackCursor, cursor, 0);
                FIELD(Word, cursor, 0) = (Word)(uintptr_t)&pose[track];
                break;
            }
        }
    }
    Word result = native(actor, b, c, d);
    for (unsigned track = 0; track < DRINK_POSE_TRACKS; ++track)
        if (cursors[track]) FIELD(struct FieldTrackCursor, cursors[track], 0) = original[track];
    if (drinking && drink_boundary.actor == actor)
        drink_boundary.has_sample = sample_drink_locals(actor, drink_boundary.sampled);
    return result;
}

static Word evaluate_drink_skeleton(Word actor, Word b, Word c, Word d)
{
    return evaluate_drink_pose(native_drink_skeleton, actor, b, c, d);
}

static Word evaluate_drink_skeleton_secondary(Word actor, Word b, Word c, Word d)
{
    return evaluate_drink_pose(native_drink_skeleton_secondary, actor, b, c, d);
}

static void install_drink_pose(void)
{
    if (!morph_weapon_entry(0x955c84, 0xe92d4ff0, 0xe28db01c) ||
        !morph_weapon_entry(0x956aa0, 0xe92d4ff0, 0xe28db01c)) return;
    forge_hook_create((void *)(uintptr_t)(base + 0x955c84), (void *)evaluate_drink_skeleton,
        (void **)&native_drink_skeleton);
    forge_hook_create((void *)(uintptr_t)(base + 0x956aa0), (void *)evaluate_drink_skeleton_secondary,
        (void **)&native_drink_skeleton_secondary);
    drink_pose_ready = native_drink_skeleton && native_drink_skeleton_secondary;
    if (drink_pose_ready) forge_log(1, "[rise-cb] split Sunbreak potion pose ready");
}
