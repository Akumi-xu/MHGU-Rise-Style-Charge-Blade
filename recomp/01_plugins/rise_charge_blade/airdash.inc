/* Sunbreak Air Dash shares the native action carrier with Axe Hopper. */
enum AirDashPhase {
    AIRDASH_START, AIRDASH_COMBO_START, AIRDASH_JUMP, AIRDASH_SWING, AIRDASH_MISS,
    AIRDASH_MISS_LOOP, AIRDASH_BURST, AIRDASH_FALL, AIRDASH_FALL_LOOP,
    AIRDASH_LAND, AIRDASH_LAND_SMALL, AIRDASH_LAND_BIG, AIRDASH_LAND_RUN, AIRDASH_LAND_STOP,
};
enum AirDashFollow { AIRDASH_RELEASE, AIRDASH_MORPH, AIRDASH_UP };
static void reset_air_inputs(void);
static void read_air_commands(Word actor, float frame, unsigned node, enum AirLanding landing);
static bool air_ground_follow(Word actor, float frame, unsigned node, enum AirLanding landing,
    unsigned length);
struct AirDashMotion { uint8_t slot, length; };
static const struct AirDashMotion airdash_motions[] = {
    [AIRDASH_START]       = {70, 54}, [AIRDASH_COMBO_START] = {69, 54},
    [AIRDASH_JUMP]        = {68, 16}, [AIRDASH_SWING]       = {67, 19},
    [AIRDASH_MISS]        = {66, 79}, [AIRDASH_MISS_LOOP]   = {60, 52},
    [AIRDASH_BURST]       = {65, 14}, [AIRDASH_FALL]        = {64, 83},
    [AIRDASH_FALL_LOOP]   = {63, 37}, [AIRDASH_LAND]        = {62, 64},
    [AIRDASH_LAND_SMALL]  = {239, 59},
    [AIRDASH_LAND_BIG]    = {59, 40}, [AIRDASH_LAND_RUN] = {58, 40},
    [AIRDASH_LAND_STOP]   = {238, 46},
};

static Word airdash_actor, airdash_combo_actor;
static enum AirDashPhase airdash_phase;
static unsigned airdash_land_node, airdash_commands;
static struct CommandChord airdash_chord;
static bool airdash_provisional_burst, airdash_reverse;
static struct BladeEntryTurn airdash_burst_turn, airdash_empty_turn;
static unsigned airdash_burst_node;
static float airdash_a_due;
static bool airdash_aim_held;
static uint16_t airdash_aim_stick;

/* The 60 degree adjustment belongs to one command. Do not spend the
 * same held stick twice. A new direction or release restores free flight. */
static void cb_dash_commit_stick(Word actor)
{
    airdash_aim_held = FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50;
    airdash_aim_stick = FIELD(uint16_t,actor,0x140c);
}

static bool cb_dash_same_stick(Word actor)
{
    int d = (int16_t)(FIELD(uint16_t,actor,0x140c)-airdash_aim_stick);
    if (FIELD(uint16_t,actor,STICK_MAGNITUDE) < 50 || d < -939 || d > 939)
        airdash_aim_held = false;
    return airdash_aim_held;
}
static uint16_t airdash_hit_id, airdash_entry_heading;
static bool airdash_entry_sword, airdash_hit_live, airdash_hit_started, airdash_lifted;
static uint8_t airdash_ground_mode, airdash_ground_jump;
static float airdash_ground_gravity, airdash_peak, airdash_takeoff_y, airdash_lift;
enum { GLIDE_HEIGHT = 575, GLIDE_STEPS = 44 };
static float glide_age, glide_entry_speed, glide_mean_speed, glide_landing_peak;
static float airdash_miss_protection, airdash_burst_protection;
static Word positioned_phial_owner;
static const float *positioned_phial_point;
static enum PhialProfile positioned_phial_profile;
static bool positioned_phial_spawned, positioned_phial_red;
static Call original_airdash_damage, original_airdash_hp, original_airdash_flinch, original_hit_resistance;
static Call original_monster_body_push;
static Word flinch_owner, hyper_armor_owner, reduced_damage_owner;
static bool discharge_damage;
static void install_scroll_redirection(void);

static void remember_airdash_entry(Word actor)
{
    /* Sword transitions bind MOT 356 directly. Axe transitions enter the
     * Air Dash parent and use MOT 175, including after an axe attack. */
    airdash_combo_actor = actor;
    if (!actor) return;
    airdash_entry_sword = FIELD(Word, actor, CB_FORM) != 0;
    airdash_entry_heading = input_heading(actor);
}

static bool contains_airdash_motions(Word actor)
{
    static const unsigned slots[] = {70, 69, 68, 67, 66, 60, 65, 64, 63, 62, 239, 59, 58, 238};
    return contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots));
}

static bool airdash_bound(Word actor)
{
    return actor && actor == airdash_actor && is_action(actor, 16, LIMIT_BREAK_ACTION) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + airdash_motions[airdash_phase].slot;
}

static bool airdash_uses_landing_mount(Word actor)
{
    return airdash_bound(actor) && airdash_phase >= AIRDASH_LAND;
}

static bool airdash_in_flight(Word actor)
{
    return airdash_bound(actor) && airdash_lifted;
}

static float saed_body_push_weight(Word actor);

static Word airdash_monster_body_push(Word manager, Word actor, Word monster, Word d)
{
    float weight;
    float leap_limit = 0.f;
    if (airdash_bound(actor) && airdash_phase != AIRDASH_LAND_STOP) {
        weight = 0.f;
        if (airdash_phase >= AIRDASH_LAND) {
            float frame = FIELD(float, actor, MAIN_FRAME);
            float duration = airdash_phase == AIRDASH_LAND_SMALL ? 8.f : 14.f;
            if (frame > 0.f) weight = frame / duration;
        }
    } else if (hopper_weapon_bound(actor)) {
        float frame = FIELD(float,actor,MAIN_FRAME);
        weight = 1.f;
        if (hopper_phase == HOPPER_START && frame >= HOPPER_SLAM_START-12.f)
            weight = frame < HOPPER_SLAM_START ? (HOPPER_SLAM_START-frame)/12.f : 0.f;
        else if (hopper_phase == HOPPER_AIR) weight = 0.f;
        else if (hopper_phase == HOPPER_LAND) weight = frame/14.f;
    } else {
        weight = saed_body_push_weight(actor);
        /* Full weight can still include a deep overlap. Keep the cap
           through the exit step so the end of the fade cannot eject us. */
        if (weight>0.f && full_separation_active(actor))
            leap_limit=1.5f+8.f*weight*weight*weight;
        if (load_phase==BOOST_LEAP && load_bound(actor)) {
            float f=FIELD(float,actor,MAIN_FRAME);
            /* EX60 lifts the pelvis, while GU keeps the player on the floor.
               A deep overlap can still shove the hunter at the start of a
               linear fade. Limit the horizontal contribution during recovery. */
            if (f>=30.f && f<130.f) {
                weight=f<40.f ? (40.f-f)/10.f : f<96.f ? 0.f : (f-96.f)/34.f;
                leap_limit=2.f+16.f*weight*weight*weight;
            }
        }
    }
    if (weight >= 1.f && !leap_limit) return original_monster_body_push(manager, actor, monster, d);

    /* Keep other contacts and terrain resolution; filter only this monster's horizontal push. */
    enum { BODY_PUSH_X = 0x1040, BODY_PUSH_Z = 0x1048 };
    float x = FIELD(float, actor, BODY_PUSH_X);
    float z = FIELD(float, actor, BODY_PUSH_Z);
    Word result = original_monster_body_push(manager, actor, monster, d);
    if (leap_limit>0.f) {
        float dx=FIELD(float,actor,BODY_PUSH_X)-x;
        float dz=FIELD(float,actor,BODY_PUSH_Z)-z;
        float span=(dx<0.f ? -dx : dx)+(dz<0.f ? -dz : dz);
        if (span*weight>leap_limit) weight=leap_limit/span;
    }
    FIELD(float, actor, BODY_PUSH_X) = x + weight * (FIELD(float, actor, BODY_PUSH_X) - x);
    FIELD(float, actor, BODY_PUSH_Z) = z + weight * (FIELD(float, actor, BODY_PUSH_Z) - z);
    return result;
}

static float airdash_protection(float frame)
{
    switch (airdash_phase) {
    case AIRDASH_START:
    case AIRDASH_COMBO_START: return 54.f - frame;
    case AIRDASH_JUMP:       return 50.f - frame;
    case AIRDASH_SWING:      return 50.f - 16.f - frame;
    case AIRDASH_MISS:       return airdash_miss_protection - frame;
    case AIRDASH_BURST:      return airdash_burst_protection - frame;
    case AIRDASH_FALL:       return airdash_burst_protection - 14.f - frame;
    default:                return 0.f;
    }
}

static bool hunter_evade_type(unsigned type)
{
    return !(type >= 25 && type <= 29) && type != 58 && type != 67 && type != 68 && type != 70;
}

static bool hunter_contact_can_evade(Word actor, unsigned type)
{
    return FIELD(uint8_t, actor, 0x31e0) && FIELD(int16_t, actor, 0x321c) >= 0 && hunter_evade_type(type);
}

static enum CbDischargePhase discharge_phase(Word actor);

static Word airdash_damage(Word actor, Word b, Word c, Word d)
{
    unsigned type = FIELD(uint8_t, actor, 0x3216);
    bool eligible = hunter_contact_can_evade(actor, type);
    if (eligible && scroll_evade_invulnerable(actor) && combat_active(actor)) {
        FIELD(uint8_t, actor, 0x31e0) = 0;
        return original_airdash_damage(actor, b, c, d);
    }
    if (!eligible || !combat_active(actor)) return original_airdash_damage(actor, b, c, d);
    float frame = FIELD(float, actor, MAIN_FRAME);
    bool strike = discharge_phase(actor) == CB_DG_ARMOR;
    bool cpp = counter_protected(actor);
    bool reduced = strike || cpp || (airdash_bound(actor) && airdash_protection(frame) > 0.f);
    bool advance = advance_armored(actor);
    bool expanded = expansion_armor(actor, frame);
    /* Axe, shield thrust and ED II share the windup. Stop at recovery or a shield cancel. */
    bool release = release_stage <= RELEASE_SAED && release_active(actor);
    bool slam = release && release_stage == RELEASE_SAED && cb_slam_armor(frame, false);
    bool armored = advance || expanded || slam;
    /* FSM 4054, 4068/4069 and 4074 grant light super armor. Check the
     * active move as draw transitions can reuse a native motion slot. */
    /* EX60 SuperArmor ends before F146. No invulnerability, damage
       reduction or launch resistance, and no effect on a normal reload. */
    bool leap_light = load_phase==BOOST_LEAP && load_bound(actor) && frame>=20.f && frame<146.f;
    bool light = leap_light || release || expansion_light_armor(actor,frame) || roll_draw_armored(actor) || (sword_active(actor) &&
        ((sword_move == SWORD_RUSH && frame < 180.f) ||
         (sword_move == SWORD_DOUBLE && frame >= 45.f && frame < 125.f)));
    if (!reduced && !armored && !light) return original_airdash_damage(actor, b, c, d);
    int hp = FIELD(int16_t, actor, 0x13d6);
    Word old_flinch = flinch_owner, old_hyper = hyper_armor_owner, old_reduced = reduced_damage_owner;
    bool old_discharge = discharge_damage;
    discharge_damage = strike || cpp;
    flinch_owner = actor;
    hyper_armor_owner = reduced || armored ? actor : 0;
    reduced_damage_owner = reduced ? actor : 0;
    Word result = original_airdash_damage(actor, b, c, d);
    discharge_damage = old_discharge;
    flinch_owner = old_flinch;
    hyper_armor_owner = old_hyper;
    reduced_damage_owner = old_reduced;
    if (reduced)
        forge_log(1, "[rise-cb] %s protected contact %u at %.1f: HP %d to %d",
            cpp ? "CPP" : strike ? "Discharge" : "Air Dash", type, (double)frame, hp, FIELD(int16_t, actor, 0x13d6));
    else
        forge_log(1, "[rise-cb] %s armored contact %u at %.1f: HP %d to %d",
            slam ? "SAED" : release ? "Release light" : expanded ? "Expansion" : advance ? "Morphing Advance" : "Weapon",
            type, (double)frame, hp, FIELD(int16_t, actor, 0x13d6));
    return result;
}

static Word airdash_hp(Word actor, Word delta, Word c, Word d)
{
    int32_t change = (int32_t)delta;
#ifdef RISE_LS_ITEMS
    remember_medicine_delta(actor, change);
#endif
    /* GU sends ordinary contact damage with mode 1 or 2. Consume just
       that debit, before HP and survival checks, not unrelated HP costs. */
    if (actor && actor == reduced_damage_owner && change < 0 &&
        (!discharge_damage || d == 1 || d == 2)) {
        if (discharge_damage) reduced_damage_owner = 0;
        if (change < -1) delta = (Word)(change / 2);
    }
    return original_airdash_hp(actor, delta, c, d);
}

static Word airdash_flinch(Word actor, Word b, Word c, Word d)
{
    if (actor && actor == flinch_owner) return 1;
    return original_airdash_flinch(actor, b, c, d);
}

static Word silkbind_hit_resistance(Word actor, Word type, Word c, Word d)
{
    /* GU checks 2f147c after HP and status buildup, before selecting a
     * reaction. Launches bypass its separate 2f4ee0 light-flinch check. */
    if (actor && actor == hyper_armor_owner) {
        switch (type) {
        case 2: case 3: case 7: case 10: case 13: case 30: case 31: case 49:
        case 18: case 19:
            return 1;
        }
    }
    return original_hit_resistance(actor, type, c, d);
}

/* Only one of these readers is installed. Both see the same GU shell after
 * initialization, so a positioned burst never needs a second allocation. */
static void bind_created_phial(Word shell, Word kind, Word source)
{
    if (!shell || (kind != 66 && kind != 67)) return;
    Word owner = positioned_phial_owner;
    bool area_phial = kind == 67;
    bool attached_phial = kind == 66;
    bool burst = owner && area_phial && source == owner;
    Word attached_owner = attached_phial ? source : 0;
#if defined(RISE_CB_TRACE_FEEDBACK) && !defined(RISE_LS_ITEMS)
    if (axe_phial_spawning_actor && source == axe_phial_spawning_actor) {
        const float *at = (const float *)(uintptr_t)(shell + 0x40);
        forge_log(1, "[rise-cb] Axe discharge native phial %u at %.1f %.1f %.1f",
            kind, (double)at[0], (double)at[1], (double)at[2]);
    }
#endif
    bind_over_shell(shell,source);
    if (attached_phial) bind_aed_hit(shell, attached_owner);
    bind_phial_feedback(shell, attached_owner, burst ? positioned_phial_profile : PHIAL_NATIVE);
    struct PhialHit *area = area_phial ?
        bind_area_phial(shell, burst ? positioned_phial_profile : PHIAL_NATIVE, burst && positioned_phial_red) : 0;
    if (burst) {
        static const char *const labels[] = {
            "Native", "High Pressure", "SAED impact", "SAED element", "Counter SAED impact", "Counter SAED element",
            "Guard impact", "Guard element", "Firing Pin impact", "Firing Pin element",
            "Air Dash impact", "Air Dash element",
            "SAED slam", "Counter SAED slam",
        };
        positioned_phial_spawned = true;
        const float *position = positioned_phial_point;
        /* Native initialization already placed the discharge near the axe.
         * Shift both current and previous positions to the source shell offset. */
        for (unsigned i = 0; i < 3; ++i) {
            FIELD(float, shell, 0x40 + i * 4) = position[i];
            FIELD(float, shell, 0x1000 + i * 4) = position[i];
        }
        if (area && positioned_phial_profile >= PHIAL_SAED_IMPACT && positioned_phial_profile <= PHIAL_SAED_COUNTER_SLAM) {
#ifdef CB_RUNTIME_ONLY
            if (positioned_phial_profile == PHIAL_PIN_IMPACT || positioned_phial_profile == PHIAL_PIN_ELEMENT)
                pin_scene_owner[area-area_hits] = start_pin_burst(owner,position,positioned_phial_profile == PHIAL_PIN_ELEMENT);
            if (pin_scene_owner[area-area_hits]) area->has_phial_visual = true;
            else
#endif
                area->has_phial_visual = show_phial_visual(owner, position, positioned_phial_profile);
        }
        if (positioned_phial_profile == PHIAL_HIGH_PRESSURE) {
            bool visual = show_phial_visual(owner, position, positioned_phial_profile);
#ifndef RISE_LS_ITEMS
            struct PhialFeedback *feedback = find_phial_feedback(shell);
            if (feedback) {
                feedback->high_pressure_visual = visual;
                feedback->has_source_sound = play_source_attached_phial(owner, shell, true);
            }
#else
            (void)visual;
#endif
        }
        if (area && (positioned_phial_profile == PHIAL_SAED_IMPACT ||
                 positioned_phial_profile == PHIAL_SAED_ELEMENT ||
                 positioned_phial_profile == PHIAL_SAED_COUNTER_IMPACT ||
                 positioned_phial_profile == PHIAL_SAED_COUNTER_ELEMENT ||
                 positioned_phial_profile == PHIAL_SAED_SLAM ||
                 positioned_phial_profile == PHIAL_SAED_COUNTER_SLAM))
            area->has_source_sound = play_source_impact_phial(owner, shell, position);
        if (area && (positioned_phial_profile == PHIAL_AIRDASH_IMPACT ||
                     positioned_phial_profile == PHIAL_AIRDASH_ELEMENT))
            area->has_source_sound = play_source_impact_phial(owner, shell, position);
#ifndef RISE_LS_ITEMS
        if (area && (positioned_phial_profile == PHIAL_PIN_IMPACT ||
                     positioned_phial_profile == PHIAL_PIN_ELEMENT ||
                     positioned_phial_profile == PHIAL_GUARD_IMPACT ||
                     positioned_phial_profile == PHIAL_GUARD_ELEMENT))
            area->has_source_sound = play_source_attached_phial(owner, shell, true);
#endif
        forge_log(1, "[rise-cb] %s phial %08x at %.1f %.1f %.1f",
            labels[positioned_phial_profile], shell,
            (double)position[0], (double)position[1], (double)position[2]);
    }
}

static Word airdash_shell(Word manager, Word setup, Word c, Word d)
{
    Word kind = setup ? FIELD(Word, setup, 4) : 0;
    Word source = (kind == 66 || kind == 67) ? FIELD(Word, setup, 0xc) : 0;
    Word shell = original_airdash_shell(manager, setup, c, d);
    bind_created_phial(shell, kind, source);
    return shell;
}

static Word register_phial_shell(Word manager, Word shell, Word c, Word d)
{
    Word result = original_shell_register(manager, shell, c, d);
    if (!shell) return result;
    Word type = FIELD(Word, shell, 0);
    if (type != base + AREA_PHIAL_VTABLE && type != base + ATTACHED_PHIAL_VTABLE) return result;
    Word setup = FIELD(Word, shell, PHIAL_SETUP);
    Word kind = type == base + AREA_PHIAL_VTABLE ? 67 : 66;
    if (setup && FIELD(Word, setup, 4) == kind)
        bind_created_phial(shell, kind, FIELD(Word, setup, 0xc));
    return result;
}

static bool spawn_phial_at(Word actor, const float position[3], enum PhialProfile profile)
{
    positioned_phial_owner = actor;
    positioned_phial_point = position;
    positioned_phial_profile = profile;
    positioned_phial_spawned = false;
    /* Native construction clears the shield timer temporarily. */
    positioned_phial_red = (profile == PHIAL_AIRDASH_IMPACT || profile == PHIAL_AIRDASH_ELEMENT) &&
        FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f;
    spawn_area_phial(actor, 1);
    positioned_phial_owner = 0;
    return positioned_phial_spawned;
}

static void spawn_guard_phial(Word actor, uint16_t facing, unsigned rapid)
{
    /* PlayerUserDataChargeAxe._GuardCounterOffsetPos is (0, 1, 1) meters. */
    const float point[] = {
        FIELD(float, actor, 0x40) + 100.f * hopper_sine(facing),
        FIELD(float, actor, 0x44) + 100.f,
        FIELD(float, actor, 0x48) + 100.f * hopper_sine(facing + 16384u),
    };
    Word equip = FIELD(Word, actor, EQUIP_RECORD);
    cb_guard_burst_morph = rapid;
    spawn_phial_at(actor, point, FIELD(int16_t, equip, 0x356) ? PHIAL_GUARD_ELEMENT : PHIAL_GUARD_IMPACT);
    cb_guard_burst_morph = 0;
}

static void spawn_positioned_phial(Word actor, float height, float forward, enum PhialProfile profile)
{
    uint16_t direction = FIELD(uint16_t, actor, HEADING);
    const float position[] = {
        FIELD(float, actor, 0x40) + forward * hopper_sine(direction),
        FIELD(float, actor, 0x44) + height,
        FIELD(float, actor, 0x48) + forward * hopper_sine(direction + 16384u),
    };
    spawn_phial_at(actor, position, profile);
}

static void install_airdash(void)
{
    const struct { Word entry, first, second; Call detour; Call *original; } hooks[] = {
        {0x48c4f0, 0xe92d41f0, 0xe24dd008, airdash_shell, &original_airdash_shell},
        {0x2ee508, 0xe92d4ff0, 0xe28db01c, airdash_damage, &original_airdash_damage},
        {0x2f0c9c, 0xe92d47f0, 0xe1a07002, airdash_hp, &original_airdash_hp},
        {0x2f4ee0, 0xe92d4070, 0xe1a04000, airdash_flinch, &original_airdash_flinch},
        {0x2f147c, 0xe92d4070, 0xe1a06001, silkbind_hit_resistance, &original_hit_resistance},
        {0x17cf40, 0xe92d4ff0, 0xe28db01c, airdash_monster_body_push, &original_monster_body_push},
    };
    for (unsigned i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i) {
        if (morph_weapon_entry(hooks[i].entry, hooks[i].first, hooks[i].second))
            forge_hook_create((void *)(uintptr_t)(base + hooks[i].entry), (void *)hooks[i].detour,
                (void **)hooks[i].original);
    }
    /* MHGU-DE replaces the shell factory prologue. Leave that entry alone.
     * GU registers a shell at +0x48c68c only after its initializer succeeds.
     * Verify that call and the registration routine before using this route. */
    const Word reg = 0x48c6c8;
    if (!original_airdash_shell && FIELD(Word, base, 0x48c68c) == 0xeb00000d &&
        morph_weapon_entry(reg, 0xe92d4070, 0xe1a04000) &&
        FIELD(Word, base, reg + 8) == 0xe3060d90 && FIELD(Word, base, reg + 12) == 0xe3a06000)
        forge_hook_create((void *)(uintptr_t)(base + reg), (void *)register_phial_shell,
            (void **)&original_shell_register);
    forge_log(observes_phial_shells() ? 1 : 3, "[rise-cb] phial shells: %s",
        original_airdash_shell ? "factory" : original_shell_register ? "registration" : "native fallback");
    install_scroll_redirection();
}

static void close_airdash_primary_hit(Word actor)
{
    if (airdash_hit_live && FIELD(uint16_t, actor, HIT_ID) == airdash_hit_id)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    airdash_hit_live = false;
}

static void close_airdash_hit(Word actor)
{
    close_saw_attack(actor);
    close_airdash_primary_hit(actor);
}

static bool stage_airdash(Word actor, enum AirDashPhase phase)
{
    close_airdash_hit(actor);
    unsigned blend = 0;
    if (phase == AIRDASH_START || phase == AIRDASH_COMBO_START) {
        unsigned previous = current_blade_slot(actor);
        if (previous == 293 || previous == 294) blend = 10;
    } else if (phase == AIRDASH_SWING || phase == AIRDASH_MISS || phase == AIRDASH_BURST) {
        /* Finish the pose blend by the next attack's first possible hit. */
        blend = 3;
    } else if (phase >= AIRDASH_LAND && phase <= AIRDASH_LAND_RUN) {
        /* Match Axe Hopper's floor contact blend without shifting this phase's input clock. */
        blend = 6;
    } else if (phase == AIRDASH_LAND_STOP) {
        blend = 5;
    }
    /* 175/356 show F1..53, then 176 F0..15 and 177 F0..18. Only
     * an automatic change carries a partial tick into the next motion. */
    bool start = phase == AIRDASH_START || phase == AIRDASH_COMBO_START;
    bool glide = phase == AIRDASH_MISS;
    float first = start || phase == AIRDASH_BURST || phase == AIRDASH_LAND ||
        (glide && airdash_a_due > 0.f) ? 1.f : 0.f;
    if (phase == AIRDASH_JUMP || phase == AIRDASH_SWING || phase == AIRDASH_FALL ||
        (glide && !airdash_a_due))
        first += cb_splice_carry(actor,FIELD(float,actor,MAIN_FRAME),airdash_motions[airdash_phase].length);
    if (!play_blade_motion_blended(actor, airdash_motions[phase].slot, first, 1.f, blend)) return false;
    airdash_phase = phase;
    airdash_hit_started = false;
    return true;
}

static void airdash_hit(Word actor, float frame, bool swing)
{
    static const struct WeaponHit hits[] = {{0, 15, 45, 12}, {3, 14, 60, 12}};
    const struct WeaponHit *hit = &hits[swing];
    if (airdash_hit_started)
        update_saw_hit(actor, airdash_hit_id, airdash_hit_live, hit->row, BUTTON_X, true);
    if (frame >= hit->end) close_airdash_primary_hit(actor);
    else if (!airdash_hit_started && frame >= hit->start) {
        airdash_hit_id = start_weapon_hit(actor, hit, 3, frame);
        /* Old and stock archives have no group 16. Never change the
           shared HDP row, the first swing or the separate saw work. */
        Word sizes = FIELD(Word,actor,0x30a4);
        unsigned bytes = sizes ? FIELD(Word,sizes,0x54) : 0;
        if (swing && FIELD(Word,actor,0x30a8)==1 &&
            (bytes==0x5a8 || bytes==0x648 || bytes==CB_AXE_BOOST_HTS_SIZE))
            FIELD(Word,actor,0x30a8)=16;
        airdash_hit_started = airdash_hit_live = true;
    }
}

static bool airdash_land(Word actor, bool burst)
{
    bool hard = airdash_peak - FIELD(float, actor, FLOOR_Y) > 500.f;
    bool move = FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50;
    airdash_lifted = false;
    FIELD(uint8_t, actor, PHYSICS_MODE) = airdash_ground_mode;
    FIELD(uint8_t, actor, JUMP_FLAG) = airdash_ground_jump;
    for (unsigned i = 0; i < 3; ++i) FIELD(float, actor, VELOCITY + i * 4) = 0.f;
    FIELD(float, actor, GRAVITY) = airdash_ground_gravity;
    airdash_commands = 0;
    airdash_chord = (struct CommandChord){0};
    reset_air_inputs();
    const struct CbFsmEdge *land = cb_terrain_land(false,false,hard,move);
    airdash_land_node = burst ? 4645 : land->to;
    /* MOT182 already contains the -180 -> 0 degree pelvis keys on F2..7.
     * Set the final axis once so its first pose still faces along recoil. */
    if (burst) face_heading(actor,FIELD(uint16_t,actor,HEADING) + 32768u);
    if (!stage_airdash(actor, burst ? AIRDASH_LAND : !hard ? AIRDASH_LAND_SMALL :
        move ? AIRDASH_LAND_RUN : AIRDASH_LAND_BIG)) return false;
    /* 4097 accepts the first contact tick. An airborne press which was
     * already consumed cannot be replayed by the ground sampler. */
    read_air_commands(actor,0.f,airdash_land_node,DASH_AXE_LAND);
    return true;
}

static bool airdash_ground_follow(Word actor, const struct AirDashMotion *motion, float frame)
{
    const struct CbFsmEdge *exit = cb_end(airdash_land_node);
    unsigned end = exit && exit->cut ? exit->cut : motion->length;
    if (air_ground_follow(actor,frame,airdash_land_node,DASH_AXE_LAND,end)) return true;
    if (airdash_land_node == 4098 && cb_due(cb_walk(4085),frame) && cb_can_walk(actor)) {
        airdash_actor = 0;
        cb_request_walk(actor,cb_walk(4085));
        return true;
    }
    if (frame < end) return true;
    if (airdash_phase == AIRDASH_LAND_SMALL || airdash_phase == AIRDASH_LAND_BIG ||
        airdash_phase == AIRDASH_LAND_RUN) {
        if (cb_can_walk(actor)) {
            airdash_actor = 0;
            cb_request_walk(actor,exit && exit->to == 4084 ? exit : cb_walk(3987));
            return true;
        }
        airdash_land_node = airdash_phase == AIRDASH_LAND_SMALL ? 4098 : 4099;
        return stage_airdash(actor,AIRDASH_LAND_STOP);
    }
    airdash_actor = 0;
    if (cb_finish_ready(actor,exit)) return true;
    airdash_actor = actor;
    return false;
}

static bool airdash_aerial_attack(Word actor, unsigned action)
{
    if (!start_air_follow(actor, action, true)) return false;
    airdash_actor = 0;
    return true;
}

static bool begin_airdash_burst(Word actor, float protection, unsigned node)
{
    if (!stage_airdash(actor, AIRDASH_BURST)) return false;
    airdash_burst_protection = protection;
    airdash_burst_node = node;
    airdash_reverse = node != 4642;
    airdash_burst_turn = (struct BladeEntryTurn){FIELD(uint16_t,actor,HEADING),0};
    if (airdash_a_due > 0.f) {
        airdash_burst_turn = cb_route_turn(actor,cb_command(node,1));
        cb_dash_commit_stick(actor);
        airdash_burst_node = 0;
    }
    airdash_provisional_burst = airdash_chord.first == BUTTON_A;
    airdash_commands = 0;
    /* MOT 179 stops forward drift and adds a slight lift before recoil. */
    hopper_impulse(actor, 2.f, 0.f, .3f);
    return true;
}

/* MOT177 -> 179 shoots behind. The glide -> 179 route reverses the
 * recoil axis and shoots ahead. Keep Radiant's immediate A animation.
 * The first 90 ms still belong to X+A, so the half-turn must not move
 * an A-then-X discharge. Commit the lever only once, before payment. */
static void cb_aim_burst(Word actor,float frame)
{
    float pose = cb_next_pose(actor,frame);
    if (airdash_burst_node) {
        if (pose - 1.f + command_input_step(actor) <= 5.4f) return;
        const struct CbFsmEdge *e = cb_command(airdash_burst_node,1);
        if (!weapon_commands_suppressed(actor)) {
            airdash_burst_turn = cb_route_turn(actor,e);
            cb_dash_commit_stick(actor);
        }
        airdash_burst_node = 0;
        if (airdash_reverse) airdash_burst_turn.delta = (int16_t)(airdash_burst_turn.delta + 32768u);
    }
    if (airdash_reverse) {
        /* Keep the pose continuous after the chord closes, then launch
         * along the corrected heading at F14, including at 30 Hz. */
        float t = (pose - 5.f) / 8.f;
        if (t < 0.f) t = 0.f;
        step_blade_entry_turn(actor,&airdash_burst_turn,t*BLADE_ENTRY_TURN_FRAMES);
    } else cb_step_route_turn(actor,&airdash_burst_turn,pose - (airdash_a_due > 0.f ? 1.f : 5.f));
}

/* Match Axe Hopper's 90 ms chord. A starts its usual animation immediately,
   but doesn't spend a phial until BURST ends. A second X within that
   window can still complete X+A. A later, fresh pair follows the recoil. */
static bool airdash_release_input(Word actor, float frame, unsigned pressed)
{
    const unsigned combo = BUTTON_X | BUTTON_A, release = 1u << AIRDASH_RELEASE;
    if (weapon_commands_suppressed(actor) || FIELD(Word, actor, SHIELD_CHARGE) != RED_SHIELD) {
        airdash_chord = (struct CommandChord){0};
        airdash_provisional_burst = false;
        airdash_commands &= ~release;
        return false;
    }
    if (hopper_grounded(actor)) return false;
    unsigned fresh = pressed & combo;
    bool finish_pair = false;
    if (!(airdash_commands & release)) {
        /* The initiating X is masked until release, but still drives the
           saw. After ZL is up, only a fresh A may complete that hold.
           Do not replay X, change plain A, or consume the recoil follow-up. */
        Word pad = (fresh & BUTTON_A) && airdash_phase <= AIRDASH_MISS_LOOP &&
            saw_buff_active(actor) ? gameplay_pad() : 0;
        bool grinding = pad && (FIELD(Word,pad,PAD_HELD) & (PAD_X|PAD_ZL)) == PAD_X;
        unsigned pair = cb_pair_edges(actor,&airdash_chord,fresh);
        finish_pair = airdash_provisional_burst && pair == BUTTON_A;
        if (airdash_chord.first != BUTTON_A || !waiting_for_chord(actor,&airdash_chord))
            airdash_provisional_burst = false;
        if (!grinding && !pair) return false;
        airdash_commands = release;
        airdash_chord = (struct CommandChord){0};
    }
    /* Keep both axe hits, then leave as soon as the second one closes. */
    if (airdash_phase == AIRDASH_JUMP || (airdash_phase == AIRDASH_SWING && frame < 14.f) ||
        (airdash_phase == AIRDASH_BURST && !finish_pair)) return false;
    airdash_commands = 0;
    /* Release runs before airdash_hit. Credit a landed final tooth without
       creating another attack on the handoff frame. */
    if (airdash_phase == AIRDASH_SWING) settle_saw_contact(actor);
    close_airdash_hit(actor);
    /* A second, paid recoil may branch to Radiant's SAED. Resume
     * facing the target, not the travel axis of the backwards impulse. */
    bool recoil = airdash_phase == AIRDASH_FALL || airdash_phase == AIRDASH_FALL_LOOP;
    uint16_t facing = FIELD(uint16_t,actor,HEADING);
    if (recoil && airdash_reverse) face_heading(actor,facing + 32768u);
    if (!airdash_aerial_attack(actor, AIR_SUPER_DISCHARGE)) {
        if (recoil && airdash_reverse) face_heading(actor,facing);
        return false;
    }
    /* Keep the overhead strike from carrying the full ascent past the target. */
    if (airdash_phase == AIRDASH_MISS && glide_age > 0.f) {
        /* A late SAED should not inherit the extra upward thrust. */
        float old_up = glide_entry_speed - .35f*glide_age;
        if (old_up < 0.f) old_up = 0.f;
        if (FIELD(float,actor,VELOCITY+4) > old_up) FIELD(float,actor,VELOCITY+4) = old_up;
    }
    if (airdash_phase == AIRDASH_SWING || airdash_phase == AIRDASH_BURST) {
        if (FIELD(float,actor,VELOCITY+4) > 4.5f) FIELD(float,actor,VELOCITY+4) = 4.5f;
        FIELD(float, actor, GRAVITY) = -.3f;
    }
    if (airdash_phase == AIRDASH_FALL || airdash_phase == AIRDASH_FALL_LOOP) {
        FIELD(float, actor, VELOCITY) *= .22f;
        FIELD(float, actor, VELOCITY + 8) *= .22f;
    }
    return true;
}

/* The saw changes the animation clock, not the duration of GU physics.
   Keep one rising velocity through both swings. Let long contacts ease
   toward a ceiling measured from takeoff, independent of slopes below.
   Retain normal downward acceleration if the action is interrupted. */
static float airdash_lift_speed(Word actor)
{
    float rise = FIELD(float,actor,POSITION_Y) - airdash_takeoff_y;
    if (rise <= 350.f) return airdash_lift;
    if (rise >= 440.f) return 0.f;
    return airdash_lift * ((440.f-rise) / 90.f);
}

/* MOT178 only. Integrate a quadratic velocity curve from the actual
   exit speed to zero, covering the remaining distance to 5.75 m.
   GU keeps gravity and collision ownership, including on interruption. */
static void glide_lift(Word actor)
{
    const float duration = GLIDE_STEPS;
    float dt = FIELD(float,actor,0x1c);
    if (dt <= 0.f || dt > 4.f || glide_age >= duration) return;
    float a = glide_age/duration;
    glide_age += dt;
    float b = glide_age < duration ? glide_age/duration : 1.f;
    float mean = .5f*(a+b);
    float bend = mean - (a*a+a*b+b*b)/3.f;
    float up = glide_entry_speed*(1.f-mean) + (6.f*glide_mean_speed-3.f*glide_entry_speed)*bend;
    FIELD(float,actor,VELOCITY+4) = up + .35f*dt;
}

static bool update_airdash(Word actor)
{
    if (!airdash_bound(actor)) {
        if (!contains_airdash_motions(actor) || FIELD(uint8_t, actor, PHYSICS_MODE) != 0) return false;
        bool queued = actor == airdash_combo_actor;
        enum AirDashPhase start = queued && airdash_entry_sword ? AIRDASH_COMBO_START : AIRDASH_START;
        uint16_t heading = queued ? airdash_entry_heading : input_heading(actor);
        airdash_combo_actor = 0;
        airdash_ground_mode = FIELD(uint8_t, actor, PHYSICS_MODE);
        airdash_ground_jump = FIELD(uint8_t, actor, JUMP_FLAG);
        airdash_ground_gravity = FIELD(float, actor, GRAVITY);
        airdash_lifted = airdash_hit_live = airdash_provisional_burst = airdash_reverse = false;
        airdash_empty_turn.delta = 0;
        airdash_a_due = 0.f;
        airdash_aim_held = false;
        airdash_chord = (struct CommandChord){0};
        airdash_commands = 0;
        airdash_land_node = 0;
        airdash_peak = FIELD(float, actor, POSITION_Y);
        if (!stage_airdash(actor, start)) return false;
        face_heading(actor, heading);
        airdash_actor = actor;
        set_blade_form(actor, 0);
        forge_log(1, "[rise-cb] Air Dash started");
        return true;
    }

    float frame = FIELD(float, actor, MAIN_FRAME);
    const struct AirDashMotion *motion = &airdash_motions[airdash_phase];
    unsigned pressed = airdash_lifted && !hopper_grounded(actor) && !weapon_commands_suppressed(actor) ?
        cb_ground_press(actor) : 0;
    float height = FIELD(float, actor, POSITION_Y);
    if (height > airdash_peak) airdash_peak = height;
    if (airdash_lifted) {
        if (airdash_phase == AIRDASH_JUMP || airdash_phase == AIRDASH_SWING) {
            float dt = FIELD(float,actor,0x1c);
            if (dt > 0.f && dt <= 4.f) {
                /* Slow only on real saw contact. Blend out across the clip
                   boundary instead of applying a second launch impulse. */
                float target = saw_attack_actor == actor ? 5.f : 7.5f;
                float delta = target - airdash_lift;
                float limit = (delta < 0.f ? .625f : .25f)*dt;
                airdash_lift += delta < -limit ? -limit : delta > limit ? limit : delta;
                FIELD(float,actor,VELOCITY+4) = airdash_lift_speed(actor) + .35f*dt;
            }
        }
        if (weapon_commands_suppressed(actor)) {
            airdash_commands = 0;
            airdash_a_due = 0.f;
            airdash_empty_turn.delta = 0;
        }
        bool glide = airdash_phase == AIRDASH_MISS || airdash_phase == AIRDASH_MISS_LOOP;
        bool selecting = glide && ((pressed & (weapon_button() | BUTTON_X)) ||
            (airdash_commands & ((1u << AIRDASH_MORPH) | (1u << AIRDASH_UP))));
        if (glide && airdash_empty_turn.delta) cb_air_aim(actor,&airdash_empty_turn,frame);
        else if (airdash_phase != AIRDASH_BURST && !(pressed & BUTTON_A) && !selecting &&
                 !(airdash_phase == AIRDASH_SWING && airdash_a_due) && !cb_dash_same_stick(actor))
            steer_silkbind_axis(actor,true,airdash_reverse ? 32768u : 0);
        if (airdash_release_input(actor, frame, pressed)) return true;
        if (airdash_commands & (1u << AIRDASH_RELEASE)) {
            pressed &= ~(BUTTON_X | BUTTON_A);
            airdash_a_due = 0.f;
        }
    }
    switch (airdash_phase) {
    case AIRDASH_START:
    case AIRDASH_COMBO_START:
        if (!blade_exit_due(actor,frame,motion->length)) return true;
        if (!stage_airdash(actor, AIRDASH_JUMP)) break;
        airdash_lifted = true;
        airdash_takeoff_y = height;
        airdash_lift = 7.5f;
        hopper_impulse(actor, airdash_lift + .35f, 3.f, -.35f);
        airdash_hit(actor, 0.f, false);
        return true;
    case AIRDASH_JUMP:
        airdash_hit(actor, frame, false);
        if (!blade_exit_due(actor,frame,motion->length)) return true;
        if (!stage_airdash(actor, AIRDASH_SWING)) break;
        return true;
    case AIRDASH_SWING: {
        airdash_hit(actor, frame, true);
        const struct CbFsmEdge *a = cb_command(4642,1);
        if ((pressed & BUTTON_A) && !airdash_a_due) {
            float sample = cb_single_sample(actor,frame,false);
            if (cb_due(a,sample)) airdash_a_due = cb_due(a,frame) ? -1.f : sample;
        }
        if (airdash_a_due && cb_next_pose(actor,frame) + .015625f >= airdash_a_due) {
            if (FIELD(uint8_t, actor, LOADED_PHIALS)) {
                if (begin_airdash_burst(actor,31.f,4642)) return true;
                break;
            }
            airdash_empty_turn = cb_route_turn(actor,a);
            cb_dash_commit_stick(actor);
            airdash_a_due = 1.f;
        } else if (!blade_exit_due(actor,frame,motion->length)) return true;
        airdash_miss_protection = airdash_protection(airdash_a_due ? frame : motion->length);
        if (!stage_airdash(actor, AIRDASH_MISS)) break;
        glide_age = 0.f;
        glide_entry_speed = airdash_lift_speed(actor);
        glide_mean_speed = (GLIDE_HEIGHT - (height-airdash_takeoff_y))/GLIDE_STEPS;
        /* Keep the existing short landing on flat ground. Only the
           unassisted apex counts toward the 500-unit drop threshold. */
        glide_landing_peak = height + glide_entry_speed*glide_entry_speed/.7f - .5f*glide_entry_speed;
        hopper_impulse(actor, glide_entry_speed, 5.f, -.35f);
        glide_lift(actor);
        airdash_a_due = 0.f;
        airdash_commands = 0;
        return true;
    }
    case AIRDASH_MISS:
    case AIRDASH_MISS_LOOP: {
        if (hopper_grounded(actor)) {
            if (airdash_peak > glide_landing_peak) airdash_peak = glide_landing_peak;
            if (airdash_land(actor, false)) return true;
            break;
        }
        bool stocked = FIELD(uint8_t,actor,LOADED_PHIALS) != 0;
        bool loop = airdash_phase == AIRDASH_MISS_LOOP;
        unsigned node = loop ? (stocked ? 4650 : 4653) : (stocked ? 4648 : 4654);
        if ((pressed & BUTTON_A) && stocked && cb_due(cb_command(node,1),frame)) {
            if (begin_airdash_burst(actor,airdash_protection(frame),node)) return true;
            break;
        }
        const struct CbFsmEdge *morph = cb_command(node,8), *axe = cb_command(node,2);
        if ((pressed & weapon_button()) && cb_open(morph,cb_single_sample(actor,frame,true)))
            airdash_commands |= 1u << AIRDASH_MORPH;
        else if ((pressed & BUTTON_X) && cb_open(axe,cb_single_sample(actor,frame,false)))
            airdash_commands |= 1u << AIRDASH_UP;
        float pose = cb_next_pose(actor,frame);
        if ((airdash_commands & (1u << AIRDASH_MORPH)) && cb_due(morph,pose) &&
            airdash_aerial_attack(actor,AIR_SWORD_SLASH)) return true;
        if ((airdash_commands & (1u << AIRDASH_UP)) && cb_due(axe,pose) &&
            !waiting_for_chord(actor,&airdash_chord) && airdash_aerial_attack(actor,AXE_SLASH)) return true;
        if (airdash_phase == AIRDASH_MISS) glide_lift(actor);
        if (frame < motion->length || stage_airdash(actor, AIRDASH_MISS_LOOP)) return true;
        break;
    }
    case AIRDASH_BURST:
        cb_aim_burst(actor,frame);
        if (!blade_exit_due(actor,frame,motion->length)) return true;
        if (!stage_airdash(actor, AIRDASH_FALL)) break;
        if (FIELD(uint8_t, actor, LOADED_PHIALS)) {
            Word prior=over_spawn_actor;
            over_spawn_actor=change_phials(actor,-1) ? actor : 0;
            Word equip = FIELD(Word, actor, EQUIP_RECORD);
            bool element = equip && FIELD(int16_t, equip, 0x356) != 0;
            spawn_positioned_phial(actor, 60.f, -200.f, element ? PHIAL_AIRDASH_ELEMENT : PHIAL_AIRDASH_IMPACT);
            over_spawn_actor=prior;
        }
        hopper_impulse(actor, 13.f, 22.f, -.95f);
        return true;
    case AIRDASH_FALL:
    case AIRDASH_FALL_LOOP:
        if (hopper_grounded(actor)) {
            if (airdash_land(actor, true)) return true;
            break;
        }
        if (frame < motion->length || stage_airdash(actor, AIRDASH_FALL_LOOP)) return true;
        break;
    default:
        if (airdash_ground_follow(actor,motion,frame)) return true;
        break;
    }
    close_airdash_hit(actor);
    airdash_actor = 0;
    request_action(actor, 1, 0);
    return true;
}
