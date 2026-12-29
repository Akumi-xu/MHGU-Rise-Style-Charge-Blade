/* ChargeAxe body WeaponHold and the matching weapon motions in bank 5. */
struct DrawMountPose { float position[3], rotation[4]; };
struct MountFrame { uint16_t pose[2]; uint8_t parent[2]; };
struct DrawMountClip { unsigned offset, end, weapon_slot; };
#include "draw_mount_data.h"

static const struct DrawMountClip *draw_mount_clip(Word actor)
{
    unsigned slot = FIELD(uint16_t, actor, MAIN_MOTION) - 0x500u;
    if (slot >= 256) return 0;
    if (slot == 8 || slot == 10 || slot == 0) {
        unsigned source = extended_source[slot];
        if (!source || !contains_motion_set(actor, &source, 1)) return 0;
        Word bank = FIELD(Word, FIELD(Word, actor, 0xf04 + 20), 0x64);
        if (FIELD(Word, bank, 8 + 4 * source) != FIELD(Word, bank, 8 + 4 * slot)) return 0;
        slot = source;
    }
    if (slot >= sizeof(mount_clips) / sizeof(*mount_clips)) return 0;
    return mount_clips[slot].end ? &mount_clips[slot] : 0;
}

/* These weapon clips change the shield pivot on the WeaponHold key.
 * The equipment offset and the wrist must switch on the same update. */
static bool morph_pivot_switch(const struct DrawMountClip *clip)
{
    if (clip->weapon_slot == 87 || clip->weapon_slot == 88) return true;
    return clip == &mount_clips[MORPH_NORMAL_AXE_START] || clip == &mount_clips[MORPH_AXE_START_SLOT] ||
        clip == &mount_clips[MORPH_PRESSURE] || clip == &mount_clips[MORPH_SWORD_MAIN_SLOT] ||
        clip == &mount_clips[MORPH_SWORD_START];
}

static unsigned mount_frame_index(const struct DrawMountClip *clip, float frame)
{
    return !(frame > 0.f) ? 0 : frame >= clip->end ? clip->end : (unsigned)frame;
}

static struct {
    Word object, actor;
    const struct DrawMountClip *clip;
    struct DrawMountPose last, outgoing;
    float last_wrist[15], outgoing_wrist[15], last_mount_origin[3];
    float handoff_frame;
    float handoff_rotation[4];
    unsigned last_parent, outgoing_parent;
    bool blending, wrist_handoff, last_wrist_valid, outgoing_wrist_valid;
    bool fixed_handoff_rotation, handoff_rotation_valid, discharge_handoff;
} draw_mount_pose[2];

static struct {
    Word object, owner;
    Word pose[12], previous, joint, kind, cache;
} draw_native_mount[2];

static struct {
    Word actor;
    float frame;
    struct DrawMountPose pose;
} back_air_axe_join;

static struct {
    Word actor;
    unsigned pending;
    float model[2][15];
} ready_morph_mount;

static struct {
    Word actor;
    unsigned motion, parts;
    float start;
    float model[2][15], last[2][15];
} damage_mount;

static unsigned capture_mount_models(Word actor, float model[2][15], bool from_last_mount)
{
    unsigned parts = 0;
    for (unsigned part = 0; part < 2; ++part) {
        Word object = FIELD(Word, actor, 0x23a0 + 4 * part);
        if (!object) continue;
        const float *matrix = (const float *)(uintptr_t)(object + 0xb0);
        for (unsigned i = 0; i < 12; ++i) model[part][i] = matrix[i];
        bool recorded_origin = from_last_mount && draw_mount_pose[part].actor == actor &&
            draw_mount_pose[part].object == object;
        for (unsigned i = 0; i < 3; ++i) {
            float origin = recorded_origin ? draw_mount_pose[part].last_mount_origin[i] :
                FIELD(float, actor, 0x40 + 4*i);
            model[part][12 + i] = matrix[12 + i] - origin;
        }
        parts |= 1u << part;
    }
    return parts;
}

static void capture_ready_morph_mount(Word actor)
{
    ready_morph_mount.actor = actor;
    ready_morph_mount.pending = capture_mount_models(actor, ready_morph_mount.model, false);
}

static void capture_damage_mount(Word actor, float start)
{
    damage_mount.actor = actor;
    damage_mount.motion = 0;
    damage_mount.start = start;
    damage_mount.parts = capture_mount_models(actor, damage_mount.model, true);
}

static void remember_mount_basis(Word actor, unsigned part, const float *basis)
{
    draw_mount_pose[part].last_wrist_valid = basis != 0;
    for (unsigned i = 0; i < 3; ++i)
        draw_mount_pose[part].last_mount_origin[i] = FIELD(float, actor, 0x40 + 4*i);
    if (!basis) return;
    for (unsigned i = 0; i < 12; ++i) draw_mount_pose[part].last_wrist[i] = basis[i];
    for (unsigned i = 0; i < 3; ++i)
        draw_mount_pose[part].last_wrist[12 + i] = basis[12 + i] - draw_mount_pose[part].last_mount_origin[i];
}

static void snapshot_air_equipment(Word actor)
{
    /* Placement precedes the model update. Use the completed equipment
       matrix and the root from its own update before changing actions. */
    for (unsigned part = 0; part < 2; ++part) {
        Word object = FIELD(Word, actor, 0x23a0 + 4*part);
        if (!object || draw_mount_pose[part].object != object ||
            draw_mount_pose[part].actor != actor || !draw_mount_pose[part].last_wrist_valid) continue;
        const float *model = (const float *)(uintptr_t)(object + 0xb0);
        for (unsigned i = 0; i < 12; ++i) draw_mount_pose[part].last_wrist[i] = model[i];
        for (unsigned i = 0; i < 3; ++i)
            draw_mount_pose[part].last_wrist[12 + i] = model[12 + i] - draw_mount_pose[part].last_mount_origin[i];
        draw_mount_pose[part].last = (struct DrawMountPose){{0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f}};
    }
}

static void remember_back_mount(Word object, Word actor, unsigned part)
{
    /* The native back attachment already includes the equipment's local pose. */
    draw_mount_pose[part].actor = actor;
    draw_mount_pose[part].object = object;
    draw_mount_pose[part].clip = 0;
    draw_mount_pose[part].last = (struct DrawMountPose){{0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f}};
    draw_mount_pose[part].last_parent = 2;
    remember_mount_basis(actor, part, (const float *)(uintptr_t)(object + 0xb0));
}

static void restore_draw_mount(Word object, Word actor, unsigned part, bool leaving)
{
    if (leaving && draw_mount_pose[part].object == object && draw_mount_pose[part].actor == actor)
        draw_mount_pose[part].object = 0;
    if (draw_native_mount[part].object != object || draw_native_mount[part].owner != actor) return;
    Word current = FIELD(Word, object, 0x13cc);
    Word joint = draw_native_mount[part].joint;
    for (unsigned i = 0; i < 12; ++i)
        FIELD(Word, object, 0x40 + 4 * i) = draw_native_mount[part].pose[i];
    FIELD(Word, object, 0x13c8) = draw_native_mount[part].previous;
    FIELD(Word, object, 0x13cc) = joint;
    FIELD(Word, object, 0x13d4) = draw_native_mount[part].kind;
    FIELD(Word, object, 0x1408) = draw_native_mount[part].cache;
    draw_native_mount[part].object = 0;
    if (leaving && joint != current && joint < 255) {
        Call attach = (Call)(uintptr_t)FIELD(Word, FIELD(Word, object, 0), 0x48);
        attach(object, actor, joint, 0);
    }
}

static bool interpolate_draw_rotation(float out[4], const float a[4], const float b[4], float fraction)
{
    float dot = 0.f, norm = 0.f, length;
    for (unsigned i = 0; i < 4; ++i) dot += a[i] * b[i];
    float sign = dot < 0.f ? -1.f : 1.f;
    for (unsigned i = 0; i < 4; ++i) {
        out[i] = a[i] + fraction * (sign * b[i] - a[i]);
        norm += out[i] * out[i];
    }
    __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(norm));
    if (!(length > 0.001f)) return false;
    for (unsigned i = 0; i < 4; ++i) out[i] /= length;
    return true;
}

static bool interpolate_draw_mount(struct DrawMountPose *out, const struct DrawMountPose *a,
    const struct DrawMountPose *b, float fraction)
{
    for (unsigned i = 0; i < 3; ++i)
        out->position[i] = a->position[i] + fraction * (b->position[i] - a->position[i]);
    return interpolate_draw_rotation(out->rotation, a->rotation, b->rotation, fraction);
}

static void compose_draw_rotation(float out[4], const float a[4], const float b[4])
{
    float q[4] = {
        a[3]*b[0] + a[0]*b[3] + a[1]*b[2] - a[2]*b[1],
        a[3]*b[1] - a[0]*b[2] + a[1]*b[3] + a[2]*b[0],
        a[3]*b[2] + a[0]*b[1] - a[1]*b[0] + a[2]*b[3],
        a[3]*b[3] - a[0]*b[0] - a[1]*b[1] - a[2]*b[2],
    };
    for (unsigned i = 0; i < 4; ++i) out[i] = q[i];
}

static bool interpolate_mount_handoff(unsigned part, struct DrawMountPose *pose,
    const struct DrawMountPose *outgoing, float weight)
{
    float *rotation = pose->rotation;
    float *correction = draw_mount_pose[part].handoff_rotation;
    if (!draw_mount_pose[part].handoff_rotation_valid) {
        float inverse[4] = {-rotation[0], -rotation[1], -rotation[2], rotation[3]};
        compose_draw_rotation(correction, inverse, outgoing->rotation);
        draw_mount_pose[part].handoff_rotation_valid = true;
    }
    /* Fade the initial rotational difference in weapon space. Choosing a new
     * shortest path every frame can flip when the rolling wrist crosses 180°. */
    const float identity[4] = {0.f, 0.f, 0.f, 1.f};
    float offset[4];
    if (!interpolate_draw_rotation(offset, identity, correction, weight)) return false;
    compose_draw_rotation(rotation, rotation, offset);
    for (unsigned i = 0; i < 3; ++i)
        pose->position[i] += weight * (outgoing->position[i] - pose->position[i]);
    return true;
}

static Word pin_joint_matrix(Word target, uint16_t joint);
static bool airdash_bound(Word actor);
static bool airdash_uses_landing_mount(Word actor);
static bool scroll_evade_wrist_handoff(Word actor, const struct DrawMountClip *outgoing);
static bool back_air_mount_active(Word actor);
static bool airdash_morph_mount_active(Word actor);
static bool back_air_draws_axe(Word actor);

static float draw_mount_root(float value)
{
    float root;
    __asm__("vsqrt.f32 %0, %1" : "=t"(root) : "t"(value));
    return root;
}

static bool move_mount_into_joint(Word actor, unsigned joint, const float old[15],
    const struct DrawMountPose *previous, struct DrawMountPose *out)
{
    Word second = pin_joint_matrix(actor, joint);
    if (!second) return false;
    const float *next = (const float *)(uintptr_t)second;
    float delta[3], old_length[3], next_length[3], relative[3][3];
    for (unsigned i = 0; i < 3; ++i) {
        float position = old[12 + i] + FIELD(float, actor, 0x40 + 4*i);
        for (unsigned k = 0; k < 3; ++k) position += old[4 * k + i] * previous->position[k];
        delta[i] = position - next[12 + i];
        old_length[i] = draw_mount_root(old[4*i]*old[4*i] + old[4*i+1]*old[4*i+1] + old[4*i+2]*old[4*i+2]);
        next_length[i] = draw_mount_root(next[4*i]*next[4*i] + next[4*i+1]*next[4*i+1] + next[4*i+2]*next[4*i+2]);
        if (!(old_length[i] > .001f && next_length[i] > .001f)) return false;
    }
    for (unsigned row = 0; row < 3; ++row) {
        const float *axis = next + 4 * row;
        out->position[row] = (delta[0]*axis[0] + delta[1]*axis[1] + delta[2]*axis[2]) /
            (next_length[row] * next_length[row]);
        for (unsigned col = 0; col < 3; ++col) {
            const float *from = old + 4 * col;
            relative[row][col] = (from[0]*axis[0] + from[1]*axis[1] + from[2]*axis[2]) /
                (next_length[row] * old_length[col]);
        }
    }
    float trace = relative[0][0] + relative[1][1] + relative[2][2];
    float sizes[4] = {1.f + 2.f*relative[0][0] - trace, 1.f + 2.f*relative[1][1] - trace,
        1.f + 2.f*relative[2][2] - trace, 1.f + trace};
    unsigned largest = 3;
    for (unsigned i = 0; i < 3; ++i)
        if (sizes[i] > sizes[largest]) largest = i;
    if (!(sizes[largest] > .001f)) return false;
    float q[4];
    q[largest] = .5f * draw_mount_root(sizes[largest]);
    float scale = .25f / q[largest];
    if (largest == 3) {
        q[0] = (relative[2][1] - relative[1][2]) * scale;
        q[1] = (relative[0][2] - relative[2][0]) * scale;
        q[2] = (relative[1][0] - relative[0][1]) * scale;
    } else {
        unsigned j = (largest + 1) % 3, k = (largest + 2) % 3;
        q[j] = (relative[j][largest] + relative[largest][j]) * scale;
        q[k] = (relative[k][largest] + relative[largest][k]) * scale;
        q[3] = (relative[k][j] - relative[j][k]) * scale;
    }
    compose_draw_rotation(out->rotation, q, previous->rotation);
    return true;
}

static void blend_back_air_axe_join(Word actor, unsigned hand, float frame, struct DrawMountPose *pose)
{
    if (back_air_axe_join.actor != actor) {
        struct DrawMountPose parts[2];
        for (unsigned part = 0; part < 2; ++part) {
            if (draw_mount_pose[part].actor != actor || !draw_mount_pose[part].last_wrist_valid ||
                draw_mount_pose[part].object != FIELD(Word, actor, 0x23a0 + part * 4) ||
                !move_mount_into_joint(actor, hand ? 12 : 8, draw_mount_pose[part].last_wrist,
                    &draw_mount_pose[part].last, &parts[part])) return;
        }
        if (!interpolate_draw_mount(&back_air_axe_join.pose, &parts[0], &parts[1], .5f)) return;
        back_air_axe_join.actor = actor;
        back_air_axe_join.frame = frame;
    }
    float elapsed = frame - back_air_axe_join.frame;
    if (!(elapsed >= 0.f && elapsed < 5.f)) return;
    float t = elapsed / 5.f;
    struct DrawMountPose joined;
    if (interpolate_draw_mount(&joined, &back_air_axe_join.pose, pose, t * t * (3.f - 2.f * t)))
        *pose = joined;
}

static void set_draw_mount(Word object, Word actor, unsigned part, unsigned joint,
    const struct DrawMountPose *pose);


static void apply_draw_mount(Word object, Word actor, unsigned part, const struct DrawMountClip *clip, float frame)
{
    if (!(frame >= 0.f)) return;
    if (frame > clip->end) frame = clip->end;
    unsigned index = mount_frame_index(clip, frame);
    const struct MountFrame *key = &mount_frames[clip->offset + index];
    unsigned hand = key->parent[part];
    if (hand > 1) return;
    const struct DrawMountPose *a = &mount_poses[key->pose[hand]];
    bool pressure_morph = clip == &mount_clips[MORPH_PRESSURE];
    bool neutral_sword_morph = clip == &mount_clips[MORPH_SWORD_START];
    bool ready_sword_morph = clip == &mount_clips[MORPH_SWORD_READY_SLOT];
    bool ready_axe_morph = clip == &mount_clips[MORPH_NORMAL_AXE_READY] ||
        clip == &mount_clips[MORPH_AXE_READY_SLOT];
    bool ready_guard = clip == &mount_clips[READY_GUARD_SLOT] && ready_bound(actor);
    bool back_air_axe_draw = back_air_draws_axe(actor);
    bool neutral_morph_handoff = clip == &mount_clips[MORPH_NORMAL_AXE_START] ||
        clip == &mount_clips[MORPH_AXE_START_SLOT] || clip == &mount_clips[MORPH_SWORD_MAIN_SLOT];
    bool hold_released_wrist = pressure_morph || neutral_sword_morph || ready_sword_morph ||
        neutral_morph_handoff || ready_guard || back_air_axe_draw;
    /* The outgoing wrist's shield offset changes when the authored clip releases it. */
    bool same_wrist = index < clip->end && (!hold_released_wrist || key[1].parent[part] == hand);
    const struct DrawMountPose *b = same_wrist ? &mount_poses[key[1].pose[hand]] : a;
    struct DrawMountPose pose;
    if (!interpolate_draw_mount(&pose, a, b, frame - index)) return;
    if (neutral_sword_morph && part == 0 && frame > 20.f && frame < 24.f) {
        /* MOT318 changes the blade's left-wrist offset as the shield separates. */
        const struct MountFrame *joined = &mount_frames[clip->offset + 20];
        const struct DrawMountPose *joined_pose = &mount_poses[joined->pose[hand]];
        float progress = (frame - 20.f) / 4.f;
        float weight = progress * progress * (3.f - 2.f * progress);
        if (!interpolate_draw_mount(&pose, joined_pose, &pose, weight)) return;
    }
    bool same_equipment = draw_mount_pose[part].actor == actor && draw_mount_pose[part].object == object;
    bool back_air = back_air_mount_active(actor);
    bool counter_success = actor == counter_actor && clip == &mount_clips[COUNTER_SUCCESS_SLOT];
    bool counter_guard = actor == counter_actor &&
        (clip == &mount_clips[AXE_GUARD_SLOT] || clip == &mount_clips[SWORD_GUARD_SLOT]);
    bool shield_bridge = clip == &mount_clips[LOAD_SHIELD_BRIDGE_SLOT] ||
        clip == &mount_clips[RELEASE_SHIELD_CUE_SLOT];
    bool morph_bridge = clip == &mount_clips[MORPH_ED2_NORMAL] || clip == &mount_clips[MORPH_ED2_COUNTER] ||
        clip == &mount_clips[ADVANCE_MORPH_SLOT] || pressure_morph || neutral_sword_morph ||
        ready_sword_morph || neutral_morph_handoff;
    bool watch_shield_handoff = part == 1 && (counter_guard || counter_success ||
        ready_guard || shield_bridge || morph_bridge || clip == &mount_clips[sword_motions[SWORD_PRESSURE].slot]);
    bool changed_clip = !same_equipment || draw_mount_pose[part].clip != clip;
    bool from_scroll = same_equipment && changed_clip &&
        scroll_evade_wrist_handoff(actor, draw_mount_pose[part].clip);
    bool from_air_mount = same_equipment && changed_clip && (back_air || airdash_morph_mount_active(actor));
    /* Both parts arrive on the blade wrist on frame zero of the Ready morph. */
    unsigned part_bit = 1u << part;
    bool from_ready_morph = ready_axe_morph && ready_morph_mount.actor == actor &&
        (ready_morph_mount.pending & part_bit);
    /* The shield changes wrist two frames before the charge bridge ends.
     * Continue the handoff into the roundslash's already active clock. */
    bool from_shield_charge = part == 1 && same_equipment && changed_clip &&
        draw_mount_pose[part].clip == &mount_clips[RELEASE_SHIELD_CUE_SLOT] &&
        sword_active(actor) && sword_move == SWORD_ELEMENT_ROUND;
    /* These morph clips release the shield shortly before the cut. */
    bool from_axe_morph = part == 1 && same_equipment && changed_clip && morph_active(actor) &&
        ((draw_mount_pose[part].clip == &mount_clips[MORPH_ED2_NORMAL] && morph_slot == MORPH_NORMAL_SWORD) ||
         (draw_mount_pose[part].clip == &mount_clips[MORPH_ED2_COUNTER] && morph_slot == MORPH_SWORD_MAIN_SLOT));
    const struct DrawMountClip *outgoing_clip = draw_mount_pose[part].clip;
    bool from_advance_morph = same_equipment && changed_clip &&
        outgoing_clip == &mount_clips[ADVANCE_MORPH_SLOT] &&
        sword_active(actor) && sword_move == SWORD_ROUND;
    bool from_morph_guard = part == 1 && same_equipment && changed_clip && morph_recoil_active(actor) &&
        (outgoing_clip == &mount_clips[MORPH_ED2_COUNTER] ||
         (draw_mount_pose[part].wrist_handoff &&
          (outgoing_clip == &mount_clips[MORPH_SWORD_MAIN_SLOT] ||
           outgoing_clip == &mount_clips[MORPH_NORMAL_AXE_START] ||
           outgoing_clip == &mount_clips[MORPH_AXE_START_SLOT])));
    /* A hit can take the shield out of the stance before the wrist transfer settles. */
    bool from_ready_guard = part == 1 && same_equipment && changed_clip &&
        draw_mount_pose[part].clip == &mount_clips[READY_GUARD_SLOT] &&
        (draw_mount_pose[part].last_parent != hand ||
         (draw_mount_pose[part].wrist_handoff && draw_mount_pose[part].blending)) &&
        ((clip == &mount_clips[READY_SUCCESS_SLOT] && ready_bound(actor)) || morph_recoil_active(actor));
    /* Never add the outgoing wrist to the new equipment pivot. */
    bool changed_wrist = !changed_clip && !(part == 1 && morph_pivot_switch(clip)) &&
        (watch_shield_handoff || (back_air && !back_air_axe_draw)) &&
        draw_mount_pose[part].last_parent != hand && draw_mount_pose[part].last_wrist_valid;
    bool from_release = (morph_recoil.discharge_parts & part_bit) && morph_recoil.playing &&
        morph_recoil_active(actor) && clip == &mount_clips[morph_recoil_motions[morph_recoil.reaction-3].slot];
    if (changed_clip || changed_wrist || from_ready_morph || from_release) {
        draw_mount_pose[part].blending = same_equipment || from_ready_morph || from_release;
        bool continuing_handoff = from_scroll || from_air_mount || from_shield_charge || from_axe_morph ||
            from_advance_morph || from_morph_guard || from_ready_guard || from_ready_morph || from_release;
        draw_mount_pose[part].wrist_handoff = changed_wrist || continuing_handoff;
        draw_mount_pose[part].fixed_handoff_rotation = continuing_handoff ||
            (changed_wrist && (ready_guard || shield_bridge || morph_bridge));
        draw_mount_pose[part].handoff_rotation_valid = false;
        draw_mount_pose[part].discharge_handoff = from_release;
        draw_mount_pose[part].handoff_frame = frame;
        draw_mount_pose[part].outgoing = draw_mount_pose[part].last;
        draw_mount_pose[part].outgoing_parent = draw_mount_pose[part].last_parent;
        draw_mount_pose[part].outgoing_wrist_valid = same_equipment && draw_mount_pose[part].last_wrist_valid;
        if (draw_mount_pose[part].outgoing_wrist_valid)
            for (unsigned i = 0; i < 15; ++i)
                draw_mount_pose[part].outgoing_wrist[i] = draw_mount_pose[part].last_wrist[i];
        if (from_ready_morph || from_release) {
            const float *model = from_release ? morph_recoil.discharge_model[part] : ready_morph_mount.model[part];
            if (from_release) morph_recoil.discharge_parts &= ~part_bit;
            else ready_morph_mount.pending &= ~part_bit;
            draw_mount_pose[part].outgoing = (struct DrawMountPose){{0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f}};
            draw_mount_pose[part].outgoing_wrist_valid = true;
            for (unsigned i = 0; i < 15; ++i)
                draw_mount_pose[part].outgoing_wrist[i] = model[i];
        }
        draw_mount_pose[part].actor = actor;
        draw_mount_pose[part].object = object;
        draw_mount_pose[part].clip = clip;
    }
    /* GU already computes the outgoing pose weight for the main body layer. */
    float previous_weight = FIELD(float, actor, 0x510);
    unsigned from = draw_mount_pose[part].outgoing_parent;
    bool dash_landing = airdash_uses_landing_mount(actor);
    bool wrist_handoff = draw_mount_pose[part].wrist_handoff;
    bool ready_recoil = part == 1 && morph_recoil.blend && morph_recoil_active(actor);
    bool actor_space = draw_mount_pose[part].outgoing_wrist_valid &&
        (wrist_handoff || (from != hand && (dash_landing || counter_success || ready_recoil)));
    if (actor_space && (dash_landing || wrist_handoff)) {
        /* Pace authored changes of hand independently of the body motion. */
        float elapsed = wrist_handoff ? frame - draw_mount_pose[part].handoff_frame : frame;
        float duration = 10.f;
        if (wrist_handoff && !pressure_morph && !neutral_morph_handoff && !ready_axe_morph)
            duration = back_air || ready_sword_morph || ready_guard ? 8.f : 6.f;
        if (draw_mount_pose[part].discharge_handoff && morph_recoil_active(actor))
            duration = (float)morph_recoil.blend;
        float progress = elapsed >= 0.f && elapsed < duration ? elapsed / duration : 1.f;
        previous_weight = 1.f - progress * progress * (3.f - 2.f * progress);
    }
    if (back_air_axe_draw && key->parent[0] == key->parent[1]) {
        /* The parts share one corrected mount from MOT121's authored join. */
        blend_back_air_axe_join(actor, hand, frame, &pose);
        draw_mount_pose[part].blending = false;
    } else if (draw_mount_pose[part].blending && previous_weight > 0.f && previous_weight <= 1.f) {
        struct DrawMountPose outgoing = draw_mount_pose[part].outgoing;
        bool same_space = from == hand;
        /* Keep the outgoing wrist in actor space during the handoff. */
        if (actor_space)
            same_space = move_mount_into_joint(actor, hand ? 12 : 8, draw_mount_pose[part].outgoing_wrist,
                                                   &draw_mount_pose[part].outgoing, &outgoing);
        if (same_space) {
            bool blended = draw_mount_pose[part].fixed_handoff_rotation ?
                interpolate_mount_handoff(part, &pose, &outgoing, previous_weight) :
                interpolate_draw_mount(&pose, &pose, &outgoing, previous_weight);
            if (!blended) return;
        } else {
            draw_mount_pose[part].blending = false;
        }
    } else {
        draw_mount_pose[part].blending = false;
    }
    draw_mount_pose[part].last = pose;
    draw_mount_pose[part].last_parent = hand;
    bool remember_wrist = airdash_bound(actor) || back_air || watch_shield_handoff ||
        (part == 1 && ready_bound(actor)) || scroll_bound(actor);
    Word wrist = remember_wrist ? pin_joint_matrix(actor, hand == 0 ? 8 : 12) : 0;
    remember_mount_basis(actor, part, (const float *)(uintptr_t)wrist);

    set_draw_mount(object, actor, part, hand == 0 ? 8 : 12, &pose);

}

static void set_draw_mount(Word object, Word actor, unsigned part, unsigned joint,
    const struct DrawMountPose *pose)
{
    draw_native_mount[part].object = object;
    draw_native_mount[part].owner = actor;
    for (unsigned i = 0; i < 12; ++i)
        draw_native_mount[part].pose[i] = FIELD(Word, object, 0x40 + 4 * i);
    draw_native_mount[part].previous = FIELD(Word, object, 0x13c8);
    draw_native_mount[part].joint = FIELD(Word, object, 0x13cc);
    draw_native_mount[part].kind = FIELD(Word, object, 0x13d4);
    draw_native_mount[part].cache = FIELD(Word, object, 0x1408);

    for (unsigned i = 0; i < 3; ++i) FIELD(float, object, 0x40 + 4 * i) = pose->position[i];
    for (unsigned i = 0; i < 4; ++i) FIELD(float, object, 0x50 + 4 * i) = pose->rotation[i];
    FIELD(Word, object, 0x13c8) = draw_native_mount[part].joint;
    FIELD(Word, object, 0x13cc) = joint;
    FIELD(Word, object, 0x13d4) = 1;
    FIELD(Word, object, 0x1408) = 0;
    Call attach = (Call)(uintptr_t)FIELD(Word, FIELD(Word, object, 0), 0x48);
    attach(object, actor, joint, 0);
}

static bool mount_matrix_rotation(const float *matrix, float q[4], float axis_scale[3])
{
    float m[3][3];
    for (unsigned row = 0; row < 3; ++row) {
        const float *axis = matrix + 4 * row;
        axis_scale[row] = draw_mount_root(axis[0]*axis[0] + axis[1]*axis[1] + axis[2]*axis[2]);
        if (!(axis_scale[row] > .001f)) return false;
        for (unsigned col = 0; col < 3; ++col) m[row][col] = axis[col] / axis_scale[row];
    }

    float trace = m[0][0] + m[1][1] + m[2][2];
    float sizes[4] = {1.f + 2.f*m[0][0] - trace, 1.f + 2.f*m[1][1] - trace,
        1.f + 2.f*m[2][2] - trace, 1.f + trace};
    unsigned largest = 3;
    for (unsigned i = 0; i < 3; ++i)
        if (sizes[i] > sizes[largest]) largest = i;
    if (!(sizes[largest] > .001f)) return false;
    q[largest] = .5f * draw_mount_root(sizes[largest]);
    float scale = .25f / q[largest];
    if (largest == 3) {
        q[0] = (m[1][2] - m[2][1]) * scale;
        q[1] = (m[2][0] - m[0][2]) * scale;
        q[2] = (m[0][1] - m[1][0]) * scale;
    } else {
        unsigned j = (largest + 1) % 3, k = (largest + 2) % 3;
        q[j] = (m[j][largest] + m[largest][j]) * scale;
        q[k] = (m[k][largest] + m[largest][k]) * scale;
        q[3] = (m[j][k] - m[k][j]) * scale;
    }
    return true;
}

static void blend_damage_mount(float model[15], const float outgoing[15], Word actor, float t)
{
    float before[4], after[4], rotation[4], old_scale[3], new_scale[3];
    if (!mount_matrix_rotation(outgoing, before, old_scale) ||
        !mount_matrix_rotation(model, after, new_scale)) return;
    float weight = t*t*(3.f - 2.f*t);
    if (!interpolate_draw_rotation(rotation, before, after, weight)) return;
    float x = rotation[0], y = rotation[1], z = rotation[2], w = rotation[3];
    const float basis[3][3] = {
        {1.f - 2.f*(y*y + z*z), 2.f*(x*y + z*w), 2.f*(x*z - y*w)},
        {2.f*(x*y - z*w), 1.f - 2.f*(z*z + x*x), 2.f*(y*z + x*w)},
        {2.f*(x*z + y*w), 2.f*(y*z - x*w), 1.f - 2.f*(x*x + y*y)},
    };
    for (unsigned i = 0; i < 3; ++i) {
        float axis_scale = old_scale[i] + weight*(new_scale[i] - old_scale[i]);
        for (unsigned component = 0; component < 3; ++component)
            model[4*i + component] = basis[i][component] * axis_scale;
        float source = outgoing[12 + i] + FIELD(float, actor, 0x40 + 4*i);
        model[12 + i] = source + weight*(model[12 + i] - source);
    }
}

static void apply_damage_mount(Word object, Word actor, unsigned part)
{
    if (damage_mount.actor != actor || !(damage_mount.parts & (1u << part))) return;
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    if (FIELD(uint16_t, actor, ACTION_GROUP) != 64 ||
        !((action >= 2 && action <= 5) || action == 119 || action == 120)) {
        damage_mount.actor = 0;
        return;
    }
    unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
    if ((motion >> 8) == 5) return;
    float frame = FIELD(float, actor, MAIN_FRAME);
    if (motion != damage_mount.motion) {
        if (damage_mount.motion) {
            /* Both parts start the next native damage clip from the completed outgoing frame. */
            for (unsigned p = 0; p < 2; ++p)
                for (unsigned i = 0; i < 15; ++i)
                    damage_mount.model[p][i] = damage_mount.last[p][i];
            damage_mount.start = frame;
        }
        damage_mount.motion = motion;
    }

    float elapsed = frame - damage_mount.start;
    float *model = (float *)(uintptr_t)(object + 0xb0);
    if (elapsed >= 0.f && elapsed < 12.f)
        blend_damage_mount(model, damage_mount.model[part], actor, elapsed / 12.f);

    for (unsigned i = 0; i < 12; ++i) damage_mount.last[part][i] = model[i];
    for (unsigned i = 0; i < 3; ++i)
        damage_mount.last[part][12+i] = model[12+i] - FIELD(float, actor, 0x40 + 4*i);
}
