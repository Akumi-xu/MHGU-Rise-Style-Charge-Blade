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
static struct BladeSoundBank guard_sound = {
    .archive_path = "arc/forge/rise_cb_guard_audio",
    .request_path = "sound/se/forge/rise_cb_guard/snd_guard",
};
static struct BladeSoundBank scroll_sound = {
    .archive_path = "arc/forge/rise_cb_scroll_audio",
    .request_path = "sound/se/forge/rise_cb_scroll/snd_scroll",
};
static struct BladeSoundBank recorded_sound = {
    .archive_path = "arc/forge/rise_cb_recorded_audio",
    .request_path = "sound/se/forge/rise_cb_recorded/snd_recorded",
};
#if RISE_CB_SOURCE_PHIAL_AUDIO
static struct BladeSoundBank impact_phial_sound = {
    .archive_path = "arc/forge/rise_cb_phial_audio",
    .request_path = "sound/se/forge/rise_cb_phial/snd_phial",
};
enum { PHIAL_IMPACT_SOUND, PHIAL_PIN_MARK_SOUND, PHIAL_PIN_STOP_SOUND, PHIAL_SOURCE_SOUND_COUNT };
static struct BladeSoundBank attached_phial_sound = {
    .archive_path = "arc/forge/rise_cb_attached_phial_audio",
    .request_path = "sound/se/forge/rise_cb_attached_phial/snd_phial",
};
static struct BladeSoundBank field_motion_sound = {
    .archive_path = "arc/forge/rise_cb_field_audio",
    .request_path = "sound/se/forge/rise_cb_field/snd_field",
};
#include "ground_audio_data.h"
static struct BladeSoundBank ground_contact_sound = {
    .archive_path = "arc/forge/rise_cb_ground_audio",
    .request_path = "sound/se/forge/rise_cb_ground/snd_ground",
};
typedef Word (*TerrainSound)(Word manager, Word actor, Word request, Word attachment,
                             Word position_mode, Word family, Word foot);
static TerrainSound native_terrain_sound;
enum { NATIVE_MATERIAL_FAMILY = 9 };
#ifdef RISE_LS_ITEMS
#include "wall_audio_data.h"
static struct BladeSoundBank wall_contact_sound = {
    .archive_path = "arc/forge/rise_cb_wall_audio",
    .request_path = "sound/se/forge/rise_cb_wall/snd_wall",
};
typedef Word (*WallRaycast)(Word, Word, Word, Word, Word, Word, Word, Word, Word);
static WallRaycast native_wall_raycast;
static struct {
    Word actor;
    unsigned area, material;
} wall_sound_surface;

static Word remember_wall_surface(Word world, Word actor, Word from, Word to, Word area,
                                  Word hit, Word normal, Word surface, Word flags)
{
    Word caller = (Word)(uintptr_t)__builtin_return_address(0);
    Word result = native_wall_raycast(world, actor, from, to, area, hit, normal, surface, flags);
    /* The native climb ray returns the polygon's material byte in its hit record. */
    if (caller != base + 0x2e7d38 || !combat_active(actor)) return result;
    if (result && surface) {
        unsigned material = FIELD(uint8_t, surface, 0);
#ifdef RISE_CB_TRACE_FEEDBACK
        if (actor != wall_sound_surface.actor || area != wall_sound_surface.area || material != wall_sound_surface.material)
            forge_log(1, "[rise-cb] wall contact survey area %u surface %08x floor %u",
                area, FIELD(Word, surface, 0), FIELD(uint8_t, actor, 0x1060));
#endif
        wall_sound_surface.actor = actor;
        wall_sound_surface.area = area;
        wall_sound_surface.material = material;
    } else if (!wall_crest_active(actor) && wall_sound_surface.actor == actor) {
        wall_sound_surface.actor = 0;
    }
    return result;
}

static void install_wall_sound(void)
{
    if (morph_weapon_entry(0x1831cc, 0xe92d4070, 0xe24dd018))
        forge_hook_create((void *)(uintptr_t)(base + 0x1831cc), (void *)remember_wall_surface,
            (void **)&native_wall_raycast);
}
#endif

typedef void (*PlayPositionedRequest)(Word, unsigned, Word, unsigned, Word, const float *, Word);
static PlayPositionedRequest original_positioned_request;
#ifndef RISE_LS_ITEMS
static struct BladeSoundBank contact_sound = {
    .archive_path = "arc/forge/rise_cb_contact_audio",
    .request_path = "sound/se/forge/rise_cb_contact_audio/snd_contact",
};
enum {
    CONTACT_VOICES = 4,
    CONTACT_TEETH = 2 * CONTACT_VOICES, CONTACT_BANK_COUNT = 3 * CONTACT_VOICES,
    CONTACT_HIT_WORK = 0x3020, CONTACT_ATTACKER = 0x70,
};
typedef void (*PlayContactRequest)(Word, unsigned, unsigned, Word, const float *, unsigned, int);
static PlayContactRequest original_contact_request;
typedef void (*ProcessContactSound)(Word, Word, Word, const float *);
static ProcessContactSound original_contact_sound;
static Word contact_hit_work;

static void scope_contact_sound(Word fx, Word defender, Word hit, const float *position)
{
    Word previous = contact_hit_work;
    contact_hit_work = hit;
    original_contact_sound(fx, defender, hit, position);
    contact_hit_work = previous;
}
#endif

#ifndef RISE_LS_ITEMS
static bool has_bound_phial_sound(Word shell)
{
    if (!shell) return false;
    Word type = FIELD(Word, shell, 0);
    if (type != base + ATTACHED_PHIAL_VTABLE && type != base + AREA_PHIAL_VTABLE) return false;
    const struct PhialFeedback *entry = find_phial_feedback(shell);
    return entry && entry->has_source_sound;
}
#endif

static void play_positioned_request(Word manager, unsigned channel, Word request, unsigned index,
                                    Word owner, const float position[4], Word listener)
{
    /* The shared item_bomb request is replaced only when its shell queued
       a source burst. Other effects still use the native request. */
    if (index == 380 && request && wire_path_matches(request, "sound/se/com/snd_com_qst")) {
        const struct PhialHit *phial = find_area_hit(owner);
        if ((phial && phial->has_source_sound) || has_bound_phial_sound(owner)) {
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] replaced GU item_bomb request %u for phial %08x", index, owner);
#endif
            return;
        }
    }
    original_positioned_request(manager, channel, request, index, owner, position, listener);
}
#endif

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
            if (bank == &scroll_sound)
                forge_log(1, "[rise-cb] local scroll sound bank ready (%u requests)", FIELD(Word, obj, 0x68));
            if (bank == &recorded_sound)
                forge_log(1, "[rise-cb] training recording sound bank ready (%u requests)", FIELD(Word, obj, 0x68));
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

static unsigned choose_blade_request(unsigned first, unsigned count, uint8_t *previous)
{
    static uint32_t random = 0x935;
    if (count < 2) return first;
    random ^= random << 13;
    random ^= random >> 17;
    random ^= random << 5;
    unsigned last = *previous;
    unsigned choice = random % (last ? count - 1 : count);
    if (last && choice >= last - 1) ++choice;
    *previous = (uint8_t)(choice + 1);
    return first + choice;
}

static unsigned choose_blade_variant(unsigned first, unsigned count, unsigned original_first)
{
    /* Imported RanSeq containers use equal weights and wAvoidRepeatCount=1.
       Requests with a different level share their original container history. */
    static uint8_t previous[128];
    if (original_first >= sizeof(previous)) return first;
    return choose_blade_request(first, count, &previous[original_first]);
}

#if RISE_CB_SOURCE_PHIAL_AUDIO && !defined(RISE_LS_ITEMS)
static unsigned contact_request_base(Word hit, Word actor)
{
    if (!hit || !actor || FIELD(Word, hit, CONTACT_ATTACKER) != actor || !combat_active(actor))
        return CONTACT_BANK_COUNT;
    if (hit == actor + CONTACT_HIT_WORK + SAW_HIT_STRIDE && actor == saw_attack_actor &&
        FIELD(uint16_t, actor, HIT_ID + SAW_HIT_STRIDE) == saw_extra_hit)
        return CONTACT_TEETH;
    return CONTACT_BANK_COUNT;
}

static Word audible_contact_bank(Word manager, unsigned area, unsigned layers)
{
    typedef bool (*IsAudibleArea)(Word, unsigned);
    if (!((IsAudibleArea)(uintptr_t)(base + 0x4df890))(manager, area)) return 0;
    Word bank = contact_sound.request;
    if (!bank || FIELD(Word, bank, 0x68) != CONTACT_BANK_COUNT) return 0;
    unsigned space = 0;
    for (unsigned i = 0; i < 64 && space < layers; ++i)
        space += !FIELD(uint8_t, manager, 0xec + 0x24 * i);
    return space >= layers ? bank : 0;
}

static bool queue_source_contact(Word manager, unsigned stock, Word actor,
                                 const float *position, unsigned area)
{
    if (!position || !((stock >= 50 && stock <= 52) || (stock >= 55 && stock <= 57)))
        return false;
    Word hit = contact_hit_work;
    unsigned first = contact_request_base(hit, actor);
    if (first == CONTACT_BANK_COUNT) return false;
    /* Preserve the native cue if both source layers cannot be queued. */
    Word bank = audible_contact_bank(manager, area, 2);
    if (!bank) return false;

    static uint8_t last[3];
    unsigned random = choose_blade_request(first + 1, CONTACT_VOICES - 1, &last[first / CONTACT_VOICES]);
    original_positioned_request(manager, 7, bank, first, actor, position, actor);
    original_positioned_request(manager, 7, bank, random, actor, position, actor);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] Sunbreak blade contact slot %u hit %u requests %u/%u replaced GU %u at %.1f %.1f %.1f",
        current_blade_slot(actor), FIELD(uint16_t, hit, HIT_ID - CONTACT_HIT_WORK),
        first, random, stock, (double)position[0], (double)position[1], (double)position[2]);
#endif
    return true;
}

static void play_contact_request(Word manager, unsigned family, unsigned index, Word actor,
                                 const float *position, unsigned area, int voice)
{
    /* The native contact handler dispatches this specific weapon layer here. */
    if (family == 4 && (Word)(uintptr_t)__builtin_return_address(0) == base + 0x180890 &&
        queue_source_contact(manager, index, actor, position, area)) return;
    original_contact_request(manager, family, index, actor, position, area, voice);
}
#endif

enum { CHARGE_START_SOUND = 81, CHARGE_HELD_SOUND = 82, CHARGE_CONFIRM_SOUND = 83, CHARGE_STOP_SOUND = 84 };
enum { SCROLL_SOURCE_ACCEPT = 0, SCROLL_SOURCE_RECOVERY, SCROLL_SOURCE_CONTACT,
    SCROLL_SOURCE_WIRE, SCROLL_SOURCE_WIRE_VARIANTS = 3,
    SCROLL_SOURCE_UI = SCROLL_SOURCE_WIRE + SCROLL_SOURCE_WIRE_VARIANTS,
    LOCAL_SOURCE_CHARGE, LOCAL_SOURCE_BANK_COUNT };
enum { LOCAL_SLIDE_DRY = 8, LOCAL_SLIDE_WET = 9, LOCAL_SLIDE_WET_VARIANTS = 3,
    LOCAL_SLIDE_STOP = 12, LOCAL_SLIDE_BANK_COUNT = 16, NATIVE_FOOTSTEP_MATERIAL = 0x1060 };
enum { CPP_CHARGE_SOUND = 63, SOURCE_SHORT_CHARGE = 15 };
static Word scroll_voice_owner, charge_sound_owner, boosted_sword_voice_owner;
static struct {
    Word actor, bank, manager;
    unsigned channel;
    float position[4];
} saw_loop_voice;
static const float boosted_sword_gain = 1.7f;
struct SurfaceSlideVoice {
    Word actor, bank, manager;
    unsigned area, channel, slot, request;
    float gain, released_gain, age, release_age, position[4];
    bool releasing;
};
static struct SurfaceSlideVoice surface_slides[3], *active_surface_slide;
static void (*original_blade_mix)(Word voice);
static void mix_blade_feedback(Word voice)
{
    Word owner = FIELD(Word, voice, 0x14), request = FIELD(Word, voice, 0x10);
    Word bank = FIELD(Word, voice, 0x0c);
    if (owner == (Word)(uintptr_t)&saw_loop_voice && bank == saw_loop_voice.bank &&
            request == CB_LIVE_SAW_LOOP)
        for (unsigned i = 0; i < 3; ++i)
            FIELD(float, voice, 0x40 + i * 4) = saw_loop_voice.position[i];
#if RISE_CB_SOURCE_PHIAL_AUDIO
    if (request == PHIAL_PIN_MARK_SOUND && impact_phial_sound.request &&
            bank == impact_phial_sound.request) {
        for (unsigned i = 0; i < PIN_STACK_SLOTS; ++i) {
            if (owner != (Word)(uintptr_t)&pins[i] || !pins[i].sound_manager) continue;
            for (unsigned axis = 0; axis < 3; ++axis)
                FIELD(float, voice, 0x40 + 4 * axis) = pins[i].sound_position[axis];
            break;
        }
    }
#endif
    const struct SurfaceSlideVoice *slide = 0;
    if (request >= LOCAL_SLIDE_DRY && request < LOCAL_SLIDE_STOP)
        for (unsigned i = 0; i < sizeof(surface_slides) / sizeof(*surface_slides); ++i)
            if (owner == (Word)(uintptr_t)&surface_slides[i]) slide = &surface_slides[i];
    float gain;
    if (owner == (Word)(uintptr_t)&boosted_sword_voice_owner)
        gain = boosted_sword_gain;
    else if (owner == (Word)(uintptr_t)&scroll_voice_owner && request == 3)
        gain = 1.7f;
    else if (owner == (Word)(uintptr_t)&charge_sound_owner && request >= CHARGE_START_SOUND && request <= CHARGE_CONFIRM_SOUND)
        gain = 1.5f;
    else if (slide)
        gain = slide->gain;
    else if (bank && bank == scroll_sound.request && request == LOCAL_SOURCE_CHARGE)
        gain = 3.f;
    else if (bank && bank == rise_blade_sound.request && FIELD(Word, bank, 0x68) > KAMURA_CHARGE_REQUEST &&
            (request == SHIELD_PRESSURE_REQUEST || request == STEAM_B_REQUEST ||
                request == SOURCE_SHORT_CHARGE || request == CPP_CONFIRM_LOUD))
        gain = 3.f;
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
#if RISE_CB_SOURCE_PHIAL_AUDIO
    const Word terrain_entry = 0x4f0be8;
    if (morph_weapon_entry(terrain_entry, 0xe92d4ff0u, 0xe24dd00cu))
        native_terrain_sound = (TerrainSound)(uintptr_t)(base + terrain_entry);
    const Word phial_entry = 0x4ee980;
    if (morph_weapon_entry(phial_entry, 0xe92d4070u, 0xe3520000u))
        forge_hook_create((void *)(uintptr_t)(base + phial_entry), (void *)play_positioned_request,
            (void **)&original_positioned_request);
#ifndef RISE_LS_ITEMS
    const Word contact_dispatch = 0x1802cc, contact_request = 0x4ef7a4;
    if (original_positioned_request && morph_weapon_entry(contact_dispatch, 0xe92d4ff0u, 0xe24dd00cu) &&
            morph_weapon_entry(contact_request, 0xe92d4bf0u, 0xe1a04003u)) {
        forge_hook_create((void *)(uintptr_t)(base + contact_dispatch), (void *)scope_contact_sound,
            (void **)&original_contact_sound);
        if (original_contact_sound)
            forge_hook_create((void *)(uintptr_t)(base + contact_request), (void *)play_contact_request,
                (void **)&original_contact_request);
    }
#endif
#endif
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

static void start_pin_mark_sound(Word actor, struct FiringPin *pin)
{
#if RISE_CB_SOURCE_PHIAL_AUDIO
    Word manager = FIELD(Word, base, 0x1896f5c);
    Word bank = weapon_sound_request(&impact_phial_sound);
    if (!manager || !bank || FIELD(Word, bank, 0x68) != PHIAL_SOURCE_SOUND_COUNT) return;
    unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    pin->sound_manager = manager;
    if (!pin_world_position(pin, pin->sound_position)) return;
    pin->sound_position[3] = 0.f;
    queue_blade_sound_owned(manager, channel, actor, bank, PHIAL_PIN_MARK_SOUND,
        pin->sound_position, (Word)(uintptr_t)pin);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] Firing Pin marker sound 2347044534 owner %08x", (Word)(uintptr_t)pin);
#endif
#else
    (void)actor;
    (void)pin;
#endif
}

static void stop_pin_mark_sound(struct FiringPin *pin)
{
#if RISE_CB_SOURCE_PHIAL_AUDIO
    Word manager = pin->sound_manager;
    pin->sound_manager = 0;
    if (!manager || manager != FIELD(Word, base, 0x1896f5c) || !pin_actor) return;
    unsigned channel = FIELD(uint8_t, pin_actor, 0x111a) ? 13 : 12;
    queue_blade_sound_owned(manager, channel, pin_actor, impact_phial_sound.request, PHIAL_PIN_STOP_SOUND,
        pin->sound_position, (Word)(uintptr_t)pin);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] Firing Pin marker stop 4030095008 owner %08x", (Word)(uintptr_t)pin);
#endif
#else
    (void)pin;
#endif
}

static void play_blade_action_sound(Word manager, unsigned channel, Word actor, Word request,
                                   unsigned value, bool boost)
{
    float pos[4] = {FIELD(float, actor, 0x40), FIELD(float, actor, 0x44) + 80.f,
                    FIELD(float, actor, 0x48), 0.f};
    Word owner = boost && original_blade_mix ? (Word)(uintptr_t)&boosted_sword_voice_owner : actor;
    queue_blade_sound_owned(manager, channel, actor, request, value, pos, owner);
}

static void play_positioned_blade_sound(Word manager, unsigned channel, Word actor, Word request, unsigned value)
{
    play_blade_action_sound(manager, channel, actor, request, value, false);
}

static bool play_source_impact_phial(Word actor, Word shell, const float at[3])
{
#if RISE_CB_SOURCE_PHIAL_AUDIO
    if (!original_positioned_request) return false;
    Word manager = FIELD(Word, base, 0x1896f5c);
    Word request = weapon_sound_request(&impact_phial_sound);
    if (!manager || !request || FIELD(Word, request, 0x68) < 1) return false;
    unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    float pos[4] = {at[0], at[1], at[2], 0.f};
    /* The native shell pool may immediately reuse an expired shell address
       while this 1.66-second sound is still playing. */
    static uint8_t future_voice_owners[16];
    static unsigned next_owner;
    Word owner = (Word)(uintptr_t)&future_voice_owners[next_owner];
    next_owner = (next_owner + 1) % sizeof(future_voice_owners);
    queue_blade_sound_owned(manager, channel, actor, request, PHIAL_IMPACT_SOUND, pos, owner);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] Sunbreak impact phial event 1334393133 shell %08x at %.1f %.1f %.1f",
        shell, (double)at[0], (double)at[1], (double)at[2]);
#endif
    (void)shell;
    return true;
#else
    (void)actor;
    (void)shell;
    (void)at;
    return false;
#endif
}

#ifndef RISE_LS_ITEMS
#if RISE_CB_SOURCE_PHIAL_AUDIO
static bool play_phial_voice(Word actor, Word point, bool burst)
{
    enum { IMPACT_BURST_FIRST = 4, ATTACHED_PHIAL_SOUND_COUNT = 6 };
    static uint8_t previous[2], owners[32];
    static unsigned next_owner;
    Word manager = FIELD(Word, base, 0x1896f5c);
    Word bank = weapon_sound_request(&attached_phial_sound);
    if (!manager || !bank || FIELD(Word, bank, 0x68) < ATTACHED_PHIAL_SOUND_COUNT) return false;
    unsigned first = burst ? IMPACT_BURST_FIRST : 0;
    unsigned request = choose_blade_request(first, burst ? 2 : 4, &previous[burst]);
    unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    const float at[4] = {FIELD(float, point, 0x40), FIELD(float, point, 0x44) + (point == actor ? 80.f : 0.f),
                         FIELD(float, point, 0x48), 0.f};
    Word owner = (Word)(uintptr_t)&owners[next_owner];
    next_owner = (next_owner + 1) % sizeof(owners);
    queue_blade_sound_owned(manager, channel, actor, bank, request, at, owner);
#ifdef RISE_CB_TRACE_FEEDBACK
    if (point == actor)
        forge_log(1, "[rise-cb] Sunbreak pressure 398720999 slot %u frame %.2f request %u",
            current_blade_slot(actor), (double)FIELD(float, actor, MAIN_FRAME), request);
    else
        forge_log(1, "[rise-cb] Sunbreak attached phial %s shell %08x request %u at %.1f %.1f %.1f",
            burst ? "burst" : "buildup", point, request, (double)at[0], (double)at[1], (double)at[2]);
#endif
    return true;
}
#endif

static bool play_source_attached_phial(Word actor, Word shell, bool burst)
{
#if RISE_CB_SOURCE_PHIAL_AUDIO
    return original_positioned_request && play_phial_voice(actor, shell, burst);
#else
    (void)actor;
    (void)shell;
    (void)burst;
    return false;
#endif
}
#endif

static void stop_surface_slide(struct SurfaceSlideVoice *voice, Word manager)
{
    if (manager && manager == voice->manager) {
        unsigned stop = LOCAL_SLIDE_STOP + voice->request - LOCAL_SLIDE_DRY;
        queue_blade_sound_owned(manager, voice->channel, voice->actor, voice->bank,
            stop, voice->position, (Word)(uintptr_t)voice);
    }
    if (active_surface_slide == voice) active_surface_slide = 0;
    voice->gain = 0.f;
    voice->actor = 0;
}

static void update_surface_slide(Word actor, Word manager, unsigned channel, Word bank)
{
    /* Sword slides stop the same event implicitly at the end of the loop track. */
    static const struct { uint8_t start, stop; } ranges[] = {
        [25] = {44, 52}, [26] = {43, 53}, [29] = {46, 55}, [30] = {42, 52},
        [31] = {47, 52}, [34] = {45, 50}, [35] = {48, 53}, [36] = {46, 51},
        [200] = {20, 37}, [203] = {18, 35}, [204] = {23, 35}, [205] = {16, 43},
        [309] = {15, 22},
        [328] = {15, 36}, [329] = {15, 34}, [330] = {15, 40},
        [331] = {0, 4}, [332] = {0, 4}, [333] = {0, 4},
    };
    static Word previous_actor;
    static unsigned previous_slot, previous_serial;
    static float previous_frame;
    static bool previous_within;
    bool available = bank && FIELD(Word, bank, 0x68) >= LOCAL_SLIDE_BANK_COUNT && original_blade_mix;
    bool evade = scroll_bound(actor) && scroll_pose >= SCROLL_EVADE_SWORD;
    bool sword_slide = sword_active(actor) && sword_move >= SWORD_SLIDE_FORWARD && sword_move <= SWORD_SLIDE_RIGHT;
    unsigned slot = evade ? scroll_slot : sword_slide ? sword_slot :
        wire_landing_active(actor) ? current_blade_slot(actor) : 0;
    unsigned serial = evade ? scroll_feedback_serial : 0;
    float frame = slot ? FIELD(float, actor, MAIN_FRAME) : 0.f;
    unsigned material = actor ? FIELD(uint8_t, actor, NATIVE_FOOTSTEP_MATERIAL) : 0;
    bool shared_material = material >= 1 && material <= 49;
    bool within = available && manager && (shared_material || evade) && slot < sizeof(ranges) / sizeof(*ranges) &&
        frame >= ranges[slot].start && frame < ranges[slot].stop;
    bool changed = actor != previous_actor || slot != previous_slot || serial != previous_serial ||
        frame + .01f < previous_frame;
    bool start = within && (changed || !previous_within);
    if (active_surface_slide && (!within || changed)) {
        struct SurfaceSlideVoice *voice = active_surface_slide;
        active_surface_slide = 0;
        voice->releasing = true;
        voice->release_age = 0.f;
        voice->released_gain = voice->gain;
#ifdef RISE_CB_TRACE_FEEDBACK
        if (voice->slot >= 309)
            forge_log(1, "[rise-cb] source Wirebug landing slide release slot %u entered slot %u F%.1f",
                voice->slot, slot, (double)frame);
        else if (voice->slot >= 200)
            forge_log(1, "[rise-cb] source sword slide release slot %u entered slot %u F%.1f",
                voice->slot, slot, (double)frame);
#endif
    }
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    float step = actor ? FIELD(float, actor, 0x1c) : 0.f;
    struct SurfaceSlideVoice *free_voice = 0, *oldest_release = 0;
    for (unsigned i = 0; i < sizeof(surface_slides) / sizeof(*surface_slides); ++i) {
        struct SurfaceSlideVoice *voice = &surface_slides[i];
        if (voice->actor && (!available || actor != voice->actor || manager != voice->manager ||
                bank != voice->bank || area != voice->area)) stop_surface_slide(voice, manager);
        if (voice->actor) {
            if (voice->releasing) {
                voice->release_age += step;
                if (voice->release_age >= 42.f) stop_surface_slide(voice, manager);
                else {
                    voice->gain = voice->released_gain * (1.f - voice->release_age / 42.f);
                    if (!oldest_release || voice->release_age > oldest_release->release_age)
                        oldest_release = voice;
                }
            } else {
                voice->age += step;
                voice->gain = voice->age < 18.f ? voice->age / 18.f : 1.f;
            }
        }
        if (!voice->actor && !free_voice) free_voice = voice;
    }
    if (start && (free_voice || oldest_release)) {
        struct SurfaceSlideVoice *voice = free_voice ? free_voice : oldest_release;
        if (voice->actor) stop_surface_slide(voice, manager);
        /* The source switch uses the wet bank on water, wet grass and flooded grass. */
        bool wet = shared_material ? material == 5 || material == 6 || material == 16 || material == 42 :
            blade_floor_is_wet(actor);
        unsigned request = wet ? choose_blade_variant(LOCAL_SLIDE_WET, LOCAL_SLIDE_WET_VARIANTS, 104) : LOCAL_SLIDE_DRY;
        float age = frame - ranges[slot].start;
        *voice = (struct SurfaceSlideVoice){
            .actor = actor, .bank = bank, .manager = manager, .area = area, .channel = channel,
            .slot = slot, .request = request, .age = age, .gain = age < 18.f ? age / 18.f : 1.f,
            .position = {FIELD(float, actor, 0x40), FIELD(float, actor, 0x44), FIELD(float, actor, 0x48), 0.f},
        };
        active_surface_slide = voice;
        queue_blade_sound_owned(manager, channel, actor, bank, request, voice->position, (Word)(uintptr_t)voice);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] source %s slot %u F%.1f material %x request %u",
            evade ? "swap slide" : sword_slide ? "sword slide play" : "Wirebug landing slide play",
            slot, (double)frame,
            evade ? FIELD(uint8_t, actor, 0x1068) : material, request);
#endif
    }
    previous_actor = actor;
    previous_slot = slot;
    previous_serial = serial;
    previous_frame = frame;
    previous_within = within;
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
    bool authored = slot < sizeof(shield_loop_ranges) / sizeof(*shield_loop_ranges) &&
        frame >= shield_loop_ranges[slot].begin && frame < shield_loop_ranges[slot].end;
    /* Sub MOT has no loop keys for ED I / ED II. Their teeth use the
     * runtime MOT 701 rotor. Join entering bridges without a second voice
     * and release it as the rotor starts coasting, including hitstop. */
    bool powered = actor && saw_driven(actor);
    /* MOT 129 stops 1218285078 at F104 in all seven training samples.
     * MOT 333 also leads to an upswing, which has no discharge voice. */
    bool bridge = slot == 39 && axe_transition && axe_transition->target == AXE_ELEMENT_TWO;
    bool discharge = powered && saw_rotor_clip == SAW_LOOP &&
        (slot == 114 || (slot == 101 && frame < 104.f) || bridge || slot == 97 ||
         slot == 98 || slot == 102 || slot == 74 || slot == 230 ||
         (saw_extra_rotation(slot,frame) && expansion_enabled(actor)) ||
         (expansion_bound(actor) && (ex_move_kind(ex.mot) || ex.mot == 646)));
    bool active = actor && manager && bank && count > SHIELD_LOOP_STOP && (authored || discharge);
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
        bool saw = powered || slot == 40 || slot == 41 || slot == 42 || slot == SAW_PREP_SLOT;
        unsigned request = saw && count > SAW_ROTATION_PLAY ? SAW_ROTATION_PLAY : SHIELD_LOOP_PLAY;
        queue_blade_sound(manager, channel, owner, bank, request, position);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] shield loop start slot %u frame %.1f request %u", slot, (double)frame, request);
#endif
    }
}

enum { SCROLL_SWEEP_SOURCE = 44, SCROLL_ACCENT_SOURCE = 48, SCROLL_SWEEP_LOUD = 87,
    SCROLL_ACCENT_LOUD = 91, SCROLL_LOUD_BANK_COUNT = 94,
    REDIRECTION_ACCENT = 94, REDIRECTION_BANK_COUNT = 97,
    LOCAL_SOURCE_CHARGE_STOP = LOCAL_SLIDE_BANK_COUNT,
    SCROLL_WIRE_VARIANT_HISTORY = KAMURA_CHARGE_REQUEST + 1 };

/* Sunbreak stops the active MOT104 trigger at the cut into MOT105 or MOT106.
   Scope the GU stop to this voice even when other feedback shares the bank. */
static void update_kamura_charge_sound(Word actor, float frame, Word request, bool recorded)
{
    static Word owner, sound_manager, playing_bank;
    static unsigned channel;
    static bool has_stop;
    static float position[4];
#ifdef RISE_CB_TRACE_FEEDBACK
    static float previous_frame;
#endif
    Word manager = FIELD(Word, base, 0x1896f5c);
    Word key = (Word)(uintptr_t)&owner;
    bool within = request && actor && sword_active(actor) &&
        ((recorded && sword_move == SWORD_CHARGE_CUE && frame >= 10.f) ||
         (sword_move == SWORD_CHARGE_START && frame >= KAMURA_CHARGE_FRAME && frame < 50.f));
    if (owner && (!within || owner != actor || manager != sound_manager || request != playing_bank)) {
        if (has_stop && manager && manager == sound_manager) {
            queue_blade_sound_owned(manager, channel, owner, playing_bank, LOCAL_SOURCE_CHARGE_STOP, position, key);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] Kamura sword charge stop after F%.1f request %u",
                      (double)previous_frame, LOCAL_SOURCE_CHARGE_STOP);
#endif
        }
        owner = 0;
    }
    if (!within || !manager) return;
#ifdef RISE_CB_TRACE_FEEDBACK
    previous_frame = frame;
#endif
    if (owner) return;
    owner = actor;
    sound_manager = manager;
    playing_bank = request;
    channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    has_stop = FIELD(Word, request, 0x68) > LOCAL_SOURCE_CHARGE_STOP;
    for (unsigned i = 0; i < 3; ++i) position[i] = FIELD(float, actor, 0x40 + 4 * i);
    position[1] += 80.f;
    queue_blade_sound_owned(manager, channel, actor, request, LOCAL_SOURCE_CHARGE, position, key);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] Kamura sword charge sound F%.1f request %u", (double)frame, LOCAL_SOURCE_CHARGE);
#endif
}

static void update_scroll_feedback(Word actor, Word gu_request, Word rise_request, unsigned rise_count, Word source_bank)
{
    enum { SWAP_LIGHT = 1, SWAP_VOICE = 2, EVADE_LIGHT = 4, EVADE_SOUND = 8, EVADE_VOICE = 16,
        SWAP_SOUND = 32, REDIRECTION_UI = 64 };
    static Word owner;
    static unsigned serial, played;
    static Word recovery_actor;
    static unsigned recovery_area;
    static float recovery_age;
    bool source = source_bank != 0;
    if (!actor || actor != recovery_actor || !source || FIELD(uint8_t, actor, ROLL_AREA) != recovery_area)
        recovery_actor = 0;
    Word manager = FIELD(Word, base, 0x1896f5c);
    unsigned channel = actor && FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    update_surface_slide(actor, manager, channel, source_bank);
    if (recovery_actor) {
        recovery_age += FIELD(float, actor, 0x1c);
        if (manager && recovery_age >= 39.f) {
            play_positioned_blade_sound(manager, channel, actor, source_bank, SCROLL_SOURCE_RECOVERY);
            recovery_actor = 0;
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] source scroll recovery F%.1f request %u", (double)recovery_age, SCROLL_SOURCE_RECOVERY);
#endif
        }
    }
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
        Word sound_bank = source && scroll_auto_evade ? source_bank : enhanced ? rise_request : gu_request;
        if (scroll_auto_evade && !(played & EVADE_SOUND) && manager && sound_bank && frame < 10.f) {
            played |= EVADE_SOUND;
            if (source && scroll_auto_evade) {
                unsigned wire = choose_blade_variant(SCROLL_SOURCE_WIRE, SCROLL_SOURCE_WIRE_VARIANTS, SCROLL_WIRE_VARIANT_HISTORY);
                play_positioned_blade_sound(manager, channel, actor, sound_bank, SCROLL_SOURCE_CONTACT);
                play_positioned_blade_sound(manager, channel, actor, sound_bank, wire);
#ifdef RISE_CB_TRACE_FEEDBACK
                forge_log(1, "[rise-cb] source Redirection contact F%.1f requests %u + %u", (double)frame, SCROLL_SOURCE_CONTACT, wire);
#endif
            } else {
                unsigned accent = rise_count >= REDIRECTION_BANK_COUNT ? REDIRECTION_ACCENT : SCROLL_ACCENT_LOUD;
                unsigned request = enhanced ? choose_blade_variant(accent, 3, SCROLL_ACCENT_SOURCE) : 76;
                play_positioned_blade_sound(manager, channel, actor, sound_bank, request);
                forge_log(1, "[rise-cb] %s %s sound %u", label, enhanced ? "accent" : "native", request);
            }
        }
        if (source && scroll_auto_evade && !(played & REDIRECTION_UI) && (played & EVADE_SOUND) && manager && frame >= 1.f) {
            played |= REDIRECTION_UI;
            play_positioned_blade_sound(manager, channel, actor, sound_bank, SCROLL_SOURCE_UI);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] source Redirection UI F%.1f request %u", (double)frame, SCROLL_SOURCE_UI);
#endif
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
    Word swap_bank = source ? source_bank : gu_request;
    if (!(played & SWAP_SOUND) && manager && swap_bank && frame < 5.f) {
        played |= SWAP_SOUND;
        unsigned request = source ? SCROLL_SOURCE_ACCEPT : 69;
        play_positioned_blade_sound(manager, channel, actor, swap_bank, request);
        if (source) {
            recovery_actor = actor;
            recovery_area = FIELD(uint8_t, actor, ROLL_AREA);
            recovery_age = frame;
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] source scroll acceptance F%.1f request %u", (double)frame, request);
#endif
        }
    }
    /* A successful F16 contact can still replace the ordinary effort voice. */
    if (!(played & SWAP_VOICE) && manager && frame >= REDIRECTION_LAST_FRAME + 1.f) {
        played |= SWAP_VOICE;
        if (play_hunter_voice(manager, channel, actor, 3, true))
            forge_log(1, "[rise-cb] Switch Skill Swap voice 3");
    }
}

static Word play_weapon_fx(Word actor, unsigned kind, unsigned uid);

static void update_cpp_body_feedback(Word actor, Word gu_request, unsigned slot, float frame, bool source_feedback)
{
    static Word owner;
    static unsigned motion;
    static bool lit, shield_lit, sounded;
    bool success = counter_phase == COUNTER_SUCCESS && slot == COUNTER_SUCCESS_SLOT;
    bool cast = counter_phase == HOLD_GUARD && (slot == AXE_GUARD_SLOT || slot == SWORD_GUARD_SLOT);
    if (!actor || actor != counter_actor || (!success && !cast)) {
        owner = 0;
        return;
    }
    if (owner != actor || motion != slot) {
        owner = actor;
        motion = slot;
        lit = shield_lit = sounded = false;
    }
    /* Flash as soon as the successful guard binds. Keep the charge
       sound on MOT162's original ten-frame cue. */
    if ((!success && frame < 20.f) || frame >= (success ? 21.f : 28.f)) return;
    if (!lit) {
        Word fx = emit_body_feedback_fx(actor, success ? BODY_CPP : BODY_CPP_CAST, false);
        if (fx) {
            lit = true;
            forge_log(1, "[rise-cb] CPP %s body FX %x at %.1f", success ? "charge" : "cast", fx, (double)frame);
        }
    }
    if (!success || frame < 10.f) return;
    if (source_feedback && !source_cpp_charge_ready() && !shield_lit) {
        Word effect = play_weapon_fx(actor, CB_SHIELD_FX, 622);
        shield_lit = effect != 0;
#ifdef RISE_CB_TRACE_FEEDBACK
        if (shield_lit) forge_log(1, "[rise-cb] CPP shield FX %x at %.1f", effect, (double)frame);
#endif
    }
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

/* MOT 155/156 and the CPP bridge 334 trigger Wwise 992426544 on
 * activation, not at a fixed frame. Its EPV loop is independent of
 * the short equipment spin windows in update_shield_sound. */
static void update_saw_voice(Word actor, Word bank)
{
    Word manager = FIELD(Word, base, 0x1896f5c);
    Word owner = (Word)(uintptr_t)&saw_loop_voice;
    bool active = actor && bank && manager && saw_buff_active(actor);
    if (saw_loop_voice.actor && (!active || actor != saw_loop_voice.actor ||
            bank != saw_loop_voice.bank || manager != saw_loop_voice.manager)) {
        if (manager && manager == saw_loop_voice.manager)
            queue_blade_sound_owned(manager, saw_loop_voice.channel, saw_loop_voice.actor,
                saw_loop_voice.bank, CB_LIVE_SAW_STOP, saw_loop_voice.position, owner);
        saw_loop_voice.actor = saw_loop_voice.bank = 0;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] spinning axe loop stop request %u", CB_LIVE_SAW_STOP);
#endif
    }
    if (!active) return;
    for (unsigned i = 0; i < 3; ++i) saw_loop_voice.position[i] = FIELD(float, actor, 0x40 + 4*i);
    saw_loop_voice.position[1] += 80.f;
    if (saw_loop_voice.actor) return;
    saw_loop_voice.actor = actor;
    saw_loop_voice.bank = bank;
    saw_loop_voice.manager = manager;
    saw_loop_voice.channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    queue_blade_sound_owned(manager, saw_loop_voice.channel, actor, bank, CB_LIVE_SAW_LOOP,
        saw_loop_voice.position, owner);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] spinning axe loop 4001709644 slot %u request %u",
        current_blade_slot(actor), CB_LIVE_SAW_LOOP);
#endif
}

#if RISE_CB_SOURCE_PHIAL_AUDIO
/* Runtime requests recorded in the training room. Motion keys do not
 * contain these state checks. The per-entry mask handles hitstop, seeks
 * into an attack, and two distinct windup clicks only three ticks apart. */
static void update_charge_events(Word actor, unsigned slot, float frame, Word bank, bool extended)
{
    static Word owner;
    static unsigned previous, played;
    static float last;
    if (!actor || !bank) {
        owner = 0;
        return;
    }
    if (owner != actor || previous != slot || frame + .01f < last) {
        owner = actor;
        previous = slot;
        played = 0;
    }
    last = frame;
    Word manager = FIELD(Word, base, 0x1896f5c);
    if (!manager) return;
    bool red = FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f;
    bool loaded = FIELD(uint8_t, actor, LOADED_PHIALS) != 0;
    enum { CLICK = 1, SECOND_CLICK = 2, NO_CUE = 255 };
    unsigned clicks = 0, cue = NO_CUE;
    if (boost_refill_active(actor,frame) || saed_reload_cue(actor,frame)) {
        clicks = CLICK;
        cue = CB_LIVE_BOTTLE;
    } else if (load_bound(actor)) {
        if (load_phase == LOAD_NORMAL && load_committed) {
            /* MOT 110 F40, never the dry reload or its shared tail. */
            clicks = CLICK;
            cue = CB_LIVE_BOTTLE;
        } else if (load_phase == BOOST_LEAP && boost_leap_exhaust(frame)) {
            cue = CB_LIVE_EXHAUST;
        } else if (load_phase == BOOST_DRAW) {
            if (frame >= 23.f) cue = CB_LIVE_EXHAUST;
        } else if (load_phase == PRESSURE_START) {
            if (frame >= 23.f) cue = CB_LIVE_EXHAUST;
            if (red && frame >= 24.f) clicks = CLICK;
            if (red && frame >= 85.f) cue = CB_LIVE_SWORD_CHARGED;
        }
    } else if (sword_active(actor)) {
        /* The release may come from MOT 116, MOT 117, or CPP 337.
         * Both release triggers resolve to one 398720999 container.
         * A late cancel to 305 must leave the completed F85 sound intact. */
        if (sword_move == SWORD_PRESSURE && pressure_burst_pending) clicks = CLICK;
        if (extended && sword_move == SWORD_ELEMENT_ROUND && red && frame >= 43.f)
            cue = CB_LIVE_SHIELD_READY;
    } else if (release_active(actor) && loaded) {
        if (release_stage == RELEASE_WINDUP || release_stage == RELEASE_SCROLL_WINDUP) {
            if (frame >= 10.f) clicks = CLICK;
            if (frame >= 13.f && release_stage == RELEASE_WINDUP && !(release_cancel & RELEASE_CANCEL_SHIELD))
                clicks |= SECOND_CLICK;
        } else if (release_stage == RELEASE_SHIELD_CUE) {
            if (extended && frame >= 5.f) cue = CB_LIVE_SHIELD_BEGIN;
            if (frame >= 25.f) clicks = CLICK;
        }
    } else if (axe_active(actor) && axe_loaded && !axe_transition) {
        /* ED I from idle reaches F18. Entries from 306/327 start later.
         * ED II always charges on entry, including F1, F36, F42 and F47. */
        if ((axe_move == AXE_ELEMENT_ONE && frame >= 18.f) || axe_move == AXE_ELEMENT_TWO)
            clicks = CLICK;
    } else if (extended && ready_bound(actor)) {
        if (ready_phase == READY_AXE_START || ready_phase == READY_SWORD_HOLD)
            cue = CB_LIVE_STANCE_CAST;
        if ((ready_phase == READY_AXE_HOLD || ready_phase == READY_SWORD_HOLD) && frame >= 19.f)
            cue = CB_LIVE_STANCE_FLASH;
    }
    /* Request indices 0..27 are unique except 0/1 reserved here for
       the two phial clicks. Keep their bits separate from recorded cues. */
    for (unsigned bit = CLICK; bit <= SECOND_CLICK; bit <<= 1)
        if ((clicks & bit) && !(played & bit) && play_phial_voice(actor, actor, false))
            played |= bit;
    if (cue == NO_CUE || (played & (4u << cue))) return;
    unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
    play_positioned_blade_sound(manager, channel, actor, bank, cue);
    played |= 4u << cue;
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] training event slot %u frame %.2f request %u red %u",
        slot, (double)frame, cue, (unsigned)red);
#endif
}
#endif

#include "expansion_audio.inc"

/* Same hunter-bank slots as the regular GU-backed sword and axe moves.
 * Only the attack efforts are unconditional. Situation dialogue, equipment
 * rustles and incidental footwork variants have no attack cue here. */
static void expansion_attack_voice(Word actor, Word manager, unsigned channel, unsigned mot,
                                   unsigned move, float frame, float last)
{
    if (ex.voice_delay>0.f) ex.voice_delay-=cb_passive_step(actor);
    unsigned at=0, voice=3;
    switch (mot) {
    case 631: at=48; break;
    case 641: at=40; break;
    case 643: case 644: at=16; break;
    case 646:
        if (last<11.f) { at=11; voice=1; }
        else at=71;
        break;
    case 657: case 658: at=94; break;
    case 659: at=38; break;
    default:
        if (!move) return;
        at=move==1 ? 64 : 37;
        voice=2;
        break;
    }
    /* MOT659 can resume 631 just before its F48 voice. An immediate
       pressure release also follows its charge without changing carrier. */
    if (last>=at || frame<at || ex.voice_delay>0.f) return;
    if (!play_hunter_voice(manager,channel,actor,voice,false)) return;
    ex.voice_delay=24.f;
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] expansion voice %u slot %u F%.1f",voice,
        current_blade_slot(actor),(double)frame);
#endif
}

static void expansion_audio(Word actor, Word bank, unsigned count, float frame)
{
    static Word owner;
    static unsigned mot;
    static float last;
    if (!expansion_bound(actor)) {
#ifdef CB_EXPANSION_MOUNTS
        expansion_source_audio(actor,0,frame,0.f);
#endif
        owner = 0;
        return;
    }
    if (actor != owner || mot != ex.mot || frame < last) {
        owner = actor;
        mot = ex.mot;
        last = frame <= 2.f ? -1.f : frame-1.f;
    }
    bool source=false;
#ifdef CB_EXPANSION_MOUNTS
    source=expansion_source_audio(actor,mot,frame,last);
#endif
    Word manager = FIELD(Word,base,0x1896f5c);
    if (!manager) return;
    unsigned channel = FIELD(uint8_t,actor,0x111a) ? 13 : 12;
    unsigned kind = ex_move_kind(mot);
    expansion_attack_voice(actor,manager,channel,mot,kind,frame,last);
    if (!bank || count<=81) { last=frame; return; }
    if (kind || mot==647 || mot==648) {
        /* Use the same axe preparation and sweep as advancing X.
           The other directions make contact 30 frames earlier. */
        float prep = kind == 1 ? 38.f : 8.f;
        /* Both retreat-to-upswing links leave for the regular F46
           uppercut after the authored F38 sweep, skipping its attack sound. */
        float swing = !kind ? 38.f : kind == 1 ? 60.f : 30.f;
        if (last < prep && frame >= prep)
            play_positioned_blade_sound(manager,channel,actor,bank,choose_blade_variant(12,3,12));
        if (last < swing && frame >= swing) {
            play_positioned_blade_sound(manager,channel,actor,bank,choose_blade_variant(10,2,10));
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1,"[rise-cb] expansion sweep %u F%.1f",mot,(double)frame);
#endif
        }
    }
    if (!source && ex.sounded<ex.spent) {
        ex.sounded=ex.spent;
        play_positioned_blade_sound(manager,channel,actor,bank,36);
    }
    static const struct { uint16_t motion; uint8_t frame, request; } cues[] = {
        {630,1,25},{409,1,25},{631,43,10},{631,63,33},{641,14,30},{641,24,38},
        {643,11,30},{643,27,30},{644,14,30},{646,37,10},{646,65,10},
        {657,27,10},{657,86,10},{657,104,33},{659,68,81}
    };
    for (unsigned i=0;i<sizeof(cues)/sizeof(*cues);++i) {
        if (source && mot!=630 && mot!=646) break;
        if (cues[i].motion == (mot == 658 ? 657 : mot) && last < cues[i].frame && frame >= cues[i].frame)
            play_positioned_blade_sound(manager,channel,actor,bank,cues[i].request);
    }
    last = frame;
}

#if RISE_CB_SOURCE_PHIAL_AUDIO && !defined(RISE_LS_ITEMS)
#include "gait_audio.inc"
#endif

static void update_weapon_audio(Word actor)
{
    static Word owner;
    static unsigned slot, cursor;
    static float last;
    if (!actor) {
#if RISE_CB_SOURCE_PHIAL_AUDIO && defined(RISE_LS_ITEMS)
        wall_sound_surface.actor = 0;
#endif
#if RISE_CB_SOURCE_PHIAL_AUDIO && !defined(RISE_LS_ITEMS)
        update_blade_steps(0,0,0.f);
#endif
        expansion_audio(0,0,0,0.f);
        update_sword_ready_sound(0, 0.f, 0);
        update_kamura_charge_sound(0, 0.f, 0, false);
        update_shield_sound(0, 0, 0.f, 0, 0);
        update_saw_voice(0, 0);
#if RISE_CB_SOURCE_PHIAL_AUDIO
        update_charge_events(0, 0, 0.f, 0, false);
#endif
        stop_weapon_charge_fx();
        update_scroll_feedback(0, 0, 0, 0, 0);
        update_cpp_body_feedback(0, 0, 0, 0.f, false);
        owner = 0;
        return;
    }
    /* Fire on the accepted skill event, never on the block animation.
       The cue remains independent of the weapon's GP and CPP requests. */
    if (cb_skill_level(CB_OFFENSIVE_GUARD) || cb_guard.sound_pending) {
        Word bank = weapon_sound_request(&guard_sound);
        if (cb_guard.actor == actor && cb_guard.sound_pending && bank && FIELD(Word, bank, 0x68) == 1) {
            Word manager = FIELD(Word, base, 0x1896f5c);
            if (manager) {
                cb_guard.sound_pending = false;
                unsigned channel = FIELD(uint8_t, actor, 0x111a) ? 13 : 12;
                play_positioned_blade_sound(manager, channel, actor, bank, 0);
#ifdef RISE_CB_TRACE_FEEDBACK
                forge_log(1, "[rise-cb] Offensive Guard sound lv %u", cb_guard.level);
#endif
            }
        }
    }
    Word gu_request = weapon_sound_request(&gu_blade_sound);
    Word rise_request = weapon_sound_request(&rise_blade_sound);
#if RISE_CB_SOURCE_PHIAL_AUDIO
#ifndef RISE_LS_ITEMS
    if (original_contact_request) weapon_sound_request(&contact_sound);
#endif
    weapon_sound_request(&impact_phial_sound);
    weapon_sound_request(&attached_phial_sound);
    weapon_sound_request(&field_motion_sound);
    weapon_sound_request(&ground_contact_sound);
#endif
    unsigned rise_count = rise_request ? FIELD(Word, rise_request, 0x68) : 0;
    bool full_bank = rise_count > SHIELD_LOOP_STOP;
    bool source_feedback = rise_count > KAMURA_CHARGE_REQUEST;
    Word recorded_bank = CB_HAS_RECORDED_SOUND && source_feedback ? weapon_sound_request(&recorded_sound) : 0;
    bool extended = recorded_bank && FIELD(Word, recorded_bank, 0x68) == CB_LIVE_COUNT;
    if (recorded_bank && !extended && FIELD(Word, recorded_bank, 0x68) != CB_RECORDED_REQUESTS)
        recorded_bank = 0;
    Word scroll_bank = source_feedback ? weapon_sound_request(&scroll_sound) : 0;
    if (scroll_bank && FIELD(Word, scroll_bank, 0x68) < LOCAL_SOURCE_CHARGE) scroll_bank = 0;
    bool local_charge = scroll_bank && FIELD(Word, scroll_bank, 0x68) >= LOCAL_SOURCE_BANK_COUNT;
    update_scroll_feedback(actor, gu_request, rise_request, rise_count, scroll_bank);
    unsigned current = discharge_feedback_slot(actor);
    float frame = FIELD(float, actor, MAIN_FRAME);
#if RISE_CB_SOURCE_PHIAL_AUDIO && defined(RISE_LS_ITEMS)
    bool crest = false;
    unsigned native_motion = FIELD(uint16_t, actor, MAIN_MOTION);
    crest = (native_motion == 73 || native_motion == 71) && wall_crest_active(actor);
    if (crest) {
        current = 428;
        frame = wall_crest_frame(actor, native_motion);
    }
    if (wall_runner.actor == actor) weapon_sound_request(&wall_contact_sound);
#endif
    enum { GP_MORPH_REQUEST = 101 };
    bool boosted_gp = rise_count > GP_MORPH_REQUEST;
    Word gp_bank = boosted_gp ? rise_request : gu_request;
    bool morph_gp = !source_feedback && gp_bank && morph_active(actor) && morph_guard_window(actor);
    if (morph_gp) play_morph_gp_sound(actor, gp_bank, boosted_gp ? GP_MORPH_REQUEST : GU_GP_SOUND, frame);
    update_cpp_body_feedback(actor, gu_request, current, frame, source_feedback);
#if RISE_CB_SOURCE_PHIAL_AUDIO && !defined(RISE_LS_ITEMS)
    update_blade_steps(actor,current,frame);
#endif
    expansion_audio(actor,rise_request,rise_count,frame);
    update_shield_sound(actor, current, frame, rise_request, rise_count);
    update_saw_voice(actor, extended ? recorded_bank : 0);
#if RISE_CB_SOURCE_PHIAL_AUDIO
    update_charge_events(actor, current, frame, recorded_bank, extended);
#endif
    if (local_charge) {
        update_sword_ready_sound(0, 0.f, 0);
        update_kamura_charge_sound(actor, frame, scroll_bank, recorded_bank != 0);
    } else {
        update_kamura_charge_sound(0, 0.f, 0, false);
        update_sword_ready_sound(actor, frame, gu_request);
    }
    if (current >= sizeof(cb_audio_ranges) / sizeof(cb_audio_ranges[0]) || !cb_audio_ranges[current].count) {
        stop_weapon_charge_fx();
        owner = 0;
        return;
    }
    unsigned first = cb_audio_ranges[current].first;
    unsigned end = first + cb_audio_ranges[current].count;
    bool red_shield = FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f;
    bool boost_sword = recorded_bank && (current == sword_motions[SWORD_DOUBLE].slot ||
        (current == sword_motions[SWORD_SHIELD].slot && !red_shield));
    if (owner != actor || slot != current || frame + .01f < last) {
        stop_weapon_charge_fx();
        owner = actor;
        slot = current;
        cursor = first;
        /* A branch starting midway does not replay cues before its entry. */
        float step = FIELD(float, actor, 0x1c);
        bool counter_contact = current == COUNTER_SUCCESS_SLOT && actor == counter_actor &&
            counter_phase == COUNTER_SUCCESS && frame < 10.f;
        bool starts_at_entry = counter_contact || frame <= step + .01f;
#if RISE_CB_SOURCE_PHIAL_AUDIO && defined(RISE_LS_ITEMS)
        starts_at_entry |= crest && frame <= 3.f + step;
#endif
        float entry = starts_at_entry ? 0.f : frame;
        while (cursor < end && cb_cues[cursor].frame < entry - .01f) ++cursor;
    }
    last = frame;
    while (cursor < end && cb_cues[cursor].frame <= frame + .001f) {
        unsigned cue = cursor++;
        if (!full_bank && cb_cues[cue].requires_full_bank) continue;
        unsigned value = cb_cues[cue].gu_request;
        unsigned kind = cb_cues[cue].kind;
        if (source_feedback && kind == CB_GROUND_FX) continue;
        if (morph_gp && kind == CB_SOUND && cb_cues[cue].rise_request == SHIELD_PRESSURE_REQUEST) continue;
        if (kind == CB_CHARGE_END) {
            stop_weapon_charge_fx();
            continue;
        }
        if (kind == CB_STEAM_FX || kind == CB_STEAM_SOUND) {
            if (recorded_bank && kind == CB_STEAM_SOUND) continue;
            bool counter_timeout = current == SWORD_GUARD_SLOT;
            /* F143 can still block. Only the transition out of guard may vent. */
            if (counter_timeout && kind==CB_STEAM_FX) continue;
            bool counter_morph = current == 55 && kind == CB_STEAM_FX && source_feedback;
            if (counter_morph || (counter_timeout ? actor == counter_actor && counter_phase == HOLD_GUARD :
                                  release_active(actor) && release_stage == RELEASE_WINDUP)) {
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
                        source_feedback ? "Sunbreak authored" : use_steam_b ? "Sunbreak B" : "GU", current, (double)frame, request);
#endif
                }
            }
            continue;
        }
        /* The CPP provider schedules both layers ten frames after the contact key. */
        if (source_feedback && current == COUNTER_SUCCESS_SLOT && kind == CB_SHIELD_FX && value == 622) continue;
        if (kind == CB_CASING_FX) {
            if (source_body_resources[BODY_SRC_PHIAL_CASING_FLASH])
                emit_body_feedback_fx(actor, BODY_PHIAL_CASING, false);
            continue;
        }
        if (kind == CB_SPARK_FX) {
            Word model = FIELD(Word, actor, value ? 0x23a4 : 0x23a0);
            if (source_body_resources[BODY_SRC_WEAPON_SPARK_FLASH] && model && FIELD(Word, model, 0x30) == actor) {
                Word effect = emit_body_feedback_fx(actor, value ? BODY_SHIELD_SPARK : BODY_BLADE_SPARK, false);
                if (effect) {
#ifdef RISE_CB_TRACE_FEEDBACK
                    forge_log(1, "[rise-cb] source weapon spark slot %u F%.1f mount %s", current, (double)frame,
                        value ? "shield" : "blade");
#endif
                    continue;
                }
            }
            play_weapon_fx(actor, value ? CB_SHIELD_FX : CB_BLADE_FX, 650);
            continue;
        }
        if (kind == CB_BLADE_FX || kind == CB_SHIELD_FX || kind == CB_CHARGE_START || kind == CB_GROUND_FX) {
            if (kind == CB_CHARGE_START && source_sword_charge_spark_ready() &&
                !(sword_active(actor) && (charge_stage(sword_move) || sword_move==SWORD_TO_CHARGE))) continue;
            if (kind == CB_BLADE_FX && value == 650 && current == sword_motions[SWORD_DOUBLE].slot &&
                    torso_flash_resources[TORSO_CHARGE] &&
                    emit_body_feedback_fx(actor, BODY_BLADE_SPARK, false)) continue;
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
        bool latch = recorded_bank && kind == CB_SOUND && cb_cues[cue].rise_request == CPP_OLD_CONTACT_REQUEST &&
            (current == load_motions[LOAD_NORMAL].slot || current == load_motions[PRESSURE_START].slot ||
             current == load_motions[LOAD_SAW_START].slot);
        if (kind == CB_RECORDED_SOUND || latch) {
            static uint8_t previous[CB_RECORDED_REQUESTS];
            if (!recorded_bank) continue;
            if (current == 87 && (!release_active(actor) ||
                    (release_stage != RELEASE_WINDUP && release_stage != RELEASE_SCROLL_WINDUP))) continue;
            if (current == sword_motions[SWORD_SHIELD].slot && !red_shield) continue;
            if ((current == AXE_GUARD_SLOT || current == SWORD_GUARD_SLOT) &&
                    (actor != counter_actor || counter_phase != HOLD_GUARD)) continue;
            if (current == COUNTER_SUCCESS_SLOT &&
                    (actor != counter_actor || counter_phase != COUNTER_SUCCESS)) continue;
            unsigned first = latch ? CB_KAMURA_LATCH : cb_cues[cue].rise_request;
            unsigned request = choose_blade_request(first, latch ? 2 : cb_cues[cue].variants, &previous[first]);
            play_blade_action_sound(manager, channel, actor, recorded_bank, request, boost_sword);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] recorded sound slot %u frame %.3f request %u",
                current, (double)frame, request);
#endif
            continue;
        }
        if (extended && kind == CB_SOUND && value == 64 &&
                (current == READY_AXE_START_SLOT || current == READY_GUARD_SLOT)) continue;
        if (recorded_bank && kind == CB_SOUND &&
                (current == sword_motions[SWORD_SHORT].slot ||
                 (current == sword_motions[SWORD_SHIELD].slot && cb_cues[cue].rise_request == SHIELD_PRESSURE_REQUEST) ||
                 ((current == AXE_GUARD_SLOT || current == SWORD_GUARD_SLOT) &&
                    cb_cues[cue].rise_request == CPP_OLD_CAST_REQUEST) ||
                 ((current == SWORD_GUARD_SLOT || current == COUNTER_SUCCESS_SLOT) &&
                    cb_cues[cue].rise_request == CPP_OLD_CONTACT_REQUEST) ||
                 (current == COUNTER_SUCCESS_SLOT && cb_cues[cue].rise_request == CPP_CONFIRM_REQUEST)))
            continue;
#if RISE_CB_SOURCE_PHIAL_AUDIO
#ifdef RISE_LS_ITEMS
        if (kind == CB_WALL_SOUND) {
            static uint8_t previous[WALL_SOUND_COUNT];
            unsigned material = wall_sound_surface.material;
            Word bank = wall_contact_sound.request;
            if (wall_runner.actor != actor || wall_sound_surface.actor != actor ||
                wall_sound_surface.area != FIELD(uint8_t, actor, ROLL_AREA) ||
                (!crest && (!climbable_contact(actor) || !is_action(actor, 1, 30))) || !bank ||
                material >= sizeof(wall_sound_requests[0]) / sizeof(*wall_sound_requests[0])) continue;
            struct TerrainRequestRange range = wall_sound_requests[value][material];
            if (!range.count || range.first + range.count > FIELD(Word, bank, 0x68)) continue;
            unsigned request = choose_blade_request(range.first, range.count, &previous[range.first]);
            play_positioned_blade_sound(manager, channel, actor, bank, request);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] source wall contact slot %u F%.1f FS%02u request %u",
                current, (double)frame, material, request);
#endif
            continue;
        }
#endif
        if (kind == CB_TERRAIN_SOUND || kind == CB_SCROLL_FOOTSTEP || kind == CB_LIGHT_TERRAIN) {
            static uint8_t previous[GROUND_RIGHT_ALIAS];
            bool scroll_footstep = kind == CB_SCROLL_FOOTSTEP;
            if (scroll_footstep && (!scroll_bound(actor) || scroll_auto_evade)) continue;
            unsigned material = FIELD(uint8_t, actor, NATIVE_FOOTSTEP_MATERIAL);
            if (value == CB_GROUND_GUARD || value == CB_GROUND_ROLL || value == CB_GROUND_STOP) {
                /* Use the hunter's current material and the native footstep bank. */
                if (native_terrain_sound) {
                    native_terrain_sound(manager, actor, 0, 0, 0, NATIVE_MATERIAL_FAMILY, 0);
#ifdef RISE_CB_TRACE_FEEDBACK
                    forge_log(1, "[rise-cb] GU terrain slot %u group %u F%.1f FS%02u",
                        current, value, (double)frame, material);
#endif
                }
                continue;
            }
            Word bank = ground_contact_sound.request;
            if (!bank || material >= sizeof(terrain_requests[0]) / sizeof(terrain_requests[0][0])) continue;
            bool light = kind != CB_TERRAIN_SOUND;
            const struct TerrainRequestRange *ranges = terrain_requests[light];
            unsigned first = ranges[material].first;
            unsigned count = ranges[material].count;
            uint8_t *prior = &previous[first];
            if (!light && current == GROUND_RIGHT_SLOT) first += GROUND_RIGHT_ALIAS;
            if (!count || first + count > FIELD(Word, bank, 0x68)) continue;
            unsigned request = choose_blade_request(first, count, prior);
            play_positioned_blade_sound(manager, channel, actor, bank, request);
#ifdef RISE_CB_TRACE_FEEDBACK
            const char *label = scroll_footstep ? "scroll" : "slide";
            if (value == CB_GROUND_LANDING) label = "landing";
            forge_log(1, "[rise-cb] source %s terrain slot %u F%.1f FS%02u request %u",
                label, current, (double)frame, material, request);
#endif
            continue;
        }
        if (kind == CB_FIELD_SOUND) {
            if (current >= ROLL_COMMON_SLOT && current <= 224) continue;
            Word bank = field_motion_sound.request;
            unsigned first = cb_cues[cue].rise_request;
            unsigned variants = cb_cues[cue].variants;
            if (!bank || first + variants > FIELD(Word, bank, 0x68)) continue;
            /* The dedicated field bank has its own variant history. */
            unsigned original = first == WIRE_FIELD_SLIDE_FIRST ? WIRE_FIELD_IMPACT_FIRST : first;
            if (first == WIRE_FIELD_RIGHT_MATERIAL_FIRST) original = WIRE_FIELD_MATERIAL_FIRST;
            unsigned request = choose_blade_variant(first, variants, 104 + original);
            play_positioned_blade_sound(manager, channel, actor, bank, request);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] source field sound slot %u F%.1f request %u", current, (double)frame, request);
#endif
            continue;
        }
#endif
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
        /* These movement clips otherwise layer a Sunbreak prop sound over GU. */
        enum { ROLL_MOVE_FIRST = 59, ROLL_MOVE_LAST = 62, COMMON_MOVEMENT = 72 };
        if (source_feedback && source &&
                ((first_request >= ROLL_MOVE_FIRST && first_request <= ROLL_MOVE_LAST) ||
                    first_request == COMMON_MOVEMENT)) {
            source = false;
            request = gu_request;
        }
        if (source) {
            bool old_scroll = first_request >= SCROLL_SWEEP_SOURCE && first_request < SCROLL_ACCENT_SOURCE + 3;
            if (old_scroll && scroll_bank) continue;
            unsigned original = cb_cues[cue].fallback_variants ? cb_cues[cue].fallback : first_request;
            value = choose_blade_variant(first_request, variants, original);
            if (old_scroll && rise_count >= SCROLL_LOUD_BANK_COUNT)
                value += SCROLL_SWEEP_LOUD - SCROLL_SWEEP_SOURCE;
            if (local_charge && value >= CHARGE_SOURCE_FIRST && value < CHARGE_SOURCE_FIRST + CHARGE_SOURCE_VARIANTS) {
                request = scroll_bank;
                value = LOCAL_SOURCE_CHARGE;
            }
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
        /* Drop numbered cue 44, GU gaxe_air, on the local weapon timeline. */
        if (!request || (recorded_bank && !source && value == 79)) continue;
        /* Preserve the authored F12 charge gain (already on local bank 7).
           Let the F57 blade transient read just before the phial at F59. */
        bool emphasize=boost_sword || (source && red_shield && current==sword_motions[SWORD_PRESSURE].slot &&
            sword_buff_active(actor) && value==30 && cb_cues[cue].frame==57.f);
        play_blade_action_sound(manager, channel, actor, request, value, emphasize);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] %s sound slot %u frame %.1f request %u%s", source ? "Sunbreak" : "GU",
                  current, (double)frame, value, emphasize ? " boosted 1.7x" : "");
#endif
    }
}
