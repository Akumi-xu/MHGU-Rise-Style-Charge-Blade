/* Typed MoveParam data selects the vibration for the phial's active burst.
 * The sword-charge follow-up and the unignited pin do not select a wave. */
#ifdef RISE_LS_ITEMS
static bool resolve_axe_phial(Word actor) { return !call(0x11ddf0c, actor, 0, 0, 0); }
#define bind_phial_rumble(shell, attached_owner, profile) ((void)0)
#define play_phial_rumble(shell, once) ((void)0)
#else
struct PhialRumble {
    Word shell, setup;
    const uint32_t *wave;
};
static struct PhialRumble phial_rumbles[2 * PIN_STACK_SLOTS + 14];
static unsigned next_phial_rumble;
static Word axe_phial_rumble_owner;

static bool resolve_axe_phial(Word actor)
{
    axe_phial_rumble_owner = actor;
    bool resolved = !call(0x11ddf0c, actor, 0, 0, 0);
    axe_phial_rumble_owner = 0;
    return resolved;
}

static void bind_phial_rumble(Word shell, Word attached_owner, enum PhialProfile profile)
{
    for (unsigned i = 0; i < sizeof(phial_rumbles) / sizeof(*phial_rumbles); ++i) {
        if (phial_rumbles[i].shell == shell) phial_rumbles[i].shell = 0;
    }
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    if (!setup) return;

    Word type = FIELD(Word, shell, 0);
    const uint32_t *wave;
    if (type == base + ATTACHED_PHIAL_VTABLE && attached_owner &&
        (attached_owner == axe_phial_rumble_owner || attached_owner == aed_spawning_actor)) {
        wave = rumble_phial_burst;
    } else if (type == base + AREA_PHIAL_VTABLE && profile != PHIAL_NATIVE) {
        wave = profile == PHIAL_AIRDASH_IMPACT || profile == PHIAL_AIRDASH_ELEMENT ?
            rumble_airdash_burst : rumble_phial_burst;
    } else return;

    phial_rumbles[next_phial_rumble] = (struct PhialRumble){shell, setup, wave};
    next_phial_rumble = (next_phial_rumble + 1) % (sizeof(phial_rumbles) / sizeof(*phial_rumbles));
}

static void play_phial_rumble(Word shell, bool once)
{
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    for (unsigned i = 0; i < sizeof(phial_rumbles) / sizeof(*phial_rumbles); ++i) {
        struct PhialRumble *entry = &phial_rumbles[i];
        if (entry->shell != shell || entry->setup != setup) continue;
        if (once) entry->shell = 0;
        Word owner = call(0x4a1b6c, shell, 0, 0, 0);
        play_blade_rumble(owner, entry->wave);
        return;
    }
}
#endif
