/* Counter Peak Performance uses 16:85 as a native action carrier. */
enum {
    ACTION_GROUP = 0x2506, ACTION_NO = 0x250a, DRAWN = 0x2749,
    PREVIOUS_ACTION_GROUP = 0x2508, PREVIOUS_ACTION_NO = 0x250c,
    MAIN_FRAME = 0x500, MAIN_MOTION = 0x4b4, PHIAL_CAPACITY = 0x2b84,
    CB_AXE_BOOST_HTS_SIZE = 0x6b0,
    CB_FORM = 0x3328, SHIELD_TIME = 0x332c, PAD_SINGLETON = 0x2126888, PAD_HELD = 0x1d0, PAD_PRESSED = 0x1e0,
    PAD_L = 0x100, PAD_R = 0x200, PAD_ZL = 0x400, PAD_X = 0x1000, PAD_A = 0x2000, PAD_Y = 0x8000,
    /* f_4a79cc copies the translated cJoyData press edges to +0x1404.
     * +0x13fc is the full held mask and remains set on every update. */
    HUNTER_HELD = 0x13f4, HUNTER_PRESSED = 0x1404,
    BUTTON_Y = 0x10, BUTTON_X = 0x20, BUTTON_A = 0x100, BUTTON_B = 0x80,
    HUNTER_R = 0x40, HUNTER_ZR = 0x800, HUNTER_WEAPON_R = 0x8000,
    HUNTER_JOY = 0x6b9c, JOY_L = 0x400,
    HUNTER_LOGICAL_HELD = 0x1414, LOGICAL_SHEATHE = (1u << 13) | (1u << 14),
    GAME_OPTIONS = 0x1897f78, SHOULDER_SWAP = 0x446e,
    HEALING_PHIAL_ACTION = 85, AXE_GUARD_SLOT = 244, SWORD_GUARD_SLOT = 245,
    LOAD_SHIELD_BRIDGE_SLOT = 46,
    COUNTER_SUCCESS_SLOT = 246, SAW_PREP_SLOT = 247, STRIKE_PREP_SLOT = 248, RELEASE_PREP_SLOT = 249, SWORD_PREP_SLOT = 250,
    AXE_GUARD_END = 40, GUARD_WINDOW = 155, SWORD_GUARD_END = 225,
    SUCCESS_INPUT_END = 72, SUCCESS_END = 120,
    STRIKE_PREP_END = 26, STRIKE_FOLLOW_START = 21, RELEASE_PREP_END = 48,
    NATIVE_SPECIAL_MORPH = 6, MORPH_TO_AXE = 11, MORPH_TO_SWORD = 37,
    NATIVE_MOVING_MORPH = 27,
    NATIVE_SWORD_DEFLECT = 14, NATIVE_AXE_DEFLECT = 16, NATIVE_DEFLECT_PARAM = 0x4000,
};

#include "rumble.inc"
enum { MAIN_MOTION_RATE = 0x50c, PLAYER_MOTION_RATE = 0x14b0 };
#include "cb_skills.inc"

typedef Word (__attribute__((pcs("aapcs-vfp"))) *PlayMotion)(
    Word, Word, Word, Word, float, float, float);
enum CounterPhase { PREPARE_GUARD, HOLD_GUARD, PREPARE_SUCCESS, COUNTER_SUCCESS, STRIKE_PREP, RELEASE_PREP, SWORD_PREP, SAW_PREP };
static Call original_weapon, original_guard, original_contact, original_guard_eligible, original_action, original_art;
static Call original_movement;
static bool counter_ready;
static Word counter_actor;
static enum CounterPhase counter_phase;
static unsigned counter_serial;
static bool cpp_stock_full;
static float counter_protection_left;
static bool counter_started_in_axe;
static bool counter_guard_buffered, counter_swap_buffered;
static Word native_morph_actor;
static unsigned native_morph_action;
typedef struct {
    void *address;
    Word length;
    const void *data, *original;
    bool enabled;
} CounterPatch;
extern CounterPatch forge_patch_create(void *, const void *, Word, Word);
extern void forge_patch_enable(CounterPatch *);
extern void forge_patch_disable(CounterPatch *);
extern void forge_patch_destroy(CounterPatch *);
static CounterPatch counter_patches[7];
#ifndef RISE_LS_ITEMS
static bool shared_weapon_r = true;
#endif

static Word gameplay_pad(void)
{
    Word pad = FIELD(Word, base, PAD_SINGLETON);
    if (!pad) return 0;
    unsigned slot = FIELD(Word, pad, 0x6b60);
    return slot < 9 ? pad + slot * 0xb50 : 0;
}

static unsigned dash_button(void)
{
    Word options = FIELD(Word, base, GAME_OPTIONS);
    return options && FIELD(uint8_t, options, SHOULDER_SWAP) ? HUNTER_ZR : HUNTER_R;
}

static unsigned weapon_button(void)
{
    /* Both styles normalize their own weapon button before GU consumes it. */
    return dash_button();
}

#ifdef RISE_LS_ITEMS
enum { LS_PAD_VIRTUAL_WEAPON = 1u << 31 };
extern unsigned ml_ls_item_weapon_sample(unsigned pressed);
static Word physical_weapon_button(void)
{
    if (rise_control_mode() == 1) return LS_PAD_VIRTUAL_WEAPON;
    return weapon_button() == HUNTER_ZR ? SETTINGS_MORPH : PAD_R;
}
#else
static unsigned cb_dash_pad(void)
{
    return shared_weapon_r && dash_button() == HUNTER_ZR ? SETTINGS_MORPH : PAD_R;
}

static unsigned cb_weapon_pad(void)
{
    return shared_weapon_r ? cb_dash_pad() : SETTINGS_MORPH;
}

/* Physical pad bits only. GU converts both weapon layouts to one logical key. */
static unsigned cb_boost_pad(void)
{
    return cb_weapon_pad() == PAD_R ? SETTINGS_MORPH : PAD_R;
}
#endif

/* Guard hold and buffered landings read the source sample even during a mod chord. */
static bool weapon_action_sample(bool pressed)
{
#ifdef RISE_LS_ITEMS
    return ml_ls_item_weapon_sample(pressed);
#else
    Word pad = gameplay_pad();
    return pad && (FIELD(Word, pad, pressed ? PAD_PRESSED : PAD_HELD) & cb_weapon_pad());
#endif
}

#ifdef RISE_LS_ITEMS
static bool ls_sheathed_spirit_pressed(Word pressed, Word held)
{
    if (rise_control_mode() == 1)
        return (pressed & LS_PAD_VIRTUAL_WEAPON) || ml_ls_item_weapon_sample(1);
    Word chord = physical_weapon_button() | PAD_X | PAD_A;
    return (pressed & chord) && (held & chord) == chord;
}
#endif

static bool sheathed_axe_pressed(Word pressed)
{
#ifdef RISE_LS_ITEMS
    Word pad = gameplay_pad();
    return ls_sheathed_spirit_pressed(pressed, pad ? FIELD(Word, pad, PAD_HELD) : 0);
#else
    if (!shared_weapon_r) return (pressed & cb_weapon_pad()) != 0;
    Word pad = gameplay_pad();
    unsigned chord = cb_weapon_pad() | PAD_X | PAD_A;
    return pad && (pressed & chord) && (FIELD(Word, pad, PAD_HELD) & chord) == chord;
#endif
}

static bool weapon_pressed(Word actor)
{
    return (FIELD(uint16_t, actor, HUNTER_PRESSED) & weapon_button()) != 0;
}

static bool sheathe_requested(Word actor)
{
    /* Recomp asks to sheathe through the command table without pressing Y. */
    return (FIELD(uint16_t, actor, HUNTER_HELD) & BUTTON_Y) ||
        (FIELD(Word, actor, HUNTER_LOGICAL_HELD) & LOGICAL_SHEATHE);
}

static bool field_sprint_held(void)
{
#ifdef RISE_LS_ITEMS
    extern unsigned ml_ls_item_dash_held(void);
    return ml_ls_item_dash_held();
#else
    Word pad = gameplay_pad();
    return pad && (FIELD(Word, pad, PAD_HELD) & cb_dash_pad());
#endif
}

static bool art_modifier_held(void)
{
    Word pad = gameplay_pad();
    return pad && (FIELD(Word, pad, PAD_HELD) & PAD_ZL);
}

static bool radial_owns_input(Word actor);
#ifdef RISE_LS_ITEMS
static bool begin_selected_item(Word actor);
#endif
static unsigned sheathe_motion(Word actor, Word native_motion);
static bool field_clip_matches(Word actor);
static bool field_gait_bound(Word actor);
static void bind_field_gait(Word actor, Word *motion, Word *flags, float *blend, float *start, float *rate);
static void bind_field_dive(Word actor, Word *motion, Word *flags, float *blend, float *start, float *rate);
static bool field_dive_in_flight(Word actor);

static bool dash_bound(Word actor);
#ifndef RISE_LS_ITEMS
static bool cb_wire_input_open(Word actor);
static void cb_drop_wire_inputs(Word actor);
#endif
static bool weapon_commands_suppressed(Word actor)
{
#ifndef RISE_LS_ITEMS
    if (dash_bound(actor) && !cb_wire_input_open(actor)) return true;
#endif
    return radial_owns_input(actor) || art_modifier_held();
}

static bool contains_motion_set(Word actor, const unsigned *slots, unsigned count)
{
    Word resource = FIELD(Word, actor, 0xf04 + 20);
    Word bank = resource ? FIELD(Word, resource, 0x64) : 0;
    if (!bank) return false;
    unsigned capacity = FIELD(uint16_t, bank, 6);
    for (unsigned i = 0; i < count; ++i)
        if (slots[i] >= capacity || !FIELD(Word, bank, 8 + 4 * slots[i])) return false;
    return true;
}

static bool contains_counter_motions(Word actor)
{
    Word resource = FIELD(Word, actor, 0xf04 + 20);
    Word bank = resource ? FIELD(Word, resource, 0x64) : 0;
    if (!bank || FIELD(uint16_t, bank, 6) <= RELEASE_PREP_SLOT)
        return false;
    for (unsigned slot = AXE_GUARD_SLOT; slot <= RELEASE_PREP_SLOT; ++slot) {
        if (!FIELD(Word, bank, 8 + slot * 4))
            return false;
    }
    return true;
}

static bool play_blade_motion_blended(Word actor, unsigned slot, float start, float speed, unsigned blend)
{
    Word vtable = FIELD(Word, actor, 0);
    PlayMotion play = (PlayMotion)(uintptr_t)FIELD(Word, vtable, 0xc4);
    /* GU adds two frames to positive blends. For a two-frame source fade,
       choose a positive input whose sum with 2 rounds to exactly 2.0f. */
    float native_blend = blend > 2 ? (float)(blend - 2) : blend == 2 ? 0x1p-24f : 0.f;
    cb_fast.actor = 0;
    play(actor, 0, 5000 + slot, blend ? 0x81 : 0, native_blend, start, speed);
    return FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + slot;
}

static bool play_blade_motion(Word actor, unsigned slot, float start, float speed)
{
    return play_blade_motion_blended(actor, slot, start, speed, 0);
}

static bool play_counter_motion(Word actor, unsigned slot)
{
    return play_blade_motion(actor, slot, 0.f, 1.f);
}

static unsigned extended_source[11];
static unsigned current_blade_slot(Word actor)
{
    unsigned slot = FIELD(uint16_t, actor, MAIN_MOTION) - 0x500u;
    if (slot == 0 || slot == 8 || slot == 10) {
        unsigned source = extended_source[slot];
        if (!source || !contains_motion_set(actor, &source, 1)) return 0;
        Word bank = FIELD(Word, FIELD(Word, actor, 0xf18), 0x64);
        return FIELD(Word, bank, 8 + 4 * slot) == FIELD(Word, bank, 8 + 4 * source) ? source : 0;
    }
    return slot;
}

static unsigned private_motion_slot(Word actor, unsigned slot)
{
    if (slot >= 256) {
        Word resource = FIELD(Word, actor, 0xf04 + 20);
        Word bank = FIELD(Word, resource, 0x64);
        static const unsigned aliases[] = {8, 10, 0};
        static unsigned next_alias;
        /* Native carrier IDs use eight bits. Keep previous poses available to blend. */
        unsigned alias = aliases[next_alias];
        next_alias = (next_alias + 1) % (sizeof(aliases) / sizeof(*aliases));
        FIELD(Word, bank, 8 + 4 * alias) = FIELD(Word, bank, 8 + 4 * slot);
        extended_source[alias] = slot;
        slot = alias;
    }
    return slot;
}

static bool play_private_motion(Word actor, unsigned slot, unsigned *bound_slot)
{
    slot = private_motion_slot(actor, slot);
    if (!play_counter_motion(actor, slot)) return false;
    *bound_slot = slot;
    return true;
}

/* GU runs the action handler before advancing its motion. Sunbreak's
 * end frame is exclusive. Include the local transform rate so we neither
 * display the end pose twice nor advance through a paused game tick. */
static bool blade_exit_due(Word actor, float frame, unsigned end)
{
    return frame + FIELD(float, actor, 0x1c) * cb_segment_step(actor) + .001f >= (float)end;
}

/* GU records and renders the advanced pose after this handler. */
static float cb_next_pose(Word actor, float frame)
{
    return frame + FIELD(float,actor,0x1c) * cb_segment_step(actor);
}

/* Carry only the fraction of this tick past an exclusive cut. A new
 * command owns its own first pose; it never inherits a late key press.
 * A clipped or resumed handler must not advance another complete tick. */
static float cb_splice_carry(Word actor, float frame, unsigned cut)
{
    float step = FIELD(float,actor,0x1c) * cb_segment_step(actor);
    float extra = frame + step - (float)cut;
    return frame < cut && extra > .015625f && extra < step ? extra : 0.f;
}

static bool is_action(Word actor, unsigned group, unsigned action)
{
    return FIELD(uint16_t, actor, ACTION_GROUP) == group && FIELD(uint16_t, actor, ACTION_NO) == action;
}

#ifndef RISE_LS_ITEMS
static unsigned cb_roll_carrier(Word actor, unsigned action);
#endif
static void request_action(Word actor, unsigned group, unsigned action)
{
#ifndef RISE_LS_ITEMS
    if (group==1 && action==6) action=cb_roll_carrier(actor,action);
#endif
    call(0x2ab670, actor, group, action, 0);
}

static void request_native_morph(Word actor, unsigned action)
{
    request_action(actor, 16, action);
    if (is_action(actor, 16, action)) {
        native_morph_actor = actor;
        native_morph_action = action;
    }
}

static void set_blade_form(Word actor, Word sword)
{
    Call set_form = (Call)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x84c);
    set_form(actor, sword, 0, 0);
}

static uint16_t input_heading(Word actor);
static uint16_t action_input_heading(Word actor);
static uint16_t action_input_heading_from(Word actor, uint16_t facing);
static void face_heading(Word actor, uint16_t heading);

enum { BLADE_ENTRY_TURN_FRAMES = 10 };
struct BladeEntryTurn { uint16_t from; int16_t delta; };

static int limit_blade_turn(int turn, int limit)
{
    if (turn > limit) return limit;
    if (turn < -limit) return -limit;
    return turn;
}

static void step_blade_entry_turn(Word actor, struct BladeEntryTurn *turn, float frame)
{
    if (!turn->delta) return;
    float progress = frame / BLADE_ENTRY_TURN_FRAMES;
    if (progress >= 1.f) {
        face_heading(actor, (uint16_t)(turn->from + turn->delta));
        turn->delta = 0;
    } else {
        float weight = progress * progress * (3.f - 2.f * progress);
        face_heading(actor, (uint16_t)(turn->from + (int)(turn->delta * weight)));
    }
}
static void set_main_motion_rate(Word actor, float rate);
static bool begin_wound_release(Word actor);
enum { READY_GUARD_SLOT = 78, READY_SUCCESS_SLOT = 75 };
static bool ready_bound(Word actor);
static bool ready_weapon_joined(Word actor);
static unsigned ready_weapon_motion(Word actor);
static bool airdash_bound(Word actor);
static bool airdash_in_flight(Word actor);
static bool air_follow_bound(Word actor);
static bool air_follow_in_flight(Word actor);
static bool air_weapon_joined(Word actor);
static bool start_air_follow(Word actor, unsigned action, bool from_axe);
static bool ledge_bound(Word actor);
static bool ledge_in_flight(Word actor);
static bool load_bound(Word actor);
static bool load_axe_clip(Word actor);
static bool scroll_bound(Word actor);
static bool scroll_sheathed(Word actor);
static bool scroll_keeps_back_mount(Word actor);
static void request_scroll_field_gait(Word actor,unsigned node,float frame);
#ifndef RISE_LS_ITEMS
static bool cb_field_resume(Word actor,unsigned node,float frame);
#endif
static bool scroll_chord_edge(Word actor);
static bool scroll_chord(Word actor, bool pressed);
enum SilkSkill { SILK_ADVANCE, SILK_DASH, SILK_COUNTER, SILK_HOPPER, SILK_READY };
static enum SilkSkill active_silk;
static bool scroll_menu_open(void);
static bool dash_airborne(Word actor);
static bool wiredash_chain_window(Word actor);
static bool wire_landing_active(Word actor);
static bool wire_landing_wire_window(Word actor);
static bool queue_wiredash_input(Word actor, unsigned kind);
static bool start_wiredash(Word actor, unsigned kind);
#ifdef RISE_LS_ITEMS
static bool medicine_wire_window(Word actor, float anticipation);
static void reserve_medicine_wire(unsigned kind);
#endif
static bool try_wirefall(Word actor);
#ifdef RISE_LS_ITEMS
static void remember_medicine_delta(Word actor, int32_t amount);
#endif
static void update_wiredash(Word actor);
static enum SilkSkill current_skill(unsigned slot);
static unsigned available_bug(void);
static bool silk_motion_available(Word actor, enum SilkSkill skill);
static bool scroll_single_art_edge(unsigned slot);
static void spend_bug(unsigned bug, enum SilkSkill skill);
static bool scroll_waits_for_face(Word actor, unsigned slot);
static bool scroll_selects_saw(Word actor);
static bool scroll_selects_normal_morph(Word actor);
static void switch_book_arts(Word actor, unsigned book);
static bool start_scroll(Word actor);
static void request_drawn_walk(Word actor, bool forward);
static bool roll_draw_bound(Word actor);
static bool resolve_sword_phial(Word actor);
static void arm_pin_axe_hit(Word actor, unsigned work);
static Call original_airdash_shell, original_shell_register;
static bool observes_phial_shells(void)
{
    return original_airdash_shell || original_shell_register;
}
enum PhialProfile {
    PHIAL_NATIVE, PHIAL_HIGH_PRESSURE, PHIAL_SAED_IMPACT, PHIAL_SAED_ELEMENT,
    PHIAL_SAED_COUNTER_IMPACT, PHIAL_SAED_COUNTER_ELEMENT,
    PHIAL_GUARD_IMPACT, PHIAL_GUARD_ELEMENT, PHIAL_PIN_IMPACT, PHIAL_PIN_ELEMENT,
    PHIAL_AIRDASH_IMPACT, PHIAL_AIRDASH_ELEMENT,
    PHIAL_SAED_SLAM, PHIAL_SAED_COUNTER_SLAM,
    PHIAL_AED_IMPACT, PHIAL_AED_ELEMENT, PHIAL_AXE_IMPACT, PHIAL_AXE_ELEMENT,
};
static bool spawn_phial_at(Word actor, const float position[3], enum PhialProfile profile);
static bool show_phial_visual(Word actor, const float at[3], enum PhialProfile profile);
#ifdef CB_RUNTIME_ONLY
static bool start_pin_burst(Word actor,const float at[3],bool elemental);
#endif
static bool play_source_impact_phial(Word actor, Word shell, const float at[3]);
#ifndef RISE_LS_ITEMS
static bool play_source_attached_phial(Word actor, Word shell, bool burst);
#endif
static bool pin_phials_available(void);
static void spawn_positioned_phial(Word actor, float height, float forward, enum PhialProfile profile);
static bool resolve_aed_phial(Word actor, bool counter);
static bool resolve_axe_phial(Word actor);

struct CommandChord {
    unsigned first;
    float left;
};

/* Steam Sunbreak at 60 fps accepted the sword chord at 88 ms and took
 * the single attack at 92 ms. Count simulation steps for the 90 ms window. */
static float command_input_step(Word actor)
{
    /* The input clock is shared across weapons and keeps running through local hitstop. */
    Word system = FIELD(Word, base, 0x2126764);
    float step = system ? FIELD(float, system, 0x68) : 0.f;
    return step > 0.f ? step : FIELD(float, actor, 0x1c);
}

static unsigned recent_chord_press(Word actor, struct CommandChord *chord, unsigned held)
{
    chord->left -= command_input_step(actor);
    if (!(held & chord->first) || chord->left < -0.001f)
        *chord = (struct CommandChord){0};
    return chord->first;
}

static void remember_chord_press(struct CommandChord *chord, unsigned fresh)
{
    if (fresh && !(fresh & (fresh - 1)))
        *chord = (struct CommandChord){fresh, 60.f * .090f};
}

static bool waiting_for_chord(Word actor, const struct CommandChord *chord)
{
    /* Commit a single on the last update that can still accept its partner. */
    return chord->first && chord->left >= command_input_step(actor) - 0.001f;
}

/* Two fresh weapon edges form a pair even if their holds never overlap.
 * Return the first edge so a provisional A burst can be distinguished
 * from a second X+A entered during recoil. Repeats do not renew it. */
static unsigned cb_pair_edges(Word actor, struct CommandChord *chord, unsigned pressed)
{
    const unsigned combo = BUTTON_X | BUTTON_A;
    unsigned fresh = pressed & combo;
    unsigned recent = recent_chord_press(actor,chord,chord->first);
    if (fresh && (fresh | recent) == combo) {
        *chord = (struct CommandChord){0};
        return recent ? recent : combo;
    }
    if (!recent) remember_chord_press(chord,fresh);
    return 0;
}

/* The A that started ZL+A cannot contribute to either new counter. */
struct SilkFollow {
    struct CommandChord chord;
    unsigned attack;
    int16_t turn;
    bool weapon;
};
static struct SilkFollow counter_follow;
static struct BladeEntryTurn counter_follow_turn;
static unsigned counter_success_art;
static Word counter_direct_actor;

static bool counter_success_bound(Word actor)
{
    return actor && actor == counter_actor && counter_phase == COUNTER_SUCCESS &&
        is_action(actor,32,2) && current_blade_slot(actor) == COUNTER_SUCCESS_SLOT;
}

enum { HEADING = 0xfec, STICK_MAGNITUDE = 0x1410 };
#include "cb_routes.inc"
static unsigned cb_ground_press(Word actor);
static void cb_request_walk(Word actor, const struct CbFsmEdge *edge);
static bool cb_can_walk(Word actor);
static unsigned cb_ready_node(const struct CbFsmEdge *end);
static bool cb_finish_form(Word actor,unsigned node,unsigned attack);
static unsigned cb_exit_attack(Word actor,unsigned node,float frame,unsigned length,bool clean);
static bool cb_finish_ready(Word actor,const struct CbFsmEdge *end);
#include "hopper.inc"
#include "roll.inc"
#ifndef RISE_LS_ITEMS
#include "cb_escape.inc"
#endif
enum { ENERGY_BLADE_ACTION = 83, WEAPON_HIT_TARGET = 0x30d0 };
enum ComboMorphCue { MORPH_SWORD_START = 288, MORPH_ED2_NORMAL, MORPH_ED2_COUNTER, MORPH_PRESSURE = 292 };
static void cb_combo_morph(Word actor, unsigned action, unsigned slot, const struct CbFsmEdge *edge);
static bool expansion_enabled(Word actor);
static void arm_guard_link(Word actor, bool perfect);
#include "sword.inc"
#include "expansion_phials.inc"
#include "release.inc"
#include "saw_hit.inc"
#include "axe.inc"
#include "advance.inc"
#include "root_turn.inc"
#include "roll_draw.inc"
#include "morph.inc"
#include "load.inc"
static void read_silk_follow(Word actor, struct SilkFollow *link, unsigned press)
{
    unsigned combo = BUTTON_X | BUTTON_A;
    if (link->attack == combo) return;
    unsigned held = FIELD(uint16_t,actor,HUNTER_HELD);
    /* Use the 90 ms edge timer, including released taps. Never infer a
     * pair from a face button still held through the original Silkbind. */
    unsigned attack = discharge_buttons(actor,&link->chord,press,0);
    if (attack == combo) {
        link->attack = combo;
        link->turn = release_input_turn(actor);
    } else if (attack && !link->attack) {
        link->attack = attack;
        link->weapon = (held & weapon_button()) != 0;
    }
    if (link->attack && (press & weapon_button())) link->weapon = true;
}

#include "ready.inc"
static struct BladeEntryTurn counter_start_turn;
#include "swap.inc"
#include "pin.inc"
#include "phial_hit.inc"
#include "cb_skill_damage.inc"
/* Start on confirmed contact, even before the brace animation binds.
 * Follow-ups share the remaining time and never restart it. */
static bool counter_direct_bound(Word actor);

static bool counter_protected(Word actor)
{
    if (!actor || counter_protection_left <= 0.f) return false;
    if (actor == counter_direct_actor) return counter_direct_bound(actor);
    if (actor != counter_actor) return false;
    if (counter_phase == PREPARE_SUCCESS)
        return FIELD(uint16_t, actor, ACTION_GROUP) == 32;
    if (!is_action(actor, 32, 2)) return false;
    unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
    switch (counter_phase) {
    case COUNTER_SUCCESS: return motion == 0x500 + COUNTER_SUCCESS_SLOT;
    case STRIKE_PREP: return motion == 0x500 + STRIKE_PREP_SLOT;
    case RELEASE_PREP: return motion == 0x500 + RELEASE_PREP_SLOT;
    case SWORD_PREP: return motion == 0x500 + SWORD_PREP_SLOT;
    case SAW_PREP: return motion == 0x500 + SAW_PREP_SLOT;
    default: return false;
    }
}

#include "cb_land.inc"
#include "airdash.inc"
#include "air.inc"
#include "ledge.inc"
#include "roll_follow.inc"
#include "guard.inc"
#include "drawn_walk.inc"
#include "field_gait.inc"
#include "field_dive.inc"
#include "expansion.inc"

/* The direct finisher skips MOT336. Carry only the unused time from
 * that one CPP, never through another action or a shield cancel. */
static bool counter_direct_bound(Word actor)
{
    return (release_active(actor) && release_stage == RELEASE_SAED) ||
           (expansion_bound(actor) && ex.mot == 657);
}

static bool cb_stow_owns_draw(Word actor);

static bool replace_ground_draw(Word actor, Word group, Word action)
{
    /* Accept the same grounded draw requests as the GU command reader. */
    enum RollDraw draw;
    if (group == 1 && action == 1) draw = ROLL_DRAW_READY;
    else if (group == 16 && action == 33) draw = ROLL_DRAW_SWORD;
    else if (group == 16 && action == 0) draw = ROLL_DRAW_AXE;
    else return false;
    if (!combat_active(actor) || !scroll_idle(actor) || (FIELD(uint8_t, actor, DRAWN) & 1) ||
        FIELD(uint8_t, actor, PHYSICS_MODE) != 0 || art_modifier_held() || scroll_menu_open())
        return false;
    /* A native copy of the same tap can mature during the ten-frame
     * running handoff. Only the original timed edge may consume it. */
    if (cb_stow_owns_draw(actor)) return true;
    if (field_gait_bound(actor) && field_safe_ground(actor)) {
        const struct CbFsmEdge *edge = cb_field_draw_edge(field_gait.source,draw == ROLL_DRAW_AXE);
        float frame = FIELD(float,actor,MAIN_FRAME);
        if (cb_open(edge,frame)) {
            if (!cb_due(edge,frame)) {
                cb_field_pending.actor = actor;
                cb_field_pending.edge = edge;
                cb_field_pending.area = FIELD(uint8_t,actor,ROLL_AREA);
                cb_field_pending.frame = frame;
                cb_field_pending.rate = FIELD(float,actor,MAIN_MOTION_RATE);
                if (cb_field_pending.rate <= 0.f) cb_field_pending.rate = 1.f;
                cb_field_pending.carry = false;
                return true;
            }
            cb_field_pending.actor = 0;
            if (cb_draw_in_gait(actor,edge)) return true;
        }
    }
    if (!begin_ground_draw(actor, draw, input_heading(actor))) return false;
    forge_log(1, "[rise-cb] grounded draw %u from native %u:%u", draw, group, action);
    return true;
}

static bool scoped_field_request(Word actor,Word group,Word action,Word param,Call submit,Word *result)
{
    *result=0;
    if (field_dive_owned(actor) && (group == 1 || group == 2)) return true;
#ifndef RISE_LS_ITEMS
    /* A shared-R draw must survive the wait for the pivot's Cmd 22. */
    if (group == 2 && (action <= FIELD_BACKWARD_ACTION || action == FIELD_LIGHT_WALK_ACTION ||
        action == FIELD_GU_ESCAPE_ACTION) && cb_roll_run_bound(actor) &&
        !FIELD(uint8_t,actor,PHYSICS_MODE) && combat_active(actor)) return true;
    if (cb_field_natural_request(actor,group,action,param,submit,result)) return true;
#endif
    if (group == 1 && (action == 6 || action == FIELD_DIVE_ACTION) && field_prepare_dive(actor)) {
        *result = submit(actor, 1, FIELD_DIVE_ACTION, param);
        if (!field_dive_owned(actor)) field_dive.actor = 0;
        return true;
    }
    if (group == 2 && action == FIELD_GU_ESCAPE_ACTION && combat_active(actor) &&
        !(FIELD(uint8_t, actor, DRAWN) & 1) && !FIELD(uint8_t, actor, PHYSICS_MODE) &&
        field_has_escape_motion(actor)) {
        *result=is_action(actor,2,FIELD_DASH_ACTION)?0:submit(actor,2,FIELD_DASH_ACTION,param);
        return true;
    }
    if (((group == 1 && action == 26) || (group == 2 && action == FIELD_STOP_ACTION)) &&
        field_tired_bound(actor) && combat_active(actor) && field_sprint_held() &&
        FIELD(uint16_t, actor, STICK_MAGNITUDE) >= FIELD_STICK_MIN)
        return true;
    if (group == 2 && action == FIELD_LIGHT_WALK_ACTION && !field_allow_light_walk(actor)) return true;
    if (group == 2 && action == FIELD_BACKWARD_ACTION && !(FIELD(uint8_t, actor, DRAWN) & 1) &&
        !FIELD(uint8_t, actor, PHYSICS_MODE) && combat_active(actor) &&
        (is_action(actor, 1, 0) || is_action(actor, 2, FIELD_LIGHT_WALK_ACTION))) {
        unsigned target = field_sprint_held() ? FIELD_DASH_ACTION : FIELD_RUN_ACTION;
        *result=submit(actor, 2, target, 0);
        return true;
    }
    return false;
}

#include "cb_deflect.inc"
#include "cb_ground.inc"

static Word accept_action(Word actor, Word group, Word action, Word param)
{
    Word field_result;
    if(scoped_field_request(actor,group,action,param,original_action,&field_result))return field_result;
    if (radial_owns_input(actor) && combat_active(actor) && (group == 16 ||
        (group == 32 && action <= 2) || (group == 1 && (action == 1 || roll_action(action)))))
        return 0;
    if (counter_ready && cb_idle_swap(actor))
        return 0;
    if (counter_ready && group == 16 && scroll_chord(actor, false)) return 0;
    if (combat_active(actor) && scroll_idle(actor) && art_modifier_held()) {
        bool draw_request = group == 1 && action == 1;
        Word pad = gameplay_pad();
        bool aiming = pad && (FIELD(Word,pad,PAD_HELD) & SETTINGS_MORPH);
        if ((draw_request || group == 16 || group == 32) &&
            (aiming || scroll_chord(actor,false) || scroll_waits_for_face(actor,0) ||
             scroll_waits_for_face(actor,1))) return 0;
    }
    if (dash_bound(actor) && (group == 16 || group == 32 ||
        (group == 1 && dash_airborne(actor) && roll_action(action)))) return 0;
    const struct RollFollowWindows *roll = roll_follow_windows(actor);
    bool sheathe = group == 1 && blade_sheathe_request(action);
    if (expansion_bound(actor) && (group == 16 || group == 32 || sheathe ||
        (group == 1 && roll_action(action)))) return 0;
    if (roll && (group == 16 || group == 32 || (sheathe && roll->sheathe.start) ||
        (cb_roll_bridge(roll->node) && group == 1 && (sheathe || roll_action(action)))))
        return 0;
    if (can_rise_roll(actor) && rise_roll_bound(actor) && roll_slot == ROLL_COMMON_SLOT &&
        (group == 16 || group == 32 || (group == 1 && action == 23))) return 0;
    if (roll_draw_bound(actor) && combat_active(actor) &&
        (group == 16 || (group == 32 && action <= 2) || (group == 1 && roll_action(action)) || sheathe))
        return 0;
    if (scroll_bound(actor) && combat_active(actor) &&
        (group == 16 || group == 32 || (group == 1 && roll_action(action)) || sheathe))
        return 0;
    /* Type 3 can queue a normal weapon move on the same chord as the art. */
    if (counter_ready && group == 16 && (actor == counter_actor || actor == ready_actor) &&
        FIELD(uint16_t, actor, ACTION_GROUP) == 32 && combat_active(actor))
        return 0;
    if (group == 1 && (ready_bound(actor) || (actor == counter_actor &&
        FIELD(uint16_t, actor, ACTION_GROUP) == 32)) &&
        (roll_action(action) || sheathe) && combat_active(actor))
        return 0;
    if (load_bound(actor) && (group == 16 || (group == 1 && roll_action(action)) || sheathe) &&
        combat_active(actor))
        return 0;
    if (air_follow_bound(actor) && combat_active(actor) &&
        (group == 16 || group == 32 || (group == 1 && roll_action(action)) || sheathe))
        return 0;
    if (ledge_bound(actor) && !ledge_in_flight(actor) && combat_active(actor) &&
        (group == 16 || group == 32 || (group == 1 && roll_action(action)) || sheathe))
        return 0;
    /* The donor command reader owns ordinary attacks during these clips. */
    if (group == 16 && action < ENERGY_BLADE_ACTION && combat_active(actor) &&
        (sword_active(actor) || axe_active(actor))) return 0;
    if (axe_active(actor) && saw_buff_active(actor) &&
        (group == 16 || (group == 1 && roll_action(action)) || sheathe) && combat_active(actor))
        return 0;
    if (counter_ready && (actor == hopper_actor || actor == airdash_actor) && group == 16 &&
        is_action(actor, 16, LIMIT_BREAK_ACTION) && combat_active(actor))
        return 0;
    if (counter_ready && actor == advance_actor && group == 16 &&
        is_action(actor, 16, ENERGY_BLADE_ACTION) && combat_active(actor))
        return 0;
    if (group == 16 && action < ENERGY_BLADE_ACTION && morph_active(actor) && combat_active(actor))
        return 0;
    if (morph_recoil_active(actor) && combat_active(actor) &&
        (group == 16 || (group == 1 && roll_action(action)) || sheathe)) return 0;
    /* Let the guard handler resolve its special chord before GU requests
       the ordinary morph/load. The handler clears ownership before dispatch. */
    if (group==16 && action<ENERGY_BLADE_ACTION && guard_link_input(actor) && combat_active(actor))
        return 0;
    if (cb_kan_bound(actor) && combat_active(actor) &&
        (group == 16 || group == 32 || sheathe || (group == 1 && roll_action(action)))) return 0;
    if (cb_roll_run_bound(actor) && (group == 16 || group == 32 ||
        (group == 1 && (action == 1 || roll_action(action))))) return 0;
    if (group == 16 && cb_idle_duplicate(actor,action) && combat_active(actor)) return 0;
    if (cb_ground_entry.actor == actor) cb_ground_entry.actor = 0;
    struct BladeEntryTurn raise = {0};
    if (counter_ready && (group == 16 || group == 32 || group == 1) && combat_active(actor))
        cb_choose_ground(actor,&group,&action,&param,&raise);
    if (group == 1 && roll_action(action) && can_rise_roll(actor)) {
        if (ordinary_guard_bound(actor)) {
            /* GU may dispatch a side roll before the ordinary guard handler runs. */
            prepare_ordinary_guard_roll(actor);
            return original_action(actor, 1, 6, 0);
        }
        bool attack = FIELD(uint16_t, actor, ACTION_GROUP) == 16;
        prepare_rise_roll(actor, attack ? action_input_heading(actor) : input_heading(actor), attack);
#ifndef RISE_LS_ITEMS
        if (action==6 || action==13 || action==14) action=cb_roll_carrier(actor,action);
#endif
    }
    if (counter_ready && replace_ground_draw(actor, group, action)) return 0;

    Word result = original_action(actor, group, action, param);
    if (group == 32 && !action) cb_keep_guard_turn(actor,raise);
    return result;
}

static Word select_art_action(Word actor, Word group, Word action, Word param)
{
    if (field_dive_owned(actor) && field_dive.clip && combat_active(actor)) return 0;
    if (combat_active(actor)) return 0;
    return original_art(actor, group, action, param);
}

static bool native_blade_deflect(Word actor)
{
    bool sword = sword_active(actor) && sword_hit_live && sword_move != SWORD_SHIELD && !sword_buff_active(actor);
    /* Sunbreak tags both element discharges like Shield Thrust and AED/SAED.
     * Keep the native contact result, and skip the separate recoil action. */
    bool axe = axe_active(actor) && axe_hit_live && axe_move != AXE_ELEMENT_ONE &&
        axe_move != AXE_ELEMENT_TWO && !saw_buff_active(actor);
    if (!sword && !axe) return false;

    /* The imported attack bypasses the GU command table. Its recoil row
     * uses selector 57, which accepts these three native contact results. */
    Call contact_result = (Call)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x26c);
    Word result = contact_result(actor, 0, 0, 0);
    if (result != 0 && result != 1 && result != 5) return false;

    unsigned action = sword ? NATIVE_SWORD_DEFLECT : NATIVE_AXE_DEFLECT;
    original_action(actor, 16, action, NATIVE_DEFLECT_PARAM);
    if (!is_action(actor,16,action)) return false;
    cb_arm_kan(actor,action);
    return true;
}

#ifndef RISE_LS_ITEMS
static bool commit_combo_boost(Word actor);
#endif

static Word weapon_update(Word actor, Word b, Word c, Word d)
{
    /* Guard update paid for the handoff frame. Only pay again on the
     * next weapon action tick, not also in the passive update that frame. */
    if (actor == counter_direct_actor && counter_protected(actor))
        counter_protection_left -= cb_passive_step(actor);
#ifndef RISE_LS_ITEMS
    if (commit_combo_boost(actor)) return 0;
#endif
    if (cb_kan_bound(actor) && combat_active(actor)) return cb_update_kan(actor,b,c,d);
    if (expansion_bound(actor) && combat_active(actor)) return expansion_update(actor);
    if (dash_bound(actor) && combat_active(actor)) {
#ifndef RISE_LS_ITEMS
        if (!cb_wire_input_open(actor)) cb_drop_wire_inputs(actor);
#endif
        update_wiredash(actor);
        return 0;
    }
    if (roll_draw_bound(actor) && combat_active(actor)) {
        update_roll_draw(actor);
        return 0;
    }
    if (scroll_bound(actor) && combat_active(actor)) {
        update_scroll(actor);
        return 0;
    }
    if (counter_ready && combat_active(actor)) {
        if (air_follow_bound(actor)) {
            update_air_follow(actor);
            return 0;
        }
        if (FIELD(uint16_t, actor, ACTION_GROUP) == 16 && FIELD(uint8_t, actor, PHYSICS_MODE) == 2 &&
            start_air_follow(actor, FIELD(uint16_t, actor, ACTION_NO), !FIELD(Word, actor, CB_FORM)))
            return 0;
    }
    if (counter_ready && original_morph_equipment && original_morph_placement &&
        (is_action(actor, 16, MORPH_TO_AXE) || is_action(actor, 16, MORPH_TO_SWORD)) &&
        actor != native_morph_actor && combat_active(actor) &&
        contains_morph_motions(actor) && update_morph(actor))
        return 0;
    if (counter_ready && is_action(actor, 16, ENERGY_BLADE_ACTION) && combat_active(actor) &&
        contains_advance_motions(actor) && update_advance(actor))
        return 0;
    if (counter_ready && hopper_ready && is_action(actor, 16, LIMIT_BREAK_ACTION) && combat_active(actor)) {
        if (actor == airdash_actor || (actor != hopper_actor && active_silk == SILK_DASH)) {
            if (update_airdash(actor)) return 0;
        } else if (contains_hopper_motions(actor) && update_hopper(actor)) {
            return 0;
        }
    }
    if (counter_ready && is_action(actor, 16, READY_ART_ACTION) && combat_active(actor) && begin_ready_stance(actor))
        return 0;
    if (counter_ready && original_morph_equipment && original_morph_placement &&
        FIELD(uint16_t, actor, ACTION_GROUP) == 16 && combat_active(actor) && update_ground_release(actor))
        return 0;
    if (counter_ready && original_morph_equipment && original_morph_placement &&
        FIELD(uint16_t, actor, ACTION_GROUP) == 16 && combat_active(actor) &&
        (native_blade_deflect(actor) || update_load(actor) || update_sword(actor) || update_axe(actor)))
        return 0;
    if (!counter_ready || !is_action(actor, 16, HEALING_PHIAL_ACTION) ||
        !combat_active(actor) || !contains_counter_motions(actor))
        return original_weapon(actor, b, c, d);
    counter_started_in_axe = FIELD(Word, actor, CB_FORM) == 0;
    request_action(actor, 32, 0);
    if (!is_action(actor, 32, 0))
        return original_weapon(actor, b, c, d);
    counter_direct_actor = 0;
    counter_protection_left = 0.f;
    counter_actor = actor;
    ++counter_serial;
    counter_phase = PREPARE_GUARD;
    counter_start_turn = cb_take_silk_turn(actor,SILK_COUNTER);
    counter_guard_buffered = false;
    forge_log(1, "[rise-cb] Hunter Art started counter in %s form",
        counter_started_in_axe ? "axe" : "sword");
    return 0;
}

static bool counter_resume_guard(Word actor, float frame, unsigned node)
{
    const struct CbFsmEdge *e = cb_command(node,31);
    if (cb_open(e,frame) && !weapon_commands_suppressed(actor) &&
        (FIELD(uint16_t, actor, HUNTER_HELD) & weapon_button()))
        counter_guard_buffered = true;
    if (!counter_guard_buffered || !cb_due(e,frame)) return false;
    counter_guard_buffered = false;
    counter_actor = 0;
    cb_enter_guard(actor,e);
    return true;
}

static bool counter_follow_swap(Word actor, float frame, unsigned node)
{
    const struct CbFsmEdge *e = cb_command(node,196);
    if (cb_open(e,frame) && scroll_chord(actor, true))
        counter_swap_buffered = true;
    if (!counter_swap_buffered || !cb_due(e,frame)) return false;
    counter_swap_buffered = false;
    if (!start_scroll(actor)) return false;
    counter_actor = 0;
    forge_log(1, "[rise-cb] Counter Peak Performance dispatched Swap at %.1f", (double)frame);
    return true;
}

static Word guard_update(Word actor, Word b, Word c, Word d)
{
#ifndef RISE_LS_ITEMS
    if ((morph_recoil_active(actor) || counter_success_bound(actor) || ready_success_bound(actor)) &&
        commit_combo_boost(actor)) return 0;
#endif
    if (morph_recoil_active(actor) && combat_active(actor)) {
        return update_morph_recoil(actor, b, c, d);
    }
    if (actor == ready_actor && combat_active(actor))
        return update_ready_guard(actor, b, c, d);
    if (!combat_active(actor))
        return original_guard(actor, b, c, d);
    if (actor != counter_actor)
        return update_ordinary_guard(actor, b, c, d);

    if (counter_protection_left > 0.f) counter_protection_left -= cb_passive_step(actor);
    if (counter_phase == PREPARE_GUARD && is_action(actor, 32, 0)) {
        Word result = original_guard(actor, b, c, d);
        unsigned slot = counter_started_in_axe ? AXE_GUARD_SLOT : SWORD_GUARD_SLOT;
        if (is_action(actor, 32, 0) && play_counter_motion(actor, slot)) {
            counter_phase = HOLD_GUARD;
            counter_swap_buffered = false;
            forge_log(1, "[rise-cb] counter guard motion bound");
        } else {
            forge_log(2, "[rise-cb] counter guard could not bind (action=%u motion=%u)",
                FIELD(uint16_t, actor, ACTION_NO), FIELD(uint16_t, actor, MAIN_MOTION));
            counter_actor = 0;
        }
        return result;
    }
    if (counter_phase == PREPARE_SUCCESS) {
        request_action(actor, 32, 2);
        if (!is_action(actor, 32, 2)) {
            counter_actor = 0;
            return original_guard(actor, b, c, d);
        }
        Word result = original_guard(actor, b, c, d);
        /* Keep the successful contact frame while passing from the raised shield
         * into the brace pose, which starts far from an early block pose. */
        if (is_action(actor, 32, 2) && play_blade_motion_blended(actor, COUNTER_SUCCESS_SLOT, 0.f, 1.f, 8)) {
            counter_phase = COUNTER_SUCCESS;
            counter_success_art = NO_ART_SLOT;
            counter_follow = (struct SilkFollow){0};
            counter_swap_buffered = false;
            play_blade_rumble(actor, rumble_guard_saw);
            forge_log(1, "[rise-cb] counter success motion bound");
        } else {
            counter_actor = 0;
        }
        return result;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
    if (counter_phase == HOLD_GUARD) {
        if (is_action(actor,32,0) && motion == 0x500 + (counter_started_in_axe ? AXE_GUARD_SLOT : SWORD_GUARD_SLOT))
            cb_step_route_turn(actor,&counter_start_turn,cb_next_pose(actor,frame));
        if (is_action(actor, 32, 0) && motion == 0x500 + AXE_GUARD_SLOT) {
            if (frame < AXE_GUARD_END) return 0;
            set_blade_form(actor, 1);
            /* ChargeAxe 4488→4489 enters the shared hold at F40. */
            const struct CbFsmEdge *hold = cb_end(4488);
            if (hold && hold->to == 4489 && play_blade_motion(actor,SWORD_GUARD_SLOT,hold->entry,1.f)) return 0;
        }
        if (is_action(actor, 32, 0) && motion == 0x500 + SWORD_GUARD_SLOT && frame < GUARD_WINDOW)
            return 0;
        if (is_action(actor, 32, 0) && motion == 0x500 + SWORD_GUARD_SLOT) {
            request_action(actor, 32, 2);
            if (is_action(actor, 32, 2)) {
                Word result = original_guard(actor, b, c, d);
                if (!play_blade_motion(actor, SWORD_GUARD_SLOT, frame, 1.f))
                    counter_actor = 0;
                else emit_blade_steam_fx(actor,true);
                return result;
            }
        }
    }

    unsigned exit_attack = 0;
    bool natural_end = false;
    if (counter_phase == HOLD_GUARD && is_action(actor, 32, 2) &&
        motion == 0x500 + SWORD_GUARD_SLOT) {
        unsigned node = counter_started_in_axe ? 4489 : 4313;
        if (counter_resume_guard(actor,frame,node)) return 0;
        if (counter_follow_swap(actor,frame,node)) return 0;
        exit_attack = cb_exit_attack(actor,node,frame,SWORD_GUARD_END,
                                     !counter_guard_buffered && !counter_swap_buffered);
        if (frame < SWORD_GUARD_END) return 0;
        natural_end = true;
    }

    if (counter_phase == COUNTER_SUCCESS &&
        motion == 0x500 + COUNTER_SUCCESS_SLOT) {
        if (counter_follow_swap(actor,frame,4315)) return 0;
        unsigned fresh = cb_ground_press(actor);
        if (frame>=10.f && expansion_enabled(actor)) {
            if (scroll_single_art_edge(0)) counter_success_art=0;
            struct HunterArtAction art={0};
            if (frame>=20.f && prepare_hunter_art(actor,&counter_success_art,&art)) {
                counter_actor=0;
                perform_hunter_art(actor,&art);
                return 0;
            }
        }
        if (frame >= 5 && !weapon_commands_suppressed(actor) &&
            (fresh & BUTTON_B) && FIELD(float,actor,ROLL_STAMINA)>=150.f &&
            expansion_enabled(actor)) {
            counter_actor = 0;
            request_rise_roll(actor,action_input_heading(actor));
            return 0;
        }
        unsigned combo = BUTTON_X | BUTTON_A;
        if (weapon_commands_suppressed(actor)) counter_follow = (struct SilkFollow){0};
        else {
            bool open = cb_open(cb_command(4315,4),frame);
            if (open) read_silk_follow(actor,&counter_follow,fresh);
            if (guard_boost_waiting(actor)) return 0;
            unsigned press = counter_follow.attack;
            if (open && waiting_for_chord(actor,&counter_follow.chord)) return 0;
            bool weapon = counter_follow.weapon;
            if (press == BUTTON_A && !weapon && frame < 10.f && expansion_enabled(actor)) return 0;
            int16_t turn = counter_follow.turn;
            counter_follow = (struct SilkFollow){0};
            /* The buffered command can finish its chord wait past F72. */
            const struct CbFsmEdge *branch = cb_command(4315,press == combo ? 4 : press == BUTTON_X ? 2 : 1);
            if (!branch) press = 0;
            if (press == combo && expansion_enabled(actor) && expansion_red(actor)) {
                counter_actor = 0;
                guard_discharge(actor,turn,true,false);
                if (counter_direct_bound(actor)) counter_direct_actor = actor;
                return 0;
            }
            if (press == combo && branch->to == 4317 &&
                play_blade_motion_blended(actor,RELEASE_PREP_SLOT,1.f,1.f,branch->blend)) {
                cb_transform(actor, false);
                counter_phase = RELEASE_PREP;
                set_blade_form(actor, 0);
                return 0;
            }
            if (press == BUTTON_A && !weapon && expansion_enabled(actor) && contains_saw_motions(actor) &&
                play_blade_motion_blended(actor, SAW_PREP_SLOT, 1.f, 1.f, 10)) {
                counter_follow_turn = cb_route_turn(actor,branch);
                cb_transform(actor, false);
                counter_phase = SAW_PREP;
                set_blade_form(actor,0);
                return 0;
            }
            if (press == BUTTON_A && branch->to == 4316 &&
                play_blade_motion_blended(actor,STRIKE_PREP_SLOT,1.f,1.f,branch->blend)) {
                counter_follow_turn = cb_route_turn(actor,branch);
                cb_transform(actor, false);
                counter_phase = STRIKE_PREP;
                set_blade_form(actor, 0);
                return 0;
            }
            if (press == BUTTON_X && branch->to == 4319 && contains_load_motions(actor)) {
                if (weapon && expansion_enabled(actor)) {
                    counter_actor = 0;
                    if (!perfect_charge(actor)) request_action(actor,1,0);
                    return 0;
                }
                if (scroll_selects_saw(actor) && contains_saw_motions(actor) && play_blade_motion_blended(actor, SAW_PREP_SLOT, 1.f, 1.f, 10)) {
                    counter_follow_turn = cb_route_turn(actor,branch);
                    cb_transform(actor, false);
                    counter_phase = SAW_PREP;
                    set_blade_form(actor, 0);
                    return 0;
                }
                if (play_blade_motion_blended(actor, SWORD_PREP_SLOT, 1.f, 1.f, 10)) {
                    counter_follow_turn = cb_route_turn(actor,branch);
                    counter_phase = SWORD_PREP;
                    return 0;
                }
            }
        }
        if (counter_resume_guard(actor,frame,4315)) return 0;
        exit_attack = cb_exit_attack(actor,4315,frame,SUCCESS_END,
                                     !counter_guard_buffered && !counter_swap_buffered && !counter_follow.attack);
        if (frame < SUCCESS_END) return 0;
        natural_end = is_action(actor,32,2);
    }
    if (counter_phase == STRIKE_PREP && motion == 0x500 + STRIKE_PREP_SLOT) {
        cb_step_turn_rate(actor,&counter_follow_turn,cb_next_pose(actor,frame) - 1.f,cb_route_rate(4316));
        if (!blade_exit_due(actor, frame, STRIKE_PREP_END)) return 0;
        counter_actor = 0;
        /* The last pose of MOT 335 matches MOT 119 F21. Continue from
         * there so the shared Axe Smash retains its original hit window. */
        const struct CbFsmEdge *smash = cb_end(4316);
        float carry = cb_splice_carry(actor,frame,STRIKE_PREP_END);
        next_transform_axe(actor,AXE_SMASH,(smash ? smash->entry : STRIKE_FOLLOW_START) + carry);
        if (smash && axe_active(actor) && axe_move == AXE_SMASH) cb_axe_node = smash->to;
        return 0;
    }
    if (counter_phase == RELEASE_PREP && motion == 0x500 + RELEASE_PREP_SLOT) {
        if (!blade_exit_due(actor, frame, RELEASE_PREP_END)) return 0;
        counter_actor = 0;
        if (begin_wound_release(actor)) cb_transform(actor, false);
        else request_action(actor, 16, GROUND_RELEASE_ACTION);
        return 0;
    }
    if (counter_phase == SWORD_PREP && motion == 0x500 + SWORD_PREP_SLOT) {
        cb_step_turn_rate(actor,&counter_follow_turn,cb_next_pose(actor,frame) - 1.f,cb_route_rate(4318));
        /* The live motion layer presents MOT337 F1..37 even though
         * the graph's blend cut says 36. MOT118 resumes at F4. */
        if (!blade_exit_due(actor,frame,38)) return 0;
        counter_actor = 0;
        start_pressure_slash(actor,cb_splice_carry(actor,frame,38));
        if (sword_active(actor) && sword_move == SWORD_PRESSURE && pressure_burst_pending)
            emit_blade_steam_fx(actor, false);
        return 0;
    }
    if (counter_phase == SAW_PREP && motion == 0x500 + SAW_PREP_SLOT) {
        cb_step_turn_rate(actor,&counter_follow_turn,cb_next_pose(actor,frame) - 1.f,cb_route_rate(4320));
        if (!blade_exit_due(actor, frame, 74)) return 0;
        counter_actor = 0;
        /* Steam 4320 -> 4312 skips the winding stroke after a successful block. */
        const struct CbFsmEdge *saw = cb_end(4320);
        next_axe_at(actor,AXE_SAW_CUT,(saw ? saw->entry : 21.f) + cb_splice_carry(actor,frame,74));
        if (saw && axe_active(actor) && axe_move == AXE_SAW_CUT) cb_axe_node = saw->to;
        return 0;
    }
    const struct CbFsmEdge *end = cb_end(counter_phase == COUNTER_SUCCESS ? 4315 :
        counter_started_in_axe ? 4489 : 4313);
    counter_actor = 0;
    if (!natural_end || !cb_finish_form(actor,cb_ready_node(end),exit_attack)) request_action(actor,1,0);
    return 0;
}

static bool counter_window(Word actor)
{
    unsigned motion = FIELD(uint16_t, actor, MAIN_MOTION);
    float frame = FIELD(float, actor, MAIN_FRAME);
    return counter_phase == HOLD_GUARD && is_action(actor, 32, 0) &&
        ((motion == 0x500 + AXE_GUARD_SLOT && frame < AXE_GUARD_END) ||
         (motion == 0x500 + SWORD_GUARD_SLOT && frame < GUARD_WINDOW));
}

static bool cb_guarding(Word actor)
{
    if (discharge_guard_window(actor)) return true;
    if (actor == counter_actor) return counter_window(actor);
    if (actor == ready_actor) return ready_guard_window(actor);
    if (morph_active(actor)) return morph_guard_window(actor);
    if (sword_active(actor)) return sword_guard_window(actor);
    if (roll_draw_bound(actor)) return roll_draw_guard(actor);
    /* Holding guard through native recoil is still continuous. */
    if (FIELD(uint16_t, actor, ACTION_GROUP) != 32) return false;
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    return action < 2 || (action >= 3 && action <= 5 && cb_guard.guarding &&
        (FIELD(uint16_t, actor, HUNTER_HELD) & weapon_button()));
}

static void cb_update_skills(Word actor)
{
    if (counter_direct_actor && (actor != counter_direct_actor || !counter_protected(actor)))
        counter_direct_actor = 0;
    if (!cb_transform_active(actor)) cb_fast.actor = 0;
    cb_guard_tick(actor, actor && cb_guarding(actor), cb_passive_step(actor));
}

static Word guard_eligible(Word actor, Word angle, Word c, Word d)
{
    bool morph = morph_active(actor);
    bool ready = ready_bound(actor);
    bool draw = roll_draw_bound(actor);
    bool discharge = discharge_guard_window(actor);
    if ((discharge || morph || sword_active(actor) || ready || draw) && combat_active(actor)) {
        bool guarding = discharge || (ready ? ready_guard_window(actor) : morph ? morph_guard_window(actor) :
            draw ? roll_draw_guard(actor) : sword_guard_window(actor));
        if (!guarding) return 0;
        unsigned facing = FIELD(uint16_t, actor, HEADING);
        unsigned flags = FIELD(uint16_t, actor, 0x3214);
        if ((uint16_t)(facing - angle + 0x4000u) > 0x8000u || (flags & 0x100)) return 0;
        /* GU 2f2d38/2f2de0. Preserve the GP's own facing, stamina and
           timing rules. Guard Up and its compound skill gate only 0x20. */
        if (!(flags & 0x20)) return 1;
        if (call(0x27b918, actor, 0, 0, 0) == 1)
            return !!call(0x2864e0, actor, 18, 0, 0);
        return call(0x2864c4, actor, 171, 0, 0) || call(0x2864c4, actor, 317, 0, 0);
    }
    if (counter_ready && actor == counter_actor && FIELD(uint16_t, actor, ACTION_GROUP) == 32 &&
        !counter_window(actor) && combat_active(actor))
        return 0;
    return original_guard_eligible(actor, angle, c, d);
}

/* GU 1.4.0 settles sharpness in 2F0670 *after* calling vtable +590.
   Snapshot exactly that contact. Settle in the same call, not at the
   next player update, so neither another guard nor an axe hit is lost. */
struct GuardGrind { Word actor; unsigned before, level; int charge; };
static struct GuardGrind *grinder_scope;
static Call native_guard_cost;
typedef Word (*ChangeSharpness)(Word, int, Word);
static ChangeSharpness native_grinder_change;

/* A normal debit followed by a refund can briefly display Sharpness Down
   and Max Sharpness. Skip only the single guard debit in this stack frame.
   Leave hits, Razor Sharp, item sharpening and all other actors alone. */
static Word guard_sharpness_change(Word actor, int delta, Word flags)
{
    if (grinder_scope && grinder_scope->actor == actor && grinder_scope->level &&
        delta < 0 && delta == grinder_scope->charge && !flags) {
        grinder_scope->charge = 0;
        return 0;
    }
    return native_grinder_change(actor, delta, flags);
}

static Word settle_guard_cost(Word actor, Word b, Word damage, Word flags)
{
    struct GuardGrind scope = {.actor = actor};
    struct GuardGrind *outer = grinder_scope;
    grinder_scope = &scope;
    Word result = native_guard_cost(actor, b, damage, flags);
    grinder_scope = outer;
    if (result && scope.level) {
        unsigned after = FIELD(Word, actor, 0x2774);
        unsigned add = cb_grinder_delta(scope.level, scope.before, after, FIELD(Word, actor, 0x2778));
        if (add) call(0x2ad288, actor, add, 0, 0);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] Grinder lv %u sharp %u -> %u -> %u / %u",
                  scope.level, scope.before, after, FIELD(Word, actor, 0x2774), FIELD(Word, actor, 0x2778));
#endif
    }
    return result;
}

static Word guard_contact(Word actor, Word kind, Word hit, Word damage)
{
    bool rise_guard = counter_ready && kind <= 2 && combat_active(actor);
    bool can_counter = rise_guard && actor == counter_actor && counter_window(actor);
    bool can_ready = rise_guard && ready_guard_window(actor);
    bool morph_guard = rise_guard && morph_active(actor) && morph_guard_window(actor);
    bool sword_morph_guard = morph_guard &&
        (morph_slot == MORPH_ED2_COUNTER || morph_slot == MORPH_SWORD_MAIN_SLOT);
    bool sword_guard = rise_guard && sword_active(actor) && sword_guard_window(actor);
    bool draw_guard = rise_guard && roll_draw_guard(actor);
    bool discharge_gp = rise_guard && discharge_guard_window(actor);
    bool landed_gp = discharge_gp && air_follow_bound(actor);
    /* GU can separate the axe before the first recoil pose is bound. */
    unsigned discharge_parts = discharge_gp ?
        capture_mount_models(actor, morph_recoil.discharge_model, true) : 0;
#ifdef RISE_CB_TRACE_FEEDBACK
    unsigned discharge_slot = discharge_gp ? current_blade_slot(actor) : 0;
    float discharge_frame = discharge_gp ? FIELD(float, actor, MAIN_FRAME) : 0.f;
#endif
    bool ordinary_block = rise_guard && actor != counter_actor && actor != ready_actor &&
        FIELD(uint16_t, actor, ACTION_GROUP) == 32;
    bool precise = ordinary_block && ordinary_guard_bound(actor) && current_blade_slot(actor) == 343 &&
        FIELD(float, actor, MAIN_FRAME) < 16.f && expansion_enabled(actor);
    bool just_candidate = discharge_gp || can_counter || can_ready || morph_guard || sword_guard || draw_guard ||
        (ordinary_block && FIELD(uint16_t, actor, ACTION_NO) < 2);
    bool guard_burst = original_native_guard_phial && !can_counter && (discharge_gp || can_ready || morph_guard || sword_guard || draw_guard) &&
        FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f;
    /* Guard recoil replaces the move before the guard shell is born.
       Preserve its attack flag, not merely the fact it was a GP. */
    unsigned guard_morph = guard_burst ? cb_transform_power_level(actor) : 0;
    bool boost_guard = morph_guard && morph_load_guard && morph_slot == MORPH_BOOST_AXE;
    bool axe_guard = boost_guard || (morph_guard && morph_load_guard && morph_slot == MORPH_SWORD_MAIN_SLOT &&
        FIELD(float, actor, MAIN_FRAME) <= BOOST_GUARD_LAST);
    uint16_t heading = guard_burst || axe_guard ? FIELD(uint16_t, actor, HEADING) : 0;
    /* MHGU 1.4.0 +0x11ddd48 branches away from normal recoil when
       +0x3340 bit 5 survives into light/medium guard settlement. Consume
       that bit BEFORE GU selects its path. Keep native chip, stamina and
       reaction strength. Never touch a missed GP or an ordinary guard. */
    bool counter_gp = morph_guard && !morph_standard;
    if (counter_gp || discharge_gp) FIELD(Word, actor, DISCHARGE_FLAGS) &= ~0x20u;
    if (counter_gp) {
        morph_buffer = 0;
        morph_link = (struct InputLink){0};
        morph_art_slot = NO_ART_SLOT;
    }
    /* Check incoming damage before GU applies guard reduction. A fully
       absorbed hit is eligible, a non-damaging packet is not. */
    if (rise_guard && grinder_scope && grinder_scope->actor == actor && damage && FIELD(int, damage, 0) > 0) {
        grinder_scope->level = cb_skill_level(CB_DEFENSE_GRINDER);
        grinder_scope->before = FIELD(Word, actor, 0x2774);
#ifdef RISE_CB_TRACE_FEEDBACK
        if (grinder_scope->level)
            forge_log(1, "[rise-cb] guard cost kind %u GP %u CPP %u incoming %d", kind,
                      morph_guard || discharge_gp, can_counter, damage ? FIELD(int, damage, 0) : -1);
#endif
    }
    /* Capture stock before native contact and before CPP fills missing phials. */
    unsigned cpp_cap = can_counter ? expansion_capacity(actor) : 0;
    bool cpp_full = cpp_cap && expansion_count(actor) == cpp_cap;
    Word result = original_contact(actor, can_counter ? 0 : kind, hit, damage);
    unsigned reaction = FIELD(uint16_t, actor, ACTION_GROUP) == 32 ? FIELD(uint16_t, actor, ACTION_NO) : 0;
    if (can_ready && reaction) {
        /* Only light knockback keeps Ready Stance (MOT183). The
           training trace shows 170 -> 421 on medium blocks. */
        if (reaction == 3) {
            ready_phase = READY_HIT;
            forge_log(1, "[rise-cb] Ready Stance accepted guard reaction %u", reaction);
        } else if (reaction == 4 || reaction == 5) {
            set_blade_form(actor, 1);
            ready_actor = 0;
            forge_log(1, "[rise-cb] Ready Stance took guard recoil %u", reaction);
        }
    }
    if (discharge_gp) {
        /* Only retire the interrupted action. The slam queue owns its
           original origin, facing and counter profile until the last child. */
        if (landed_gp ? air_follow_bound(actor) : release_active(actor)) {
            FIELD(Word, actor, DISCHARGE_FLAGS) &= ~0x20u;
            request_action(actor, 32, 3 + kind);
            reaction = is_action(actor, 32, 3 + kind) ? 3 + kind : 0;
        }
        if (reaction >= 3 && reaction <= 5) {
            if (landed_gp) finish_air(actor);
            else {
                close_release_hit(actor);
                release_actor = 0;
                release_cancel = 0;
                release_art = NO_ART_SLOT;
                release_evade = false;
            }
            if (!FIELD(Word, actor, CB_FORM)) set_blade_form(actor, 1);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] Discharge GP slot %u F%.2f air %u kind %u reaction %u bottles %u",
                discharge_slot, (double)discharge_frame, landed_gp, kind, reaction,
                FIELD(uint8_t, actor, LOADED_PHIALS));
#endif
        }
    }
    if (morph_guard) {
        /* GU's GP bit can leave light/medium contacts in the attack action.
           Only complete that missing transition after native guard settlement. */
        if (counter_gp && is_action(actor, 16, morph_action)) {
            FIELD(Word, actor, DISCHARGE_FLAGS) &= ~0x20u;
            request_action(actor, 32, 3 + kind);
            reaction = is_action(actor, 32, 3 + kind) ? 3 + kind : 0;
        }
        if (counter_gp && reaction >= 3 && reaction <= 5) {
            if (!boost_guard && !FIELD(Word, actor, CB_FORM)) set_blade_form(actor, 1);
#ifdef RISE_CB_TRACE_FEEDBACK
            forge_log(1, "[rise-cb] GP stop slot %u kind %u reaction %u form %u",
                morph_slot, kind, reaction, FIELD(Word, actor, CB_FORM));
#endif
        }
        close_morph_hit(actor);
        morph_actor = 0;
    }
    if (reaction >= 3 && reaction <= 5) {
        reset_guard_boost(actor);
        if (guard_link.actor == actor) guard_link.actor = 0;
        if (just_candidate) cb_just_guard(actor);
    }
    /* Preserve GU's original settlement, then replace only the confirmed
       guard recoil. The new shell takes the place of the red shield burst. */
    /* EX40 driver.exit: a confirmed S/M/L GP can leave before ReloadTrg.
       Plain Weapon+A and unrelated interrupts have no such transaction. */
    if (boost_guard && reaction >= 3 && reaction <= 5) commit_axe_load(actor);
    if (axe_guard && reaction >= 3 && reaction <= 5 && expansion_start(actor,axe_gp_motion(actor))) {
        ex.guard_counter = true;
        ex.boost_gp = boost_guard;
        set_saw_buff(actor);
        if (original_native_guard_phial || !expansion_red(actor))
            spawn_guard_phial(actor,heading,guard_morph);
        play_blade_rumble(actor,rumble_guard_saw);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] axe guard counter reaction %u bottles %u",reaction,expansion_count(actor));
#endif
        if (grinder_scope && grinder_scope->actor == actor && grinder_scope->level)
            grinder_scope->charge = kind == 2 ? -10 : kind == 1 ? -2 : -1;
        return result;
    }
    if (precise && reaction >= 3 && reaction <= 5 && expansion_start(actor, 630)) {
        ordinary_guard.actor = 0;
        morph_recoil.actor = 0;
        return result;
    }
    bool ready_recoil = can_ready && (reaction == 4 || reaction == 5);
    if (discharge_gp || ordinary_block || morph_guard || sword_guard || draw_guard || ready_recoil)
        bind_guard_recoil(actor, counter_gp || discharge_gp,
            discharge_gp || morph_guard || sword_guard || draw_guard, discharge_gp ? 10 :
            ready_recoil || sword_morph_guard ? 8 : 0);
    else if (morph_recoil.actor == actor) morph_recoil.actor = 0;
    if (discharge_gp && morph_recoil.actor == actor)
        morph_recoil.discharge_parts = discharge_parts;
    if (guard_burst && reaction >= 3 && reaction <= (can_ready ? 4u : 5u))
        spawn_guard_phial(actor, heading, guard_morph);
    if (can_counter && reaction >= 3 && reaction <= 5) {
        set_blade_form(actor, 1);
        cpp_stock_full=cpp_full;
        if (cpp_full) grant_boost_energy(actor);
        else change_phials(actor, expansion_capacity(actor));
        counter_direct_actor = 0;
        counter_protection_left = 45.f;
        counter_phase = PREPARE_SUCCESS;
        forge_log(1, "[rise-cb] native guard contact %s", cpp_full ? "full stock: sword energy" : "filled phials");
    }
    if (rise_guard && grinder_scope && grinder_scope->actor == actor && grinder_scope->level)
        grinder_scope->charge = kind == 2 ? -10 : kind == 1 ? -2 : -1;
    return result;
}

static void rollback_counter_slots(unsigned count)
{
    while (count) {
        CounterPatch *patch = &counter_patches[--count];
        if (patch->address) {
            forge_patch_disable(patch);
            forge_patch_destroy(patch);
        }
    }
}

static void install_counter(void)
{
    const struct { Word slot, function; Call detour; Call *original; } hooks[] = {
        {0x2f8, 0x2ab670, accept_action, &original_action},
        {0x31c, 0x2e5810, update_ground_movement, &original_movement},
        {0x320, 0x2b8178, weapon_update, &original_weapon},
        {0x33c, 0x2c8110, ledge_update, &original_ledge},
        {0x328, 0x2c4eec, guard_update, &original_guard},
        {0x354, 0x2acb60, select_art_action, &original_art},
        {0x590, 0x11ddd34, guard_contact, &original_contact},
    };
    const Word eligible = 0x2f2ba0;
    /* The SDK hooks GU's shared guard probe before the first onUpdate.
       Chain through Forge only when the untouched instructions match GU. */
    Word first = FIELD(Word, base, eligible), second = FIELD(Word, base, eligible + 4);
    bool stock = first == 0xe92d41f0 && second == 0xe1a04000;
    bool chained = first == 0xe51ff004 && second && !(second & 3) &&
        FIELD(Word, base, eligible + 8) == 0xe30103c4 &&
        FIELD(Word, base, eligible + 12) == 0xe1a08001;
    if (!stock && !chained) {
        forge_log(3, "[rise-cb] counter skipped because the guard eligibility entry differs");
        return;
    }
    Word vtable = base + CHARGE_BLADE_VTABLE;
    for (unsigned i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i) {
        Word address = FIELD(Word, vtable, hooks[i].slot);
        if (address != base + hooks[i].function) {
            forge_log(3, "[rise-cb] counter skipped because a Charge Blade slot differs: %x", hooks[i].slot);
            return;
        }
        *hooks[i].original = (Call)(uintptr_t)address;
    }
    for (unsigned i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i) {
        Word address = vtable + hooks[i].slot;
        counter_patches[i] = forge_patch_create((void *)(uintptr_t)address, &hooks[i].detour, 4, 0);
        if (counter_patches[i].address)
            forge_patch_enable(&counter_patches[i]);
        if (FIELD(Word, address, 0) != (Word)(uintptr_t)hooks[i].detour) {
            rollback_counter_slots(i + 1);
            forge_log(3, "[rise-cb] failed to bind Charge Blade slot %x", hooks[i].slot);
            return;
        }
    }
    forge_hook_create((void *)(uintptr_t)(base + eligible), (void *)guard_eligible,
        (void **)&original_guard_eligible);
    counter_ready = original_guard_eligible != 0;
    if (!counter_ready) {
        rollback_counter_slots(sizeof(hooks) / sizeof(*hooks));
        forge_log(3, "[rise-cb] guard hook failed, restored Charge Blade slots");
        return;
    }
    const Word cost = 0x2f0670;
    if (morph_weapon_entry(cost, 0xe92d4bf0, 0xe1a06003) &&
        FIELD(Word, base, cost + 8) == 0xe3a07000 && FIELD(Word, base, cost + 12) == 0xe1a05002)
        forge_hook_create((void *)(uintptr_t)(base + cost), (void *)settle_guard_cost,
                          (void **)&native_guard_cost);
    if (!native_guard_cost) forge_log(3, "[rise-cb] Defense Grinder unavailable on this guard entry");
    else if (morph_weapon_entry(0x2ad288, 0xe92d48f0, 0xe1a06002) &&
             FIELD(Word, base, 0x2ad290) == 0xe1a05001 && FIELD(Word, base, 0x2ad294) == 0xe1a04000)
        forge_hook_create((void *)(uintptr_t)(base + 0x2ad288), (void *)guard_sharpness_change,
                          (void **)&native_grinder_change);
    forge_log(1, "[rise-cb] counter callbacks ready (guard %s)", chained ? "chained" : "stock");
}

