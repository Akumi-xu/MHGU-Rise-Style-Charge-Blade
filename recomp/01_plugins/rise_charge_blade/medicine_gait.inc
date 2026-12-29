/* QuestCommonLower (Switch patch_014 #2113), item_run nodes 12–29. */
enum DrinkGait {
    DRINK_STILL, DRINK_WALK_START, DRINK_WALK, DRINK_WALK_STOP,
    DRINK_RUN_START, DRINK_RUN, DRINK_RUN_STOP, DRINK_TIRED,
    DRINK_SLOW_LEFT, DRINK_SLOW_RIGHT,
};

struct DrinkGaitClip {
    const struct DrinkGaitPose *pose;
    const float (*root)[2];
    unsigned end, stamina_ticks;
    bool loop;
};

static const struct DrinkGaitClip drink_gaits[] = {
    [DRINK_STILL] = {drink_idle_keys, 0, 0, 0, false},
    [DRINK_WALK_START] = {drink_walk_start_keys, drink_walk_start_root, DRINK_WALK_START_END, 0, false},
    [DRINK_WALK] = {drink_walk_keys, drink_walk_root, DRINK_WALK_END, 0, true},
    [DRINK_WALK_STOP] = {drink_walk_stop_keys, drink_walk_stop_root, DRINK_WALK_STOP_END, 0, false},
    [DRINK_RUN_START] = {drink_run_start_keys, drink_run_start_root, DRINK_RUN_START_END, 1, false},
    [DRINK_RUN] = {drink_run_keys, drink_run_root, DRINK_RUN_END, 1, true},
    [DRINK_RUN_STOP] = {drink_run_stop_keys, drink_run_stop_root, DRINK_RUN_STOP_END, 0, false},
    [DRINK_TIRED] = {drink_tired_keys, drink_tired_root, DRINK_TIRED_END, 2, true},
    [DRINK_SLOW_LEFT] = {drink_run_to_walk_left_keys, drink_run_to_walk_left_root, DRINK_RUN_TO_WALK_LEFT_END, 0, false},
    [DRINK_SLOW_RIGHT] = {drink_run_to_walk_right_keys, drink_run_to_walk_right_root, DRINK_RUN_TO_WALK_RIGHT_END, 0, false},
};

static struct {
    enum DrinkGait gait;
    uint16_t heading_goal;
#ifdef MOBILE_ITEM_DRIVER
    float turn_boost;
#endif
    float frame, blend_age, blend_duration, turn_fraction, stick_scale, entry_time;
    float blend_root_rate[2], root_rate[2];
    struct DrinkGaitPose blend_pose;
    bool linear_blend;
} drink_gait;

static struct {
    Word actor;
    unsigned area, source;
    float frame, rate[2];
} drink_entry_gait;

static void sample_drink_entry(Word actor, float step)
{
    drink_entry_gait.actor = 0;
#ifdef RISE_ITEMS_STANDALONE
    if (!actor || !(step > 0.f) || FIELD(uint8_t, actor, PHYSICS_MODE) ||
        FIELD(uint16_t, actor, ACTION_GROUP) != 2) return;
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    if (action != FIELD_LIGHT_WALK_ACTION && action > FIELD_DASH_ACTION) return;
    unsigned source = action == FIELD_LIGHT_WALK_ACTION ? FIELD_WALK_LOOP : FIELD_RUN_LOOP;
    float stride = FIELD(float, actor, MAIN_FRAME);
#else
    if (!(step > 0.f) || !field_gait_bound(actor) || FIELD(uint8_t, actor, PHYSICS_MODE))
        return;
    unsigned source = field_gait.source;
    if ((source != FIELD_WALK_LOOP && source != FIELD_RUN_LOOP && !field_dash_loop(source) &&
            field_start_family(source) >= 4) ||
        !(field_gait.stride_frame >= 0.f))
        return;
    float stride = field_gait.stride_frame;
#endif
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    float sine = hopper_sine(heading), cosine = hopper_sine(heading + 16384u);
    float dx = FIELD(float, actor, 0x40) - FIELD(float, actor, 0x1000);
    float dz = FIELD(float, actor, 0x48) - FIELD(float, actor, 0x1008);
    drink_entry_gait.actor = actor;
    drink_entry_gait.area = FIELD(uint8_t, actor, ROLL_AREA);
    drink_entry_gait.source = source;
    drink_entry_gait.frame = stride;
    drink_entry_gait.rate[0] = (dx * cosine - dz * sine) / step;
    drink_entry_gait.rate[1] = (dx * sine + dz * cosine) / step;
}

static void apply_drink_step(Word actor, uint16_t heading, float x, float z, bool replace_native)
{
    float sine = hopper_sine(heading), cosine = hopper_sine(heading + 16384u);
    float from_x = FIELD(float, actor, replace_native ? 0x1000 : 0x40);
    float from_z = FIELD(float, actor, replace_native ? 0x1008 : 0x48);
    FIELD(float, actor, 0x40) = from_x + sine * z + cosine * x;
    FIELD(float, actor, 0x48) = from_z + cosine * z - sine * x;
}

static bool drink_entry_matches(Word actor, unsigned area)
{
    return actor == drink_entry_gait.actor && area == drink_entry_gait.area &&
        !FIELD(uint8_t, actor, PHYSICS_MODE) && FIELD(uint16_t, actor, STICK_MAGNITUDE) >= FIELD_STICK_MIN;
}

static void reset_drink_gait(Word actor)
{
    drink_gait.gait = DRINK_STILL;
    drink_gait.frame = drink_gait.blend_duration = drink_gait.blend_age = drink_gait.turn_fraction = 0.f;
    drink_gait.stick_scale = drink_gait.root_rate[0] = drink_gait.root_rate[1] = 0.f;
    drink_gait.entry_time = 0.f;
    drink_gait.heading_goal = FIELD(uint16_t, actor, HEADING);
#ifdef MOBILE_ITEM_DRIVER
    drink_gait.turn_boost = 0.f;
#endif
}

static float drink_gait_weight(float age)
{
    if (age >= drink_gait.blend_duration) return 1.f;
    float progress = age / drink_gait.blend_duration;
    return drink_gait.linear_blend ? progress : progress * progress * (3.f - 2.f * progress);
}

static void sample_drink_gait_pose(float pose[4], unsigned track)
{
    const struct DrinkGaitClip *clip = &drink_gaits[drink_gait.gait];
    drink_sample_gait(pose, clip->pose, clip->end, drink_gait.frame, track);
    if (drink_gait.blend_age < drink_gait.blend_duration)
        drink_blend(pose, drink_gait.blend_pose.track[track], pose,
            drink_gait_weight(drink_gait.blend_age), track != DRINK_PELVIS_POSITION);
}

static void drink_gait_root(const struct DrinkGaitClip *clip, float frame, float position[2])
{
    position[0] = position[1] = 0.f;
    if (!clip->root) return;
    unsigned cycles = clip->loop ? (unsigned)(frame / clip->end) : 0;
    frame -= cycles * clip->end;
    if (frame > clip->end) frame = clip->end;
    unsigned key = (unsigned)frame, next = key < clip->end ? key + 1 : key;
    for (unsigned axis = 0; axis < 2; ++axis)
        position[axis] = clip->root[key][axis] +
            (clip->root[next][axis] - clip->root[key][axis]) * (frame - key) +
            cycles * clip->root[clip->end][axis];
}

static void bind_drink_gait(enum DrinkGait gait, float first, unsigned blend, bool linear)
{
    struct DrinkGaitPose previous;
    for (unsigned track = 0; track < DRINK_GAIT_TRACKS; ++track)
        sample_drink_gait_pose(previous.track[track], track);
    drink_gait.blend_pose = previous;
    drink_gait.blend_root_rate[0] = drink_gait.root_rate[0];
    drink_gait.blend_root_rate[1] = drink_gait.root_rate[1];
    drink_gait.gait = gait;
    drink_gait.frame = first;
    drink_gait.blend_age = 0.f;
    drink_gait.blend_duration = blend;
    drink_gait.linear_blend = linear;
}

static void seed_drink_gait(Word actor, bool run)
{
    if (!drink_entry_matches(actor, medicine.area)) return;
    enum DrinkGait next = run ? DRINK_RUN : DRINK_WALK;
    unsigned source = drink_entry_gait.source;
    unsigned family = field_start_family(source);
    float frame = drink_entry_gait.frame;
    if (family < 4) {
        /* The shared starts use MOT 5 and 23. Carry their playhead into the
           item branch, which joins its loop at F30 or F20. */
        if (run && family < 2 && frame < 30.f) next = DRINK_RUN_START;
        else if (!run && family >= 2 && frame < 20.f) next = DRINK_WALK_START;
    } else {
        float previous_length = source == FIELD_WALK_LOOP ? DRINK_WALK_END : DRINK_RUN_END;
        frame *= drink_gaits[next].end / previous_length;
    }
    unsigned length = drink_gaits[next].end;
    if (frame >= length) frame -= (unsigned)(frame / length) * length;
    drink_gait.root_rate[0] = drink_entry_gait.rate[0];
    drink_gait.root_rate[1] = drink_entry_gait.rate[1];
    drink_gait.entry_time = DRINK_BOUNDARY_FRAMES;
    /* The outer pose blend already has the live field pose as its source. */
    drink_gait.gait = next;
    drink_gait.frame = frame;
    bind_drink_gait(next, frame, DRINK_BOUNDARY_FRAMES, true);
}

static void leave_drink_gait(Word actor, bool run)
{
    unsigned stick = FIELD(uint16_t, actor, STICK_MAGNITUDE), length = drink_gaits[drink_gait.gait].end;
    if (!medicine.drink_pose || !is_action(actor, 1, 0) || FIELD(uint8_t, actor, PHYSICS_MODE) ||
        stick < FIELD_STICK_MIN || !length) return;
    run = run && !medicine.exhausted && FIELD(float, actor, ROLL_STAMINA) > RISE_RUN_STAMINA_LIMIT;
    bool walk = !run && stick < FIELD_STICK_RUN;
    unsigned action = run ? FIELD_DASH_ACTION : walk ? FIELD_LIGHT_WALK_ACTION : FIELD_RUN_ACTION;
#ifdef RISE_ITEMS_STANDALONE
    request_action(actor, 2, action);
#else
    float frame = drink_gait.frame * ((float)(walk ? DRINK_WALK_END : DRINK_RUN_END) / length);
    enter_field_gait(actor, action, frame, DRINK_BOUNDARY_FRAMES);
    if (field_gait.entering == actor) {
        float step = FIELD(float, actor, 0x1c);
        field_gait.carry_step[0] = step * drink_gait.root_rate[0];
        field_gait.carry_step[1] = step * drink_gait.root_rate[1];
        field_gait.carry_heading = FIELD(uint16_t, actor, HEADING);
        field_gait.carry_step_actor = actor;
    }
#endif
}

static float matched_drink_phase(enum DrinkGait next)
{
    return drink_gait.frame * drink_gaits[next].end / drink_gaits[drink_gait.gait].end;
}

static void select_drink_gait(bool moving, bool run, bool low_stamina)
{
    enum DrinkGait next = drink_gait.gait;
    float frame = drink_gait.frame;
    unsigned end = drink_gaits[next].end;
    float first = 0.f;
    unsigned blend = 10;
    bool linear = false;
    switch (next) {
    case DRINK_STILL:
        if (moving) next = run ? DRINK_RUN_START : DRINK_WALK_START;
        break;
    case DRINK_WALK_START:
        if (!moving && frame >= 10.f) next = DRINK_WALK_STOP;
        else if (frame >= 20.f) { next = DRINK_WALK; first = 20.f; linear = true; }
        break;
    case DRINK_RUN_START:
        if (frame >= 30.f) { next = DRINK_RUN; first = 26.f; linear = true; }
        else if (!moving && frame >= 10.f) next = DRINK_RUN_STOP;
        break;
    case DRINK_WALK:
        if (!moving) next = DRINK_WALK_STOP;
        else if (run) { next = DRINK_RUN; first = matched_drink_phase(next); blend = 20; linear = true; }
        break;
    case DRINK_RUN:
        if (!moving) next = DRINK_RUN_STOP;
        else if (!run) next = frame >= 12.f && frame <= 38.f ? DRINK_SLOW_RIGHT : DRINK_SLOW_LEFT;
        else if (low_stamina) { next = DRINK_TIRED; first = matched_drink_phase(next); }
        break;
    case DRINK_WALK_STOP:
        if (moving && frame >= 10.f) next = run ? DRINK_RUN_START : DRINK_WALK_START;
        else if (frame >= end) next = DRINK_STILL;
        break;
    case DRINK_RUN_STOP:
        if (moving && frame >= 10.f) next = run ? DRINK_RUN_START : DRINK_WALK_START;
        else if (frame >= end) next = DRINK_STILL;
        break;
    case DRINK_TIRED:
        if (!moving) next = DRINK_RUN_STOP;
        else if (!run) { next = DRINK_WALK; first = matched_drink_phase(next); }
        else if (!low_stamina) { next = DRINK_RUN; first = matched_drink_phase(next); }
        break;
    case DRINK_SLOW_LEFT:
    case DRINK_SLOW_RIGHT:
        if (frame >= end) next = DRINK_WALK;
        else if (frame >= 30.f) {
            if (!moving) next = DRINK_WALK_STOP;
            else if (run) { next = DRINK_RUN; first = matched_drink_phase(next); }
        }
        break;
    }
    if (next != drink_gait.gait) bind_drink_gait(next, first, blend, linear);
}

static uint16_t drink_gait_heading(Word actor, float step, bool moving)
{
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    if (drink_gait.gait == DRINK_STILL || drink_gait.gait == DRINK_WALK_STOP ||
        drink_gait.gait == DRINK_RUN_STOP) return heading;
    if (moving) drink_gait.heading_goal = input_heading(actor);
    int turn = (int16_t)(drink_gait.heading_goal - heading);
    if (turn == -32768 && (int16_t)drink_gait.heading_goal < (int16_t)heading) turn = 32768;
    /* PlayerFsm2ActionAngleSpeed type 0 uses AngleSpeed.Run. */
    const float turn_per_frame = .09f * (65536.f / 6.28318530718f);
    float budget = step * turn_per_frame + drink_gait.turn_fraction;
#ifdef MOBILE_ITEM_DRIVER
    /* A roll commits the stick bearing immediately. Close large turns
       during the drink instead of counter-rotating an accepted evade.
       Leave small corrections and light-stick steering alone. */
    float gap = (float)(turn < 0 ? -turn : turn);
    float goal = moving && FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 102 ?
        (gap - 3641.f) / 6372.f : 0.f;
    if (goal < 0.f) goal = 0.f;
    if (goal > 1.f) goal = 1.f;
    float rate = step * .38f;
    drink_gait.turn_boost += (goal - drink_gait.turn_boost) * (rate < 1.f ? rate : 1.f);
    budget += step * turn_per_frame * 1.35f * drink_gait.turn_boost * goal;
#endif
    int limit = (int)budget;
    if (turn > limit || turn < -limit) {
        turn = turn < 0 ? -limit : limit;
        drink_gait.turn_fraction = budget - limit;
    } else drink_gait.turn_fraction = 0.f;
    heading += turn;
    face_heading(actor, heading);
    return heading;
}

static void update_drink_gait(Word actor, float step, unsigned stick, bool run)
{
    bool moving = stick >= 50;
    select_drink_gait(moving, run, FIELD(float, actor, ROLL_STAMINA) < RISE_RUN_STAMINA_LIMIT);
    const struct DrinkGaitClip *clip = &drink_gaits[drink_gait.gait];
    if (moving) drink_gait.stick_scale = stick < 127 ? stick / 127.f : 1.f;
    float first[2], last[2];
    drink_gait_root(clip, drink_gait.frame, first);
    drink_gait.frame += step;
    drink_gait_root(clip, drink_gait.frame, last);
    if (clip->loop) drink_gait.frame -= (unsigned)(drink_gait.frame / clip->end) * clip->end;
    else if (drink_gait.frame > clip->end) drink_gait.frame = clip->end;
    float blend = drink_gait_weight(drink_gait.blend_age + .5f * step);
    drink_gait.blend_age += drink_gait.blend_age < drink_gait.blend_duration ? step : 0.f;
    for (unsigned axis = 0; axis < 2; ++axis) {
        float rate = (last[axis] - first[axis]) * drink_gait.stick_scale / step;
        drink_gait.root_rate[axis] = drink_gait.blend_root_rate[axis] +
            (rate - drink_gait.blend_root_rate[axis]) * blend;
    }
    uint16_t heading = drink_gait_heading(actor, step, moving);
    float x = step * drink_gait.root_rate[0], z = step * drink_gait.root_rate[1];
    /* The native carrier still blends its outgoing locomotion root.
       The sampled drink gait already includes that displacement. */
    bool from_field = drink_gait.entry_time > 0.f;
    if (from_field) drink_gait.entry_time -= step;
    apply_drink_step(actor, heading, x, z, from_field);
}
