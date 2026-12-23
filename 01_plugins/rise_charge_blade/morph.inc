/* Neutral Counter Morph Slash routes from ChargeAxe FSM commands 528 and 6458. */
enum {
    MORPH_AXE_START_SLOT = 227, MORPH_AXE_MAIN_SLOT = 226, MORPH_SWORD_MAIN_SLOT = 225,
    MORPH_AXE_READY_SLOT = 71, MORPH_SWORD_READY_SLOT = 72,
    MORPH_AXE_START_END = 70, MORPH_AXE_GUARD_END = 46, MORPH_SWORD_GUARD_END = 84,
    MORPH_ED2_COUNTER_GUARD_END = 40,
    MORPH_AXE_HIT_START = 106, MORPH_AXE_HIT_END = 126, MORPH_AXE_MV = 44,
    MORPH_SWORD_HIT_START = 91, MORPH_SWORD_HIT_END = 116, MORPH_SWORD_MV = 35,
    MORPH_AXE_END = 266, MORPH_SWORD_END = 166,
    MORPH_NORMAL_AXE_START = 18, MORPH_NORMAL_AXE = 117, MORPH_NORMAL_SWORD = 208,
    MORPH_NORMAL_AXE_READY = 17, MORPH_NORMAL_SWORD_READY = 11,
};

enum MorphFollow {
    MORPH_EVADE, MORPH_REVERSE, MORPH_LOAD, MORPH_COMBO, MORPH_X, MORPH_A, MORPH_GUARD,
    MORPH_SLIDE, MORPH_RUSH,
};

static Word morph_actor, interrupted_assembly;
static Call original_morph_equipment, original_morph_placement, original_damage_weapon_model;
static unsigned morph_action, morph_slot, morph_bound_slot, morph_buffer, morph_art_slot;
static struct InputLink morph_link;
static int16_t morph_release_turn;
static struct BladeEntryTurn morph_entry_turn;
static uint16_t morph_evade_heading, morph_rush_heading, morph_hit_id;
static enum SwordMove morph_slide;
static bool morph_hit_live, morph_phial_pending, morph_standard, morph_gp_sound_played;

struct MorphRecoilMotion { uint16_t slot, follow, length, guard; };
static const struct MorphRecoilMotion morph_recoil_motions[] = {
    {279, 30, 40, 40}, {280, 45, 90, 86}, {281, 0, 134, 130},
};
static struct {
    Word actor;
    unsigned reaction, slot, commands, art, blend;
    uint16_t heading;
    int16_t release_turn;
    struct InputLink link;
    bool playing, counter, guard_point;
    unsigned discharge_parts;
    float discharge_model[2][15];
} morph_recoil;

static bool contains_morph_motions(Word actor)
{
    static const unsigned slots[] = {MORPH_AXE_START_SLOT, MORPH_AXE_MAIN_SLOT, MORPH_SWORD_MAIN_SLOT};
    return contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots));
}

static bool morph_active(Word actor)
{
    return actor && actor == morph_actor && is_action(actor, 16, morph_action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + morph_bound_slot;
}

static bool morph_axe_joined(void)
{
    return morph_slot == MORPH_AXE_MAIN_SLOT || morph_slot == MORPH_NORMAL_AXE;
}

static bool morph_recoil_active(Word actor)
{
    return actor && actor == morph_recoil.actor && is_action(actor, 32, morph_recoil.reaction) &&
        (!morph_recoil.playing || FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + morph_recoil.slot);
}

enum WeaponAssembly { ASSEMBLY_NATIVE, ASSEMBLY_BACK, ASSEMBLY_SWORD, ASSEMBLY_AXE };
#include "draw_mount.inc"

static bool leaving_wire_landing_for_gait(Word actor);
static bool field_dive_owned(Word actor);
static bool wire_air_carries_back_mount(Word actor);

static enum WeaponAssembly private_weapon_assembly(Word actor, Word object, const struct DrawMountClip **draw)
{
    *draw = 0;
    if (!combat_active(actor)) {
        if (interrupted_assembly == actor) interrupted_assembly = 0;
        return ASSEMBLY_NATIVE;
    }
    if (FIELD(uint16_t, actor, ACTION_GROUP) == 64 && (FIELD(uint8_t, actor, DRAWN) & 1)) {
        /* Keep the drawn assembly when a hit interrupts a custom axe attack or a native morph. */
        unsigned previous = FIELD(uint16_t, actor, PREVIOUS_ACTION_NO);
        bool interrupted_axe = axe_actor == actor && previous == axe_motions[axe_move].action;
        if (FIELD(uint16_t, actor, PREVIOUS_ACTION_GROUP) == 16 &&
                (previous == NATIVE_SPECIAL_MORPH || interrupted_axe))
            interrupted_assembly = actor;
        if (interrupted_assembly == actor)
            return FIELD(Word, actor, CB_FORM) ? ASSEMBLY_SWORD : ASSEMBLY_AXE;
    } else if (interrupted_assembly == actor) {
        interrupted_assembly = 0;
    }
    *draw = draw_mount_clip(actor);
    if (*draw) {
        float frame = FIELD(float, actor, MAIN_FRAME);
        const uint8_t *parents = mount_frames[(*draw)->offset + mount_frame_index(*draw, frame)].parent;
        bool shield = object == FIELD(Word, actor, 0x23a4);
        if ((shield || object == FIELD(Word, actor, 0x23a0)) && parents[shield] == 2) {
            /* WeaponHold releases each part independently. GU carries that
             * model at its own sheathed offset as soon as it leaves the hand. */
            *draw = 0;
            return ASSEMBLY_BACK;
        }
        if (parents[0] == 2 && parents[1] == 2) return ASSEMBLY_BACK;
        return parents[0] == parents[1] ? ASSEMBLY_AXE : ASSEMBLY_SWORD;
    }
    bool morph = morph_active(actor);
    bool roll = rise_roll_bound(actor);
    bool ready = ready_bound(actor);
    bool scroll = scroll_bound(actor);
    bool saw_prep = actor == counter_actor && counter_phase == SAW_PREP;
    bool airborne = air_follow_bound(actor);
    bool load = load_bound(actor);
    bool wiredash_active = dash_bound(actor);
    /* GU commits the idle or gait action one update before it binds its
     * motion. The outgoing sheathed clip still needs the back mount. */
    if (field_gait_bound(actor) || field_dive_owned(actor) || scroll_keeps_back_mount(actor) ||
            ((is_action(actor, 1, 0) || leaving_wire_landing_for_gait(actor)) &&
            !(FIELD(uint8_t, actor, DRAWN) & 1) && (FIELD(uint16_t, actor, MAIN_MOTION) >> 8) == 5))
        return ASSEMBLY_BACK;
    if (!morph && !morph_recoil_active(actor) && !roll && !scroll && !wiredash_active && !sword_active(actor) && !axe_active(actor) && !release_active(actor) &&
            !ready && !airdash_bound(actor) && !hopper_weapon_bound(actor) && !airborne && !ledge_bound(actor) &&
            !load && !saw_prep && !saw_buff_active(actor))
        return ASSEMBLY_NATIVE;
    if ((roll && roll_slot == ROLL_COMMON_SLOT) || wiredash_active)
        return ASSEMBLY_BACK;
    bool axe = morph ? morph_axe_joined() : ready ? ready_weapon_joined(actor) :
        load ? load_axe_clip(actor) : airborne ? air_weapon_joined(actor) : !FIELD(Word, actor, CB_FORM);
    return axe ? ASSEMBLY_AXE : ASSEMBLY_SWORD;
}

static Word call_weapon_event(Call next, Word object, Word actor, Word c, Word d, unsigned event)
{
    Word event_mask = FIELD(Word, actor, 0x14dc);
    Word first_event = FIELD(Word, actor, 0x14ec);
    FIELD(Word, actor, 0x14dc) = 1;
    FIELD(Word, actor, 0x14ec) = event;
    Word result = next(object, actor, c, d);
    FIELD(Word, actor, 0x14ec) = first_event;
    FIELD(Word, actor, 0x14dc) = event_mask;
    return result;
}

static Word morph_weapon_call(Call next, Word object, Word actor, Word c, Word d,
    enum WeaponAssembly assembly, const struct DrawMountClip *draw)
{
    if (assembly == ASSEMBLY_NATIVE) return next(object, actor, c, d);

    /* GU indexes the weapon's assembly layers by the body motion. Keep
     * its matching drawn assembly while the private clip drives the hands. */
    uint16_t motion = FIELD(uint16_t, actor, MAIN_MOTION);
    float frame = FIELD(float, actor, MAIN_FRAME);
    unsigned weapon_motion = assembly == ASSEMBLY_BACK ? 65 : (assembly == ASSEMBLY_AXE ? 0x514 : 0x501);
    float weapon_frame = 0.f;
    bool shield = object == FIELD(Word, actor, 0x23a4);
    unsigned slot = motion & 0xff;
    unsigned ready_slot = ready_weapon_motion(actor);
    bool ready_clip = ready_slot && ready_slot == slot && (shield || object == FIELD(Word, actor, 0x23a0));
    if (shield || ready_clip) {
        bool saw_prep = actor == counter_actor && counter_phase == SAW_PREP;
        bool saw_clip = shield && assembly == ASSEMBLY_AXE &&
            (slot == 42 || slot == 41 || slot == 40 || (slot == SAW_PREP_SLOT && saw_prep)) &&
            motion == 0x500 + slot;
        bool has_donor = saw_clip || ready_clip;
        bool discharge = draw && (draw->weapon_slot == SAED_SHIELD_CLIP ||
            draw->weapon_slot == SAED_AIR_SHIELD_CLIP || draw->weapon_slot == SAED_AIR_LOOP_CLIP);
        bool spin = shield && assembly == ASSEMBLY_AXE && saw_driven(actor) && saw_rotor_clip &&
            (!release_active(actor) || (slot == 86 && expansion_enabled(actor))) && !discharge &&
            !(draw && ((draw->weapon_slot >= 85 && draw->weapon_slot <= 89) || draw->weapon_slot == 93));
        if (!has_donor) slot = saw_rotor_clip;
        if ((has_donor || spin) && call(0x953b10, object, slot, 0, 0)) {
            weapon_motion = 0x500 + slot;
            weapon_frame = has_donor ? frame : saw_visual_frame;
        }
    }
    bool spinning = shield && (weapon_motion == 0x500 + SAW_LOOP || weapon_motion == 0x500 + SAW_COAST);
    if (draw && draw->weapon_slot && !spinning &&
            (shield || object == FIELD(Word, actor, 0x23a0)) &&
            call(0x953b10, object, draw->weapon_slot, 0, 0)) {
        weapon_motion = 0x500 + draw->weapon_slot;
        weapon_frame = draw->weapon_slot == SWORD_STANDING_WEAPON_SLOT ? 0.f : frame;
        if (shield && morph_pivot_switch(draw)) {
            /* Rapid Morph can sample between the last key on one wrist and
             * the first on the other. Never interpolate across those spaces. */
            unsigned index = mount_frame_index(draw, frame);
            const struct MountFrame *key = &mount_frames[draw->offset + index];
            if (index < draw->end && key->parent[1] != key[1].parent[1])
                weapon_frame = (float)index;
        }
    }
    FIELD(uint16_t, actor, MAIN_MOTION) = weapon_motion;
    FIELD(float, actor, MAIN_FRAME) = weapon_frame;
    bool model = shield || object == FIELD(Word, actor, 0x23a0);
    /* GU's sheathed idle supplies event 2 to both the equipment and placement
     * updates. The event selects the back joint, model offset and folded size. */
    Word result;
    if (!draw && model && (assembly == ASSEMBLY_BACK || next == original_morph_placement))
        result = call_weapon_event(next, object, actor, c, d,
            assembly == ASSEMBLY_BACK ? 2 : assembly == ASSEMBLY_AXE ? 13 : 3);
    else result = next(object, actor, c, d);
    FIELD(uint16_t, actor, MAIN_MOTION) = motion;
    FIELD(float, actor, MAIN_FRAME) = frame;
    return result;
}

static Word morph_equipment(Word object, Word actor, Word c, Word d)
{
    const struct DrawMountClip *draw;
    enum WeaponAssembly assembly = private_weapon_assembly(actor, object, &draw);
    return morph_weapon_call(original_morph_equipment, object, actor, c, d, assembly, draw);
}

static Word morph_placement(Word object, Word actor, Word c, Word d)
{
    const struct DrawMountClip *draw;
    enum WeaponAssembly assembly = private_weapon_assembly(actor, object, &draw);
    bool shield = c == 22 && actor && object == FIELD(Word, actor, 0x23a4);
    bool handle = c == 21 && actor && object == FIELD(Word, actor, 0x23a0);
    if (shield || handle) restore_draw_mount(object, actor, shield, draw == 0);
    if (draw && (shield || handle)) {
        Word result = morph_weapon_call(original_morph_placement, object, actor, c, d, assembly, draw);
        apply_draw_mount(object, actor, shield, draw, FIELD(float, actor, MAIN_FRAME));
        return result;
    }
    Word result = morph_weapon_call(original_morph_placement, object, actor, c, d, assembly, 0);
    if (assembly == ASSEMBLY_BACK && (shield || handle) &&
            (scroll_keeps_back_mount(actor) || wire_air_carries_back_mount(actor) || back_air_mount_active(actor)))
        remember_back_mount(object, actor, shield);
    return result;
}

static Word update_damage_weapon_model(Word object, Word b, Word c, Word d)
{
    Word result = original_damage_weapon_model(object, b, c, d);
    Word actor = FIELD(Word, object, 0x30);
    if (!actor || actor != damage_mount.actor) return result;
    if (object == FIELD(Word, actor, 0x23a0)) apply_damage_mount(object, actor, 0);
    else if (object == FIELD(Word, actor, 0x23a4)) apply_damage_mount(object, actor, 1);
    return result;
}

static bool morph_weapon_entry(Word entry, Word prologue, Word following)
{
    Word first = FIELD(Word, base, entry), second = FIELD(Word, base, entry + 4);
    return (first == prologue && second == following) ||
        (first == 0xe51ff004 && second && !(second & 3));
}

static void install_morph_equipment(void)
{
    const Word motion = 0x308b3c, placement = 0x3078b8;
    if (!morph_weapon_entry(motion, 0xe92d47f0, 0xed2d8b02) ||
        !morph_weapon_entry(placement, 0xe92d4bf0, 0xe28db018)) return;
    forge_hook_create((void *)(uintptr_t)(base + motion), (void *)morph_equipment,
        (void **)&original_morph_equipment);
    forge_hook_create((void *)(uintptr_t)(base + placement), (void *)morph_placement,
        (void **)&original_morph_placement);
    const Word model = 0x3077f0;
    if (morph_weapon_entry(model, 0xe92d48f0, 0xe1a04000))
        forge_hook_create((void *)(uintptr_t)(base + model), (void *)update_damage_weapon_model,
            (void **)&original_damage_weapon_model);
    if (original_morph_equipment && original_morph_placement)
        forge_log(1, "[rise-cb] Counter Morph Slash weapon assembly ready");
}

/* Opt in on the neutral axe counter morph. Leave directional slide,
   Ready Stance, ED2 and the ordinary morph book on their existing paths. */
static bool morph_load_guard, morph_load_checked, morph_boost_started, morph_loaded;
enum { MORPH_SLIDE_LAST = 5 };

static bool boost_chord(Word actor);
static bool morph_boost_requested;

static void commit_morph_boost(Word actor)
{
    if (!morph_load_guard || !morph_boost_requested || morph_boost_started) return;
    morph_boost_started=true;
    start_entry_boost(actor);
}

static struct { bool released; unsigned keys; float first; } axe_follow;

static bool morph_load_chord(Word actor)
{
    unsigned weapon = weapon_button();
    unsigned held = FIELD(uint16_t,actor,HUNTER_HELD);
    return !morph_standard && morph_slot == MORPH_SWORD_MAIN_SLOT &&
        (held & (weapon | BUTTON_X | BUTTON_A)) == (weapon | BUTTON_A) &&
        !weapon_commands_suppressed(actor) && !expansion_direction(actor) && expansion_enabled(actor);
}

static bool morph_guard_window(Word actor)
{
    float frame = FIELD(float, actor, MAIN_FRAME);
    if (morph_standard)
        return (morph_slot == MORPH_PRESSURE && frame < 40.f) ||
            ((morph_slot == MORPH_NORMAL_AXE_START || morph_slot == MORPH_NORMAL_AXE_READY) && frame < 30.f) ||
            (morph_slot == MORPH_NORMAL_SWORD && frame >= 48.f && frame < 86.f);
    return ((morph_slot == MORPH_AXE_START_SLOT || morph_slot == MORPH_AXE_READY_SLOT) && frame < MORPH_AXE_GUARD_END) ||
        (morph_slot == MORPH_SWORD_READY_SLOT && frame < 44.f) ||
        (morph_slot == MORPH_ED2_COUNTER && frame < MORPH_ED2_COUNTER_GUARD_END) ||
        (morph_slot == MORPH_SWORD_MAIN_SLOT && frame < MORPH_SWORD_GUARD_END);
}

static bool morph_gp_sound_due(float frame)
{
    /* Normal sword-to-axe uses the first stock GP sound beat. Counter morph
       uses the shield's beats inside its own GP, including the Ready routes. */
    switch (morph_slot) {
    case MORPH_AXE_START_SLOT: return frame >= 15.f;
    case MORPH_AXE_READY_SLOT: return frame >= 7.f;
    case MORPH_SWORD_READY_SLOT: return frame >= 2.f;
    case MORPH_SWORD_MAIN_SLOT: return frame >= 28.f;
    case MORPH_NORMAL_SWORD: return frame >= 48.f;
    case MORPH_NORMAL_AXE_READY: return frame >= 2.f;
    case MORPH_NORMAL_AXE_START: return frame >= 22.f;
    default: return false;
    }
}

static void close_morph_hit(Word actor)
{
    if (morph_hit_live) close_saw_attack(actor);
    if (morph_hit_live && FIELD(uint16_t, actor, HIT_ID) == morph_hit_id)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    morph_hit_live = morph_phial_pending = false;
}

static void bind_guard_recoil(Word actor, bool counter, bool guard_point, unsigned blend)
{
    unsigned reaction = FIELD(uint16_t, actor, ACTION_NO);
    if (FIELD(uint16_t, actor, ACTION_GROUP) != 32 || reaction < 3 || reaction > 5) return;
    unsigned slot = morph_recoil_motions[reaction - 3].slot;
    if (!contains_motion_set(actor, &slot, 1)) return;
    morph_recoil.discharge_parts = 0;
    morph_recoil.actor = actor;
    morph_recoil.reaction = reaction;
    morph_recoil.commands = 0;
    morph_recoil.link = (struct InputLink){0};
    morph_recoil.art = NO_ART_SLOT;
    morph_recoil.blend = blend;
    morph_recoil.playing = false;
    morph_recoil.counter = counter;
    morph_recoil.guard_point = guard_point;
}

static void buffer_morph_recoil(Word actor, float frame, float follow)
{
    if (frame < follow - 20.f) return;
    buffer_hunter_art(actor, &morph_recoil.art);
    if (weapon_commands_suppressed(actor)) {
        consume_link(&morph_recoil.link, &morph_recoil.commands);
        return;
    }
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned weapon = weapon_button();
    unsigned combo = BUTTON_X | BUTTON_A;
    unsigned fresh = pressed & combo;
    unsigned keys = link_keys(actor, &morph_recoil.link, fresh, 0);
    if (keys == combo || ((held & combo) == combo && fresh)) {
        consume_link(&morph_recoil.link, &morph_recoil.commands);
        morph_recoil.commands |= 1u << MORPH_COMBO;
        morph_recoil.release_turn = release_input_turn(actor);
    } else {
        unsigned before = morph_recoil.commands;
        /* Guard recoil commands 495/505 turn the sword into an axe on X alone. */
        if (pressed & BUTTON_X) morph_recoil.commands |= 1u << MORPH_REVERSE;
        else if ((held & (weapon | BUTTON_A)) == (weapon | BUTTON_A) && (pressed & (weapon | BUTTON_A)))
            morph_recoil.commands |= 1u << MORPH_LOAD;
        link_single(&morph_recoil.link, fresh, morph_recoil.commands & ~before);
    }
    if (frame >= follow - 10.f && (pressed & BUTTON_B)) {
        morph_recoil.commands |= 1u << MORPH_EVADE;
        morph_recoil.heading = action_input_heading(actor);
    }
}

static bool commit_morph_recoil(Word actor, float frame)
{
    struct HunterArtAction art = {0};
    unsigned commands = morph_recoil.commands;
    if (prepare_hunter_art(actor, &morph_recoil.art, &art)) {
        morph_recoil.actor = 0;
        perform_hunter_art(actor, &art);
    } else if (commands & (1u << MORPH_COMBO)) {
        morph_recoil.actor = 0;
        if (morph_recoil.guard_point && five_guard_release(actor,morph_recoil.release_turn)) return true;
        bool started = follow_ground_release(actor, RELEASE_SWORD_CUE, morph_recoil.release_turn);
        if (started) release_counter_morph = morph_recoil.counter;
        forge_log(1, "[rise-cb] Guard recoil release at %.1f, counter %u", (double)frame, release_counter_morph);
    } else if (commands & ((1u << MORPH_REVERSE) | (1u << MORPH_LOAD))) {
        float length = morph_recoil_motions[morph_recoil.reaction - 3].length;
        if (link_waiting(actor, &morph_recoil.link, 1u << MORPH_REVERSE) &&
            frame + FIELD(float, actor, 0x1c) < length)
            return true;
        morph_recoil.actor = 0;
        request_action(actor, 16, commands & (1u << MORPH_REVERSE) ? MORPH_TO_AXE : sword_load_action(actor));
    } else if ((commands & (1u << MORPH_EVADE)) && FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
        morph_recoil.actor = 0;
        request_rise_roll(actor, morph_recoil.heading);
    } else return false;
    return true;
}

static Word update_morph_recoil(Word actor, Word b, Word c, Word d)
{
    const struct MorphRecoilMotion *motion = &morph_recoil_motions[morph_recoil.reaction - 3];
    if (!morph_recoil.playing) {
        set_blade_form(actor, 1);
        Word result = original_guard(actor, b, c, d);
        if (is_action(actor, 32, morph_recoil.reaction)) {
            unsigned slot = private_motion_slot(actor, motion->slot);
            if (play_blade_motion_blended(actor, slot, 1.f, 1.f, morph_recoil.blend)) {
                morph_recoil.slot = slot;
                morph_recoil.playing = true;
                return result;
            }
        }
        morph_recoil.actor = 0;
        return result;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    if (expansion_recoil_input(actor, frame)) return 0;
    if (motion->follow) {
        buffer_morph_recoil(actor, frame, motion->follow);
        if (frame >= motion->follow && commit_morph_recoil(actor, frame)) return 0;
    }
    bool guarding = !weapon_commands_suppressed(actor) &&
        (FIELD(uint16_t, actor, HUNTER_HELD) & weapon_button());
    if ((frame >= motion->guard && guarding) || blade_exit_due(actor, frame, motion->length)) {
        morph_recoil.actor = 0;
        if (guarding) request_action(actor, 32, morph_recoil.reaction == 3 ? 1 : 0);
        else request_action(actor, 1, 0);
    }
    return 0;
}

static void finish_morph(Word actor, unsigned group, unsigned action)
{
    close_morph_hit(actor);
    morph_actor = 0;
    request_action(actor, group, action);
}

static void read_morph_commands(Word actor, bool sword, float frame, float start)
{
    if (weapon_commands_suppressed(actor)) {
        consume_link(&morph_link, &morph_buffer);
        return;
    }
    unsigned held = FIELD(uint16_t, actor, HUNTER_HELD);
    unsigned pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    unsigned weapon = weapon_button();
    if (sword && frame >= (morph_standard ? 80.f : 125.f) && (held & weapon) && !(held & (BUTTON_X | BUTTON_A)))
        morph_buffer |= 1u << MORPH_GUARD;
    unsigned evade_pre = morph_standard && sword ? 5 : 10;
    if ((pressed & BUTTON_B) && frame >= start - evade_pre) {
        morph_buffer |= 1u << MORPH_EVADE;
        morph_evade_heading = action_input_heading(actor);
    }
    if (!in_input_window(frame, start, morph_standard && sword ? 90 : 0, morph_standard && sword ? 15 : 10)) {
        morph_link = (struct InputLink){0};
        return;
    }
    unsigned combo = BUTTON_X | BUTTON_A;
    unsigned fresh = pressed & (combo | (sword ? weapon : 0));
    unsigned paired = link_keys(actor, &morph_link, fresh, sword ? held & weapon : 0);
    unsigned reverse = weapon | BUTTON_X;
    unsigned load = weapon | BUTTON_A;
    bool reverse_pair = sword && (fresh & reverse) && (paired & reverse) == reverse;
    bool load_pair = sword && (fresh & load) && (paired & load) == load;
    bool attack_pair = (fresh & combo) && (paired & combo) == combo;
    if (reverse_pair || load_pair || attack_pair) consume_link(&morph_link, &morph_buffer);
    if (reverse_pair || (!sword && (pressed & weapon))) {
        morph_buffer |= 1u << MORPH_REVERSE;
    } else if (load_pair) {
        morph_buffer |= 1u << MORPH_LOAD;
    }
    if (attack_pair) {
        morph_buffer |= 1u << MORPH_COMBO;
        if (!sword) morph_release_turn = release_input_turn(actor);
    }
    if (reverse_pair || load_pair || attack_pair) return;
    unsigned before = morph_buffer;
    if (sword && (pressed & BUTTON_A) && !(held & weapon) && book_slide_enabled(actor) &&
             FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50) {
        morph_slide = sword_slide_move(actor);
        morph_buffer |= 1u << MORPH_SLIDE;
    } else if (!sword && (pressed & BUTTON_X) && FIELD(uint16_t, actor, STICK_MAGNITUDE) >= 50) {
        morph_rush_heading = action_input_heading(actor);
        morph_buffer |= 1u << MORPH_RUSH;
    } else if ((pressed & BUTTON_A) && !(sword && (held & weapon)))
        morph_buffer |= 1u << MORPH_A;
    else if ((pressed & BUTTON_X) && !(sword && (held & weapon)))
        morph_buffer |= 1u << MORPH_X;
    link_single(&morph_link, fresh, morph_buffer & ~before);
}

static bool commit_morph_command(Word actor, bool sword, float frame, float start)
{
    static const unsigned sword_priority[] = {MORPH_EVADE, MORPH_REVERSE, MORPH_LOAD, MORPH_COMBO, MORPH_SLIDE, MORPH_A, MORPH_X};
    static const unsigned axe_priority[] = {MORPH_EVADE, MORPH_REVERSE, MORPH_COMBO, MORPH_RUSH, MORPH_X, MORPH_A};
    static const unsigned sword_actions[] = {0, MORPH_TO_AXE, 3, 13, 4, 1};
    static const unsigned axe_actions[] = {0, MORPH_TO_SWORD, 0, 40, 8, 7};
    const unsigned *priority = sword ? sword_priority : axe_priority;
    unsigned count = sword ? sizeof(sword_priority) / sizeof(*sword_priority) :
        sizeof(axe_priority) / sizeof(*axe_priority);

    if (frame >= start) {
        if ((morph_buffer & (1u << MORPH_EVADE)) && FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
            close_morph_hit(actor);
            morph_actor = 0;
            request_rise_roll(actor, morph_evade_heading);
            return true;
        }
        struct HunterArtAction art = {0};
        if (prepare_hunter_art(actor, &morph_art_slot, &art)) {
            close_morph_hit(actor);
            morph_actor = 0;
            perform_hunter_art(actor, &art);
            return true;
        }
        for (unsigned i = 0; i < count; ++i) {
            unsigned choice = priority[i];
            if (choice == MORPH_EVADE || !(morph_buffer & (1u << choice))) continue;
            if (link_waiting(actor, &morph_link, 1u << choice) &&
                (choice == MORPH_RUSH || choice == MORPH_SLIDE || choice == MORPH_A || choice == MORPH_X))
                return true;
            if (choice == MORPH_RUSH) {
                close_morph_hit(actor);
                morph_actor = 0;
                next_axe_turning(actor, AXE_RUSH, morph_rush_heading);
            } else if (choice == MORPH_SLIDE) {
                close_morph_hit(actor);
                morph_actor = 0;
                next_sword(actor, morph_slide);
            } else if (sword && (choice == MORPH_A || choice == MORPH_X || choice == MORPH_COMBO)) {
                close_morph_hit(actor);
                morph_actor = 0;
                enum SwordMove move = choice == MORPH_A ? SWORD_CHARGE_START :
                    choice == MORPH_X ? (morph_standard ? SWORD_VERTICAL : SWORD_TO_VERTICAL) : SWORD_SHIELD;
                next_sword_at_blended(actor, move, 0.f, move == SWORD_TO_VERTICAL ? 0 : 8);
            } else if (!sword && choice == MORPH_COMBO) {
                close_morph_hit(actor);
                morph_actor = 0;
                follow_ground_release(actor, RELEASE_AXE_CUE, morph_release_turn);
            } else if (!sword && (choice == MORPH_X || choice == MORPH_A)) {
                if (choice == MORPH_A && expansion_move(actor,0,frame,expansion_direction(actor))) return true;
                close_morph_hit(actor);
                morph_actor = 0;
                next_axe_at_blended(actor, choice == MORPH_X ? AXE_UP : AXE_ELEMENT_TWO, 0.f, 10);
            } else {
                unsigned action = (sword ? sword_actions : axe_actions)[choice];
                if (choice == MORPH_LOAD) action = sword_load_action(actor);
                finish_morph(actor, 16, action);
            }
            forge_log(1, "[rise-cb] Counter Morph Slash follow %u at %.1f", choice, (double)frame);
            return true;
        }
    }
    if (sword && frame >= (morph_standard ? 100.f : 145.f) && (morph_buffer & (1u << MORPH_GUARD))) {
        if (waiting_for_chord(actor, &morph_link.chord)) return true;
        finish_morph(actor, 32, 0);
        return true;
    }
    return false;
}

static bool bind_morph_entry(Word actor, unsigned action, unsigned slot, unsigned entry_blend, bool late_boost)
{
    if (!contains_motion_set(actor, &slot, 1)) return false;
    unsigned previous = current_blade_slot(actor);
    unsigned bound = private_motion_slot(actor, slot);
    /* Carry the outgoing sword pose through the start of either axe morph.
       The normal morph's shield transfer at F15 is past the entry blend. */
    bool axe_entry = slot == MORPH_AXE_START_SLOT || slot == MORPH_NORMAL_AXE_START ||
        slot == MORPH_AXE_READY_SLOT || slot == MORPH_NORMAL_AXE_READY;
    unsigned blend = axe_entry || previous == 293 || previous == 294 ? 10 : 0;
    bool from_ed2 = slot == MORPH_ED2_NORMAL || slot == MORPH_ED2_COUNTER;
    if (from_ed2) blend = 6;
    if (slot == MORPH_PRESSURE) blend = 10;
    if (blend < entry_blend) blend = entry_blend;
    /* MOT 339 -> 153 spends 69 ticks on F1..69. MOT 154 also
       starts at F1. The guard bounds are authored in motion frames. */
    bool first = from_ed2 || slot == MORPH_AXE_START_SLOT || slot == MORPH_SWORD_MAIN_SLOT;
    if (!play_blade_motion_blended(actor, bound, first ? 1.f : 0.f, 1.f, blend))
        return false;
    cb_transform(actor, slot == MORPH_SWORD_MAIN_SLOT);
    morph_bound_slot = bound;
    morph_actor = actor;
    morph_action = action;
    morph_slot = slot;
    morph_entry_turn.delta = 0;
    morph_buffer = 0;
    morph_link = (struct InputLink){0};
    morph_art_slot = NO_ART_SLOT;
    morph_standard = scroll_selects_normal_morph(actor);
    morph_boost_requested = action==MORPH_TO_SWORD && slot==MORPH_SWORD_MAIN_SLOT && (late_boost || boost_chord(actor));
    if (morph_boost_requested) morph_standard=false;
    morph_load_guard = action==MORPH_TO_SWORD && (morph_boost_requested || morph_load_chord(actor));
    morph_boost_started = morph_loaded = morph_load_checked = false;
    if (morph_boost_requested) commit_morph_boost(actor);
    axe_follow = (__typeof__(axe_follow)){0};
    morph_hit_live = morph_phial_pending = morph_gp_sound_played = false;
    if (action == MORPH_TO_SWORD) set_blade_form(actor, slot != MORPH_ED2_COUNTER);
    return true;
}

static bool bind_morph(Word actor, unsigned action, unsigned slot, unsigned entry_blend)
{
    return bind_morph_entry(actor,action,slot,entry_blend,false);
}

static bool start_combo_morph(Word actor, unsigned action, unsigned slot)
{
    request_action(actor, 16, action);
    return is_action(actor, 16, action) && bind_morph(actor, action, slot, 0);
}

static void start_ready_morph(Word actor, bool sword)
{
    unsigned action = sword ? MORPH_TO_SWORD : MORPH_TO_AXE;
    unsigned slot = sword ? MORPH_SWORD_READY_SLOT : MORPH_AXE_READY_SLOT;
    if (scroll_selects_normal_morph(actor)) slot = sword ? MORPH_NORMAL_SWORD_READY : MORPH_NORMAL_AXE_READY;
    if (!sword) capture_ready_morph_mount(actor);
    request_action(actor, 16, action);
    if (is_action(actor, 16, action) && contains_morph_motions(actor) && bind_morph(actor, action, slot, 0))
        return;
    if (!sword) ready_morph_mount.pending = 0;
}

static unsigned initial_morph_slot(Word actor, bool sword)
{
    if (scroll_selects_normal_morph(actor))
        return sword ? MORPH_SWORD_START : MORPH_NORMAL_AXE_START;
    return sword ? MORPH_SWORD_MAIN_SLOT : MORPH_AXE_START_SLOT;
}

static bool boost_axe_branch(Word actor, float frame);

static bool update_morph(Word actor)
{
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    bool sword = action == MORPH_TO_SWORD;
    if (!morph_active(actor))
        return bind_morph(actor, action, initial_morph_slot(actor, sword), 0);
    float frame = FIELD(float, actor, MAIN_FRAME);
    step_blade_entry_turn(actor, &morph_entry_turn, frame);
    if (sword && !morph_boost_requested && frame <= MORPH_SLIDE_LAST && !weapon_commands_suppressed(actor) &&
        (FIELD(uint16_t,actor,HUNTER_HELD) & BUTTON_A) && expansion_direction(actor) &&
        expansion_enabled(actor) && book_slide_enabled(actor)) {
        close_morph_hit(actor);
        morph_actor = 0;
        set_blade_form(actor,1);
        next_sword_at_blended(actor,sword_slide_move(actor),0.f,8);
        return true;
    }
    if (sword && morph_slot == MORPH_SWORD_MAIN_SLOT) {
        if (!morph_load_guard && frame <= 20.f && morph_load_chord(actor)) {
            morph_load_guard=true;
        }
        if (frame > MORPH_SLIDE_LAST) commit_morph_boost(actor);
        if (morph_load_guard && !(FIELD(uint16_t,actor,HUNTER_HELD)&BUTTON_A))
            axe_follow.released=true;
        if (weapon_commands_suppressed(actor)) {
            axe_follow.keys=0;
            axe_follow.released=false;
        }
        if (morph_load_guard && !morph_load_checked && frame >= 45.f) {
            morph_load_checked = true;
            unsigned loaded = full_release_load(actor);
            morph_loaded = loaded != 0;
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1,"[rise-cb] axe guard load F%.2f +%u", (double)frame,loaded);
#endif
        }
    }
    if (sword && morph_load_guard && morph_load_checked && frame>=50.f && frame<64.f &&
        !weapon_commands_suppressed(actor) && boost_axe_branch(actor,frame)) return true;
    /* Motion-end transitions from ChargeAxe.motfsm2.43. */
    unsigned end = 0, start = 0;
    switch (morph_slot) {
    case MORPH_AXE_START_SLOT: end = MORPH_AXE_START_END; start = 70; break;
    case MORPH_AXE_READY_SLOT: end = 80; start = 80; break;
    case MORPH_SWORD_READY_SLOT: end = 44; start = 45; break;
    case MORPH_NORMAL_AXE_START: end = 45; start = 28; break;
    case MORPH_NORMAL_AXE_READY: end = 76; start = 58; break;
    case MORPH_NORMAL_SWORD_READY: end = 24; start = 24; break;
    case MORPH_SWORD_START: end = 24; start = 26; break;
    case MORPH_ED2_NORMAL: end = 52; start = 26; break;
    case MORPH_ED2_COUNTER: end = 38; start = 38; break;
    case MORPH_PRESSURE: end = 64; start = 28; break;
    }
    if (end) {
        if ((morph_slot == MORPH_ED2_NORMAL || morph_slot == MORPH_ED2_COUNTER ||
                morph_slot == MORPH_AXE_START_SLOT) ?
            !blade_exit_due(actor, frame, end) : frame < end) return true;
        unsigned slot = sword ? MORPH_SWORD_MAIN_SLOT : MORPH_AXE_MAIN_SLOT;
        if (morph_standard) slot = sword ? MORPH_NORMAL_SWORD : MORPH_NORMAL_AXE;
        /* MOT319 and MOT340 blend on entry. FSM 4245/4250 hand off to
           their respective sword motions at F26/F38 with zero interpolation. */
        unsigned blend = morph_slot == MORPH_PRESSURE ? 10 :
            morph_slot == MORPH_SWORD_READY_SLOT || morph_slot == MORPH_SWORD_START ? 6 : 0;
        if (!play_blade_motion_blended(actor, slot, start, 1.f, blend)) {
            morph_actor = 0;
            return false;
        }
        cb_transform(actor, true);
        morph_bound_slot = morph_slot = slot;
        set_blade_form(actor, sword);
        return true;
    }

    unsigned hit_start = sword ? MORPH_SWORD_HIT_START : MORPH_AXE_HIT_START;
    unsigned hit_end = sword ? MORPH_SWORD_HIT_END : MORPH_AXE_HIT_END;
    if (morph_standard) {
        hit_start = sword ? 30 : 68;
        hit_end = sword ? 44 : 77;
    }
    if (morph_phial_pending && FIELD(uint16_t, actor, HIT_ID) == morph_hit_id &&
        FIELD(uint8_t, actor, HIT_ENABLE) && resolve_sword_phial(actor))
        morph_phial_pending = false;
    if (!morph_hit_live && frame >= hit_start && frame < hit_end) {
        call(0x2b7240, actor, 0, sword ? 7 : 12, sword ? 0 : 3);
        if (!sword) arm_pin_axe_hit(actor, 0);
        FIELD(uint16_t, actor, HIT_MOTION_VALUE) = morph_standard ? (sword ? 28 : 37) :
            (sword ? MORPH_SWORD_MV : MORPH_AXE_MV);
        morph_hit_id = FIELD(uint16_t, actor, HIT_ID);
        cb_arm_transform_hit(actor, morph_hit_id);
        morph_hit_live = true;
        morph_phial_pending = sword && sword_buff_active(actor);
    }
    if (!sword && morph_hit_live && saw_buff_active(actor) && expansion_enabled(actor))
        update_saw_hit(actor,morph_hit_id,true,12,BUTTON_X,false);
    if (frame >= hit_end) {
        close_morph_hit(actor);
    }

    float follow_start = sword ? 126.f : 150.f;
    unsigned length = sword ? MORPH_SWORD_END : MORPH_AXE_END;
    if (morph_standard) {
        follow_start = sword ? 58.f : 90.f;
        length = sword ? 114 : 174;
    }
    if (frame >= follow_start - (morph_standard && sword ? 15.f : 10.f)) buffer_hunter_art(actor, &morph_art_slot);
    read_morph_commands(actor, sword, frame, follow_start);
    if (commit_morph_command(actor, sword, frame, follow_start)) return true;
    if (!morph_standard ? blade_exit_due(actor, frame, length) : frame >= length)
        finish_morph(actor, 1, 0);
    return true;
}
