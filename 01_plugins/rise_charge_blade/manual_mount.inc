enum {
    START_MOUNT = 0x2f7124,
    AUTOMATIC_MOUNT_RETURN = 0x29bd84,
    HUNTER_AIR_FLAGS = 0x2514,
    HUNTER_AIRBORNE = 0x400,
};

typedef Word (*StartMount)(Word);
static StartMount native_start_mount;

static bool mount_input(Word actor)
{
    if (!(FIELD(uint16_t, actor, HUNTER_PRESSED) & BUTTON_A) ||
        (FIELD(uint8_t, actor, DRAWN) & 1) ||
        (FIELD(Word, actor, HUNTER_AIR_FLAGS) & HUNTER_AIRBORNE) ||
        FIELD(uint8_t, actor, PHYSICS_MODE) || scroll_menu_open() ||
        forge_graphics_isMenuOpen() || weapon_commands_suppressed(actor))
        return false;

    Word pad = gameplay_pad();
    if (pad && sheathed_axe_pressed(FIELD(Word, pad, PAD_PRESSED))) return false;

    unsigned group = FIELD(uint16_t, actor, ACTION_GROUP);
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    return (group == 1 && action < 37) || (group == 2 && action >= 1 && action <= 3);
}

static Word start_mount(Word actor)
{
    Word caller = (Word)(uintptr_t)__builtin_return_address(0);
    /* Wyvern Riding requests this entry directly after its own A interaction. */
    if (caller == base + AUTOMATIC_MOUNT_RETURN && combat_active(actor) && !mount_input(actor))
        return 0;
    return native_start_mount(actor);
}

static void install_manual_mount(void)
{
    if (FIELD(Word, base, AUTOMATIC_MOUNT_RETURN - 4) != 0xeb016ce7 ||
        FIELD(Word, base, START_MOUNT) != 0xe92d41f0 ||
        FIELD(Word, base, START_MOUNT + 4) != 0xe1a05000) {
        forge_log(3, "[rise-cb] unsupported automatic mount entry");
        return;
    }
    forge_hook_create((void *)(uintptr_t)(base + START_MOUNT), (void *)start_mount,
        (void **)&native_start_mount);
    if (!native_start_mount) forge_log(3, "[rise-cb] failed to attach manual mount");
}
