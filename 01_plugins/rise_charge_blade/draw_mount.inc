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

static unsigned mount_frame_index(const struct DrawMountClip *clip, float frame)
{
    return !(frame > 0.f) ? 0 : frame >= clip->end ? clip->end : (unsigned)frame;
}

static struct {
    Word object, actor;
    const struct DrawMountClip *clip;
    struct DrawMountPose last, outgoing;
    unsigned last_parent, outgoing_parent;
    bool blending;
} draw_mount_pose[2];

static struct {
    Word object, owner;
    Word pose[12], previous, joint, kind, cache;
} draw_native_mount[2];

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

static bool interpolate_draw_mount(struct DrawMountPose *out, const struct DrawMountPose *a,
    const struct DrawMountPose *b, float fraction)
{
    for (unsigned i = 0; i < 3; ++i)
        out->position[i] = a->position[i] + fraction * (b->position[i] - a->position[i]);
    float dot = 0.f, norm = 0.f, length;
    for (unsigned i = 0; i < 4; ++i) dot += a->rotation[i] * b->rotation[i];
    float sign = dot < 0.f ? -1.f : 1.f;
    for (unsigned i = 0; i < 4; ++i) {
        out->rotation[i] = a->rotation[i] + fraction * (sign * b->rotation[i] - a->rotation[i]);
        norm += out->rotation[i] * out->rotation[i];
    }
    __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(norm));
    if (!(length > 0.001f)) return false;
    for (unsigned i = 0; i < 4; ++i) out->rotation[i] /= length;
    return true;
}

static void apply_draw_mount(Word object, Word actor, unsigned part, const struct DrawMountClip *clip, float frame)
{
    if (!(frame >= 0.f)) return;
    if (frame > clip->end) frame = clip->end;
    unsigned index = mount_frame_index(clip, frame);
    const struct MountFrame *key = &mount_frames[clip->offset + index];
    unsigned hand = key->parent[part];
    if (hand > 1) return;
    const struct DrawMountPose *a = &mount_poses[key->pose[hand]];
    const struct DrawMountPose *b = index == clip->end ? a : &mount_poses[key[1].pose[hand]];
    struct DrawMountPose pose;
    if (!interpolate_draw_mount(&pose, a, b, frame - index)) return;
    bool same_equipment = draw_mount_pose[part].actor == actor && draw_mount_pose[part].object == object;
    if (!same_equipment || draw_mount_pose[part].clip != clip) {
        draw_mount_pose[part].blending = same_equipment;
        draw_mount_pose[part].outgoing = draw_mount_pose[part].last;
        draw_mount_pose[part].outgoing_parent = draw_mount_pose[part].last_parent;
        draw_mount_pose[part].actor = actor;
        draw_mount_pose[part].object = object;
        draw_mount_pose[part].clip = clip;
    }
    /* GU already computes the outgoing pose weight for the main body layer. */
    float previous_weight = FIELD(float, actor, 0x510);
    if (draw_mount_pose[part].blending && draw_mount_pose[part].outgoing_parent == hand &&
        previous_weight > 0.f && previous_weight <= 1.f) {
        if (!interpolate_draw_mount(&pose, &pose, &draw_mount_pose[part].outgoing, previous_weight)) return;
    } else {
        draw_mount_pose[part].blending = false;
    }
    draw_mount_pose[part].last = pose;
    draw_mount_pose[part].last_parent = hand;

    draw_native_mount[part].object = object;
    draw_native_mount[part].owner = actor;
    for (unsigned i = 0; i < 12; ++i)
        draw_native_mount[part].pose[i] = FIELD(Word, object, 0x40 + 4 * i);
    draw_native_mount[part].previous = FIELD(Word, object, 0x13c8);
    draw_native_mount[part].joint = FIELD(Word, object, 0x13cc);
    draw_native_mount[part].kind = FIELD(Word, object, 0x13d4);
    draw_native_mount[part].cache = FIELD(Word, object, 0x1408);

    /* The source Arm_03 parents map to the GU left and right wrists. */
    unsigned joint = hand == 0 ? 8 : 12;
    for (unsigned i = 0; i < 3; ++i) FIELD(float, object, 0x40 + 4 * i) = pose.position[i];
    for (unsigned i = 0; i < 4; ++i) FIELD(float, object, 0x50 + 4 * i) = pose.rotation[i];
    FIELD(Word, object, 0x13c8) = draw_native_mount[part].joint;
    FIELD(Word, object, 0x13cc) = joint;
    FIELD(Word, object, 0x13d4) = 1;
    FIELD(Word, object, 0x1408) = 0;
    Call attach = (Call)(uintptr_t)FIELD(Word, FIELD(Word, object, 0), 0x48);
    attach(object, actor, joint, 0);
}
