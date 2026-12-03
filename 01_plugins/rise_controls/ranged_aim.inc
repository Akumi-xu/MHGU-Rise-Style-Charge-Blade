/* GU shares a target yaw between movement and aiming. Let the action compute
 * its normal walk direction, then apply that yaw only to the root-motion step. */
static Word aim_actor, walk_actor, walk_yaw;
static Word previous_aim_yaw;
static float previous_aim_pitch;
static bool aim_hooks_ready;
static Call native_walk_heading, native_root_step, native_camera_angles, native_bow_pitch, native_camera_follow;

static bool aim_pose(Word actor)
{
    if (!aim_hooks_ready || !actor || actor != aim_actor || !rise_active() || !(FIELD(uint8_t, actor, DRAWN) & 1))
        return false;
    unsigned group = FIELD(uint16_t, actor, 0x2506);
    unsigned action = FIELD(uint16_t, actor, 0x250a);
    if (group == 1) return action == 0 || (action >= 45 && action <= 49);
    if (group == 2) return action == 0 || action == 16 || action == 30;
    if (group != 16) return false;
    if (sampled_weapon == BOW)
        return action <= 3 || (action >= 11 && action <= 13) || action == 20 || action == 37;
    return (action >= 5 && action <= 7) || (action >= 100 && action <= 102) ||
        (action >= 124 && action <= 126);
}

static void begin_ranged_aim(Word actor, bool continuing)
{
    aim_actor = actor;
    if (!aim_pose(actor)) {
        aim_actor = 0;
        return;
    }
    if (!continuing) {
        walk_actor = 0;
        Word camera = FIELD(Word, base, 0x184d750);
        Word view = camera ? FIELD(Word, camera, 0x54) : 0;
        if (!view || FIELD(Word, view, 0x85c) != actor) {
            aim_actor = 0;
            return;
        }
        Word pitch = 0, yaw = 0;
        native_camera_angles(actor, (Word)(uintptr_t)&pitch, (Word)(uintptr_t)&yaw, 0);
        FIELD(Word, actor, 0x14a0) = FIELD(Word, actor, 0xfec) = yaw;
        call(0x2a1970, actor, pitch, actor + 0x14b8, 0);
        FIELD(float, actor, 0x14bc) = FIELD(float, actor, 0x14b8);
        FIELD(uint16_t, actor, 0x2714) = (uint16_t)pitch;
    }
    previous_aim_yaw = FIELD(Word, actor, 0x14a0);
    previous_aim_pitch = FIELD(float, actor, 0x14b8);
}

static Word aimed_bow_pitch(Word actor, Word b, Word c, Word d)
{
    /* The bow samples the shoulder camera on walk/charge transitions. We
     * already seeded pitch at ZL entry; only its native pose refresh is due. */
    if (sampled_weapon == BOW && aim_pose(actor)) {
        FIELD(float, actor, 0x14b8) = previous_aim_pitch;
        return call(0x282420, actor, 0, 0, 0);
    }
    return native_bow_pitch(actor, b, c, d);
}

static Word aimed_camera_angles(Word actor, Word pitch, Word yaw, Word d)
{
    Word result = native_camera_angles(actor, pitch, yaw, d);
    /* The bowgun's walk-stop and walk-fire transitions re-sample the offset
     * shoulder camera. Carry the last reticle yaw across those transitions. */
    if (aim_pose(actor) && sampled_weapon != BOW && FIELD(uint16_t, actor, 0x2506) == 1) {
        unsigned action = FIELD(uint16_t, actor, 0x250a);
        if (action == 47 || action == 48) FIELD(Word, yaw, 0) = previous_aim_yaw;
    }
    return result;
}

static Word aimed_camera_follow(Word view, Word b, Word c, Word d)
{
    Word result = native_camera_follow(view, b, c, d);
    if (view && aim_pose(FIELD(Word, view, 0x85c)) &&
        !FIELD(uint8_t, view, 0x470) && !(FIELD(uint8_t, view, 0x98) & 0x18)) {
        /* GU's follow modes share this orbit target. During strafing the
         * weapon reticle supplies it, including when both sticks are moving. */
        FIELD(Word, view, 0x9ec) = (uint16_t)(FIELD(Word, aim_actor, 0x14a0) ^ 0x8000);
    }
    return result;
}

static Word aimed_walk_heading(Word actor, Word b, Word c, Word d)
{
    if (!aim_pose(actor)) return native_walk_heading(actor, b, c, d);
    Word yaw = FIELD(Word, actor, 0x14a0);
    Word result = native_walk_heading(actor, b, c, d);
    walk_actor = actor;
    walk_yaw = FIELD(Word, actor, 0x14a0);
    FIELD(Word, actor, 0x14a0) = yaw;
    return result;
}

static Word aimed_root_step(Word actor, Word b, Word c, Word d)
{
    if (!aim_pose(actor) || actor != walk_actor)
        return native_root_step(actor, b, c, d);
    unsigned group = FIELD(uint16_t, actor, 0x2506);
    unsigned action = FIELD(uint16_t, actor, 0x250a);
    bool walk = group == 2 || (sampled_weapon == BOW && group == 16 &&
        (action == 2 || action == 3 || action == 13));
    if (!walk || FIELD(int16_t, actor, 0x1410) <= 49)
        return native_root_step(actor, b, c, d);

    Word facing = FIELD(Word, actor, 0xfec);
    FIELD(Word, actor, 0xfec) = walk_yaw;
    Word result = native_root_step(actor, b, c, d);
    FIELD(Word, actor, 0xfec) = facing;
    call(0x53a9fc, actor, 0, 0, 0);
    return result;
}

static void install_ranged_aim(void)
{
    const struct { Word offset, first, second; Call detour; Call *original; } hooks[] = {
        {0x27f678, 0xe92d4010, 0xe1a04000, aimed_walk_heading, &native_walk_heading},
        {0x281ef8, 0xe92d48f0, 0xed2d8b04, aimed_root_step, &native_root_step},
        {0x2a02c4, 0xe92d4830, 0xed2d8b0c, aimed_camera_angles, &native_camera_angles},
        {0x2a1a3c, 0xe92d4830, 0xed2d8b04, aimed_bow_pitch, &native_bow_pitch},
        {0x28cf8, 0xe92d4010, 0xe1a04000, aimed_camera_follow, &native_camera_follow},
    };
    for (unsigned i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i) {
        Word site = base + hooks[i].offset;
        if (FIELD(Word, site, 0) != hooks[i].first || FIELD(Word, site, 4) != hooks[i].second) {
            forge_log(2, "[rise controls] ranged aim unavailable at %x", hooks[i].offset);
            return;
        }
    }
    for (unsigned i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i)
        forge_hook_create((void *)(uintptr_t)(base + hooks[i].offset), (void *)hooks[i].detour,
            (void **)hooks[i].original);
    aim_hooks_ready = native_walk_heading && native_root_step && native_camera_angles &&
        native_bow_pitch && native_camera_follow;
}
