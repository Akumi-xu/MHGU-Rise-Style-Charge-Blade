/* Play weapon and hunter cues on the active Sunbreak motion's authored frame. */
#include "weapon_audio_data.h"
struct BladeSoundBank {
    const char *archive_path, *request_path;
    Word archive, request;
    bool failed;
};
static struct BladeSoundBank gu_blade_sound = {
    .archive_path = "arc/weapon/w14/snd/mat",
    .request_path = "sound/se/pl/wp/gaxe/com/snd_wp_gaxe_com",
};
static struct BladeSoundBank rise_blade_sound = {
    .archive_path = "arc/forge/rise_cb_audio",
    .request_path = "sound/se/forge/rise_cb/snd_cb",
};

static Word weapon_sound_request(struct BladeSoundBank *bank)
{
    if (bank->request || bank->failed) return bank->request;
    if (!bank->archive) {
        Word manager = FIELD(Word, base, 0x2126a64);
        if (!manager) return 0;
        typedef Word (*Load)(Word, Word, const char *, unsigned);
        Load load = (Load)(uintptr_t)FIELD(Word, FIELD(Word, manager, 0), 0x30);
        bank->archive = load(manager, base + 0x2124df0, bank->archive_path, 1);
    }
    unsigned flags = bank->archive ? FIELD(uint8_t, bank->archive, 0x50) : 0x50;
    if (flags & 0x50) {
        bank->failed = true;
        return 0;
    }
    if (!(flags & 1)) return 0;
    Word objects = FIELD(Word, bank->archive, 0x64);
    if (!objects) return 0;
    for (unsigned i = 0; i < FIELD(Word, bank->archive, 0x68); ++i) {
        Word obj = FIELD(Word, objects, 4*i);
        if (obj && FIELD(Word, obj, 0) == base + 0x1794210 &&
                (FIELD(uint8_t, obj, 0x50) & 0x51) == 1 &&
                wire_path_matches(obj, bank->request_path)) {
            bank->request = obj;
            if (bank == &rise_blade_sound)
                forge_log(1, "[rise-cb] local Sunbreak sound bank ready (%u requests)", FIELD(Word, obj, 0x68));
            break;
        }
    }
    return bank->request;
}

static unsigned rise_sound_variants(unsigned cue, unsigned request_count, unsigned *first)
{
    /* Numbering is consecutive. Older banks can still play the original
       variant range when they lack the action's quieter request. */
    unsigned count = cb_cues[cue].variants;
    *first = cb_cues[cue].rise_request;
    if (*first + count <= request_count) return count;
    count = cb_cues[cue].fallback_variants;
    *first = cb_cues[cue].fallback;
    return *first + count <= request_count ? count : 0;
}

static unsigned choose_blade_variant(unsigned first, unsigned count, unsigned original_first)
{
    /* Imported RanSeq containers use equal weights and wAvoidRepeatCount=1.
       Requests with a different level share their original container history. */
    static uint8_t previous[128];
    static uint32_t random = 0x935;
    if (count < 2 || original_first >= sizeof(previous)) return first;
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    unsigned last = previous[original_first];
    unsigned choice = random % (last ? count - 1 : count);
    if (last && choice >= last - 1) ++choice;
    previous[original_first] = (uint8_t)(choice + 1);
    return first + choice;
}

enum { CHARGE_START_SOUND = 81, CHARGE_HELD_SOUND = 82, CHARGE_CONFIRM_SOUND = 83, CHARGE_STOP_SOUND = 84 };
static Word scroll_voice_owner, charge_sound_owner;
static void (*original_blade_mix)(Word voice);

static void mix_blade_feedback(Word voice)
{
    Word owner = FIELD(Word, voice, 0x14), request = FIELD(Word, voice, 0x10);
    float gain;
    if (owner == (Word)(uintptr_t)&scroll_voice_owner && request == 3)
        gain = 1.7f;
    else if (owner == (Word)(uintptr_t)&charge_sound_owner && request >= CHARGE_START_SOUND && request <= CHARGE_CONFIRM_SOUND)
        gain = 1.5f;
    else {
        original_blade_mix(voice);
        return;
    }
    float dry = FIELD(float, voice, 0x78), auxiliary = FIELD(float, voice, 0x8c);
    FIELD(float, voice, 0x78) = dry * gain;
    FIELD(float, voice, 0x8c) = auxiliary * gain;
    original_blade_mix(voice);
    FIELD(float, voice, 0x78) = dry;
    FIELD(float, voice, 0x8c) = auxiliary;
}

static void install_blade_feedback_gain(void)
{
    /* The first update runs after every onInit. Forge chains any existing
       mixer detour and each plugin can still use its own voice owner key. */
    const Word entry = 0xbe260c;
    if (!morph_weapon_entry(entry, 0xe92d4010u, 0xed2d8b10u)) return;
    forge_hook_create((void *)(uintptr_t)(base + entry), (void *)mix_blade_feedback,
        (void **)&original_blade_mix);
    if (original_blade_mix) forge_log(1, "[rise-cb] scoped charge and scroll gains ready");
}

static bool play_hunter_voice(Word manager, unsigned channel, Word actor, unsigned value, bool swap)
{
    /* The native player owns the bank selected at character creation. */
    Word request = FIELD(Word, actor, 0x1290);
    if (!request || FIELD(Word, request, 0) != base + 0x1794210 ||
        (FIELD(uint8_t, request, 0x50) & 0x51) != 1) return false;
    Word owner = swap && original_blade_mix ? (Word)(uintptr_t)&scroll_voice_owner : actor;
    typedef void (*PlayVoice)(Word, unsigned, Word, unsigned, Word, Word, int);
    ((PlayVoice)(uintptr_t)(base + 0x4eea18))(manager, channel, request, value, owner, actor, -1);
    return true;
}

static void queue_blade_sound_owned(Word manager, unsigned channel, Word actor, Word request, unsigned value,
                                   const float pos[4], Word owner)
{
    typedef void (*Play)(Word, unsigned, Word, unsigned, Word, const float *, Word);
    ((Play)(uintptr_t)(base + 0x4ee980))(manager, channel, request, value, owner, pos, actor);
}

static void queue_blade_sound(Word manager, unsigned channel, Word actor, Word request, unsigned value,
                             const float pos[4])
{
    queue_blade_sound_owned(manager, channel, actor, request, value, pos, actor);
}

static void play_positioned_blade_sound(Word manager, unsigned channel, Word actor, Word request, unsigned value)
{
    float pos[4] = {FIELD(float, actor, 0x40), FIELD(float, actor, 0x44) + 80.f,
                    FIELD(float, actor, 0x48), 0.f};
    queue_blade_sound(manager, channel, actor, request, value, pos);
}

static void update_sword_ready_sound(Word actor, float frame, Word bank)
{
    static Word owner, sound_manager, playing_bank;
    static unsigned channel;
    static bool holding_sound;
    static float position[4];
    Word manager = FIELD(Word, base, 0x1896f5c);
    Word charge_key = original_blade_mix ? (Word)(uintptr_t)&charge_sound_owner : actor;
    bool sword = sword_active(actor);
    bool charging = sword && (charge_stage(sword_move) || sword_move == SWORD_TO_CHARGE);
    if (owner && (!charging || owner != actor || manager != sound_manager || bank != playing_bank)) {
        if (manager && manager == sound_manager) {
            Word stop_key = original_blade_mix ? charge_key : owner;
            queue_blade_sound_owned(manager, channel, owner, playing_bank, CHARGE_STOP_SOUND, position, stop_key);
            bool confirmed = owner == actor && sword && sword_move == SWORD_DOUBLE;
            if (confirmed) {
                float pos[4] = {FIELD(float, actor, 0x40), FIELD(float, actor, 0x44) + 80.f,
                                FIELD(float, actor, 0x48), 0.f};
                queue_blade_sound_owned(manager, channel, actor, playing_bank, CHARGE_CONFIRM_SOUND, pos, charge_key);
            }
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] GU sword charge sound ended%s", confirmed ? " with confirmation" : "");
#endif
        }
        owner = 0;
        holding_sound = false;
    }
    if (!charging || !manager || !bank) return;
    for (unsigned axis = 0; axis < 3; ++axis) position[axis] = FIELD(float, actor, 0x40 + 4 * axis);
    position[1] += 80.f;
    /* Native w14_000 plays UID 500 at charge onset and stops its voice on exit.
       UID 501 sounds during the hold; UID 505 accompanies charged release. */
    if (!owner && sword_move != SWORD_CHARGE_HOLD && frame >= 5.f &&
            (FIELD(uint16_t, actor, HUNTER_HELD) & BUTTON_A)) {
        owner = actor;
        sound_manager = manager;
        playing_bank = bank;
        channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
        queue_blade_sound_owned(manager, channel, actor, bank, CHARGE_START_SOUND, position, charge_key);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] GU sword charge sound started F%.1f request %u", (double)frame, CHARGE_START_SOUND);
#endif
    }
    if (owner && sword_move == SWORD_CHARGE_HOLD && !holding_sound) {
        queue_blade_sound_owned(manager, channel, actor, bank, CHARGE_HELD_SOUND, position, charge_key);
        holding_sound = true;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] GU sword charge sound held F%.1f request %u", (double)frame, CHARGE_HELD_SOUND);
#endif
    }
}

/* The Sub equipment bank owns a sustained layer, separate from the hunter
 * motion. Consecutive active ranges share one voice, including hitstop. */
static void update_shield_sound(Word actor, unsigned slot, float frame, Word bank, unsigned count)
{
    enum { SAW_ROTATION_PLAY = 99 };
    static Word owner, sound_manager, playing_bank;
    static unsigned channel;
    static float position[4];
    Word manager = FIELD(Word, base, 0x1896f5c);
    bool active = actor && manager && bank && count > SHIELD_LOOP_STOP &&
        slot < sizeof(shield_loop_ranges) / sizeof(*shield_loop_ranges) &&
        frame >= shield_loop_ranges[slot].begin && frame < shield_loop_ranges[slot].end;
    if (owner && (!active || owner != actor || manager != sound_manager || bank != playing_bank)) {
        if (manager && manager == sound_manager) {
            queue_blade_sound(manager, channel, owner, playing_bank, SHIELD_LOOP_STOP, position);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] shield loop stop request %u", SHIELD_LOOP_STOP);
#endif
        }
        owner = 0;
    }
    if (!active) return;
    for (unsigned i = 0; i < 3; ++i) position[i] = FIELD(float, actor, 0x40 + 4*i);
    position[1] += 80.f;
    if (!owner) {
        owner = actor;
        playing_bank = bank;
        sound_manager = manager;
        channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
        /* The equipment track also plays during SAED. Its authored
           chainsaw motions are the three load phases and CPP's saw follow-up. */
        bool saw = slot == 40 || slot == 41 || slot == 42 || slot == SAW_PREP_SLOT;
        unsigned request = saw && count > SAW_ROTATION_PLAY ? SAW_ROTATION_PLAY : SHIELD_LOOP_PLAY;
        queue_blade_sound(manager, channel, owner, bank, request, position);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] shield loop start slot %u frame %.1f request %u", slot, (double)frame, request);
#endif
    }
}

enum { SCROLL_SWEEP_SOURCE = 44, SCROLL_ACCENT_SOURCE = 48, SCROLL_SWEEP_LOUD = 87,
    SCROLL_ACCENT_LOUD = 91, SCROLL_LOUD_BANK_COUNT = 94,
    REDIRECTION_ACCENT = 94, REDIRECTION_BANK_COUNT = 97 };

static void update_scroll_feedback(Word actor, Word gu_request, Word rise_request, unsigned rise_count)
{
    enum { SWAP_LIGHT = 1, SWAP_VOICE = 2, EVADE_LIGHT = 4, EVADE_SOUND = 8, EVADE_VOICE = 16, SWAP_SOUND = 32 };
    static Word owner;
    static unsigned serial, played;
    if (!scroll_bound(actor)) {
        owner = 0;
        return;
    }
    if (owner != actor || serial != scroll_feedback_serial) {
        owner = actor;
        serial = scroll_feedback_serial;
        played = 0;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    Word manager = FIELD(Word, base, 0x1896f5c);
    unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    if (scroll_pose >= SCROLL_EVADE_SWORD) {
        const char *label = scroll_auto_evade ? "Redirection" : "Swap Evade";
        if (!(played & EVADE_LIGHT) && frame < 10.f) {
            Word fx = emit_body_feedback_fx(actor, scroll_auto_evade ? BODY_REDIRECTION : BODY_EVADE,
                scroll_feedback_from_sheathe);
            if (fx) {
                played |= EVADE_LIGHT;
                forge_log(1, "[rise-cb] %s body FX %x slot %u", label, fx, scroll_slot);
            }
        }
        bool enhanced = scroll_auto_evade && rise_count >= SCROLL_LOUD_BANK_COUNT;
        Word sound_bank = enhanced ? rise_request : gu_request;
        if (!(played & EVADE_SOUND) && manager && sound_bank && frame < 10.f) {
            played |= EVADE_SOUND;
            unsigned accent = rise_count >= REDIRECTION_BANK_COUNT ? REDIRECTION_ACCENT : SCROLL_ACCENT_LOUD;
            unsigned request = enhanced ?
                choose_blade_variant(accent, 3, SCROLL_ACCENT_SOURCE) :
                scroll_auto_evade ? 76 : 79;
            play_positioned_blade_sound(manager, channel, actor, sound_bank, request);
            forge_log(1, "[rise-cb] %s %s sound %u", label, enhanced ? "accent" : "native", request);
        }
        bool backwards = scroll_slot == 25 || scroll_slot == 31;
        bool right = scroll_slot == 26 || scroll_slot == 34;
        bool left = scroll_slot == 29 || scroll_slot == 35;
        float voice_frame = scroll_auto_evade ? 0.f : backwards ? 11.f : right ? 14.f : left ? 8.f : 7.f;
        if (!(played & EVADE_VOICE) && manager && frame >= voice_frame) {
            played |= EVADE_VOICE;
            if (play_hunter_voice(manager, channel, actor, scroll_auto_evade ? 20 : 1, false))
                forge_log(1, "[rise-cb] %s hunter voice", label);
        }
        return;
    }
    if (!(played & SWAP_LIGHT) && frame < 14.f) {
        Word fx = emit_body_feedback_fx(actor, scroll_blue ? BODY_SWAP_BLUE : BODY_SWAP_RED,
            scroll_feedback_from_sheathe);
        if (fx) {
            played |= SWAP_LIGHT;
            forge_log(1, "[rise-cb] Switch Skill Swap body FX %x on %s scroll", fx, scroll_blue ? "blue" : "red");
        }
    }
    if (!(played & SWAP_SOUND) && manager && gu_request && frame < 5.f) {
        played |= SWAP_SOUND;
        play_positioned_blade_sound(manager, channel, actor, gu_request, 69);
        forge_log(1, "[rise-cb] Switch Skill Swap native sound 69");
    }
    /* A successful F16 contact can still replace the ordinary effort voice. */
    if (!(played & SWAP_VOICE) && manager && frame >= REDIRECTION_LAST_FRAME + 1.f) {
        played |= SWAP_VOICE;
        if (play_hunter_voice(manager, channel, actor, 3, true))
            forge_log(1, "[rise-cb] Switch Skill Swap voice 3");
    }
}

static void update_cpp_body_feedback(Word actor, Word gu_request, unsigned slot, float frame)
{
    enum { CPP_CHARGE_SOUND = 63 };
    static Word owner;
    static unsigned motion;
    static bool lit, sounded;
    bool success = counter_phase == COUNTER_SUCCESS && slot == COUNTER_SUCCESS_SLOT;
    bool cast = counter_phase == HOLD_GUARD && (slot == AXE_GUARD_SLOT || slot == SWORD_GUARD_SLOT);
    if (!actor || actor != counter_actor || (!success && !cast)) {
        owner = 0;
        return;
    }
    if (owner != actor || motion != slot) {
        owner = actor;
        motion = slot;
        lit = sounded = false;
    }
    /* MOT162 issues 50:70 on contact. Its EPV has a ten-frame delay. */
    if (frame < (success ? 10.f : 20.f) || frame >= (success ? 21.f : 28.f)) return;
    if (!lit) {
        Word fx = emit_body_feedback_fx(actor, success ? BODY_CPP : BODY_CPP_CAST, false);
        if (fx) {
            lit = true;
            forge_log(1, "[rise-cb] CPP %s body FX %x at %.1f", success ? "charge" : "cast", fx, (double)frame);
        }
    }
    if (!success) return;
    Word manager = FIELD(Word, base, 0x1896f5c);
    if (!sounded && manager && gu_request) {
        sounded = true;
        unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
        play_positioned_blade_sound(manager, channel, actor, gu_request, CPP_CHARGE_SOUND);
        forge_log(1, "[rise-cb] CPP charge sound %u at %.1f", CPP_CHARGE_SOUND, (double)frame);
    }
}

static Word play_weapon_fx(Word actor, unsigned kind, unsigned uid)
{
    Word common_pel = 0;
    float point[3];
    if (kind == CB_GROUND_FX) {
        common_pel = FIELD(Word, actor, 0x1358);
        if (!common_pel || !hopper_grounded(actor)) return 0;
        point[0] = FIELD(float, actor, POSITION_Y - 4);
        point[1] = FIELD(float, actor, FLOOR_Y);
        point[2] = FIELD(float, actor, POSITION_Y + 4);
    } else {
        Word model = FIELD(Word, actor, kind == CB_SHIELD_FX ? 0x23a4 : 0x23a0);
        if (!FIELD(Word, actor, 0x3304) || !model || FIELD(Word, model, 0x30) != actor) return 0;
        for (unsigned axis = 0; axis < 3; ++axis)
            point[axis] = FIELD(float, model, 0xe0 + 4 * axis);
    }
    uint8_t storage[0x110] __attribute__((aligned(16)));
    Word descriptor = (Word)(uintptr_t)storage;
    call(0x40b10, descriptor, 0, 0, 0);
    FIELD(Word, descriptor, 8) = 2;
    FIELD(Word, descriptor, 20) |= 1;
    for (unsigned axis = 0; axis < 3; ++axis)
        FIELD(float, descriptor, 32 + 4 * axis) = point[axis];
    FIELD(Word, descriptor, 44) = 0;
    Word effect;
    if (common_pel) {
        /* The floor layer is independent of weapon contact and sound. */
        typedef Word (*Spawn)(Word, Word, Word, Word, Word, Word);
        Spawn spawn = (Spawn)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x138);
        effect = spawn(actor, common_pel, 2, uid, descriptor, 0);
    } else {
        effect = call(0x2ae620, actor, 2, uid, descriptor);
    }
    call(0x40b50, descriptor, 0, 0, 0);
    return effect;
}

/* GU's sword charge uses group 1 UID 500 of w14_000 (w14_005, joint 8).
   Group 2 UID 500 instead places the common cm001_500 at a world position. */
static Word charge_core, charge_manager;
static const Word charge_running = 1, charge_finished = 2;

static void stop_weapon_charge_fx(void)
{
    if (charge_core && charge_manager == FIELD(Word, base, 0x18509e8) &&
        FIELD(Word, charge_core, 0) == base + 0x1731578 &&
        FIELD(Word, charge_core, 0x194) == (Word)(uintptr_t)&charge_running) {
        FIELD(Word, charge_core, 0x194) = (Word)(uintptr_t)&charge_finished;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] charge FX ended core %x", charge_core);
#endif
    }
    charge_core = 0;
}

static Word start_weapon_charge_fx(Word actor)
{
    stop_weapon_charge_fx();
    Word manager = FIELD(Word, base, 0x188a12c), index = FIELD(Word, actor, 0x1360);
    if (!manager || index >= 64) return 0;
    Word controller = FIELD(Word, manager, 0x1c + 4 * index);
    if (!controller || FIELD(Word, controller, 0xb4) != actor + 0xfd8) return 0;
    Word psl = FIELD(Word, controller, 0x40);
    if (!psl || FIELD(Word, psl, 0) != base + 0x17526c4) return 0;
    /* Slot 152, channel 0 is GU's original mounted charge cue. Reuse its
       reader and native descriptor, including the equipment transform. */
    Word clip = call(0x324aa8, psl, 152, 0, 0);
    Word data = clip ? FIELD(Word, clip, 8) : 0;
    if (!data || !(FIELD(Word, data, 0) & 1) || FIELD(uint16_t, data, 4) != 500 ||
        FIELD(Word, data, 0x44) != 2) return 0;
    Word reader = FIELD(Word, controller, 0xb4), table = FIELD(Word, reader, 0);
    uint8_t storage[0xd0] __attribute__((aligned(16)));
    Word request = (Word)(uintptr_t)storage;
    call(0x31be70, request, 0, 0, 0);
    FIELD(Word, request, 0xc) |= 2;
    FIELD(Word, request, 0xc0) = ((Call)(uintptr_t)FIELD(Word, table, 0x1c))(reader, 0, 0, 0);
    typedef Word (*Emit)(Word, Word, Word, Word, Word);
    Word core = ((Emit)(uintptr_t)FIELD(Word, table, 0x18))(reader, 1, data, 0, request);
    call(0x31c03c, request, 0, 0, 0);
    if (core && FIELD(Word, core, 0) == base + 0x1731578) {
        charge_manager = FIELD(Word, base, 0x18509e8);
        charge_core = core;
        /* The native PSL normally supplies the active channel's stop flags.
           This channel follows the Rise range even if its GU slot is aliased. */
        FIELD(Word, core, 0x194) = (Word)(uintptr_t)&charge_running;
    }
    return core;
}

static void play_morph_gp_sound(Word actor, Word bank, unsigned request, float frame)
{
    if (morph_gp_sound_played || !morph_gp_sound_due(frame)) return;
    Word manager = FIELD(Word, base, 0x1896f5c);
    if (!manager) return;
    unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    play_positioned_blade_sound(manager, channel, actor, bank, request);
    morph_gp_sound_played = true;
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] GU GP morph sound slot %u frame %.1f request %u", morph_slot, (double)frame, request);
#endif
}

static void update_weapon_audio(Word actor)
{
    static Word owner;
    static unsigned slot, cursor;
    static float last;
    if (!actor) {
        update_sword_ready_sound(0, 0.f, 0);
        update_shield_sound(0, 0, 0.f, 0, 0);
        stop_weapon_charge_fx();
        update_scroll_feedback(0, 0, 0, 0);
        update_cpp_body_feedback(0, 0, 0, 0.f);
        owner = 0;
        return;
    }
    Word gu_request = weapon_sound_request(&gu_blade_sound);
    Word rise_request = weapon_sound_request(&rise_blade_sound);
    unsigned rise_count = rise_request ? FIELD(Word, rise_request, 0x68) : 0;
    bool full_bank = rise_count > SHIELD_LOOP_STOP;
    update_scroll_feedback(actor, gu_request, rise_request, rise_count);
    unsigned current = current_blade_slot(actor);
    float frame = FIELD(float, actor, MAIN_FRAME);
    enum { GP_MORPH_REQUEST = 101 };
    bool boosted_gp = rise_count > GP_MORPH_REQUEST;
    Word gp_bank = boosted_gp ? rise_request : gu_request;
    bool morph_gp = gp_bank && morph_active(actor) && morph_guard_window(actor);
    if (morph_gp) play_morph_gp_sound(actor, gp_bank, boosted_gp ? GP_MORPH_REQUEST : GU_GP_SOUND, frame);
    update_cpp_body_feedback(actor, gu_request, current, frame);
    update_shield_sound(actor, current, frame, rise_request, rise_count);
    update_sword_ready_sound(actor, frame, gu_request);
    if (current >= sizeof(cb_audio_ranges) / sizeof(cb_audio_ranges[0]) || !cb_audio_ranges[current].count) {
        stop_weapon_charge_fx();
        owner = 0;
        return;
    }
    unsigned first = cb_audio_ranges[current].first;
    unsigned end = first + cb_audio_ranges[current].count;
    if (owner != actor || slot != current || frame + .01f < last) {
        stop_weapon_charge_fx();
        owner = actor;
        slot = current;
        cursor = first;
        /* A branch starting midway does not replay cues before its entry. */
        float step = FIELD(float, actor, 0x1c);
        bool counter_contact = current == COUNTER_SUCCESS_SLOT && actor == counter_actor &&
            counter_phase == COUNTER_SUCCESS && frame < 10.f;
        float entry = counter_contact || frame <= step + .01f ? 0.f : frame;
        while (cursor < end && cb_cues[cursor].frame < entry - .01f) ++cursor;
    }
    last = frame;
    while (cursor < end && cb_cues[cursor].frame <= frame + .001f) {
        unsigned cue = cursor++;
        if (!full_bank && cb_cues[cue].requires_full_bank) continue;
        unsigned value = cb_cues[cue].gu_request;
        unsigned kind = cb_cues[cue].kind;
        if (morph_gp && kind == CB_SOUND && cb_cues[cue].rise_request == SHIELD_PRESSURE_REQUEST) continue;
        if (kind == CB_CHARGE_END) {
            stop_weapon_charge_fx();
            continue;
        }
        if (kind == CB_STEAM_FX || kind == CB_STEAM_SOUND) {
            bool counter_timeout = current == SWORD_GUARD_SLOT;
            if (counter_timeout ? actor == counter_actor && counter_phase == HOLD_GUARD :
                                  release_active(actor) && release_stage == RELEASE_WINDUP) {
                if (kind == CB_STEAM_FX) {
                    emit_blade_steam_fx(actor, counter_timeout);
                } else {
                    bool use_steam_b = rise_count > STEAM_B_REQUEST;
                    Word bank = use_steam_b ? rise_request : gu_request;
                    Word manager = FIELD(Word, base, 0x1896f5c);
                    if (!manager || !bank) continue;
                    unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
                    unsigned request = use_steam_b ? STEAM_B_REQUEST : value;
                    play_positioned_blade_sound(manager, channel, actor, bank, request);
#ifdef RISE_CB_TRACE_FEEDBACK
                    forge_log(1, "[rise-cb] %s steam sound slot %u frame %.1f request %u",
                        use_steam_b ? "Sunbreak B" : "GU", current, (double)frame, request);
#endif
                }
            }
            continue;
        }
        if (kind == CB_BLADE_FX || kind == CB_SHIELD_FX || kind == CB_CHARGE_START || kind == CB_GROUND_FX) {
            Word effect = kind == CB_CHARGE_START ? start_weapon_charge_fx(actor) : play_weapon_fx(actor, kind, value);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] GU effect slot %u frame %.1f UID %u result %x handle %x",
                current, (double)frame, value, effect, FIELD(Word, actor, kind == CB_GROUND_FX ? 0x1358 : 0x3304));
#else
            (void)effect;
#endif
            continue;
        }
        Word manager = FIELD(Word, base, 0x1896f5c);
        if (!manager) continue;
        unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
        if (kind == CB_VOICE) {
            bool played = play_hunter_voice(manager, channel, actor, value, false);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] hunter voice slot %u frame %.1f request %u queued %u bank %x",
                current, (double)frame, value, (unsigned)played, FIELD(Word, actor, 0x1290));
#else
            (void)played;
#endif
            continue;
        }
        unsigned first_request;
        unsigned variants = rise_sound_variants(cue, rise_count, &first_request);
        bool source = variants != 0;
        Word request = source ? rise_request : gu_request;
        if (source) {
            unsigned original = cb_cues[cue].fallback_variants ? cb_cues[cue].fallback : first_request;
            value = choose_blade_variant(first_request, variants, original);
            if (rise_count >= SCROLL_LOUD_BANK_COUNT && value >= SCROLL_SWEEP_SOURCE &&
                    value < SCROLL_ACCENT_SOURCE + 3)
                value += SCROLL_SWEEP_LOUD - SCROLL_SWEEP_SOURCE;
            if (current == COUNTER_SUCCESS_SLOT && actor == counter_actor &&
                    counter_phase == COUNTER_SUCCESS && value == CPP_CONFIRM_REQUEST &&
                    rise_count > CPP_CONFIRM_LOUD)
                value = CPP_CONFIRM_LOUD;
        } else {
            unsigned next = cursor;
            if (!full_bank)
                while (next < end && cb_cues[next].requires_full_bank) ++next;
            if (next < end && cb_cues[next].kind == CB_SOUND && cb_cues[next].frame == cb_cues[cue].frame &&
                    cb_cues[next].gu_request == value && !rise_sound_variants(next, rise_count, &first_request))
                continue;
        }
        if (!request) continue;
        play_positioned_blade_sound(manager, channel, actor, request, value);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] %s sound slot %u frame %.1f request %u", source ? "Sunbreak" : "GU",
                  current, (double)frame, value);
#endif
    }
}
