/* Feedback follows the native shell activation so it shares the real burst
 * position and timing. The sword-charge follow-up and unignited pin have no wave. */
#ifdef RISE_LS_ITEMS
static bool resolve_axe_phial(Word actor) { return !call(0x11ddf0c, actor, 0, 0, 0); }
#define bind_phial_feedback(shell, attached_owner, profile) ((void)0)
#define play_phial_feedback(shell, once) ((void)0)
#define has_axe_phial_visual(shell) false
#define has_bound_phial_sound(shell) false
#else
struct PhialFeedback {
    Word shell, setup;
    const uint32_t *wave;
    enum PhialProfile visual;
    bool attached_audio, has_visual, has_source_sound, high_pressure_visual;
};
static struct PhialFeedback phial_feedback[2 * PIN_STACK_SLOTS + 14];
static unsigned next_phial_feedback;
static Word axe_phial_spawning_actor;

static bool resolve_axe_phial(Word actor)
{
    axe_phial_spawning_actor = actor;
    bool resolved = !call(0x11ddf0c, actor, 0, 0, 0);
    axe_phial_spawning_actor = 0;
    return resolved;
}

static void bind_phial_feedback(Word shell, Word attached_owner, enum PhialProfile profile)
{
    for (unsigned i = 0; i < sizeof(phial_feedback) / sizeof(*phial_feedback); ++i) {
        if (phial_feedback[i].shell == shell) phial_feedback[i].shell = 0;
    }
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    if (!setup) return;

    Word type = FIELD(Word, shell, 0);
    const uint32_t *wave;
    enum PhialProfile visual = PHIAL_NATIVE;
    bool attached_audio = false;
    if (type == base + ATTACHED_PHIAL_VTABLE && attached_owner &&
        (attached_owner == axe_phial_spawning_actor || attached_owner == aed_spawning_actor)) {
        wave = rumble_phial_burst;
        if (combat_active(attached_owner)) {
            Word equip = FIELD(Word, attached_owner, EQUIP_RECORD);
            if (equip) {
                bool element = FIELD(int16_t, equip, 0x356) != 0;
                attached_audio = true;
                if (attached_owner == axe_phial_spawning_actor) {
                    visual = element ? PHIAL_AXE_ELEMENT : PHIAL_AXE_IMPACT;
                    /* GU decrements the new shell on its creation tick.
                     * MOT128/129 Shell000 must wait 40 full updates. */
                    float timer = FIELD(float, shell, PHIAL_TIMER);
                    if (timer > 39.99f && timer < 40.01f)
                        FIELD(float, shell, PHIAL_TIMER) = timer + 1.f;
#ifdef RISE_CB_TRACE_FEEDBACK
                    forge_log(1, "[rise-cb] Shell000 %08x countdown %.2f -> %.2f",
                        shell, (double)timer, (double)FIELD(float, shell, PHIAL_TIMER));
#endif
                }
            }
        }
    } else if (type == base + AREA_PHIAL_VTABLE && profile != PHIAL_NATIVE) {
        wave = profile == PHIAL_AIRDASH_IMPACT || profile == PHIAL_AIRDASH_ELEMENT ?
            rumble_airdash_burst : rumble_phial_burst;
    } else return;

    phial_feedback[next_phial_feedback] = (struct PhialFeedback){
        .shell = shell, .setup = setup, .wave = wave, .visual = visual, .attached_audio = attached_audio,
    };
    next_phial_feedback = (next_phial_feedback + 1) % (sizeof(phial_feedback) / sizeof(*phial_feedback));
    if (visual != PHIAL_NATIVE && original_attached_activate)
        start_attached_phial_buildup(attached_owner, shell);
    if (attached_audio && original_attached_activate)
        play_source_attached_phial(attached_owner, shell, false);
}

static struct PhialFeedback *find_phial_feedback(Word shell)
{
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    for (unsigned i = 0; i < sizeof(phial_feedback) / sizeof(*phial_feedback); ++i) {
        struct PhialFeedback *entry = &phial_feedback[i];
        if (entry->shell == shell && entry->setup == setup) return entry;
    }
    return 0;
}

static void play_phial_feedback(Word shell, bool once)
{
    struct PhialFeedback *entry = find_phial_feedback(shell);
    if (!entry) return;
    if (once) entry->shell = 0;
    Word owner = call(0x4a1b6c, shell, 0, 0, 0);
    play_blade_rumble(owner, entry->wave);
    entry->has_visual = false;
    if (entry->visual != PHIAL_NATIVE && owner && combat_active(owner)) {
        const float *at = (const float *)(uintptr_t)(shell + 0x40);
        entry->has_visual = show_phial_visual(owner, at, entry->visual);
    }
}

static __attribute__((unused)) bool has_axe_phial_visual(Word shell)
{
    if (!shell || FIELD(Word, shell, 0) != base + ATTACHED_PHIAL_VTABLE) return false;
    const struct PhialFeedback *entry = find_phial_feedback(shell);
    return entry && entry->has_visual;
}

#endif
