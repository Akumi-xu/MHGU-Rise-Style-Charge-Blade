/* Native roll owns stamina, collision and the common exit. */
enum { ROLL_AREA = 0x1054, ROLL_STAMINA = 0x13e0, ROLL_INVULNERABILITY = 0x2b40, ROLL_COMMON_SLOT = 214,
       ROLL_LEFT = 1, ROLL_RIGHT, ROLL_BACK };
static const unsigned roll_slots[2][4] = {{218, 217, 216, 215}, {224, 223, 220, 219}};
static CounterPatch roll_patch;
static PlayMotion original_roll_bind;
static Call original_roll_timer_event;
static const float rise_roll_invulnerability = 7.9f;
static float roll_pending_timer;
static Word roll_pending_actor, roll_actor;
static unsigned roll_pending_slot, roll_pending_area, roll_slot;
static uint16_t roll_pending_heading;
static bool roll_pending_guard, roll_pending_repeat;
static float roll_follow_frame;
static struct {
    Word actor;
    unsigned slot, frames;
} roll_attack_blend;

static unsigned standing_motion(Word actor)
{
    return FIELD(Word, actor, CB_FORM) ? 293 : 294;
}

struct DrawMountClip;
static const struct DrawMountClip *draw_mount_clip(Word actor);

static bool roll_action(unsigned action)
{
    return action == 6 || action == 13 || action == 14 || (action >= 158 && action <= 160);
}

static bool can_rise_roll(Word actor)
{
    return original_roll_bind && combat_active(actor) && FIELD(uint8_t, actor, PHYSICS_MODE) == 0;
}

static bool rise_roll_bound(Word actor)
{
    return actor && roll_actor == actor && FIELD(uint16_t, actor, ACTION_GROUP) == 1 &&
        roll_action(FIELD(uint16_t, actor, ACTION_NO)) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + roll_slot;
}

static void prepare_rise_roll(Word actor, uint16_t desired, bool relative)
{
    uint16_t facing = FIELD(uint16_t, actor, HEADING);
    unsigned direction = 0;
    if (relative) {
        int delta = (int16_t)(desired - facing);
        if (delta >= 24576 || delta <= -24576) direction = ROLL_BACK;
        else if (delta >= 8192) direction = ROLL_LEFT;
        else if (delta <= -8192) direction = ROLL_RIGHT;
    } else {
        facing = desired;
    }
    roll_pending_actor = actor;
    roll_pending_guard = roll_pending_repeat = false;
    roll_pending_timer = -1.f;
    roll_pending_area = FIELD(uint8_t, actor, ROLL_AREA);
    roll_pending_heading = facing;
    roll_pending_slot = (FIELD(uint8_t, actor, DRAWN) & 1) ?
        roll_slots[FIELD(Word, actor, CB_FORM) != 0][direction] : ROLL_COMMON_SLOT;
}

static void request_rise_roll(Word actor, uint16_t desired)
{
    if (can_rise_roll(actor))
        prepare_rise_roll(actor, desired, true);
    else
        face_heading(actor, desired);
    request_action(actor, 1, 6);
}

static void capture_damage_mount(Word actor, float start);

static Word __attribute__((pcs("aapcs-vfp"))) rise_roll_bind(
    Word actor, Word layer, Word motion, Word flags, float blend, float start, float rate)
{
    float timer = -1.f;
    unsigned sheathe = !layer ? sheathe_motion(actor, motion) : 0;
    if (sheathe && contains_motion_set(actor, &sheathe, 1)) {
        motion = 5000 + private_motion_slot(actor, sheathe);
        flags |= 0x81u;
        blend = 8.f;
    }
    /* The common idle, its posture change, and the second idle have stationary
       roots. Let their breathing advance while GU fades out the preceding pose. */
    if (!layer && blend > 0.f && (motion == 1 || motion == 63 || motion == 65) &&
        (is_action(actor, 1, 0) || (motion == 1 && is_action(actor, 2, 3))) &&
        !(FIELD(uint8_t, actor, DRAWN) & 1) &&
        !FIELD(uint8_t, actor, PHYSICS_MODE) && combat_active(actor))
        flags |= 0x81u;
    /* Blend the held pose into the first native damage motion. Keep its original clock and physics. */
    unsigned reaction = FIELD(uint16_t, actor, ACTION_NO);
    if (!layer && reaction >= 2 && reaction <= 5 && is_action(actor, 64, reaction) &&
        FIELD(uint16_t, actor, PREVIOUS_ACTION_GROUP) == 16 &&
        (FIELD(uint16_t, actor, MAIN_MOTION) >> 8) == 5 &&
        (FIELD(uint8_t, actor, DRAWN) & 1) && combat_active(actor)) {
        capture_damage_mount(actor, start);
        flags |= 0x81u;
        if (blend < 4.f) blend = 4.f;
    }
    if (!layer) bind_field_gait(actor, &motion, &flags, &blend, &start, &rate);
    if (!layer) bind_field_dive(actor, &motion, &flags, &blend, &start, &rate);
    if (!layer && roll_attack_blend.actor && roll_attack_blend.actor == actor &&
        motion == 5000 + roll_attack_blend.slot) {
        flags |= 0x81u;
        blend = (float)(roll_attack_blend.frames - 2);
    }
    if (!layer && (motion == 5001 || motion == 5020) && is_action(actor, 1, 0) && combat_active(actor)) {
        unsigned slot = motion == 5001 ? 293 : 294;
        if (contains_motion_set(actor, &slot, 1)) {
            if (draw_mount_clip(actor)) {
                /* Blend the recovery pose without applying its root a second time. */
                flags |= 0x81u;
                if (blend < 8.f) blend = 8.f;
            }
            motion = 5000 + private_motion_slot(actor, slot);
        }
    }
    if (!layer && FIELD(uint16_t, actor, ACTION_GROUP) == 1 &&
        roll_action(FIELD(uint16_t, actor, ACTION_NO)) && can_rise_roll(actor) && !rise_roll_bound(actor)) {
        unsigned action = FIELD(uint16_t, actor, ACTION_NO);
        if (roll_pending_actor != actor && action == 6 && motion == 28u)
            prepare_rise_roll(actor, input_heading(actor), false);
        if (roll_pending_actor == actor && roll_pending_area == FIELD(uint8_t, actor, ROLL_AREA)) {
            roll_pending_actor = 0;
            if (contains_motion_set(actor, &roll_pending_slot, 1)) {
                face_heading(actor, roll_pending_heading);
                roll_actor = actor;
                roll_slot = roll_pending_slot;
                roll_follow_frame = -1.f;
                motion = 5000 + roll_slot;
                timer = roll_pending_timer;
                /* The repeated roll uses its own local-space pose handoff.
                   Do not blend the old pose in the new facing a second time. */
                if (roll_pending_repeat && roll_slot != ROLL_COMMON_SLOT && draw_mount_clip(actor)) {
                    flags |= 0x81u;
                    blend = 0.f;
                } else if (roll_pending_guard) blend = 8.f; /* GU adds two frames to the source guard fade. */
                else if (roll_slot == ROLL_COMMON_SLOT && blend < 4.f && field_clip_matches(actor))
                    blend = 4.f; /* Carry the sheathed pose out of the walking or running clip. */
                else if (roll_slot != ROLL_COMMON_SLOT &&
                         FIELD(uint16_t, actor, PREVIOUS_ACTION_GROUP) == 16 && draw_mount_clip(actor)) {
                    /* The shorter fade lets these two authored turns take over sooner. */
                    bool short_fade = roll_slot == roll_slots[1][ROLL_BACK] ||
                                      roll_slot == roll_slots[0][ROLL_RIGHT];
                    float attack_fade = short_fade ? 6.f : 10.f;
                    if (blend < attack_fade) blend = attack_fade;
                }
                /* Advance the donor clock through the entry blend and apply
                 * root motion on that clock instead of accumulating it at F0. */
                if (blend > 0.f) flags |= 0x81;
            }
        }
    }
    Word result = original_roll_bind(actor, layer, motion, flags, blend, start, rate);
    if (timer >= 0.f && rise_roll_bound(actor)) FIELD(float, actor, ROLL_INVULNERABILITY) = timer;
    return result;
}

static Word rise_roll_timer_event(Word actor, Word event, Word c, Word d)
{
    Word result = original_roll_timer_event(actor, event, c, d);
    if (event == 0 && actor && can_rise_roll(actor) &&
        (roll_pending_actor == actor || (roll_slot >= ROLL_COMMON_SLOT && rise_roll_bound(actor)))) {
        /* With the motion clock advancing through the blend, preserve any
         * skill bonus above GU's twelve-frame setup value. */
        float duration = FIELD(float, actor, ROLL_INVULNERABILITY);
        if (duration >= 12.f) {
            duration += rise_roll_invulnerability - 12.f;
            if (roll_pending_actor == actor) roll_pending_timer = duration;
            else FIELD(float, actor, ROLL_INVULNERABILITY) = duration;
        }
    }
    return result;
}

static void install_roll_timer(void)
{
    const Word event = 0x2a6844;
    if (FIELD(Word, base, event) == 0xe92d48f0 && FIELD(Word, base, event + 4) == 0xe1a04000)
        forge_hook_create((void *)(uintptr_t)(base + event), (void *)rise_roll_timer_event, (void **)&original_roll_timer_event);
}

static void install_rise_roll(void)
{
    Word entry = base + CHARGE_BLADE_VTABLE + 0xc4;
    if (FIELD(Word, entry, 0) != base + 0x2a1d8c) return;
    PlayMotion replacement = rise_roll_bind;
    roll_patch = forge_patch_create((void *)(uintptr_t)entry, &replacement, sizeof(replacement), 0);
    if (!roll_patch.address) return;
    original_roll_bind = (PlayMotion)(uintptr_t)(base + 0x2a1d8c);
    forge_patch_enable(&roll_patch);
    if (FIELD(Word, entry, 0) != (Word)(uintptr_t)replacement) {
        original_roll_bind = 0;
        return;
    }
    install_roll_timer();
}
