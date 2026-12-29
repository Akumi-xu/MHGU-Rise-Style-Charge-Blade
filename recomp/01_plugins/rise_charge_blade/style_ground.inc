
/* Native field callbacks shared by the Charge Blade's locomotion. */
typedef Word (*SheatheFinish)(Word, Word, Word, Word, Word);
static SheatheFinish native_medicine_finish;
static Call native_style_ground, native_style_ledge, native_style_pose, native_style_pose_secondary;
static bool external_item_wheel;

static bool radial_owns_input(Word actor)
{
    Word pad = external_item_wheel && actor ? gameplay_pad() : 0;
    return pad && (FIELD(Word, pad, PAD_HELD) & PAD_L);
}

static Word style_ground(Word actor, Word b, Word c, Word d)
{
    scale_dash_root(actor);
    return native_style_ground(actor, b, c, d);
}

static Word style_ledge(Word actor, Word group, Word action, Word flags)
{
    if ((Word)(uintptr_t)__builtin_return_address(0) == base + 0x2e8764 &&
        group == 4 && action == LEDGE_NATIVE_DROP && FIELD(uint8_t, actor, PHYSICS_MODE) == 2 &&
        keep_attack_on_small_drop(actor)) return 0;
    return native_style_ledge(actor, group, action, flags);
}

static Word style_pose_primary(Word actor, Word b, Word c, Word d)
{
    return evaluate_blade_pose(native_style_pose, actor, b, c, d);
}

static Word style_pose_secondary(Word actor, Word b, Word c, Word d)
{
    return evaluate_blade_pose(native_style_pose_secondary, actor, b, c, d);
}

static void install_style_ground(void)
{
#ifndef CB_RUNTIME_ONLY
    void *wheel = fopen("app:/nativeNX/plugins/rise_item_wheel.nro", "rb");
    if (wheel) {
        external_item_wheel = true;
        fclose(wheel);
    }
#endif
    if (morph_weapon_entry(0x2b6e94, 0xe92d4010, 0xe24dd010))
        native_medicine_finish = (SheatheFinish)(uintptr_t)(base + 0x2b6e94);
    if (morph_weapon_entry(0x2e9720, 0xe92d4830, 0xed2d8b0a))
        forge_hook_create((void *)(uintptr_t)(base + 0x2e9720), (void *)style_ground,
            (void **)&native_style_ground);
    if (hopper_ready && FIELD(Word, base, 0x2e8760) == 0xebfe6a9e &&
        morph_weapon_entry(0x2831e0, 0xe92d4800, 0xe3a0cc25))
        forge_hook_create((void *)(uintptr_t)(base + 0x2831e0), (void *)style_ledge,
            (void **)&native_style_ledge);
    if (morph_weapon_entry(0x955c84, 0xe92d4ff0, 0xe28db01c) &&
        morph_weapon_entry(0x956aa0, 0xe92d4ff0, 0xe28db01c)) {
        forge_hook_create((void *)(uintptr_t)(base + 0x955c84), (void *)style_pose_primary,
            (void **)&native_style_pose);
        forge_hook_create((void *)(uintptr_t)(base + 0x956aa0), (void *)style_pose_secondary,
            (void **)&native_style_pose_secondary);
    }
    install_rise_running(native_style_ground != 0);
    if (native_style_pose && native_style_pose_secondary) install_field_slope();
}

