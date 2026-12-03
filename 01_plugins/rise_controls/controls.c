#include <stdbool.h>
#include <stdint.h>

typedef uint32_t Word;
typedef Word (*Call)(Word, Word, Word, Word);
typedef Word (*SetOption)(Word, Word, Word, Word, Word);
typedef struct { uint16_t major, minor, patch; char name[64]; } PluginInitParam;
typedef struct { void *target, *detour, *original, *context; void **cell; bool has_context; } Hook;
typedef struct { void *address; Word length; const void *data, *original; bool enabled; } Patch;
extern Word forge_mem_getMainTextAddr(void);
extern Hook forge_hook_create(void *, void *, void **);
extern Patch forge_patch_create(void *, const void *, Word, Word);
extern void forge_patch_enable(Patch *);
extern void forge_patch_disable(Patch *);
extern void forge_patch_destroy(Patch *);
extern bool forge_fs_mountSaveData(void);
extern void forge_fs_unmountSaveData(void);
extern void forge_log(int, const char *, ...);
extern void *fopen(const char *, const char *);
extern Word fread(void *, Word, Word, void *);
extern Word fwrite(const void *, Word, Word, void *);
extern int fclose(void *);

#define EXPORT __attribute__((visibility("default")))
#define FIELD(type, object, offset) (*(type *)(uintptr_t)((object) + (offset)))
enum {
    OPTIONS = 0x1897f78, OPTION_TYPE = 0x446c, SHOULDER_SWAP = 0x446e,
    GAME_OPTION_VTABLE = 0x1772c88, CONTROLS_PAGE = 2, TYPE_ROW = 4, SHOULDER_ROW = 6,
    STOCK_TYPE3 = 2, RISE_TYPE5 = 4,
    MESSAGE_MANAGER = 0x1899220, CHAT_OWNER = 0x18843f0, CAN_CHAT = 0x227a98,
    PLAYER_MANAGER = 0x1885b58, LOCAL_HUNTER = 0x2772c4, HUNTER_CONTEXT = 0x13c8,
    EQUIPMENT = 0x13c4, WEAPON_TYPE = 0x4d4, DRAWN = 0x2749, ART_FLAGS = 0x143c,
    HEAVY_BOWGUN = 4, LIGHT_BOWGUN = 6, LONG_SWORD = 7, BOW = 10,
    MEMBER_OPTIONS = 0x188ca48, BOW_CONTROL_TYPE = 0x6c, BOW_AIM_TOGGLED = 0x3334,
    WEAPON_BUTTON_TIME = 0x144c,
    EQUIPMENT_BOX = 0x1856fe8, WORLD_STYLE_TAG = 254028 + 98,
    JOY_SAMPLER = 0x3de064,
    PAD = 0x2126888, JOY = 0x6b9c,
    JOY_Y = 0x10, JOY_X = 0x20, JOY_A = 0x100, JOY_B = 0x80,
    JOY_R = 0x40, JOY_ZR = 0x800, JOY_ZL = 0x200, JOY_L = 0x400, JOY_MINUS = 0x4000,
    PAD_DEFAULT = 0x6b60, PAD_STRIDE = 0xb50, PAD_HELD = 0x1d0, PAD_PREVIOUS = 0x1d8,
    PAD_PRESSED = 0x1e0, PAD_RELEASED = 0x1e8, PAD_CHANGED = 0x1f0,
    PAD_R = 0x200, PAD_ZL = 0x400, PAD_ZR = 0x800,
    PAD_X = 0x1000, PAD_A = 0x2000, PAD_B = 0x4000,
};

static Word base, sampled_actor, sampled_weapon, swallowed_faces, last_effective;
static Word pending_bar_keys;
static bool ranged_chord;
static bool ready, attempted, loaded, active, merge_r, chinese = true;
static bool sample_valid, write_pending;
static bool sheathe_from_r;
static Call native_info, native_get, native_reset, native_input, native_chat;
static SetOption native_set;
static Patch patches[4];
#ifndef RISE_LS_INTEGRATED
static Call world_refresh_original, world_request_pad_original;
static Patch world_patches[2];
static bool world_attached;
#endif
static const char settings_path[] = "savedata:/rise_controls.bin";

#ifdef RISE_CB_INTEGRATED
/* The style owns Y, the item wheel and Wirebug chords during its quest.
 * Both input paths share this single cJoyData hook and menu selection. */
extern bool charge_blade_control_context(Word actor, bool enabled);
extern Word charge_blade_input(Call next, Word actor, Word b, Word c, Word d, bool combined);
unsigned rise_control_mode(void)
{
    return ready && active ? (merge_r ? 2u : 1u) : 0u;
}
#endif

static Word call(Word offset, Word a, Word b, Word c, Word d)
{
    return ((Call)(uintptr_t)(base + offset))(a, b, c, d);
}

static Word options(void)
{
    return FIELD(Word, base, OPTIONS);
}

static bool rise_active(void)
{
    return ready && active;
}

static Word local_hunter(void)
{
    Word manager = FIELD(Word, base, PLAYER_MANAGER);
    return manager ? call(LOCAL_HUNTER, manager, 0, 0, 0) : 0;
}

static bool chat_allowed(void)
{
    Word owner = FIELD(Word, base, CHAT_OWNER);
    return owner && call(CAN_CHAT, owner, 0, 0, 0) == 1;
}

static void refresh_menu_text(void)
{
    /* StartMenuMsg holds pointers to the already-loaded strings. */
    Word resource = FIELD(Word, base, MESSAGE_MANAGER);
    Word holder = resource ? FIELD(Word, resource, 0x5c) : 0;
    Word entry = holder ? FIELD(Word, holder, 0) : 0;
    Word groups = entry ? FIELD(Word, entry, 0) : 0;
    Word message = groups ? FIELD(Word, groups, 9 * 4) : 0;
    if (!message || FIELD(Word, message, 0x88) <= 549) return;
    Word table = FIELD(Word, message, 0x98);
    if (!table) return;

    static Word previous_table;
    static Word original_text[5];
    const Word indices[] = {533, 546, 547, 548, 549};
    if (previous_table != table) {
        Word label = FIELD(Word, table, 530 * 4);
        if (label) chinese = FIELD(uint8_t, label, 0) == 0xe6 &&
            (FIELD(uint8_t, label, 6) == 0xe7 || FIELD(uint8_t, label, 6) == 0xe9);
        for (unsigned i = 0; i < 5; ++i)
            original_text[i] = FIELD(Word, table, indices[i] * 4);
        previous_table = table;
    }
    const char *type = chinese ? "近战按ZL+X/A/B发动狩技。远程用R组合发动，ZL瞄准、ZR射击。"
        : "Arts: ZL+X/A/B for melee, R+X/A/B for ranged. Aim with ZL, fire with ZR.";
    const char *shoulder = chinese ? "分开时R收刀冲刺，ZR操作武器。合并时R按收刀或拔刀状态切换。"
        : "Separate: R sheathes/dashes, ZR uses the weapon. Combined: R does both.";
    const char *confirm = chinese ? "是否让R键在收刀时冲刺、拔刀时操作武器？"
        : "Use R to dash when sheathed and operate the weapon when drawn?";
    const char *text[] = {type, shoulder, shoulder, shoulder, confirm};
    for (unsigned i = 0; i < 5; ++i) {
        Word *cell = (Word *)(uintptr_t)(table + indices[i] * 4);
        Word replacement = (Word)(uintptr_t)text[i];
        if (rise_active() && *cell == original_text[i]) *cell = replacement;
        if (!rise_active() && *cell == replacement) *cell = original_text[i];
    }
}

static void load_config(void)
{
    if (!forge_fs_mountSaveData()) return;
    void *file = fopen(settings_path, "rb");
    if (file) {
        uint8_t data[4];
        Word n = fread(data, 1, sizeof(data), file);
        if (!fclose(file) && n == 3 && data[0] == 'R' && data[1] == '5' && data[2] <= 3) {
            active = (data[2] & 1) != 0;
            merge_r = (data[2] & 2) != 0;
            if (active) FIELD(uint8_t, options(), OPTION_TYPE) = STOCK_TYPE3;
            forge_log(1, "[rise controls] restored type 5 %s, R mode %s",
                active ? "on" : "off", merge_r ? "combined" : "separate");
        }
    }
    forge_fs_unmountSaveData();
    loaded = true;
}

static void save_config(void)
{
    if (!forge_fs_mountSaveData()) return;
    void *file = fopen(settings_path, "wb");
    if (file) {
        const uint8_t data[] = {'R', '5', (uint8_t)(active + 2 * merge_r)};
        Word n = fwrite(data, 1, sizeof(data), file);
        if (!fclose(file) && n == sizeof(data)) write_pending = false;
    }
    forge_fs_unmountSaveData();
}

static Word option_info(Word menu, Word info, Word page, Word row)
{
    Word result = native_info(menu, info, page, row);
    if (page != CONTROLS_PAGE) return result;
    if (row == TYPE_ROW) {
        refresh_menu_text();
        FIELD(uint16_t, info, 0xc) = RISE_TYPE5;
        if (rise_active())
            FIELD(Word, info, 0) = (Word)(uintptr_t)(chinese ? "操作类型（崛起）" : "Control Type (Rise)");
    } else if (row == SHOULDER_ROW && rise_active()) {
        FIELD(Word, info, 0) = (Word)(uintptr_t)(chinese ? "R键模式" : "R Button Mode");
        FIELD(Word, info, 0x10) = (Word)(uintptr_t)(chinese ? "分开" : "Separate");
        FIELD(Word, info, 0x14) = (Word)(uintptr_t)(chinese ? "合并" : "Combined");
    }
    return result;
}

static Word get_option(Word menu, Word page, Word row, Word d)
{
    if (rise_active() && page == CONTROLS_PAGE) {
        if (row == TYPE_ROW) return RISE_TYPE5;
        if (row == SHOULDER_ROW) return merge_r;
    }
    return native_get(menu, page, row, d);
}

static Word set_option(Word menu, Word page, Word row, Word info, Word value)
{
    if (page == CONTROLS_PAGE && row == TYPE_ROW && value <= RISE_TYPE5) {
        bool selected = value == RISE_TYPE5;
        Word result = native_set(menu, page, row, info, selected ? STOCK_TYPE3 : value);
        if (active != selected) {
            active = selected;
            sample_valid = false;
            loaded = true;
            write_pending = true;
            refresh_menu_text();
            forge_log(1, "[rise controls] type %u selected", value + 1);
        }
        return result;
    }
    if (page == CONTROLS_PAGE && row == SHOULDER_ROW && rise_active() && value < 2) {
        if (merge_r != (value != 0)) {
            merge_r = value != 0;
            write_pending = true;
            sample_valid = false;
            forge_log(1, "[rise controls] R mode %s", merge_r ? "combined" : "separate");
        }
        return 0;
    }
    return native_set(menu, page, row, info, value);
}

static Word reset_options(Word menu, Word b, Word c, Word d)
{
    Word result = native_reset(menu, b, c, d);
    if (active || merge_r) {
        active = false;
        merge_r = false;
        sample_valid = false;
        write_pending = true;
        refresh_menu_text();
    }
    return result;
}

typedef struct { Word held, previous, pressed, released; } Joy;

static unsigned player_weapon(Word actor)
{
    Word equip = FIELD(Word, actor, EQUIPMENT);
    return equip ? FIELD(uint8_t, equip, WEAPON_TYPE) : 255;
}

#ifdef RISE_CB_INTEGRATED
#include "ranged_aim.inc"
#endif

static void ranged_buttons(Word actor, unsigned weapon, Joy raw, bool drawn,
    Word native_r, Word *effective, Word *retrigger)
{
    const Word pair = JOY_X | JOY_A;
    if (raw.held & JOY_L) {
        const Word keys = pair | JOY_B | JOY_Y;
        const Word native_l = native_r == JOY_R ? JOY_L : JOY_ZL;
        /* f_4a79cc retains L in the full sample and filters it from the
         * hunter's combat sample once the item bar has acquired input. */
        bool open = (FIELD(Word, actor, 0x13fc) & native_l) &&
            !(FIELD(uint16_t, actor, 0x13f4) & native_l);
        swallowed_faces |= raw.held & (keys | JOY_ZR);
        *effective &= ~keys;
        pending_bar_keys |= raw.pressed & keys;
        if (open) {
            *effective |= (raw.held & keys) | pending_bar_keys;
            *retrigger |= pending_bar_keys;
            pending_bar_keys = 0;
        }
        ranged_chord = false;
        return;
    }
    pending_bar_keys = 0;
    Word held = raw.held & ~swallowed_faces;
    if (!drawn) {
        ranged_chord = false;
        if (raw.held & JOY_R) *effective |= native_r;
        if (weapon != BOW && (raw.pressed & held & JOY_X)) {
            *effective |= native_r | pair; /* Draw and reload. */
            swallowed_faces |= JOY_X;
        } else if (raw.pressed & held & JOY_ZR) {
            *effective |= JOY_X; /* Draw without reloading. */
        }
        return;
    }
    Word face = *effective & pair;
    *effective &= ~pair;
    if (face == pair) {
        ranged_chord = true;
        swallowed_faces |= pair;
    }
    ranged_chord = ranged_chord && (raw.held & pair) == pair && !(raw.held & JOY_R);
    if (ranged_chord) {
        face = 0;
        if (weapon != BOW) *effective |= JOY_MINUS; /* GU special attack: gun bash. */
    }

    if (weapon != BOW) {
        if (face & JOY_X) *effective |= JOY_X;
        if (weapon == HEAVY_BOWGUN && (face & JOY_A)) *effective |= JOY_X | JOY_A;
        if (raw.held & JOY_ZL) *effective |= native_r;
        if (held & JOY_ZR) *effective |= JOY_A;
        return;
    }

    Word member = FIELD(Word, base, MEMBER_OPTIONS);
    bool toggle = member && FIELD(uint8_t, member, BOW_CONTROL_TYPE) == 1;
    bool aim = (raw.held & JOY_ZL) != 0;
    if (face & JOY_A) *effective |= JOY_A;
    if (face & JOY_X) *effective |= JOY_X | JOY_A;
    if (held & JOY_ZR) *effective |= toggle ? native_r : JOY_X;
    if (!toggle && aim) *effective |= native_r;
    if (toggle && !(face & JOY_X) && aim != (FIELD(uint8_t, actor, BOW_AIM_TOGGLED) != 0)) {
        *effective |= JOY_X;
        *retrigger |= JOY_X;
    }
}

static Word hunter_input(Word actor, Word b, Word c, Word d)
{
#ifdef RISE_CB_INTEGRATED
    bool continuing_aim = sample_valid && actor == aim_actor;
    if (actor == aim_actor) aim_actor = 0;
    if (charge_blade_control_context(actor, rise_active())) {
        sample_valid = false;
        return charge_blade_input(native_input, actor, b, c, d, merge_r);
    }
#endif
    Word pad = FIELD(Word, base, PAD);
    Word opt = options();
    if (!rise_active() || !pad || !opt || !actor || actor != local_hunter() ||
        FIELD(Word, actor, HUNTER_CONTEXT) != 0) {
        if (actor == sampled_actor) sample_valid = false;
        return native_input(actor, b, c, d);
    }
    unsigned weapon = player_weapon(actor);
    if (weapon > 14) {
        sample_valid = false;
        return native_input(actor, b, c, d);
    }

    Joy *joy = (Joy *)(uintptr_t)(pad + JOY);
    Joy raw = *joy;
    bool drawn = (FIELD(uint8_t, actor, DRAWN) & 1) != 0;
    bool ranged = weapon == HEAVY_BOWGUN || weapon == LIGHT_BOWGUN || weapon == BOW;
    bool swapped = FIELD(uint8_t, opt, SHOULDER_SWAP) != 0;
    Word native_r = swapped ? JOY_ZR : JOY_R;
    Word native_zl = swapped ? JOY_L : JOY_ZL;
    Word face = JOY_X | JOY_A | JOY_B;
    Word managed = face | JOY_R | JOY_ZR | JOY_ZL | JOY_L | JOY_Y;
    if (((raw.held | raw.previous) & JOY_MINUS) && chat_allowed()) managed |= JOY_MINUS;

    if (!sample_valid || sampled_actor != actor || sampled_weapon != weapon) {
        sampled_actor = actor;
        sampled_weapon = weapon;
        ranged_chord = false;
        pending_bar_keys = 0;
        last_effective = raw.previous & ~(JOY_R | JOY_ZR | JOY_ZL | JOY_L);
        swallowed_faces = 0;
        sheathe_from_r = false;
        sample_valid = true;
    }
    swallowed_faces &= raw.held;
    Word art_edges = 0;
    Word art_modifier = ranged ? (drawn ? JOY_R : 0) : JOY_ZL;
    bool arts = (raw.held & art_modifier) && !(ranged && (raw.held & JOY_L));
    if (arts) {
        swallowed_faces |= raw.held & face;
        art_edges = raw.pressed & face;
    }
    Word effective = raw.held & ~(managed & ~(face | JOY_Y));
    effective &= ~swallowed_faces;
    if (raw.held & JOY_L) effective |= swapped ? JOY_ZL : JOY_L;
    if (arts) effective |= native_zl;
    Word retrigger = 0;
    if (ranged) {
        /* Include the synthetic gun bash in held/press/release history. */
        if (drawn && weapon != BOW) managed |= JOY_MINUS;
        ranged_buttons(actor, weapon, raw, drawn, native_r, &effective, &retrigger);
    } else {
        if (raw.held & (drawn && !merge_r ? JOY_ZR : JOY_R)) effective |= native_r;
        if (!drawn && !merge_r && !(raw.held & (JOY_ZL | JOY_L)) && (raw.pressed & JOY_ZR))
            effective |= native_r | JOY_X | JOY_A;
        /* A dash begun while sheathed can overlap X through the entire draw. */
        if (!drawn || !(raw.held & JOY_R)) sheathe_from_r = false;
        else if (raw.pressed & JOY_R) sheathe_from_r = true;
        if (!merge_r && sheathe_from_r &&
            !(raw.held & (JOY_ZL | JOY_ZR | JOY_Y | face))) {
            /* Maintain the native sheathe request through recovery while dash is held. */
            effective |= JOY_Y;
            retrigger |= JOY_Y;
        }
    }
    Word previous = (last_effective & managed) | (raw.previous & ~managed);
    joy->held = effective;
    joy->previous = previous;
    joy->pressed = (raw.pressed & ~managed) | ((effective & ~previous) & managed) | retrigger;
    joy->released = (raw.released & ~managed) | ((previous & ~effective) & managed);
    last_effective = effective;
#ifdef RISE_CB_INTEGRATED
    if (ranged && drawn && (raw.held & JOY_ZL) && !(raw.held & JOY_L))
        begin_ranged_aim(actor, continuing_aim);
#endif
    Word result = native_input(actor, b, c, d);
    *joy = raw;

    /* f_47ca28 checks for a tap on release, f_13e426c uses 18 for held aim. */
    if (ranged && weapon != BOW && drawn && (raw.held & JOY_ZL) &&
        (FIELD(uint16_t, actor, 0x13f4) & native_r) && FIELD(float, actor, WEAPON_BUTTON_TIME) < 19.f)
        FIELD(float, actor, WEAPON_BUTTON_TIME) = 19.f;

    Word flags = FIELD(Word, actor, ART_FLAGS) & ~7u;
    /* The native player reader zeroes its held word when a menu owns input. */
    if (FIELD(uint16_t, actor, 0x13f4) & native_zl) {
        if (art_edges & JOY_X) flags |= 1;
        else if (art_edges & JOY_A) flags |= 2;
        else if (art_edges & JOY_B) flags |= 4;
    }
    FIELD(Word, actor, ART_FLAGS) = flags;
    return result;
}

#ifndef RISE_LS_INTEGRATED
static Word world_weapon_buttons(Word bits, Word blocked_faces)
{
    return (bits & ~(PAD_R | PAD_ZR | blocked_faces)) | ((bits & PAD_ZR) ? PAD_R : 0);
}

static Word world_input(Call next, Word a, Word b, Word c, Word d)
{
    if (!rise_active()) return next(a, b, c, d);
    Word pad = FIELD(Word, base, PAD);
    Word box = FIELD(Word, base, EQUIPMENT_BOX);
    Word hunter = local_hunter();
    if (!pad || !box || !hunter || FIELD(Word, hunter, HUNTER_CONTEXT) ||
        player_weapon(hunter) != LONG_SWORD || FIELD(uint16_t, box, WORLD_STYLE_TAG) != 0x574c)
        return next(a, b, c, d);
    Word index = FIELD(Word, pad, PAD_DEFAULT);
    if (index >= 9) return next(a, b, c, d);
    Word selected = pad + index * PAD_STRIDE;
    Word blocked = 0;
    if (FIELD(Word, selected, PAD_HELD) & PAD_ZL) {
        blocked = PAD_X | PAD_A | PAD_B;
    } else if (hunter == sampled_actor && sample_valid) {
        if (swallowed_faces & JOY_X) blocked |= PAD_X;
        if (swallowed_faces & JOY_A) blocked |= PAD_A;
        if (swallowed_faces & JOY_B) blocked |= PAD_B;
    }
    const Word fields[] = {PAD_HELD, PAD_PREVIOUS, PAD_PRESSED, PAD_RELEASED, PAD_CHANGED};
    Word original[5];
    for (unsigned i = 0; i < 5; ++i) {
        original[i] = FIELD(Word, selected, fields[i]);
        FIELD(Word, selected, fields[i]) = merge_r
            ? original[i] & ~blocked : world_weapon_buttons(original[i], blocked);
    }
    Word result = next(a, b, c, d);
    for (unsigned i = 0; i < 5; ++i)
        FIELD(Word, selected, fields[i]) = original[i];
    return result;
}

static Word world_refresh_pad(Word a, Word b, Word c, Word d)
{
    return world_input(world_refresh_original, a, b, c, d);
}

static Word world_request_pad(Word a, Word b, Word c, Word d)
{
    return world_input(world_request_pad_original, a, b, c, d);
}

static void attach_world_controls(void)
{
    /* World Enhanced v1.4.31-Recomp samples raw sPad after native cJoyData
     * conversion and again in its action request hook. Guard both call sites. */
    Word sampler = base + JOY_SAMPLER;
    if (FIELD(Word, sampler, 0) != 0xe51ff004) return;
    Word detour = FIELD(Word, sampler, 4);
    if ((detour & 0xfff) != 0x458) return;
    Word world = detour - 0x458;
    if (FIELD(Word, world, 0x10) != 0x304f524e ||
        FIELD(Word, world, 0x20) != 0 || FIELD(Word, world, 0x24) < 0x23e78 ||
        FIELD(Word, detour, 0) != 0xe92d4c70 ||
        FIELD(Word, world, 0x23e74) != 0xe59f354c ||
        FIELD(Word, world, 0x1096c) != 0xe59331d0)
        return;
    static const struct { Word site, instruction, target; Call replace; Call *original; } calls[] = {
        {0x490, 0xeb008e77, 0x23e74, world_refresh_pad, &world_refresh_original},
        {0x1cf18, 0xebffce7d, 0x10914, world_request_pad, &world_request_pad_original},
    };
    static Word branches[2];
    for (unsigned i = 0; i < 2; ++i) {
        Word site = world + calls[i].site;
        if (FIELD(Word, site, 0) != calls[i].instruction) return;
        int32_t distance = (int32_t)((Word)(uintptr_t)calls[i].replace - (site + 8));
        if ((distance & 3) || distance < -0x2000000 || distance >= 0x2000000) return;
        branches[i] = 0xeb000000 | (((Word)(distance / 4)) & 0xffffff);
        *calls[i].original = (Call)(uintptr_t)(world + calls[i].target);
    }
    for (unsigned i = 0; i < 2; ++i) {
        Word address = world + calls[i].site;
        world_patches[i] = forge_patch_create((void *)(uintptr_t)address, &branches[i], 4, 0);
        if (world_patches[i].address) forge_patch_enable(&world_patches[i]);
        if (FIELD(Word, address, 0) != branches[i]) {
            for (unsigned j = 0; j <= i; ++j) {
                if (!world_patches[j].address) continue;
                forge_patch_disable(&world_patches[j]);
                forge_patch_destroy(&world_patches[j]);
            }
            return;
        }
    }
    world_attached = true;
    forge_log(1, "[rise controls] World Long Sword input attached");
}

#endif

static Word chat_input(Word ui, Word b, Word c, Word d)
{
    Word pad = FIELD(Word, base, PAD);
    Word opt = options();
    if (!rise_active() || !pad || !opt || !chat_allowed()) return native_chat(ui, b, c, d);
    Word chat_key = FIELD(uint8_t, opt, SHOULDER_SWAP) ? JOY_R : JOY_ZR;
    Word pressed = FIELD(Word, pad, JOY + 8);
    FIELD(Word, pad, JOY + 8) = (pressed & ~chat_key) | ((pressed & JOY_MINUS) ? chat_key : 0);
    Word result = native_chat(ui, b, c, d);
    FIELD(Word, pad, JOY + 8) = pressed;
    return result;
}

static bool install(void)
{
    static const struct { Word slot, target; void *replace; void **original; } vtable[] = {
        {0x68, 0x5e7558, (void *)option_info, (void **)&native_info},
        {0x6c, 0x5e7d34, (void *)get_option, (void **)&native_get},
        {0x74, 0x5e8130, (void *)set_option, (void **)&native_set},
        {0x78, 0x5e8550, (void *)reset_options, (void **)&native_reset},
    };
    const struct { Word address, first, second, chained_tail[2]; Call replace; Call *original; } hooks[] = {
        {0x2a79cc, 0xe92d4ff0, 0xe24dd014, {0xe1a04000, 0xe59f05f0}, hunter_input, &native_input},
        {0x6787dc, 0xe92d4010, 0xe1a04000, {0, 0}, chat_input, &native_chat},
    };
    for (unsigned i = 0; i < sizeof(vtable) / sizeof(*vtable); ++i) {
        Word addr = FIELD(Word, base + GAME_OPTION_VTABLE, vtable[i].slot);
        if (addr != base + vtable[i].target) {
            forge_log(3, "[rise controls] unexpected options slot %x", vtable[i].slot);
            return false;
        }
        *vtable[i].original = (void *)(uintptr_t)addr;
    }
    for (unsigned i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i) {
        Word address = base + hooks[i].address;
        Word first = FIELD(Word, address, 0);
        Word second = FIELD(Word, address, 4);
        bool original_entry = first == hooks[i].first && second == hooks[i].second;
        // GU Training can already own the hunter-input detour. Forge 2.0 chains it.
        bool chained_entry = hooks[i].chained_tail[0] && first == 0xe51ff004
            && second && !(second & 3)
            && FIELD(Word, address, 8) == hooks[i].chained_tail[0]
            && FIELD(Word, address, 12) == hooks[i].chained_tail[1];
        if (!original_entry && !chained_entry) {
            forge_log(3, "[rise controls] changed entry at %x", hooks[i].address);
            return false;
        }
    }
    for (unsigned i = 0; i < sizeof(hooks) / sizeof(*hooks); ++i) {
        forge_hook_create((void *)(uintptr_t)(base + hooks[i].address),
            (void *)hooks[i].replace, (void **)hooks[i].original);
        if (!*hooks[i].original) return false;
    }
    for (unsigned i = 0; i < sizeof(vtable) / sizeof(*vtable); ++i) {
        Word addr = base + GAME_OPTION_VTABLE + vtable[i].slot;
        patches[i] = forge_patch_create((void *)(uintptr_t)addr, &vtable[i].replace, 4, 0);
        if (patches[i].address) forge_patch_enable(&patches[i]);
        if (FIELD(Word, addr, 0) != (Word)(uintptr_t)vtable[i].replace) {
            for (unsigned j = 0; j <= i; ++j) {
                if (!patches[j].address) continue;
                forge_patch_disable(&patches[j]);
                forge_patch_destroy(&patches[j]);
            }
            return false;
        }
    }
    return true;
}

#if !defined(RISE_CB_INTEGRATED) && !defined(RISE_LS_INTEGRATED)
EXPORT void forge_onLoad(PluginInitParam *params)
{
    params->major = 2;
    params->minor = 0;
    params->patch = 0;
    const char name[] = "Rise Controls";
    for (unsigned i = 0; i < sizeof(name); ++i)
        params->name[i] = name[i];
}

EXPORT void forge_onInit(void)
{
    base = forge_mem_getMainTextAddr();
}
#endif

#if defined(RISE_CB_INTEGRATED) || defined(RISE_LS_INTEGRATED)
void update_rise_control_menu(Word main_text)
{
    base = main_text;
#else
EXPORT void forge_onUpdate(float dt)
{
    (void)dt;
#endif
    if (!attempted && base) {
        attempted = true;
        ready = install();
#ifdef RISE_CB_INTEGRATED
        if (ready) install_ranged_aim();
#endif
        forge_log(ready ? 1 : 3, "[rise controls] %s", ready ? "ready" : "unsupported game entries");
    }
    if (!ready || !options()) return;
    if (!loaded && local_hunter()) load_config();
#ifndef RISE_LS_INTEGRATED
    if (rise_active() && !world_attached) attach_world_controls();
#endif
    if (write_pending) {
        static unsigned retry;
        if (retry++ % 30 == 0) save_config();
    }
}

#ifdef RISE_LS_INTEGRATED
/* The shield axe and standalone preset install the same menu and input hook.
 * Give those providers the first update. All three expose the active type and
 * shoulder mode through the native options getter, including live changes. */
unsigned long_sword_control_mode(Word main_text)
{
    base = main_text;
    if (!base || !options()) return 0;
    Word table = base + GAME_OPTION_VTABLE;
    Word getter = FIELD(Word, table, 0x6c);
    if (!ready && getter == base + 0x5e7d34) {
        if (!local_hunter()) return 0;
        update_rise_control_menu(base);
        getter = FIELD(Word, table, 0x6c);
    } else if (ready) {
        update_rise_control_menu(base);
    }
    if (ready) return active ? (merge_r ? 2 : 1) : 0;
    if (getter == base + 0x5e7d34 || !getter ||
        FIELD(Word, table, 0x68) == base + 0x5e7558 ||
        FIELD(Word, table, 0x74) == base + 0x5e8130 ||
        FIELD(Word, table, 0x78) == base + 0x5e8550) return 0;
    /* In GU 1.4.0 f_7e7d34 overwrites r0 before reading the option. */
    Call get = (Call)(uintptr_t)getter;
    if (get(0, CONTROLS_PAGE, TYPE_ROW, 0) != RISE_TYPE5) return 0;
    return get(0, CONTROLS_PAGE, SHOULDER_ROW, 0) ? 2 : 1;
}
#endif
