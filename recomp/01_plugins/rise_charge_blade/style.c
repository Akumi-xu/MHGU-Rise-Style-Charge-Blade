#include <stdbool.h>
#include <stdint.h>
#ifdef CB_RUNTIME_ONLY
#include "relink_native_pilot/standalone/names.h"
#endif
#ifndef CB_RUNTIME_VERSION
#define CB_RUNTIME_VERSION "dev"
#endif

typedef uint32_t Word;
typedef Word (*Call)(Word, Word, Word, Word);
typedef struct { uint16_t major, minor, patch; char name[64]; } PluginInitParam;
typedef struct { void *target, *detour, *original, *context; void **cell; bool has_context; } Hook;
extern Word forge_mem_getMainTextAddr(void);
extern Hook forge_hook_create(void *, void *, void **);
extern void forge_log(int, const char *, ...);
extern bool forge_fs_mountSaveData(void);
extern void forge_fs_unmountSaveData(void);
extern bool forge_graphics_isMenuOpen(void);
extern void *fopen(const char *, const char *);
extern Word fread(void *, Word, Word, void *);
extern Word fwrite(const void *, Word, Word, void *);
extern int fclose(void *);

#define EXPORT __attribute__((visibility("default")))
#define FIELD(type, object, offset) (*(type *)(uintptr_t)((object) + (offset)))

enum {
    EQUIP_BOX = 0x1856fe8, PLAYER_MANAGER = 0x1885b58, LOCAL_ACTOR = 0x2772c4,
    PLAYER_RECORD = 0x275a30, EQUIP_RECORD = 0x13c4, WEAPON_KIND = 1236,
    NATIVE_STYLE = 1241, CHARGE_BLADE = 14, CHARGE_BLADE_VTABLE = 0x1750d20,
    MENU_PAD = 0x188c670, PRESSED = 0x6bfc, ACCEPT = 0x2000, SETTINGS = 0x1000,
    SETTINGS_MORPH = 0x800,
    SETTINGS_BOOK_LEFT = 0x100, SETTINGS_BOOK_RIGHT = 0x200,
    STOCK_STYLES = 6, EXTRA_STYLE_NODE = 0x4e, GUILD_NODE = 7,
    SETS = 254028, SET_SIZE = 136, SET_COUNT = 40, SET_EQUIPMENT = 42,
    SELECTED_TAG = 98, SET_NATIVE_STYLE = 130, SET_TAG = 135,
    RISE_TAG = 0x4342, RISE_SAW_TAG = 0x5342,
    RISE_SET = 0x43, RISE_SAW_SET = 0x53, WORLD_TAG = 0x574c,
    RISE_PIN_RED = 1, RISE_PIN_BLUE = 4, RISE_BLUE_SAME = 8,
    RISE_MORPH_RED = 16, RISE_MORPH_BLUE = 32,
    RISE_BOOK_FLAGS = RISE_PIN_RED | RISE_PIN_BLUE | RISE_BLUE_SAME | RISE_MORPH_RED | RISE_MORPH_BLUE,
    RISE_SET_PIN_RED = 0x20, RISE_SET_PIN_BLUE = 0x80,
    RISE_BOOK_SET = 0x80, RISE_BOOK_SET_MASK = 0xc0,
    WIREBUG_COUNT = 3,
};

#ifdef CB_RELINK_PILOT
#include "relink_native_pilot/protocol.h"
// Zero until the matching Runtime Mod binds. The normal release has no slot.
EXPORT volatile Word cb_relink_v1[12] = { CB_LINK_TAG, 0 };
static Word cb_native(Word op, Word actor, Word a, Word b)
{
    Word entry=cb_relink_v1[1];
    return entry ? ((Call)(uintptr_t)entry)(op,actor,a,b) : CB_UNHANDLED;
}
#endif

static Word base, style_box, preview_label;
static unsigned rise_row = STOCK_STYLES;
#ifdef RISE_LS_ITEMS
extern unsigned ml_ls_item_control(void);
#define rise_control_mode ml_ls_item_control
#endif
static unsigned preview_slot;
static bool attempted, installed, pending_choice;
static Call native_open, native_tick, native_description, native_status_large, native_status_small;
static Call native_reset, native_register, native_apply, native_clear, native_swap;
static Call native_preview, native_preview_label;
static bool book_slide_enabled(Word actor);
static bool book_reload_thrust(Word actor);

static Word call(Word offset, Word a, Word b, Word c, Word d)
{
    return ((Call)(uintptr_t)(base + offset))(a, b, c, d);
}

static Word current_box(void) { return FIELD(Word, base, EQUIP_BOX); }
static Word set_row(Word box, unsigned slot) { return box + SETS + slot * SET_SIZE; }
static Word local_record(void)
{
    Word manager = FIELD(Word, base, PLAYER_MANAGER);
    return manager ? call(PLAYER_RECORD, manager, 0, 0, 0) : 0;
}

static bool is_charge_blade(Word record)
{
    return record && FIELD(uint8_t, record, WEAPON_KIND) == CHARGE_BLADE;
}

static uint16_t current_tag(void)
{
    Word box = current_box();
    return box ? FIELD(uint16_t, set_row(box, 0), SELECTED_TAG) : 0;
}

static bool is_rise_tag(uint16_t tag)
{
    tag &= ~RISE_BOOK_FLAGS;
    return tag == RISE_TAG || tag == RISE_SAW_TAG;
}

static bool rise_tag_selects_saw(uint16_t tag, unsigned book)
{
    bool red = (tag & ~RISE_BOOK_FLAGS) == RISE_SAW_TAG;
    return red != (book && !(tag & RISE_BLUE_SAME));
}

/* Row 0 used to hold both weapons' selections. LS reads its new row 1
 * as well as legacy row 0. Nothing is moved while browsing or cancelling. */
static bool cb_choice_available(Word box)
{
    if (!box) return false;
    uint16_t current = FIELD(uint16_t, set_row(box, 0), SELECTED_TAG);
    if (current != WORLD_TAG) return !current || is_rise_tag(current);
    uint16_t ls = FIELD(uint16_t, set_row(box, 1), SELECTED_TAG);
    return !ls || ls == WORLD_TAG;
}

static void select_style(uint16_t selected)
{
    Word box = current_box();
    if (!box) return;
    uint16_t *tag = &FIELD(uint16_t, set_row(box, 0), SELECTED_TAG);
    if (is_rise_tag(selected)) {
        /* Check again for set recall and for a change since the menu opened. */
        if (!cb_choice_available(box)) return;
        if (*tag == WORLD_TAG)
            FIELD(uint16_t, set_row(box, 1), SELECTED_TAG) = WORLD_TAG;
        *tag = selected;
    } else if (!selected && is_rise_tag(*tag))
        *tag = 0;
}

static uint16_t set_selected(unsigned slot)
{
    Word box = current_box();
    if (!box || slot >= SET_COUNT) return 0;
    Word row = set_row(box, slot);
    if (FIELD(uint8_t, row, SET_NATIVE_STYLE)) return 0;
    uint8_t tag = FIELD(uint8_t, row, SET_TAG);
    if ((tag & RISE_BOOK_SET_MASK) == RISE_BOOK_SET)
        return (tag & 32 ? RISE_SAW_TAG : RISE_TAG) | (tag & 1) | ((tag & 0x1e) << 1);
    unsigned style = tag & ~(RISE_SET_PIN_RED | RISE_SET_PIN_BLUE);
    if (style != RISE_SET && style != RISE_SAW_SET) return 0;
    return (style << 8) | 0x42 | (tag & RISE_SET_PIN_RED ? RISE_PIN_RED : 0) |
        (tag & RISE_SET_PIN_BLUE ? RISE_PIN_BLUE : 0);
}

static void mark_set(Word row, uint16_t selected)
{
    uint8_t *tag = &FIELD(uint8_t, row, SET_TAG);
    unsigned style = *tag & ~(RISE_SET_PIN_RED | RISE_SET_PIN_BLUE);
    if (is_rise_tag(selected)) {
        unsigned flags = selected & RISE_BOOK_FLAGS;
        *tag = RISE_BOOK_SET | (rise_tag_selects_saw(selected, 0) ? 32 : 0) | (flags & 1) | ((flags & 0x3c) >> 1);
    } else if (style == RISE_SET || style == RISE_SAW_SET || (*tag & RISE_BOOK_SET_MASK) == RISE_BOOK_SET) {
        *tag = 0;
    }
}

static Word reset_box(Word box, Word b, Word c, Word d)
{
    Word result = native_reset(box, b, c, d);
    if (installed && box && box == current_box()) {
        select_style(0);
        for (unsigned slot = 0; slot < SET_COUNT; ++slot)
            mark_set(set_row(box, slot), 0);
    }
    return result;
}

static Word register_set(Word box, Word slot, Word c, Word d)
{
    Word result = native_register(box, slot, c, d);
    if (installed && result == 1 && box == current_box() && slot < SET_COUNT) {
        Word row = set_row(box, slot);
        mark_set(row, FIELD(uint8_t, row, SET_NATIVE_STYLE) == 0 &&
            is_charge_blade(local_record()) ? current_tag() : 0);
    }
    return result;
}

static Word apply_set(Word box, Word slot, Word c, Word d)
{
    bool applies = false;
    uint16_t selected = 0;
    if (installed && box && box == current_box() && slot < SET_COUNT) {
        const uint16_t *ids = &FIELD(uint16_t, set_row(box, slot), SET_EQUIPMENT);
        for (unsigned i = 0; i < 7; ++i) {
            if (ids[i] != UINT16_MAX) {
                Word manager = FIELD(Word, base, PLAYER_MANAGER);
                applies = manager && call(LOCAL_ACTOR, manager, 0, 0, 0);
                break;
            }
        }
        selected = set_selected(slot);
    }
    Word result = native_apply(box, slot, c, d);
    if (applies)
        select_style(is_charge_blade(local_record()) ? selected : 0);
    return result;
}

static Word clear_set(Word box, Word slot, Word c, Word d)
{
    Word result = native_clear(box, slot, c, d);
    if (installed && box == current_box() && slot < SET_COUNT)
        mark_set(set_row(box, slot), 0);
    return result;
}

static Word swap_sets(Word box, Word category, Word left, Word right)
{
    bool tracked = installed && box == current_box() && !category && left < SET_COUNT && right < SET_COUNT;
    uint16_t left_rise = tracked ? set_selected(left) : 0;
    uint16_t right_rise = tracked ? set_selected(right) : 0;
    Word result = native_swap(box, category, left, right);
    if (left_rise || right_rise) {
        mark_set(set_row(box, left), right_rise);
        mark_set(set_row(box, right), left_rise);
    }
    return result;
}

static void set_text(Word ui, Word node, Word part, const char *text)
{
    call(0x56ea08, ui, node, part, (Word)(uintptr_t)text);
}

/* GU copies the saved text language to sGUI + 0x24. Match the Long Sword
 * menu on both Chinese locales and use English for the other GU languages. */
static bool cb_menu_english(void)
{
    Word cell = FIELD(Word, base, 0x1838eb8);
    Word gui = cell ? FIELD(Word, cell, 0) : 0;
    Word language = gui ? FIELD(Word, gui, 0x24) : 7;
    return language != 7 && language != 8;
}

#define CB_TEXT(zh, en) (cb_menu_english() ? (en) : (zh))
#define style_name CB_TEXT("凌光风格", "Radiant Ascension")

static unsigned rise_style_node(void)
{
    return EXTRA_STYLE_NODE + rise_row - STOCK_STYLES;
}

static void label_current(Word menu)
{
    bool guild = FIELD(Word, menu, 104) == 0;
    uint16_t tag = current_tag();
    bool selected = is_rise_tag(tag);
    call(0x56e530, menu, rise_style_node(), 1, guild && selected);
    if (!guild || (!selected && tag != WORLD_TAG)) return;
    if (rise_row > STOCK_STYLES && selected)
        call(0x56e530, menu, EXTRA_STYLE_NODE, 1, 0);
    call(0x56e530, menu, GUILD_NODE, 1, !selected);
    set_text(menu, 0x55, 1, selected ? style_name : CB_TEXT("公会风格", "Guild Style"));
}

static void refresh_list(Word box, bool restore_selection)
{
    Word menu = FIELD(Word, box, 4);
    Word list = FIELD(Word, menu, 88);
    Word cursor = box + 12;
    uint8_t row = FIELD(uint8_t, cursor, 13);
    call(0x54edec, cursor, rise_row + 1, 1, 0);
    if (rise_row > STOCK_STYLES) call(0x54ee34, cursor, rise_row + 1, 3, 0);
    bool selected = FIELD(Word, menu, 104) == 0 && is_rise_tag(current_tag());
    if (restore_selection && selected)
        row = rise_row;
    else if (restore_selection && row == rise_row)
        row = 0;  /* The chained World menu maps its extra row to Guild. */
    FIELD(uint8_t, cursor, 13) = row;
    call(0x5c5500, list, rise_row + 1, 0, 0);
    set_text(menu, rise_style_node(), 2, style_name);
    label_current(menu);
    /* SDK has already drawn its own details. GU has only six style records. */
    if (rise_row == STOCK_STYLES || row != STOCK_STYLES)
        call(0x548e24, box, 0, 0, 0);
}

static bool shows_rise(Word record)
{
    return is_charge_blade(record) && record == local_record() &&
        FIELD(uint8_t, record, NATIVE_STYLE) == 0 && is_rise_tag(current_tag());
}

static bool combat_active(Word actor)
{
#ifdef RISE_LS_ITEMS
    extern unsigned ml_ls_item_active(Word actor);
    return actor && ml_ls_item_active(actor);
#else
    if (!installed || !actor || !is_rise_tag(current_tag()) ||
        FIELD(Word, actor, 0) != base + CHARGE_BLADE_VTABLE || FIELD(Word, actor, 0x13c8) != 0)
        return false;
    Word manager = FIELD(Word, base, PLAYER_MANAGER);
    Word equip = FIELD(Word, actor, EQUIP_RECORD);
    return manager && actor == call(LOCAL_ACTOR, manager, 0, 0, 0) && is_charge_blade(equip) &&
        FIELD(uint8_t, equip, NATIVE_STYLE) == 0 && FIELD(int16_t, actor, 0x13d6) > 0;
#endif
}

/* forge_onUpdate owns passive clocks even when GU skips weapon actions.
 * Use simulation time only. A stalled or invalid sample cannot create debt. */
static float cb_passive_step(Word actor)
{
    float step = actor ? FIELD(float, actor, 0x1c) : 0.f;
    return step > 0.f && step < 30.f ? step : 0.f;
}

static void emit_blade_steam_fx(Word actor, bool counter_timeout);
#include "cb_skill_ids.h"
static unsigned cb_skill_level(enum CbSkill skill);
#ifdef CB_TRACE_FSM
static void obs_line(Word,char,unsigned,unsigned,float);
#endif
#include "counter.inc"
#include "books.inc"
#include "redirection.inc"
#include "expansion_camera.inc"
#ifdef RISE_LS_ITEMS
#include "rise_item_bindings.inc"
#endif
#include "wiredash.inc"
#include "field_slope.inc"
#include "running.inc"
#ifdef RISE_LS_ITEMS
#include "medicine.inc"
#include "radial.inc"
#else
#define RADIAL_PAGES 4
#include "radial_profiles.inc"
#include "pose_link.inc"
#include "style_ground.inc"
#endif
#ifndef RISE_LS_ITEMS
#include "cb_field_land.inc"
#include "sheathe.inc"
#include "controls.inc"
#include "cb_recovery.inc"
#include "manual_mount.inc"
#include "wire_fx.inc"
#include "wire_line.inc"
#include "pin_sparks.inc"
#include "counter_wire_line.inc"
#include "counter_wire_bursts.inc"
#include "ready_wire_line.inc"
#include "ascendance_scene.inc"
#include "discharge_wire.inc"
#include "weapon_audio.inc"
#ifdef CB_EXPANSION_MOUNTS
_Static_assert(CB_HAS_RECORDED_SOUND && RISE_CB_SOURCE_PHIAL_AUDIO,
               "Rebuild expansion with --local-source-feedback --recorded-audio-steam RISE_DIR");
#endif
#include "charge_hud.inc"
#endif

typedef struct { float x, y; } Vec2;
#include "../rise_shared_wire/hud_editor.inc"
#include "../rise_shared_wire/hint_settings.inc"
#include "book_menu.inc"
#include "../rise_shared_wire/scroll_hud.inc"
#ifdef RISE_CB_METER
#include "charge_hud_draw.inc"
#endif
#ifdef RISE_LS_ITEMS
#include "rise_item_runtime.inc"
#else
static Word status_large(Word ui, Word record, Word detail, Word d)
{
    Word result = native_status_large(ui, record, detail, d);
    if (installed && shows_rise(record)) {
        set_text(ui, 0x5c, 1, style_name);
        Word cursor = FIELD(Word, ui, 80);
        if (detail && cursor && FIELD(uint8_t, cursor, 13) == 0) {
            set_text(ui, 0x14, 1, style_name);
            set_text(ui, 0x14, 2, CB_TEXT("盾斧专用。可在装备箱切回原版风格。",
                "Charge Blade only. Change styles at the Item Box."));
        }
    }
    return result;
}

static Word status_small(Word ui, Word b, Word c, Word d)
{
    Word result = native_status_small(ui, b, c, d);
    if (installed && shows_rise(FIELD(Word, ui, 76)))
        set_text(ui, 0x69, 2, style_name);
    return result;
}

static Word preview_set(Word panel, Word slot, Word c, Word d)
{
    Word result = native_preview(panel, slot, c, d);
    if (!installed) return result;
    preview_label = call(0x65cb3c, panel, 22, 0, 0);
    preview_slot = slot;
    if (FIELD(Word, panel, 840) && set_selected(slot)) {
        Word ui = call(0x65cb3c, panel, 21, 0, 0);
        if (ui && FIELD(Word, ui, 76) == panel + 3052 && is_charge_blade(panel + 3052))
            set_text(ui, 2, 3, style_name);
    }
    return result;
}

static Word paint_preview(Word ui, Word b, Word c, Word d)
{
    Word result = native_preview_label(ui, b, c, d);
    if (installed && ui == preview_label && FIELD(Word, ui, 76) == 0 && set_selected(preview_slot))
        set_text(ui, 0, 3, style_name);
    return result;
}

#ifdef CB_EXPANSION_MOUNTS
#include "hunter_notes.inc"
#endif

EXPORT void forge_onLoad(PluginInitParam *params)
{
    params->major = 2;
    params->minor = 0;
    params->patch = 0;
    const char name[] = "Radiant Ascension Charge Blade";
    for (unsigned i = 0; i < sizeof(name); ++i)
        params->name[i] = name[i];
}

static void install(void)
{
    const struct { Word address, first, second; Call replacement; Call *original; } hooks[] = {
        {0x141b70, 0xe92d4ff0, 0xe24dd004, reset_box, &native_reset},
        {0x146cb8, 0xe92d4ff0, 0xe24dd014, register_set, &native_register},
        {0x146560, 0xe92d4ff0, 0xe24ddf6f, apply_set, &native_apply},
        {0x147250, 0xe92d4070, 0xe1a05001, clear_set, &native_clear},
        {0x1480b4, 0xe92d4bf0, 0xe24dde11, swap_sets, &native_swap},
        {0x6394b8, 0xe92d48f0, 0xe24dd008, describe, &native_description},
        {0x62fb78, 0xe92d4ff0, 0xe24dd004, status_large, &native_status_large},
        {0x633450, 0xe92d4ff0, 0xe24dd014, status_small, &native_status_small},
        {0x72d3d8, 0xe92d4bf0, 0xe28db018, preview_set, &native_preview},
        {0x58a44c, 0xe92d4830, 0xe1a04000, paint_preview, &native_preview_label},
        {0x5490fc, 0xe92d4ff0, 0xe24dd004, tick_menu, &native_tick},
        {0x548b7c, 0xe92d4ff0, 0xe24dd014, open_menu, &native_open},
    };
    unsigned total = sizeof(hooks) / sizeof(hooks[0]);
    for (unsigned i = 0; i < total; ++i) {
        Word address = hooks[i].address;
        Word first = FIELD(Word, base, address);
        Word second = FIELD(Word, base, address + 4);
        if ((first != hooks[i].first || second != hooks[i].second) &&
            (first != 0xe51ff004 || !second)) {
            forge_log(3, "[rise-cb] unsupported menu or save entry %x", address);
            return;
        }
    }
    for (unsigned i = 0; i < total; ++i) {
        forge_hook_create((void *)(uintptr_t)(base + hooks[i].address),
            (void *)hooks[i].replacement, (void **)hooks[i].original);
        if (!*hooks[i].original) {
            forge_log(3, "[rise-cb] failed to attach at %x", hooks[i].address);
            return;
        }
    }
    installed = true;
#ifdef CB_EXPANSION_MOUNTS
    install_cb_notes();
    cb_install_lens();
    forge_log(1, "[rise-cb] equipment style ready / " CB_RUNTIME_VERSION " expansion + recorded audio");
#else
    forge_log(1, "[rise-cb] equipment style ready / 1.5.5");
#endif
}

EXPORT void forge_onInit(void)
{
    base = forge_mem_getMainTextAddr();
}

static void cb_passive_timers(Word actor, bool pause_wire)
{
    float step = cb_passive_step(actor);
    float sword_step = step;
#ifdef CB_EXPANSION_MOUNTS
    /* Preserve sword time only while the powered axe is actually drawn.
       Changing books in the same form must not continually grant the saw. */
    static Word shared_axe;
    bool axe = actor && !FIELD(Word, actor, CB_FORM) && (FIELD(uint8_t,actor,DRAWN)&1);
    if (axe && actor == sword_buff_actor && sword_buff_left > 0.f && expansion_enabled(actor)) {
        if (shared_axe != actor) set_saw_buff(actor);
        sword_step = 0.f;
    }
#ifdef RISE_CB_TRACE_FEEDBACK
    if (actor && shared_axe != (axe ? actor : 0) && sword_buff_active(actor))
        forge_log(1,"[rise-cb] linked form axe=%u saw=%u sword=%.1f",axe,saw_buff_active(actor),(double)sword_buff_left);
#endif
    shared_axe = axe ? actor : 0;
#endif
    if (actor != sword_buff_actor || sword_buff_left <= sword_step) {
        sword_buff_left = 0.f;
        sword_buff_actor = 0;
    } else {
        sword_buff_left -= sword_step;
    }
    if (!pause_wire && book_session.actor == actor) tick_wirebugs(step);
}

#ifdef CB_TRACE_FSM
#include "cb_observe.inc"
#endif
EXPORT void forge_onUpdate(float dt)
{
    scroll_hud = 0;
    static Word previous_actor;
    /* The World style installs its menu in onInit and validates pristine
     * save entries. Chain after all onInit callbacks on either load order. */
    if (!attempted && base) {
        attempted = true;
        install();
        if (installed) {
            install_counter();
            if (counter_ready) install_manual_mount();
#ifndef RISE_LS_ITEMS
            if (counter_ready) install_blade_input();
#endif
        }
        if (counter_ready) {
#ifdef CB_RELINK_PILOT
            cb_relink_v1[3]=(Word)(uintptr_t)&recovery.actor;
            cb_relink_v1[4]=(Word)(uintptr_t)&recovery.enhanced;
            cb_relink_v1[5]=(Word)(uintptr_t)&sword_buff_actor;
            cb_relink_v1[6]=(Word)(uintptr_t)&sword_buff_left;
            cb_relink_v1[7]=(Word)(uintptr_t)&recovery.gauge_fraction;
            if (!cb_relink_v1[2])
#endif
                install_pressure_gain();
            install_cb_damage_skills();
            install_hopper();
            install_morph_equipment();
            install_rise_roll();
#ifndef RISE_LS_ITEMS
            cb_install_escape();
#endif
            install_airdash();
            if (observes_phial_shells()) {
                install_phial_hits();
            }
            install_book_arts();
#ifdef RISE_LS_ITEMS
            install_medicine();
            install_rise_running(native_before_ground_collision != 0);
            if (drink_pose_ready) install_field_slope();
            install_radial();
#else
            install_style_ground();
#endif
            if (hopper_ready) install_field_dive();
            install_wire_fx();
            install_wire_line();
            install_saw_shield_visual();
            install_blade_feedback_gain();
            install_cb_hud();
        }

    }
    /* Field inputs and sheathe follow-ups require the full combat hooks.
       A saved Rise tag alone cannot authorize an action. */
    if (!installed || !counter_ready) return;
    update_radial_settings();
    if (!is_rise_tag(current_tag())) {
        cb_end_inputs();
        cb_update_skills(0);
        update_cb_hud(0);
        field_neutral_tick(0);
        expansion_tick(0);
#ifdef CB_EXPANSION_MOUNTS
        cb_update_lens(0);
#endif
        update_scroll_hud(0, 0.f);
        stop_wirefall_recovery_clock(0);
        update_weapon_audio(0);
        update_wire_fx(0);
        update_travel_wire_line(0);
        update_aiki_ribbon(0);
        update_counter_wire_line(0);
        update_counter_bursts(0);
        update_ready_wire_line(0);
        update_discharge_wire(0);
        update_scroll_owner(0);
#ifdef RISE_LS_ITEMS
        update_medicine(0);
#endif
        clear_rise_running();
#ifdef RISE_LS_ITEMS
        update_radial(0);
#endif
        wiredash.actor = 0;
        update_book_arts(0);
        update_pins(0);
        update_saed_phials(0);
        previous_actor = 0;
        counter_actor = 0;
        ordinary_guard.actor = guard_link.actor = 0;
        drawn_walk.actor = drawn_walk.entry_actor = 0;
#ifndef RISE_LS_ITEMS
        reset_blade_pose();
        cb_side.actor = 0;
#endif
        ready_actor = 0;
        morph_actor = 0;
        morph_recoil.actor = 0;
        sword_actor = 0;
        load_actor = sword_buff_actor = 0;
        sword_buff_left = 0.f;
        saw_buff_actor = saw_attack_actor = 0;
        saw_parent_hit = 0;
        axe_actor = 0;
        release_actor = 0;
        roll_pending_actor = roll_actor = 0;
        roll_draw_actor = roll_draw_follow_actor = 0;
        native_morph_actor = 0;
        advance_actor = 0;
        hopper_actor = 0;
        airdash_actor = airdash_combo_actor = 0;
        air_actor = ledge_actor = 0;
        return;
    }
    Word manager = FIELD(Word, base, PLAYER_MANAGER);
    Word actor = manager ? call(LOCAL_ACTOR, manager, 0, 0, 0) : 0;
    if (!combat_active(actor)) {
        cb_end_inputs();
        field_neutral_tick(0);
        expansion_tick(0);
#ifdef CB_EXPANSION_MOUNTS
        cb_update_lens(0);
#endif
        cb_update_skills(0);
        update_cb_hud(0);
        update_scroll_hud(0, 0.f);
        stop_wirefall_recovery_clock(actor);
        update_weapon_audio(0);
        update_wire_fx(0);
        update_travel_wire_line(0);
        update_aiki_ribbon(0);
        update_counter_wire_line(0);
        update_counter_bursts(0);
        update_ready_wire_line(0);
        update_discharge_wire(0);
        update_scroll_owner(0);
#ifdef RISE_LS_ITEMS
        update_medicine(0);
#endif
        clear_rise_running();
#ifdef RISE_LS_ITEMS
        update_radial(0);
#endif
        wiredash.actor = 0;
        update_book_arts(0);
        update_pins(0);
        update_saed_phials(0);
        previous_actor = 0;
        counter_actor = 0;
        ordinary_guard.actor = guard_link.actor = 0;
        drawn_walk.actor = drawn_walk.entry_actor = 0;
#ifndef RISE_LS_ITEMS
        reset_blade_pose();
        cb_side.actor = 0;
#endif
        ready_actor = 0;
        morph_actor = 0;
        morph_recoil.actor = 0;
        sword_actor = 0;
        load_actor = sword_buff_actor = 0;
        sword_buff_left = 0.f;
        if (actor) close_saw_attack(actor);
        saw_buff_actor = saw_attack_actor = 0;
        saw_parent_hit = 0;
        axe_actor = 0;
        release_actor = 0;
        roll_pending_actor = roll_actor = 0;
        roll_draw_actor = roll_draw_follow_actor = 0;
        native_morph_actor = 0;
        advance_actor = 0;
        hopper_actor = 0;
        airdash_actor = airdash_combo_actor = 0;
        air_actor = ledge_actor = 0;
        return;
    }
    if (actor != previous_actor) {
        previous_actor = actor;
        forge_log(1, "[rise-cb] selected for the local Charge Blade hunter");
    }
    if (field_dive.actor && !field_dive_owned(actor)) field_dive.actor = 0;
    if (field_slope.actor && (!field_run_loop_bound(actor) || FIELD(uint8_t, actor, PHYSICS_MODE)))
        field_slope.actor = 0;
    if (wiredash.actor && !dash_bound(actor)) {
        if (actor == wiredash.actor) {
            if (FIELD(float, actor, GRAVITY) == 0.f)
                FIELD(float, actor, GRAVITY) = wiredash.gravity;
            if (wire_uses_fast_landing(actor)) {
                if (FIELD(float, actor, PLAYER_MOTION_RATE) == 1.3f) FIELD(float, actor, PLAYER_MOTION_RATE) = 1.f;
                if (FIELD(float, actor, MAIN_MOTION_RATE) == 1.3f) FIELD(float, actor, MAIN_MOTION_RATE) = 1.f;
            }
        }
        wiredash.actor = 0;
    }
    update_book_arts(actor);
    cb_update_skills(actor);
#ifdef RISE_LS_ITEMS
    update_medicine(actor);
    update_sheathe_follow(actor, radial.pending != 0);
    update_radial(actor);
#else
    cb_field_contact(actor);
    update_sheathe_follow(actor, false);
#endif
    cb_passive_timers(actor, scroll_menu_open() || (dash_bound(actor) && wiredash.phase == DASH_HANG));
    field_neutral_tick(counter_ready ? actor : 0);
    if (!guard_link_active(actor)) guard_link.actor=0;
    expansion_tick(actor);
#ifdef CB_EXPANSION_MOUNTS
    cb_update_lens(actor);
#endif
    if (cb_field_pending.actor && (cb_field_pending.actor != actor || !field_gait_bound(actor)))
        cb_field_pending.actor = 0;
    cb_hit_update(actor);
    /* The style can become active after GU has already bound its standing loop. */
    if (is_action(actor, 1, 0) && (FIELD(uint8_t, actor, DRAWN) & 1)) {
        unsigned slot = standing_motion(actor);
        if (FIELD(uint16_t, actor, MAIN_MOTION) == (slot == 293 ? 0x501 : 0x514) &&
                contains_motion_set(actor, &slot, 1)) {
            /* GU already began blending into its idle after a climb or get-up.
             * Preserve the outgoing body pose when substituting the Rise stance. */
            bool getting_up = wire_recovery_clock.actor == actor && wire_recovery_clock.motion &&
                FIELD(uint16_t, actor, PREVIOUS_ACTION_GROUP) == 64 &&
                FIELD(uint16_t, actor, PREVIOUS_ACTION_NO) == wire_recovery_clock.motion->action;
            bool climbed_ledge = FIELD(uint16_t, actor, PREVIOUS_ACTION_GROUP) == 1 &&
                FIELD(uint16_t, actor, PREVIOUS_ACTION_NO) == NATIVE_DRAWN_LEDGE_CLIMB &&
                FIELD(float, actor, MAIN_FRAME) <= FIELD(float, actor, 0x1c);
            play_blade_motion_blended(actor, private_motion_slot(actor, slot), 0.f, 1.f,
                getting_up || climbed_ledge ? 10 : 0);
        }
    }
    update_saw_rotor(actor);
    update_wire_fx(actor);
    update_travel_wire_line(actor);
    update_aiki_ribbon(actor);
    update_counter_wire_line(actor);
    update_counter_bursts(actor);
    update_ready_wire_line(actor);
    update_discharge_wire(actor);
    update_weapon_audio(actor);
    update_wirefall_recovery_clock(actor);
    update_scroll_owner(actor);
    update_saed_phials(actor);
    commit_saed_slam(actor);
    commit_pressure_phial(actor);
    update_pins(actor);
#ifndef RISE_LS_ITEMS
    asc_update(actor);
#endif
    update_cb_hud(actor);
    update_scroll_hud(actor, dt);
    if (counter_ready && !scroll_menu_open() && !forge_graphics_isMenuOpen())
        scroll_hud = scroll_blue ? 2 : 1;
    if (scroll_hud_first_frame) scroll_hud_first_frame = false;
    else if (scroll_hud_age < 11.f) scroll_hud_age += FIELD(float, actor, 0x1c);
    if (saw_buff_actor && !saw_buff_active(actor)) {
        close_saw_attack(actor);
        saw_buff_actor = saw_attack_actor = 0;
        saw_parent_hit = 0;
    }
    if (counter_actor && (counter_actor != actor || FIELD(uint16_t, actor, ACTION_GROUP) != 32))
        counter_actor = 0;
    if (ready_actor && (ready_actor != actor || FIELD(uint16_t, actor, ACTION_GROUP) != 32))
        ready_actor = 0;
    if (morph_actor && (morph_actor != actor || !morph_active(actor))) {
        if (morph_actor == actor) close_morph_hit(actor);
        morph_actor = 0;
    }
    if (morph_recoil.actor && !morph_recoil_active(actor)) morph_recoil.actor = 0;
    if (cb_kan.actor && !cb_kan_bound(actor)) cb_kan.actor = 0;
    if (sword_actor && (sword_actor != actor || !sword_active(actor))) {
        if (sword_actor == actor) close_sword_hit(actor);
        sword_actor = 0;
    }
    if (load_actor && (load_actor != actor || !load_bound(actor))) load_actor = 0;
    if (axe_actor && (axe_actor != actor || !axe_active(actor))) {
        if (axe_actor == actor) close_axe_hit(actor);
        axe_actor = 0;
    }
    if (release_actor && (release_actor != actor || !release_active(actor))) {
        if (release_actor == actor) {
            if (release_stage==RELEASE_SAED) end_saed_reload_rate(actor);
            close_release_hit(actor);
        }
        release_actor = 0;
    }
    if (native_morph_actor && (native_morph_actor != actor || !is_action(actor, 16, native_morph_action)))
        native_morph_actor = 0;
    if (roll_pending_actor && (roll_pending_actor != actor || FIELD(uint16_t, actor, ACTION_GROUP) != 1 ||
            !roll_action(FIELD(uint16_t, actor, ACTION_NO))))
        roll_pending_actor = 0;
#ifndef RISE_LS_ITEMS
    cb_step_update(actor);
#endif
    if (roll_actor && (roll_actor != actor || !rise_roll_bound(actor))) roll_actor = 0;
    else update_roll_follow(actor);
    if (roll_draw_actor && (roll_draw_actor != actor || !roll_draw_bound(actor))) roll_draw_actor = 0;
    if (roll_draw_follow_actor && !roll_draw_follow_bound(actor)) roll_draw_follow_actor = 0;
    if (advance_actor && (advance_actor != actor || !is_action(actor, 16, ENERGY_BLADE_ACTION))) {
        if (advance_actor == actor && FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + advance_start_slot)
            set_main_motion_rate(actor, 1.f);
        advance_actor = 0;
    }
    if (hopper_actor && (hopper_actor != actor || !is_action(actor, 16, LIMIT_BREAK_ACTION))) {
        if (hopper_actor == actor) close_hopper_hit(actor);
        hopper_actor = 0;
    }
    if (airdash_actor && (airdash_actor != actor || !airdash_bound(actor))) {
        if (airdash_actor == actor) close_airdash_hit(actor);
        airdash_actor = 0;
    }
    if (air_actor && (air_actor != actor || !air_follow_bound(actor))) {
        if (air_actor == actor) close_air_hit(actor);
        air_actor = 0;
    }
    if (ledge_actor && (ledge_actor != actor || !ledge_bound(actor))) ledge_actor = 0;
#ifdef CB_TRACE_FSM
    obs_tick(actor);
#endif
}

#endif /* RISE_LS_ITEMS */
