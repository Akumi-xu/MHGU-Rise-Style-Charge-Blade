/* ChargeAxe.updateAchorGuardEffect requests common EPV 100:4000 and 4002.
   The persistent 9100 strain ribbons run from the ground to R_Weapon_00. */
enum { COUNTER_ANCHORS = 6, COUNTER_ANCHOR_POINTS = 12 };

static struct {
    Word actor, manager;
    unsigned area;
    float ends[COUNTER_ANCHORS][3], mount[3], frame, release;
    float paths[COUNTER_ANCHORS][COUNTER_ANCHOR_POINTS][3];
    unsigned birth[COUNTER_ANCHORS], visible;
    bool holding;
} counter_wire;

static bool counter_wire_mount(Word actor, float position[3])
{
    /* The source socket is a child of R_Arm_03. draw_mounts contains its
       original, per-frame local translation even when the axe is still joined. */
    const struct DrawMountClip *clip = actor ? draw_mount_clip(actor) : 0;
    Word wrist = clip ? pin_joint_matrix(actor, 12) : 0;
    if (!wrist) return false;
    float frame = FIELD(float, actor, MAIN_FRAME);
    unsigned index = mount_frame_index(clip, frame);
    const struct MountFrame *key = &mount_frames[clip->offset + index];
    const float *a = mount_poses[key->pose[1]].position;
    const float *b = index == clip->end ? a : mount_poses[key[1].pose[1]].position;
    float fraction = index == clip->end ? 0.f : frame - (float)index;
    for (unsigned axis = 0; axis < 3; ++axis) {
        float value = FIELD(float, wrist, 48 + 4 * axis);
        for (unsigned local = 0; local < 3; ++local)
            value += FIELD(float, wrist, 16 * local + 4 * axis) *
                (a[local] + fraction * (b[local] - a[local]));
        position[axis] = value;
    }
    return true;
}

static void stop_counter_wire(Word actor)
{
    (void)actor;
    counter_wire.actor = 0;
}

static float counter_wire_random(void)
{
    /* Cosmetic variation stays independent of the hunt's gameplay RNG. */
    static uint32_t seed = 0x9100u;
    seed = seed * 1664525u + 1013904223u;
    return (float)(seed >> 8) * (1.f / 16777216.f);
}

static void plant_counter_wire(Word actor, Word manager, unsigned area)
{
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    float sine = hopper_sine(heading), cosine = hopper_sine(heading + 0x4000);
    float y = FIELD(float, actor, POSITION_Y);
    typedef float (__attribute__((pcs("aapcs-vfp"))) *FloorHeight)(Word, const float *,
        const float *, Word, uint8_t *, Word, Word, void *);
    FloorHeight floor_height = (FloorHeight)(uintptr_t)(base + 0x49b4c);
    unsigned frame = 8, remaining = 0;
    for (unsigned i = 0; i < COUNTER_ANCHORS; ++i) {
        /* 9100 cylinder: six horizontal divisions, X=4 m, Z=1–2 m. */
        uint16_t angle = (uint16_t)(i * 65536u / COUNTER_ANCHORS);
        float side = 400.f * hopper_sine(angle + 0x4000);
        float forward = (100.f + 100.f * counter_wire_random()) * hopper_sine(angle);
        float *end = counter_wire.ends[i];
        end[0] = FIELD(float, actor, 0x40) + forward * sine + side * cosine;
        end[2] = FIELD(float, actor, 0x48) + forward * cosine - side * sine;
        _Alignas(16) float lower[4] = {end[0], y - 180.f, end[2], 0.f};
        _Alignas(16) float upper[4] = {end[0], y + 105.f, end[2], 0.f};
        uint8_t found = 0;
        float ground = floor_height(actor, lower, upper, area, &found, 0, 0, 0);
        end[1] = found ? ground + 1.f : y - 50.f * counter_wire_random();
        /* EmitterDelayFrame 8, SpawnNum 1–2 per two source frames. */
        if (!remaining) remaining = counter_wire_random() < .5f ? 1 : 2;
        counter_wire.birth[i] = frame;
        if (!--remaining) frame += 2;
    }
    counter_wire.actor = actor;
    counter_wire.manager = manager;
    counter_wire.area = area;
    counter_wire.visible = 0;
    counter_wire.holding = true;
    counter_wire.release = 0.f;
}

static void pose_counter_anchor(unsigned strand, float frame, float amount)
{
    const float *start = counter_wire.mount, *target = counter_wire.ends[strand];
    float age = frame - (float)counter_wire.birth[strand];
    /* Adapt 9100's brief procedural disturbance to the taut GU ribbon. */
    float wave = age < 10.f ? 1.f - age / 10.f : age < 11.f ? 5.f * (11.f - age) : 0.f;
    float cross[3] = {target[2] - start[2], 0.f, start[0] - target[0]};
    float norm = cross[0] * cross[0] + cross[2] * cross[2], length;
    __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(norm));
    float scale = length > 1.f ? wave / length : 0.f;
    uint16_t phase = (uint16_t)(int)(age * 2184.f);
    for (unsigned vertex = 0; vertex < COUNTER_ANCHOR_POINTS; ++vertex) {
        float t = (float)vertex / (float)(COUNTER_ANCHOR_POINTS - 1);
        float bend = scale * 4.f * t * (1.f - t) * hopper_sine(phase + (unsigned)(t * 131072.f));
        for (unsigned axis = 0; axis < 3; ++axis)
            counter_wire.paths[strand][vertex][axis] = start[axis] +
                amount * (t * (target[axis] - start[axis]) + bend * cross[axis]);
    }
}

static bool counter_wire_guard(Word actor)
{
    if (!actor || actor != counter_actor || counter_phase != HOLD_GUARD || !is_action(actor, 32, 0))
        return false;
    unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
    return motion == 0x500 + AXE_GUARD_SLOT ||
        (motion == 0x500 + SWORD_GUARD_SLOT && FIELD(float, actor, MAIN_FRAME) < GUARD_WINDOW);
}

static void update_counter_wire_line(Word actor)
{
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    Word manager = actor ? FIELD(Word, base, 0x18509e8) : 0;
    if (counter_wire.actor && (counter_wire.actor != actor || counter_wire.area != area ||
            counter_wire.manager != manager))
        stop_counter_wire(actor);
    if (!actor) return;
    bool guard = counter_wire_guard(actor);
    float frame = FIELD(float, actor, MAIN_FRAME);
    if (!counter_wire.actor) {
        if (!guard) return;
        plant_counter_wire(actor, manager, area);
    }
    float amount = 1.f;
    if (guard && counter_wire.holding) {
        counter_wire.frame = frame;
        if (!counter_wire_mount(actor, counter_wire.mount)) {
            stop_counter_wire(actor);
            return;
        }
        while (counter_wire.visible < COUNTER_ANCHORS && frame >= counter_wire.birth[counter_wire.visible])
            ++counter_wire.visible;
    } else {
        counter_wire.holding = false;
        counter_wire.release += FIELD(float, actor, 0x1c);
        if (counter_wire.release >= 10.f) {
            stop_counter_wire(actor);
            return;
        }
        amount -= counter_wire.release * counter_wire.release * .0085f;
    }
    for (unsigned i = 0; i < counter_wire.visible; ++i)
        pose_counter_anchor(i, counter_wire.frame + counter_wire.release, amount);
    if (cb_relink_v1[8] && counter_wire.visible) {
        _Static_assert(COUNTER_ANCHOR_POINTS==12 && COUNTER_ANCHORS==6,"Tether request");
        CbSceneRequest req={.kind=CB_SCENE_TETHER,.seed=counter_wire.visible,
            .variant=(Word)(uintptr_t)counter_wire.paths,.age=counter_wire.frame+counter_wire.release,.scale=amount};
        cb_scene(actor,&req);
    }
}
