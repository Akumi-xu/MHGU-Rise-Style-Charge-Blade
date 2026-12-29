/* Grounded, drawn Charge Blade only. The animation already owns the root
 * and WeaponHold. Substitute local body tracks during evaluation only. */
enum BladePoseKind { BP_NONE, BP_IDLE, BP_WALK, BP_CUT, BP_ROLL };
enum {
    BP_TRACKS = FIELD_SLOPE_TRACKS - 1, BP_RECORDS = 0x494, BP_RECORD_SIZE = 0xa0,
    BP_ROTATION = 0x60, BP_POSITION = 0x80, BP_OUTGOING = 0x510,
    BP_AIR_FLAGS = 0x2514, BP_AIRBORNE = 0x400,
};
static struct {
    Word actor, bank;
    unsigned area, form, slot;
    enum BladePoseKind kind;
    uint16_t heading;
    float frame, span, turn;
    bool repeated;
    struct FieldTrackValue from[BP_TRACKS];
} blade_pose;

static void reset_blade_pose(void)
{
    blade_pose.actor = 0;
}

static enum BladePoseKind blade_pose_kind(Word actor, unsigned slot, unsigned form, unsigned *hit)
{
    if (is_action(actor, 1, 0) && slot == standing_motion(actor)) return BP_IDLE;
    if (has_drawn_walk(actor) && drawn_walk.sword == form &&
        slot == drawn_walk_motions[form][drawn_walk.gait].slot) return BP_WALK;
    if (rise_roll_bound(actor)) {
        if (form && (slot == CB_ROLL_STEP || slot == CB_ROLL_REVERSE)) return BP_ROLL;
        for (unsigned dir = 0; dir <= ROLL_BACK; ++dir)
            if (slot == roll_slots[form][dir]) return BP_ROLL;
    }
    if (form && sword_active(actor) && slot == sword_motions[sword_move].slot)
        *hit = sword_motions[sword_move].hits[0].start;
    if (!form && axe_active(actor) && !axe_transition && !axe_jump_recovery &&
        slot == axe_motions[axe_move].slot)
        *hit = axe_motions[axe_move].hits[0].start;
    return *hit ? BP_CUT : BP_NONE;
}

static float blade_join_span(enum BladePoseKind next, unsigned slot, unsigned hit)
{
    /* No extra fade on the matched step/loop samples, mid-move bridges,
     * or direct weapon combos with their own authored blends. */
    if (next == BP_WALK && blade_pose.kind == BP_WALK && drawn_walk.gait == DRAWN_WALK_LOOP)
        return 0.f;
    if (next == BP_CUT) {
        if (blade_pose.kind == BP_CUT) return 0.f;
        return hit < 11 ? (float)(hit - 1) : 10.f;
    }
    if (next == BP_ROLL) {
        if (slot == roll_slots[blade_pose.form][ROLL_BACK]) return 10.5f;
        if (blade_pose.form) return 11.f;
        if (slot == roll_slots[0][ROLL_LEFT] && blade_pose.kind == BP_CUT) return 12.f;
        return slot == roll_slots[0][0] ? 9.f : 8.f;
    }
    return 10.f;
}

static float blade_pose_dot(struct FieldTrackValue a, struct FieldTrackValue b)
{
    float dot = 0.f;
    for (unsigned k = 0; k < 4; ++k) dot += a.axes[k] * b.axes[k];
    return dot;
}

/* The pelvis can pass the antipode of ED II's recovery on the way into
 * either side roll. Pick the side of the arc at the end of the fade.
 * Keep the incoming key on that side until it gets there, so neither
 * our blend nor GU's remaining blend reverses the turn mid-step. */
static struct FieldTrackValue blade_side_hip(Word row, struct FieldTrackValue q)
{
    struct FieldTrackValue old = blade_pose.from[0], end = field_sample_track(row, blade_pose.span);
    float side = blade_pose_dot(old, end) * blade_pose_dot(q, end) < 0.f ? -1.f : 1.f;
    float dot = blade_pose_dot(old, q) * side;
    if (!(dot < .01f && dot > -.8f)) return q;
    for (unsigned k = 0; k < 4; ++k) q.axes[k] += old.axes[k] * side * (.01f - dot);
    float length = draw_mount_root(blade_pose_dot(q, q));
    for (unsigned k = 0; k < 4; ++k) q.axes[k] /= length;
    return q;
}

static float blade_pose_ease(float t)
{
    if (t <= 0.f) return 0.f;
    if (t >= 1.f) return 1.f;
    return t * t * (3.f - 2.f * t);
}

/* MOT25 attaches both pieces to the left hand throughout the forward
 * roll. Spread the free wrist's fast F12-14 reversal across the tuck,
 * then meet the source exactly before the hand comes back to the axe. */
static float blade_free_arm_frame(float f)
{
    return f + 2.45f * (blade_pose_ease((f - 2.f) / 6.f) -
        2.f * blade_pose_ease((f - 8.f) / 9.f) + blade_pose_ease((f - 17.f) / 8.f));
}

static bool blade_pose_valid(struct FieldTrackValue value, bool position)
{
    if (position) {
        for (unsigned k = 0; k < 3; ++k)
            if (!(value.axes[k] > -250.f && value.axes[k] < 250.f)) return false;
        return true;
    }
    float norm = blade_pose_dot(value, value);
    return norm > .9f && norm < 1.1f;
}

static void blade_turn_chest(struct FieldSlopeRow *rows, float turn)
{
    /* Apply yaw above the hips. Both arms and both weapon attachments
     * follow the same rotation, with the feet still on their own clock. */
    float *hip = rows[0].value.axes, *spine = rows[2].value.axes;
    float inverse[4] = {-hip[0], -hip[1], -hip[2], hip[3]};
    float yaw[4] = {0.f, turn, 0.f, draw_mount_root(1.f - turn * turn)}, chest[4];
    compose_draw_rotation(chest, hip, spine);
    compose_draw_rotation(chest, yaw, chest);
    compose_draw_rotation(spine, inverse, chest);
}

static Word evaluate_blade_pose(Call native, Word actor, Word b, Word c, Word d)
{
    if (!actor || FIELD(Word, actor, 0) != base + CHARGE_BLADE_VTABLE || !combat_active(actor)) {
        if (actor == blade_pose.actor) reset_blade_pose();
        return evaluate_field_pose(native, actor, b, c, d);
    }
    unsigned form = FIELD(Word, actor, CB_FORM);
    if (!sample_field_track || form > 1 || !(FIELD(uint8_t, actor, DRAWN) & 1) ||
        FIELD(uint8_t, actor, PHYSICS_MODE) || (FIELD(Word, actor, BP_AIR_FLAGS) & BP_AIRBORNE))
        goto skip;
    const struct DrawMountClip *clip = draw_mount_clip(actor);
    if (!clip) goto skip;
    unsigned slot = (unsigned)(clip - mount_clips), hit = 0;
    enum BladePoseKind kind = blade_pose_kind(actor, slot, form, &hit);
    if (!kind) {
        /* GU publishes group 1 one evaluation before it binds the roll
         * or idle. At that instant the completed cut is still on screen.
         * Retain only its identity. Capture the actual pose on the new bind. */
        if (actor == blade_pose.actor && slot == blade_pose.slot && (blade_pose.kind == BP_CUT || blade_pose.kind == BP_ROLL) &&
            blade_pose.form == form && blade_pose.area == FIELD(uint8_t, actor, ROLL_AREA) &&
            blade_pose.bank == field_actor_bank(actor) && FIELD(uint16_t, actor, ACTION_GROUP) == 1 &&
            (is_action(actor, 1, 0) || (roll_pending_actor == actor && roll_action(FIELD(uint16_t, actor, ACTION_NO)))))
            return native(actor, b, c, d);
        goto skip;
    }
    Word bank = field_actor_bank(actor);
    unsigned area = FIELD(uint8_t, actor, ROLL_AREA);
    float frame = FIELD(float, actor, FIELD_DRAW_FRAME);
    if (!(frame >= 0.f && frame <= clip->end + 1.f)) goto skip;
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    bool same = blade_pose.actor == actor && blade_pose.bank == bank &&
        blade_pose.area == area && blade_pose.form == form;
    bool changed = !same || blade_pose.slot != slot || frame < blade_pose.frame;
    bool repeat = same && kind == BP_ROLL && blade_pose.kind == BP_ROLL &&
        slot == blade_pose.slot && frame < 2.f && blade_pose.frame >= 40.f;
    int delta = (int16_t)(blade_pose.heading - heading);
    if (changed) {
        blade_pose.span = same && (blade_pose.slot != slot || repeat) && frame < 2.f ?
            blade_join_span(kind, slot, hit) : 0.f;
        blade_pose.turn = 0.f;
        blade_pose.repeated = repeat;
        blade_pose.actor = actor;
        blade_pose.bank = bank;
        blade_pose.area = area;
        blade_pose.form = form;
        blade_pose.slot = slot;
        blade_pose.kind = kind;
    } else if (frame > blade_pose.frame && (kind == BP_WALK || kind == BP_CUT)) {
        float step = frame - blade_pose.frame;
        int yaw = (int16_t)(heading - blade_pose.heading);
        float lead = yaw * .000048f / step;
        if (lead > .22f || lead < -.22f) lead = 0.f;
        float rate = field_limit(.29f * step, 1.f);
        blade_pose.turn += (field_limit(lead, form ? .052f : .04f) - blade_pose.turn) * rate;
    }
    blade_pose.frame = frame;
    blade_pose.heading = heading;
    if (frame >= blade_pose.span || (hit && FIELD(float, actor, MAIN_FRAME) >= hit - 1.f))
        blade_pose.span = 0.f;
    bool free_arm = kind == BP_ROLL && slot == roll_slots[0][0] && frame > 2.f && frame < 25.f;
    if (!blade_pose.span && kind != BP_WALK && !free_arm) return native(actor, b, c, d);
    float turn = blade_pose.turn;
    if (kind == BP_CUT) turn *= field_limit((blade_pose.span - frame) / 4.f, 1.f);
    if (!blade_pose.span && !free_arm && turn > -.0001f && turn < .0001f) return native(actor, b, c, d);

    Word table = field_start_track_table(bank, slot, clip->end);
    Word cache = FIELD(Word, actor, FIELD_SKELETON_CACHE), records = FIELD(Word, actor, BP_RECORDS);
    if (!table || !cache || !records || FIELD(Word, actor, FIELD_SKELETON_JOINTS) != BP_TRACKS - 1)
        goto skip;
    bool side = kind == BP_ROLL && !form &&
        (slot == roll_slots[0][ROLL_LEFT] || slot == roll_slots[0][ROLL_RIGHT]);
    float join = 1.f;
    if (blade_pose.span) {
        /* GU will still mix the held pose after evaluating these tracks.
         * Ease only the uncovered part of the handoff. */
        float old = FIELD(float, actor, BP_OUTGOING);
        if (!(old >= 0.f && old <= 1.f)) goto skip;
        float incoming = blade_pose.repeated ? 1.f : old > .9f ? .1f : 1.f - old;
        join = field_limit(blade_pose_ease((frame + 1.f) / blade_pose.span) / incoming, 1.f);
    }
    struct FieldSlopeRow rows[BP_TRACKS];
    struct FieldTrackCursor *cursors[BP_TRACKS], saved[BP_TRACKS];
    unsigned mask = 0;
    for (unsigned joint = 0; joint < BP_TRACKS - 1; ++joint) {
        for (unsigned usage = 0; usage < 2; ++usage) {
            Word cursor = cache + joint * FIELD_JOINT_CACHE_SIZE + usage * 0x10;
            Word row = FIELD(Word, cursor, 0);
            if (row <= table || row >= table + FIELD_SLOPE_TRACKS * FIELD_SLOPE_TRACK_SIZE) continue;
            if ((row - table) % FIELD_SLOPE_TRACK_SIZE) goto skip;
            unsigned index = (row - table) / FIELD_SLOPE_TRACK_SIZE - 1;
            if (mask & (1u << index)) goto skip;
            unsigned bone = index == 0 ? 0 : index < 14 ? index - 1 : index;
            if (usage != (index == 1) || FIELD(Word, row, 0) >> 8 != ((bone << 16) | usage)) goto skip;
            if (changed && blade_pose.span) {
                /* Before GU evaluates the incoming clip these are the
                 * completed joint locals, including the last hit-stop. */
                Word record = records + joint * BP_RECORD_SIZE + (usage ? BP_POSITION : BP_ROTATION);
                struct FieldTrackValue *from = &blade_pose.from[index];
                for (unsigned k = 0; k < 4; ++k) from->axes[k] = FIELD(float, record, 4 * k);
                if (!blade_pose_valid(*from, usage)) goto skip;
                /* The new travel bearing already applies to the whole rig.
                 * Re-express the outgoing pelvis in that local basis before
                 * blending. Root translation remains the incoming roll's. */
                if (repeat && delta && index == 0) {
                    uint16_t half = (uint16_t)(delta / 2);
                    float yaw[4] = {0.f, hopper_sine(half), 0.f, hopper_sine(half + 16384u)};
                    compose_draw_rotation(from->axes, yaw, from->axes);
                }
                if (repeat && delta && index == 1) {
                    float s = hopper_sine(delta), c = hopper_sine(delta + 16384u);
                    float x = from->axes[0], z = from->axes[2];
                    from->axes[0] = x*c + z*s;
                    from->axes[2] = z*c - x*s;
                }
            }
            float clock = free_arm && index >= 10 && index <= 13 ? blade_free_arm_frame(frame) : frame;
            struct FieldTrackValue q = field_sample_track(row, clock);
            if (!blade_pose_valid(q, usage)) goto skip;
            if (side && !index) q = blade_side_hip(row, q);
            if (join < 1.f) q = field_blend_track(blade_pose.from[index], q, join, !usage, true);
            rows[index].type = usage ? 1 : 2;
            rows[index].flags[0] = rows[index].flags[1] = rows[index].flags[2] = 0;
            rows[index].value = q;
            cursors[index] = (struct FieldTrackCursor *)(uintptr_t)cursor;
            saved[index] = *cursors[index];
            mask |= 1u << index;
        }
    }
    if (mask != (1u << BP_TRACKS) - 1) goto skip;
    if (turn != 0.f) blade_turn_chest(rows, turn);
#ifdef RISE_CB_TRACE_FEEDBACK
    if (changed) forge_log(1, "[rise-cb] pose join slot=%u span=%.1f", slot, (double)blade_pose.span);
#endif
    for (unsigned i = 0; i < BP_TRACKS; ++i) cursors[i]->row = (Word)(uintptr_t)&rows[i];
    /* GU still has a short outgoing weight on a zero-duration bind.
       Our repeat already includes the entire outgoing pose in the new
       coordinate frame. Let only the skeleton evaluator see that pose. */
    bool own_join = blade_pose.repeated && blade_pose.span > 0.f;
    float weight = FIELD(float, actor, BP_OUTGOING);
    if (own_join) FIELD(float, actor, BP_OUTGOING) = 0.f;
    Word result = native(actor, b, c, d);
    if (own_join) FIELD(float, actor, BP_OUTGOING) = weight;
    for (unsigned i = 0; i < BP_TRACKS; ++i) *cursors[i] = saved[i];
    return result;
skip:
    reset_blade_pose();
    return evaluate_field_pose(native, actor, b, c, d);
}
