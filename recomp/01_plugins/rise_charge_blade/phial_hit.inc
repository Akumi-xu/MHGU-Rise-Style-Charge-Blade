/* Private hit rows for grounded discharge, guard counters, and Firing Pins. */
enum { PHIAL_SETUP = 0x136c, PHIAL_TIMER = 0x1378, PHIAL_RESOURCE = 0x1384,
       PHIAL_FIXED_DAMAGE = 0x13e0, PHIAL_ELEMENT_DAMAGE = 0x13f8, PHIAL_WEAPON_ELEMENT = 0x15b0,
       ATTACHED_ELEMENT_FLAGS = 0x15c8, ATTACHED_ELEMENT_POWER = 0x15d0,
       ATTACHED_SHIELD_SCALE = 0x15d8, ATTACHED_PHIAL_VTABLE = 0x1762db4,
       AREA_PHIAL_VTABLE = 0x1762f4c, NATIVE_GUARD_COOLDOWN = 0x3358,
       AED_IMPACT_ROW = 10, AED_COUNTER_IMPACT_ROW = 11, AED_ELEMENT_ROW = 12, AED_COUNTER_ELEMENT_ROW = 13,
       PHIAL_CONTACT = 0x13a8,
       PHIAL_HIT_FRAMES = 10,
       SAED_IMPACT_ROW = 30, SAED_ELEMENT_ROW = 31,
       SAED_COUNTER_IMPACT_ROW = 32, SAED_COUNTER_ELEMENT_ROW = 33,
       GUARD_IMPACT_ROW = 34, GUARD_ELEMENT_ROW = 35, PIN_IMPACT_ROW = 36, PIN_ELEMENT_ROW = 37,
       AIRDASH_IMPACT_ROW = 38, AIRDASH_ELEMENT_ROW = 39,
       SAED_SLAM_ROW = 40, SAED_COUNTER_SLAM_ROW = 41 };
typedef float (__attribute__((pcs("aapcs-vfp"))) *PhialMoveParam)(Word, Word, Word);
typedef void (*ImpactPhialPower)(Word, Word, Word, uint16_t *, uint8_t *, uint8_t *);
static unsigned cb_guard_raw(Word actor, unsigned raw);

static Call original_phial_row;
static PhialMoveParam original_phial_time;
static Call original_attached_activate;
static Call original_phial_activate, original_shell_effect;
static Call original_native_guard_phial;
static unsigned cb_guard_burst_morph, cb_impact_morph;
struct PhialHit { Word shell, setup; unsigned row; uint16_t morph, full_row; bool red, has_phial_visual, has_source_sound, full; };
_Static_assert(sizeof(struct PhialHit)==20,"Relink phial_time table stride");
static struct PhialHit aed_hits[4];
/* Up to two consecutive eight-frame Pin pulses can overlap each other. */
static struct PhialHit area_hits[2 * PIN_STACK_SLOTS + 10];
/* Preserve the guest table's 20-byte ABI. GU activates a shell after it
   was bound, possibly after reusing the actor's primary contact. */
static struct SaedBlade slam_blades[sizeof area_hits / sizeof *area_hits];
#ifdef CB_RUNTIME_ONLY
// phial_time indexes the guest table at its original 20-byte stride.
static bool pin_scene_owner[sizeof area_hits / sizeof *area_hits];
#endif
static Word aed_spawning_actor;
static bool aed_counter;
static unsigned next_aed_hit;
static unsigned next_area_hit;
static void start_attached_phial_buildup(Word actor, Word shell);
static void stop_attached_phial_buildup(Word shell);

#include "phial_rumble.inc"

static bool pin_phials_available(void)
{
    return observes_phial_shells() && original_phial_row && original_phial_time && original_phial_activate;
}

static bool resolve_aed_phial(Word actor, bool counter)
{
    aed_spawning_actor = actor;
    aed_counter = counter;
    bool resolved = !call(0x11ddf0c, actor, 1, 0, 0);
    aed_spawning_actor = 0;
    return resolved;
}

static const struct PhialHit *find_aed_hit(Word shell)
{
    if (!shell || FIELD(Word, shell, 0) != base + ATTACHED_PHIAL_VTABLE) return 0;
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    for (unsigned i = 0; i < sizeof(aed_hits) / sizeof(*aed_hits); ++i) {
        if (aed_hits[i].shell == shell && aed_hits[i].setup == setup) return &aed_hits[i];
    }
    return 0;
}

static void bind_aed_hit(Word shell, Word owner)
{
    stop_attached_phial_buildup(shell);
    for (unsigned i = 0; i < sizeof(aed_hits) / sizeof(*aed_hits); ++i) {
        if (aed_hits[i].shell == shell) aed_hits[i].shell = 0;
    }
    if (!owner || owner != aed_spawning_actor || !original_phial_row || !original_attached_activate ||
        FIELD(Word, shell, 0) != base + ATTACHED_PHIAL_VTABLE) return;
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    Word resource = FIELD(Word, shell, PHIAL_RESOURCE);
    if (!setup || !resource) return;
    unsigned mode = FIELD(uint8_t, setup, 8);
    if (mode != 2 && mode != 3) return;
    unsigned row = (mode == 3 ? AED_ELEMENT_ROW : AED_IMPACT_ROW) + aed_counter;
    Word hds = FIELD(Word, resource, 0xbc);
    if (!hds) return;
    Word data = call(0x489d5c, hds, row, 0, 0);
    int power = mode == 3 ? 1 : aed_counter ? 9 : 7;
    if (!data || FIELD(uint8_t, data, 0x19) != 0 || FIELD(int16_t, data, 0) != 0 ||
        FIELD(int16_t, data, 2) != PHIAL_HIT_FRAMES || FIELD(int16_t, data, 4) != power) return;

    bool red = FIELD(Word, owner, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, owner, SHIELD_TIME) > 0.f;
    if (mode == 3) {
        Word element_flags[2] = {0, 0};
        uint16_t element_power = 0;
        call(0x11e00c8, owner, 0, (Word)(uintptr_t)element_flags, (Word)(uintptr_t)&element_power);
        FIELD(Word, shell, ATTACHED_ELEMENT_FLAGS) = element_flags[0];
        FIELD(Word, shell, ATTACHED_ELEMENT_FLAGS + 4) = element_flags[1];
        unsigned coefficient = aed_counter ? 6250 : 5000;
        if (red) coefficient = coefficient * 13 / 10;
        unsigned damage = (element_power * coefficient + 500) / 1000;
        FIELD(uint16_t, shell, ATTACHED_ELEMENT_POWER) = damage > INT16_MAX ? INT16_MAX : damage;
    } else {
        FIELD(Word, shell, ATTACHED_SHIELD_SCALE) = 0;
    }
    stop_attached_phial_buildup(aed_hits[next_aed_hit].shell);
    aed_hits[next_aed_hit] = (struct PhialHit){.shell = shell, .setup = setup, .row = row, .red = red};
    next_aed_hit = (next_aed_hit + 1) % (sizeof(aed_hits) / sizeof(*aed_hits));
    forge_log(1, "[rise-cb] AED phial %08x row %u", shell, row);
    start_attached_phial_buildup(owner, shell);
}

static unsigned impact_attack_for_contact(Word shell, Word owner)
{
    /* Ask GU for skill-adjusted attack before applying the fractional phial power. */
    uint16_t attack = 0;
    uint8_t ko, exhaust;
    uint16_t power = FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE);
    FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE) = 100;
    ((ImpactPhialPower)(uintptr_t)(base + 0x11e01a0))(
        owner, 0, shell + PHIAL_CONTACT, &attack, &ko, &exhaust);
    FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE) = power;
    return attack;
}

static void apply_aed_hit(Word shell, const struct PhialHit *aed)
{
    Word owner = call(0x4a1b6c, shell, 0, 0, 0);
    Word equip = owner ? FIELD(Word, owner, EQUIP_RECORD) : 0;
    if (!equip) return;

    unsigned damage;
    if (aed->row >= AED_ELEMENT_ROW) {
        unsigned raw = cb_guard_raw(owner, FIELD(uint16_t, equip, 0x320));
        damage = FIELD(uint16_t, shell, ATTACHED_ELEMENT_POWER) ?
            (raw * (aed->red ? 11 : 10) + 500) / 1000 : 0;
    } else {
        unsigned power = aed->row == AED_COUNTER_IMPACT_ROW ? 9 : 7;
        unsigned attack = impact_attack_for_contact(shell, owner);
        damage = (attack * power * (aed->red ? 132u : 100u) + 5000) / 10000;
    }
    FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE) = damage;
}

/* Shell slots are pooled. Invalidate on every construction, including
   normal sword, guard, pin and remote player shells. */
static struct OverShell { Word shell,setup; } over_shells[32];
static unsigned over_cursor;
static void bind_over_shell(Word shell,Word source)
{
    for (unsigned i=0;i<32;++i)
        if (over_shells[i].shell==shell) over_shells[i].shell=0;
    if (source && source==over_spawn_actor)
        over_shells[over_cursor++%32]=(struct OverShell){shell,FIELD(Word,shell,PHIAL_SETUP)};
}

static unsigned over_damage(unsigned damage)
{
    unsigned scaled=(damage*8u+2u)/5u;
    return scaled>INT16_MAX ? INT16_MAX : scaled;
}

static void apply_over_shell(Word shell)
{
    unsigned raw=FIELD(uint16_t,shell,PHIAL_FIXED_DAMAGE);
    unsigned elem=FIELD(uint16_t,shell,PHIAL_ELEMENT_DAMAGE);
    bool over=false;
    for (unsigned i=0;i<32;++i)
        if (over_shells[i].shell==shell && over_shells[i].setup==FIELD(Word,shell,PHIAL_SETUP)) {
            over=true;
            break;
        }
    if (over) {
        FIELD(uint16_t,shell,PHIAL_FIXED_DAMAGE)=over_damage(raw);
        FIELD(uint16_t,shell,PHIAL_ELEMENT_DAMAGE)=over_damage(elem);
    }
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] Burst %x over %u fixed %u->%u element %u->%u",shell,over,raw,
        FIELD(uint16_t,shell,PHIAL_FIXED_DAMAGE),elem,FIELD(uint16_t,shell,PHIAL_ELEMENT_DAMAGE));
#endif
}

static Word attached_phial_activate(Word shell, Word b, Word c, Word d)
{
    stop_attached_phial_buildup(shell);
#ifndef RISE_LS_ITEMS
    struct PhialFeedback *feedback = find_phial_feedback(shell);
    if (feedback && feedback->attached_audio) {
        Word owner = call(0x4a1b6c, shell, 0, 0, 0);
        feedback->has_source_sound = owner && combat_active(owner) &&
            play_source_attached_phial(owner, shell, true);
    }
#endif
    /* Sword follow-ups and ED I check Rapid Morph at detonation.
       Cancelling the attack before the burst removes this bonus. */
    unsigned saved = cb_impact_morph;
    cb_impact_morph = find_aed_hit(shell) ? 0 : cb_transform_power_level(cb_guard.actor);
    Word result = original_attached_activate(shell, b, c, d);
    cb_impact_morph = saved;
    play_phial_feedback(shell, false);
    const struct PhialHit *aed = find_aed_hit(shell);
    if (aed) {
        apply_aed_hit(shell, aed);
        Word owner = call(0x4a1b6c, shell, 0, 0, 0);
        if (owner && combat_active(owner)) {
            const float *position = (const float *)(uintptr_t)(shell + 0x40);
            show_phial_visual(owner, position, aed->row >= AED_ELEMENT_ROW ? PHIAL_AED_ELEMENT : PHIAL_AED_IMPACT);
        }
    }
#ifdef CB_RUNTIME_ONLY
    /* The basic sword, shield thrust and their aerial/morph continuations
       all create kind 66 via 11ddf0c. Draw only on a real detonation.
       The ED/AED paths above already own their corresponding events. */
    if (!aed && !feedback) {
        Word owner=call(0x4a1b6c,shell,0,0,0);
        if (combat_active(owner))
            show_phial_visual(owner,(const float *)(uintptr_t)(shell+0x40),PHIAL_AXE_IMPACT);
    }
#endif
    apply_over_shell(shell);
    return result;
}

static const struct PhialHit *find_area_hit(Word shell)
{
    if (!shell || FIELD(Word, shell, 0) != base + AREA_PHIAL_VTABLE || FIELD(uint8_t, shell, 5) == 0)
        return 0;
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    for (unsigned i = 0; i < sizeof(area_hits) / sizeof(*area_hits); ++i) {
        if (area_hits[i].shell == shell && area_hits[i].setup == setup) return &area_hits[i];
    }
    return 0;
}

static struct PhialHit *bind_area_phial(Word shell, enum PhialProfile profile, bool red)
{
    for (unsigned i = 0; i < sizeof(area_hits) / sizeof(*area_hits); ++i) {
        if (area_hits[i].shell == shell) {
            area_hits[i].shell = 0;
            slam_blades[i].owner = 0;
        }
    }
    if (profile < PHIAL_SAED_IMPACT || !original_phial_row || !original_phial_time ||
        !original_phial_activate) return 0;
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    Word resource = FIELD(Word, shell, PHIAL_RESOURCE);
    if (!setup || !resource) return 0;
    bool guard = profile == PHIAL_GUARD_IMPACT || profile == PHIAL_GUARD_ELEMENT;
    bool pin = profile == PHIAL_PIN_IMPACT || profile == PHIAL_PIN_ELEMENT;
    bool dash = profile == PHIAL_AIRDASH_IMPACT || profile == PHIAL_AIRDASH_ELEMENT;
    bool slam = profile >= PHIAL_SAED_SLAM;
    bool element = profile == PHIAL_SAED_ELEMENT || profile == PHIAL_SAED_COUNTER_ELEMENT ||
        profile == PHIAL_GUARD_ELEMENT || profile == PHIAL_PIN_ELEMENT || profile == PHIAL_AIRDASH_ELEMENT;
    bool counter = profile == PHIAL_SAED_COUNTER_IMPACT || profile == PHIAL_SAED_COUNTER_ELEMENT;
    unsigned row = (dash ? AIRDASH_IMPACT_ROW : pin ? PIN_IMPACT_ROW : guard ? GUARD_IMPACT_ROW :
        counter ? SAED_COUNTER_IMPACT_ROW : SAED_IMPACT_ROW) + element;
    unsigned group = dash ? 4 : pin || guard ? 3 : element ? 2 : 1;
    int power = dash ? (element ? 20 : 40) : element ? pin : pin || guard ? 5 : counter ? 27 : 22;
    if (slam) {
        row = profile == PHIAL_SAED_COUNTER_SLAM ? SAED_COUNTER_SLAM_ROW : SAED_SLAM_ROW;
        group = 5;
        power = row == SAED_COUNTER_SLAM_ROW ? 90 : 72;
    }
    Word hds = FIELD(Word, resource, 0xbc);
    Word hts = FIELD(Word, resource, 0xc0);
    if (!hds || !hts) return 0;
    /* Keep the existing profile for effects, skills and sounds. Only
       the private EX50/51 HDS rows select the new per-contact geometry. */
    unsigned full_row=0;
    if (saed_phials.owner && saed_phials.full &&
        (profile==PHIAL_SAED_SLAM || profile==PHIAL_SAED_IMPACT || profile==PHIAL_SAED_ELEMENT) &&
        FIELD(Word,hds,0x54)==16+47*0x38 && FIELD(Word,hts,0x54)==16+8*56) {
        bool over=over_spawn_actor==saed_phials.owner;
        full_row=slam ? 42 : (element ? 44 : 43) + (over ? 2 : 0);
        group=slam ? 6 : 7;
        power=slam ? 135 : element ? 0 : over ? 45 : 38;
    }
    Word data = call(0x489d5c, hds, full_row ? full_row : row, 0, 0);
    Word shapes = call(0x16a4e4, hts, group, 0, 0);
    if (!data || !shapes || FIELD(uint8_t, data, 0x19) != group || FIELD(int16_t, data, 0) != 0 ||
        FIELD(int16_t, data, 2) != PHIAL_HIT_FRAMES || FIELD(int16_t, data, 4) != power ||
        FIELD(Word, shapes, 4) != 1) return 0;
    Word list = FIELD(Word, shapes, 8);
    Word shape = list ? FIELD(Word, list, 0) : 0;
    if (!shape) return 0;
    if (full_row) {
        if (FIELD(uint16_t,shape,4)!=1 || FIELD(float,shape,0x14)!=450.f ||
            FIELD(float,shape,0x24)!=(slam ? 150.f : 0.f) ||
            FIELD(float,shape,0x0c)!=(slam ? 200.f : 120.f)) return 0;
    } else if (pin || guard || dash) {
        if (FIELD(uint16_t, shape, 4) != 0 || FIELD(float, shape, 0x0c) != (dash ? 200.f : 100.f) ||
            FIELD(float, shape, 0x10) != 0.f || FIELD(float, shape, 0x14) != 0.f ||
            FIELD(float, shape, 0x18) != 0.f) return 0;
    } else if (FIELD(uint16_t, shape, 4) != 1 || FIELD(float, shape, 0x24) != (slam ? 0.f : 100.f) ||
               FIELD(float, shape, 0x14) != (slam ? 180.f : element ? 155.f : 120.f) ||
               FIELD(float, shape, 0x0c) != (slam ? 120.f : element ? 200.f : 150.f)) return 0;
    struct PhialHit *hit = &area_hits[next_area_hit];
#ifdef CB_RUNTIME_ONLY
    pin_scene_owner[next_area_hit] = false;
#endif
    *hit = (struct PhialHit){.shell = shell, .setup = setup, .row = row, .red = red};
    struct SaedBlade *blade = &slam_blades[next_area_hit];
    blade->owner = 0;
    if (slam && saed_phials.owner) {
        if (pending_slam_blade.owner == saed_phials.owner && pending_slam_blade.id == saed_phials.blade_id)
            *blade = pending_slam_blade;
        else
            *blade = (struct SaedBlade){.owner = saed_phials.owner};
        pending_slam_blade.owner = 0;
    }
    hit->full_row=full_row;
    hit->full = saed_phials.owner && saed_phials.full &&
        (profile == PHIAL_SAED_IMPACT || profile == PHIAL_SAED_ELEMENT);
    if (guard) hit->morph = cb_guard_burst_morph;
    next_area_hit = (next_area_hit + 1) % (sizeof(area_hits) / sizeof(*area_hits));
    /* The first move-parameter lookup ran inside native construction. */
    FIELD(float, shell, PHIAL_TIMER) = 0.f;
    return hit;
}

static Word shell_effect(Word shell, Word effect, Word descriptor, Word d)
{
    const struct PhialHit *hit = descriptor ? find_area_hit(shell) : 0;
#ifdef CB_RUNTIME_ONLY
    /* Shell activation can consume its audio/rumble binding before this
       callback. Validate the live owner on the two native CB classes.
       Never send a second weapon light, even if scene submission failed. */
    if (shell && descriptor && (hit || FIELD(Word,shell,0)==base+ATTACHED_PHIAL_VTABLE ||
                                FIELD(Word,shell,0)==base+AREA_PHIAL_VTABLE)) {
        Word owner=call(0x4a1b6c,shell,0,0,0);
        if (combat_active(owner)) {
#ifdef CB_TRACE_SCENE
            cb_native(CB_AUDIT_SHELL,owner,shell,(hit?hit->row:0) |
                      (FIELD(Word,shell,0)==base+ATTACHED_PHIAL_VTABLE?65536u:0));
#endif
            return 0;
        }
    }
#else
    bool axe = descriptor && has_axe_phial_visual(shell);
    bool pressure = false;
#ifndef RISE_LS_ITEMS
    const struct PhialFeedback *feedback = descriptor ? find_phial_feedback(shell) : 0;
    pressure = feedback && feedback->high_pressure_visual;
#endif
    bool area = hit && hit->has_phial_visual &&
        (hit->row == SAED_IMPACT_ROW || hit->row == SAED_COUNTER_IMPACT_ROW ||
         hit->row == SAED_ELEMENT_ROW || hit->row == SAED_COUNTER_ELEMENT_ROW ||
         hit->row == AIRDASH_IMPACT_ROW || hit->row == AIRDASH_ELEMENT_ROW ||
         (hit->row >= GUARD_IMPACT_ROW && hit->row <= PIN_ELEMENT_ROW));
    bool slam = hit && (hit->row == SAED_SLAM_ROW || hit->row == SAED_COUNTER_SLAM_ROW);
#ifdef CB_EXPANSION_MOUNTS
    /* The independent impact bank owns audio. Do not spawn the GU flash
       underneath the replacement or modify a shared effect descriptor. */
    if (hit && hit->has_phial_visual && (slam ||
        (hit->row>=SAED_IMPACT_ROW && hit->row<=SAED_COUNTER_ELEMENT_ROW))) return 0;
#endif
    if (axe || area || pressure || slam) {
        /* The shared native blast also owns its tied sound. Keep it as a
           smaller ground flare so it does not cover the source burst. */
        bool compact = pressure || (area && (hit->row == AIRDASH_IMPACT_ROW ||
            hit->row == SAED_ELEMENT_ROW || hit->row == SAED_COUNTER_ELEMENT_ROW));
        /* This separate ground hit shares the first bottle's position.
           Its stock soot cloud otherwise obscures every subsequent burst. */
        bool impact = area && (hit->row==SAED_IMPACT_ROW || hit->row==SAED_COUNTER_IMPACT_ROW);
        float scale = slam ? .055f : impact ? .022f : compact ? .075f : .21f;
        for (unsigned axis = 0; axis < 3; ++axis) FIELD(float, descriptor, 64 + 4 * axis) *= scale;
#ifdef RISE_CB_TRACE_FEEDBACK
        const char *profile = pressure ? "High Pressure" : axe ? "Axe discharge" :
            hit->row == AIRDASH_IMPACT_ROW || hit->row == AIRDASH_ELEMENT_ROW ? "Air Dash" :
            hit->row == PIN_IMPACT_ROW || hit->row == PIN_ELEMENT_ROW ? "Firing Pin" :
            hit->row == GUARD_IMPACT_ROW || hit->row == GUARD_ELEMENT_ROW ? "Guard" : "SAED";
        forge_log(1, "[rise-cb] %s base flare reduced for %08x", profile, shell);
#endif
    }
#endif
    return original_shell_effect(shell, effect, descriptor, d);
}

static Word phial_hit_index(Word shell, Word index, Word c, Word d)
{
    const struct PhialHit *hit = index <= 2 ? find_aed_hit(shell) : 0;
    if (!hit && index == 0) hit = find_area_hit(shell);
    return hit ? (hit->full_row ? hit->full_row : hit->row) : original_phial_row(shell, index, c, d);
}

static float __attribute__((pcs("aapcs-vfp"))) phial_move_time(Word shell, Word index, Word mode)
{
    /* Type 67 starts in phase zero, then runs its effect and active stages. */
    if (index < 3 && find_area_hit(shell)) return index == 2 ? (float)PHIAL_HIT_FRAMES : 0.f;
    return original_phial_time(shell, index, mode);
}

static void apply_saed_slam(Word shell, const struct PhialHit *hit)
{
    Word owner = call(0x4a1b6c, shell, 0, 0, 0);
    const struct SaedBlade *blade = &slam_blades[hit - area_hits];
    if (!owner || owner != blade->owner || find_area_hit(shell) != hit) return;
    Word contact = shell + PHIAL_CONTACT;
    /* This is a new ground collision, even after an aerial SAED. Leave
       +54, the target, hit ID and shape to GU for its own crit check. */
    /* If the parent never opened, keep the shell's own flags except
       for GU's crit gate. A zero roll with that gate set would pass WEX. */
    Word flags = blade->hand ? blade->flags : FIELD(Word, contact, 0x30) & ~0x20000u;
    Word attributes = blade->hand ? blade->attributes : FIELD(Word, contact, 0x40);
    FIELD(uint8_t, contact, 0x6d) = 1;
    FIELD(uint8_t, contact, 0x6e) = 0;
    FIELD(Word, contact, 0x70) = owner;
    FIELD(Word, contact, 0x30) = flags & ~(0x100u | 0x80000u);
    FIELD(uint16_t, contact, 0x38) = hit->full_row ? 135 : hit->row == SAED_COUNTER_SLAM_ROW ? 90 : 72;
    FIELD(uint8_t, contact, 0x3a) = CB_GROUND_CUT;
    FIELD(Word, contact, 0x40) = attributes & ~0x80000000u;
    FIELD(Word, contact, 0x90) = blade->affinity_roll;
    Word element_flags[2] = {0, 0};
    uint16_t element = 0;
    call(0x11e00c8, owner, 0, (Word)(uintptr_t)element_flags, (Word)(uintptr_t)&element);
    FIELD(Word, contact, 0x48) = element_flags[0];
    FIELD(Word, contact, 0x4c) = element_flags[1];
    FIELD(uint16_t, contact, 0x50) = element;
}

static Word phial_activate(Word shell, Word b, Word c, Word d)
{
    play_phial_feedback(shell, true);
    const struct PhialHit *hit = find_area_hit(shell);
    unsigned row = hit ? hit->row : 0;
    if (row == SAED_SLAM_ROW || row == SAED_COUNTER_SLAM_ROW) {
        Word result = original_phial_activate(shell, b, c, d);
        apply_saed_slam(shell, hit);
        return result;
    }
    if (row == SAED_IMPACT_ROW || row == SAED_COUNTER_IMPACT_ROW || row == GUARD_IMPACT_ROW ||
        row == PIN_IMPACT_ROW || row == AIRDASH_IMPACT_ROW) {
        Word setup = FIELD(Word, shell, PHIAL_SETUP);
        uint8_t count = FIELD(uint8_t, setup, 0x11);
        /* This shell already represents one bottle. GU adds 50% per setup count. */
        FIELD(uint8_t, setup, 0x11) = 0;
        unsigned saved = cb_impact_morph;
        cb_impact_morph = row == GUARD_IMPACT_ROW ? hit->morph :
            row == PIN_IMPACT_ROW ? cb_transform_power_level(cb_guard.actor) : 0;
        Word result = original_phial_activate(shell, b, c, d);
        FIELD(uint8_t, setup, 0x11) = count;
        if (row == PIN_IMPACT_ROW || row == AIRDASH_IMPACT_ROW) {
            Word owner = call(0x4a1b6c, shell, 0, 0, 0);
            if (owner && FIELD(Word, owner, EQUIP_RECORD)) {
                unsigned percent = row == PIN_IMPACT_ROW ? 5 : hit->red ? 48 : 40;
                FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE) = (impact_attack_for_contact(shell, owner) * percent + 50) / 100;
            }
        }
        if (hit->full && !hit->full_row)
            FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE) = (5u * FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE) + 2) / 4;
        cb_impact_morph = saved;
        if (!hit->full_row) apply_over_shell(shell);
        return result;
    }

    Word result = original_phial_activate(shell, b, c, d);
    if (row == SAED_ELEMENT_ROW || row == SAED_COUNTER_ELEMENT_ROW || row == GUARD_ELEMENT_ROW ||
        row == PIN_ELEMENT_ROW || row == AIRDASH_ELEMENT_ROW) {
        /* GU caches the element after applying weapon skills and dragonblight.
         * Sunbreak adds a fixed raw component beside the hitzone-scaled element. */
        int element = FIELD(int16_t, shell, PHIAL_WEAPON_ELEMENT);
        bool minor = row == GUARD_ELEMENT_ROW || row == PIN_ELEMENT_ROW;
        bool dash = row == AIRDASH_ELEMENT_ROW;
        unsigned coefficient = minor ? 200 : row == SAED_COUNTER_ELEMENT_ROW ? 1350 : 1125;
        unsigned fixed_percent = minor ? 1 : row == SAED_COUNTER_ELEMENT_ROW ? 10 : 8;
        if (hit->full_row) {
            coefficient = hit->full_row==46 ? 1400 : 1000;
            fixed_percent=0;
        } else if (hit->full) { coefficient = 1406; fixed_percent = 10; }
        if (dash) {
            coefficient = hit->red ? 1560 : 1200;
            fixed_percent = 20;
        }
        unsigned damage = element > 0 ? ((unsigned)element * coefficient + 50) / 100 : 0;
        FIELD(uint16_t, shell, PHIAL_ELEMENT_DAMAGE) = damage > INT16_MAX ? INT16_MAX : damage;
        if (hit->full_row || row == PIN_ELEMENT_ROW || dash) FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE) = 0;
        if (element > 0 && fixed_percent) {
            Word owner = call(0x4a1b6c, shell, 0, 0, 0);
            Word equip = owner ? FIELD(Word, owner, EQUIP_RECORD) : 0;
            if (equip) {
                unsigned raw = cb_guard_raw(owner, FIELD(uint16_t, equip, 0x320));
                FIELD(uint16_t, shell, PHIAL_FIXED_DAMAGE) = (raw * fixed_percent + 50) / 100;
            }
        }
    }
    if (!hit || !hit->full_row) apply_over_shell(shell);
    return result;
}

static Word native_guard_phial(Word actor, Word b, Word c, Word d)
{
    if (!combat_active(actor)) return original_native_guard_phial(actor, b, c, d);
    /* Keep the stock flag cleanup. Its cooldown branch exits before allocating type 65. */
    float cooldown = FIELD(float, actor, NATIVE_GUARD_COOLDOWN);
    FIELD(float, actor, NATIVE_GUARD_COOLDOWN) = 1.f;
    Word result = original_native_guard_phial(actor, b, c, d);
    FIELD(float, actor, NATIVE_GUARD_COOLDOWN) = cooldown;
    return result;
}

static void install_phial_hits(void)
{
    if (morph_weapon_entry(0x4a1e50, 0xe92d48f0, 0xe24dd008))
        forge_hook_create((void *)(uintptr_t)(base + 0x4a1e50), (void *)shell_effect,
            (void **)&original_shell_effect);
    if (morph_weapon_entry(0x48874c, 0xe92d48f0, 0xe24dd010))
        forge_hook_create((void *)(uintptr_t)(base + 0x48874c), (void *)attached_phial_activate,
            (void **)&original_attached_activate);
    if (!morph_weapon_entry(0x4a3060, 0xe92d4830, 0xe1a05000) ||
        !morph_weapon_entry(0x4a3164, 0xe92d4830, 0xe1a04001) ||
        !morph_weapon_entry(0x488fc0, 0xe92d41f0, 0xed2d8b04)) return;
    forge_hook_create((void *)(uintptr_t)(base + 0x4a3060), (void *)phial_hit_index, (void **)&original_phial_row);
#ifdef CB_RELINK_PILOT
    cb_relink_v1[8]=(Word)(uintptr_t)area_hits;
    cb_relink_v1[9]=sizeof(area_hits)/sizeof(*area_hits);
    cb_relink_v1[10]=sizeof(*area_hits);
    cb_relink_v1[11]=PHIAL_HIT_FRAMES;
#endif
    forge_hook_create((void *)(uintptr_t)(base + 0x4a3164), (void *)phial_move_time, (void **)&original_phial_time);
    forge_hook_create((void *)(uintptr_t)(base + 0x488fc0), (void *)phial_activate, (void **)&original_phial_activate);
    if (original_phial_row && original_phial_time && original_phial_activate &&
        morph_weapon_entry(0x11df600, 0xe92d4070, 0xe3a01dcd))
        forge_hook_create((void *)(uintptr_t)(base + 0x11df600), (void *)native_guard_phial,
            (void **)&original_native_guard_phial);
}
