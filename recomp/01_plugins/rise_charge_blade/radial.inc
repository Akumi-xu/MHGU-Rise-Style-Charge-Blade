/* Quest item shortcuts use the same legality checks and actions as Y. */
enum {
    RADIAL_L = 0x100, RADIAL_ZR = 0x800, RADIAL_STICK_CLICK = 0x4,
    RADIAL_UP = 0x10, RADIAL_RIGHT = 0x20, RADIAL_DOWN = 0x40, RADIAL_LEFT = 0x80,
    RADIAL_GROUP_KEYS = RADIAL_UP | RADIAL_RIGHT | RADIAL_DOWN | RADIAL_LEFT | RADIAL_ZR,
    RADIAL_AXIS_X = 0x200, RADIAL_AXIS_Y = 0x204,
    RADIAL_HOLD = 12, RADIAL_NONE = 8, RADIAL_PAGES = 4,
    RADIAL_TILT = 15000, RADIAL_CENTER = 8500,
    RADIAL_WHETSTONE = 56, RADIAL_SHARPEN = 90,
    RADIAL_POUCH_CHANGE = 0x28806c, RADIAL_ITEM_MANAGER_REF = 0x1838bd0, RADIAL_ITEM_DATA = 0x194228,
    RADIAL_POUCH_REF = 0x183a828, RADIAL_CONTEXT_REF = 0x1838bb4, RADIAL_POUCH_LIMITS = 0x159f710,
};

#include "radial_profiles.inc"

typedef Word (*ResolveItem)(Word, uint16_t *, uint16_t *, uint16_t *, Word *, Word, uint16_t *, Word *);
static Call native_radial_camera;
static Call native_radial_quantity, native_pouch_change;
static Call native_sharpen;
static Word resolving_actor, resolving_item, sharpening_actor;
enum GrindPhase { GRIND_START, GRIND_MAIN, GRIND_END };
static struct {
    Word actor;
    unsigned area, first_slot, alias, passes, end_frame;
    enum GrindPhase phase;
    bool bound;
} drawn_sharpen;
static bool radial_ready, radial_crafting_ready;
static struct {
    Word actor;
    unsigned character;
    unsigned page, selected, pending, area, command_latch;
    float held, timeout, feedback_time, transition;
    bool fading_out;
    bool open, stick_armed, suppress_release, camera_until_neutral, sheathing, pending_craft;
    unsigned counts[RADIAL_SLOTS];
    bool available[RADIAL_SLOTS];
    const char *feedback;
} radial;

static const struct RadialProfile *current_radial_profile(void)
{
    return &radial_save.profiles[radial.character];
}

static unsigned current_radial_item(unsigned slot)
{
    return current_radial_profile()->items[radial.page][slot];
}

static unsigned radial_tilt_squared(int x, int y)
{
    return (unsigned)(x * x) + (unsigned)(y * y);
}

static bool radial_open_chord(Word pad)
{
    if (!pad) return false;
    unsigned held = FIELD(Word, pad, PAD_HELD);
    return (held & RADIAL_L) && ((held & RADIAL_GROUP_KEYS) ||
        (radial.stick_armed && radial_tilt_squared(FIELD(int32_t, pad, RADIAL_AXIS_X),
            FIELD(int32_t, pad, RADIAL_AXIS_Y)) >= RADIAL_TILT * RADIAL_TILT));
}

static bool radial_owns_input(Word actor)
{
    return actor && radial.actor == actor &&
        (radial.open || radial.command_latch || radial_open_chord(gameplay_pad()));
}

static bool unlimited_whetstone(unsigned item)
{
    return item == RADIAL_WHETSTONE && native_radial_quantity && native_pouch_change;
}

static Word wheel_item_count(Word actor, Word item, Word c, Word d)
{
    if (actor && actor == resolving_actor && item == resolving_item) return 1;
    return native_radial_quantity(actor, item, c, d);
}

static Word preserve_whetstone(Word pouch, Word item, Word amount, Word flags)
{
    if ((int32_t)amount < 0 && (Word)(uintptr_t)__builtin_return_address(0) == base + 0x30163c) {
        if (item == RADIAL_WHETSTONE && sharpening_actor && is_action(sharpening_actor, 1, RADIAL_SHARPEN) &&
            FIELD(uint16_t, sharpening_actor, MEDICINE_ITEM) == item) return 1;
    }
    return native_pouch_change(pouch, item, amount, flags);
}

static unsigned radial_quantity(Word actor, unsigned item)
{
    if (unlimited_whetstone(item)) return 1;
    return item ? call(0x28813c, actor, item, 0, 0) : 0;
}

static void radial_feedback(const char *message)
{
    radial.feedback = message;
    radial.feedback_time = 90.f;
}

#include "radial_crafting.inc"

static const char *radial_use_problem(Word actor, unsigned item, unsigned stock, bool allow_craft)
{
    const struct MedicineDose *dose = medicine_dose(item);
    if (stock && dose && dose->mushroom_effect && !hunter_can_eat_mushrooms(actor)) return "需要食用蘑菇技能";
    if (stock) return 0;
    const struct RadialRecipe *recipe = allow_craft ? radial_recipe(item) : 0;
    if (!recipe) return "道具不足";
    if (!native_radial_quantity) return "当前无法调合";
    return radial_craft_problem(actor, recipe, 0);
}

static const char *begin_radial_item(Word actor, unsigned item, const struct RadialRecipe *recipe)
{
    uint16_t group = 0, action = 0, param = 12, detail = 0xffff;
    Word related = 0, heading = FIELD(Word, actor, ADVANCE_TARGET_HEADING);
    Word entry = FIELD(Word, FIELD(Word, actor, 0), 0x5b8);
    if (entry != base + 0x2f80f8) return "当前无法使用";
    if (recipe) {
        bool healing_only = item == 9 || item == 10 || item == 1716 || item == 1717;
        const struct MedicineDose *dose = medicine_dose(item);
        if (single_drink_unneeded(actor, item) ||
            (dose && dose->take && take_unneeded(actor, item)) ||
            (healing_only && FIELD(int16_t, actor, MEDICINE_HP) >= FIELD(int16_t, actor, MEDICINE_MAX_HP) &&
             !medicine_can_share(actor))) return "当前无法使用";
    }
    ResolveItem resolve = (ResolveItem)(uintptr_t)entry;
    /* GU checks stock first, then status and action eligibility. Resolve a
       proposed craft without changing the pouch until these checks pass. */
    if (recipe || unlimited_whetstone(item)) {
        resolving_actor = actor;
        resolving_item = item;
    }
    Word result = resolve(actor, &group, &action, &param, &heading, item, &detail, &related);
    resolving_actor = resolving_item = 0;
    if (result != 1 || group != 1 || !action || related) return "当前无法使用";

    struct RadialCraftStock before;
    if (recipe) {
        const char *problem = craft_radial_batch(actor, recipe, &before);
        if (problem) return problem;
    }

    /* The native item-bar command publishes the chosen item and its use flag
       before submitting the returned action. All consumption happens later. */
    unsigned previous = FIELD(uint16_t, actor, MEDICINE_ITEM);
    Word flags = FIELD(Word, actor, 0x2500);
    FIELD(uint16_t, actor, MEDICINE_ITEM) = item;
    FIELD(Word, actor, 0x2500) = flags | 0x10;
    if (native_sharpen && action == RADIAL_SHARPEN && (FIELD(uint8_t, actor, DRAWN) & 1) &&
        (item == RADIAL_WHETSTONE || item == 362 || item == 1720)) {
#ifdef RISE_LS_ITEMS
        unsigned first = 400, end_frame = 150;
#else
        unsigned first = FIELD(Word, actor, CB_FORM) ? 400 : 403;
        unsigned end_frame = first == 400 ? 126 : 150;
#endif
        unsigned slots[] = {first, first + 1, first + 2};
        if (contains_motion_set(actor, slots, 3)) {
            drawn_sharpen.actor = actor;
            drawn_sharpen.area = FIELD(uint8_t, actor, ROLL_AREA);
            drawn_sharpen.first_slot = first;
            drawn_sharpen.end_frame = end_frame;
            drawn_sharpen.passes = item == 362 ? 2 : 4;
            if (call(0x2864c4, actor, 0x51, 0, 0) || call(0x2864c4, actor, 0x115, 0, 0) ||
                call(0x2864c4, actor, 0x127, 0, 0)) drawn_sharpen.passes = 1;
            drawn_sharpen.phase = GRIND_START;
            drawn_sharpen.bound = false;
        }
    }
    original_action(actor, group, action, param | (detail == 0xffff ? 0 : 0x20));
    if (is_action(actor, group, action)) {
        if (unlimited_whetstone(item) && action == RADIAL_SHARPEN) sharpening_actor = actor;
        if (recipe) {
            radial_feedback("已调合，开始使用");
            forge_log(1, "[rise-items] radial crafted %u for immediate use (Sunbreak recipe %u)", item, recipe->source);
        }
        return 0;
    }
    if (action == RADIAL_SHARPEN) drawn_sharpen.actor = 0;
    FIELD(uint16_t, actor, MEDICINE_ITEM) = previous;
    FIELD(Word, actor, 0x2500) = flags;
    if (recipe && !restore_radial_batch(actor, recipe, &before)) return "调合结算失败";
    return "当前无法使用";
}

static unsigned selected_item(Word actor)
{
    /* Native Y normally resolves the cursor slot and uses the ID only when
       the item's native selection flag requests it. */
    bool by_item = (FIELD(Word, actor, 0x2500) & 0x400) != 0;
    unsigned selected = FIELD(uint16_t, actor, by_item ? 0x329c : RADIAL_ITEM_CURSOR);
    Word row = call(by_item ? 0x28802c : 0x287fec, actor, selected, 2, 0);
    return row ? FIELD(uint16_t, row, 0) : 0;
}

static bool begin_selected_item(Word actor)
{
    unsigned item = selected_item(actor);
    return item && !begin_radial_item(actor, item, 0);
}

static void queue_item_use(Word actor, unsigned item, bool allow_craft)
{
    if (radial.pending) return;
    unsigned stock = radial_quantity(actor, item);
    const char *problem = radial_use_problem(actor, item, stock, allow_craft);
    if (problem) {
        radial_feedback(problem);
        return;
    }
    radial.pending = item;
    radial.pending_craft = !stock && allow_craft;
    radial.area = FIELD(uint8_t, actor, ROLL_AREA);
    radial.timeout = 160.f;
    radial.sheathing = false;
}

static bool queue_selected_item(Word actor)
{
    if (!radial_ready || radial.actor != actor) return false;
    unsigned item = selected_item(actor);
    if (!radial_catalog_item(item)->id && !medicine_dose(item)) return false;
    queue_item_use(actor, item, false);
    return true;
}

static void update_radial_item(Word actor, float step)
{
    if (!radial.pending) return;
    radial.timeout -= step;
    unsigned group = FIELD(uint16_t, actor, ACTION_GROUP);
    unsigned action = FIELD(uint16_t, actor, ACTION_NO);
    bool drowsy_drink = radial.pending == MEDICINE_ENERGY_DRINK && hunter_drowsy(actor);
    if (FIELD(uint8_t, actor, ROLL_AREA) != radial.area || radial.timeout <= 0.f ||
        (!drowsy_drink && (FIELD(uint8_t, actor, PHYSICS_MODE) != 0 || group == 64)) ||
        (group == 1 && roll_action(action))) {
        radial.pending = 0;
        radial_feedback("道具使用已取消");
        return;
    }
    if (group == 1 && blade_sheathe_request(action)) {
        radial.sheathing = true;
        return;
    }
    if (!drowsy_drink && !scroll_idle(actor)) {
        if (!radial.sheathing && (group == 16 || group == 32)) return;
        radial.pending = 0;
        radial_feedback("当前无法使用");
        return;
    }
    unsigned item = radial.pending;
    if (!drowsy_drink && (FIELD(uint8_t, actor, DRAWN) & 1) &&
        !(radial_catalog_item(item)->flags & RADIAL_USE_DRAWN)) {
        if (!radial.sheathing) {
            unsigned sheathe = blade_sheathe_action(actor);
            original_action(actor, 1, sheathe, 0);
            radial.sheathing = is_action(actor, 1, sheathe);
        }
        return;
    }
    radial.pending = 0;
    unsigned stock = radial_quantity(actor, item);
    const char *problem = radial_use_problem(actor, item, stock, radial.pending_craft);
    if (!problem) problem = begin_radial_item(actor, item, stock ? 0 : radial_recipe(item));
    if (problem) radial_feedback(problem);
    else forge_log(1, "[rise-items] radial item %u started through native action %u", item,
        FIELD(uint16_t, actor, ACTION_NO));
}

static unsigned radial_sector(int x, int y)
{
    int ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
    if (ax * 1000 < ay * 414) return y > 0 ? 0 : 4;
    if (ay * 1000 < ax * 414) return x > 0 ? 2 : 6;
    if (y > 0) return x > 0 ? 1 : 7;
    return x > 0 ? 3 : 5;
}

static void confirm_radial(Word actor)
{
    if (radial.selected == RADIAL_NONE || radial.pending) return;
    unsigned item = current_radial_item(radial.selected);
    if (!item) return;
    if (radial_catalog_item(item)->flags & RADIAL_CRAFT_ONLY) {
        const char *problem = radial_quantity(actor, item) ? "已有成品" :
            craft_radial_batch(actor, radial_recipe(item), 0);
        radial_feedback(problem ? problem : "已调合");
        return;
    }
    queue_item_use(actor, item, true);
}

/* The stock 1:90 handler applies its item at the F260 crossing. Its
 * inventory and sharpness helpers are also valid on the Sunbreak end cue. */
static bool settle_drawn_sharpen(Word actor)
{
    unsigned item = FIELD(uint16_t, actor, MEDICINE_ITEM);
    if (!radial_quantity(actor, item)) return false;
    Word quest = FIELD(Word, FIELD(Word, base, 0x1838d28), 0);
    if (call(0x3a5ed0, quest, 5, 1, 0)) return false;
    if (!unlimited_whetstone(item)) {
        MedicineCall5 consume = (MedicineCall5)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x360);
        consume(actor, item, (Word)-1, 0, 0);
    }
    call(0x2ad288, actor, item == 1720 ? 100 : 150, 0, 0);
    if (FIELD(Word, actor, 0x2774) >= FIELD(Word, actor, 0x2778)) FIELD(Word, actor, 0x29d0) = 0;
    if (call(0x2864c4, actor, 0x59, 0, 0)) {
        typedef float (__attribute__((pcs("aapcs-vfp"))) *PolishDuration)(Word, float);
        PolishDuration duration = (PolishDuration)(uintptr_t)(base + 0x2fd67c);
        FIELD(float, actor, 0x277c) = duration(actor, 3600.f);
    }
    return true;
}

static bool bind_grind_phase(Word actor, enum GrindPhase phase)
{
    if (!play_private_motion(actor, drawn_sharpen.first_slot + phase, &drawn_sharpen.alias)) return false;
    drawn_sharpen.phase = phase;
    drawn_sharpen.bound = true;
    return true;
}

static Word sharpen_action(Word actor, Word b, Word c, Word d)
{
    if (actor != drawn_sharpen.actor || !is_action(actor, 1, RADIAL_SHARPEN) ||
        FIELD(uint8_t, actor, ROLL_AREA) != drawn_sharpen.area || !combat_active(actor))
        return native_sharpen(actor, b, c, d);
    if (!drawn_sharpen.bound) {
        call(0x282fd8, actor, 0, 0, 0);
        call(0x283238, actor, 0, 0x200000, 0);
        if (!bind_grind_phase(actor, GRIND_START)) request_action(actor, 1, 0);
        return 0;
    }
    if (FIELD(uint16_t, actor, MAIN_MOTION) != 0x500 + drawn_sharpen.alias) {
        request_action(actor, 1, 0);
        return 0;
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    enum GrindPhase phase = drawn_sharpen.phase;
    Word pad = gameplay_pad();
    bool can_roll = phase == GRIND_MAIN || (phase == GRIND_END && frame >= 110.f);
#ifdef RISE_LS_ITEMS
    /* The Long Sword uses GU's ground roll, with no Charge Blade roll hook. */
    can_roll = can_roll && !FIELD(uint8_t, actor, PHYSICS_MODE);
#else
    can_roll = can_roll && can_rise_roll(actor);
#endif
    if (can_roll && pad && (FIELD(Word, pad, PAD_PRESSED) & PAD_B) &&
        !weapon_commands_suppressed(actor) && FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
        request_rise_roll(actor, input_heading(actor));
        return 0;
    }
    if (phase == GRIND_START && frame >= 58.f) {
        if (!bind_grind_phase(actor, GRIND_MAIN)) request_action(actor, 1, 0);
    } else if (phase == GRIND_MAIN && frame >= 50.f) {
        if (--drawn_sharpen.passes) {
            if (!bind_grind_phase(actor, GRIND_MAIN)) request_action(actor, 1, 0);
        } else if (!bind_grind_phase(actor, GRIND_END) || !settle_drawn_sharpen(actor)) {
            request_action(actor, 1, 0);
        }
    } else if (phase == GRIND_END && (frame >= drawn_sharpen.end_frame ||
        (frame >= 120.f && FIELD(uint16_t, actor, STICK_MAGNITUDE) >= FIELD_STICK_MIN))) {
        request_action(actor, 1, 0);
    }
    return 0;
}

static void update_radial(Word actor)
{
    if (!actor || sharpening_actor != actor || !is_action(actor, 1, RADIAL_SHARPEN)) sharpening_actor = 0;
    Word pad = actor ? gameplay_pad() : 0;
    if (drawn_sharpen.actor && (actor != drawn_sharpen.actor || !is_action(actor, 1, RADIAL_SHARPEN) ||
        FIELD(uint8_t, actor, ROLL_AREA) != drawn_sharpen.area)) drawn_sharpen.actor = 0;
    unsigned character = pad ? book_character() : BOOK_CHARACTERS;
    if (!radial_ready || !pad || character >= BOOK_CHARACTERS ||
        !radial_loaded || scroll_menu_open() || forge_graphics_isMenuOpen()) {
        radial.actor = 0;
        radial.fading_out = false;
        radial.open = radial.camera_until_neutral = false;
        radial.stick_armed = false;
        radial.held = radial.feedback_time = 0.f;
        radial.pending = radial.command_latch = 0;
        return;
    }
    if (radial.actor != actor || radial.character != character) {
        radial.actor = actor;
        radial.character = character;
        radial.page = 0;
        radial.fading_out = false;
        radial.open = radial.camera_until_neutral = false;
        radial.stick_armed = false;
        radial.held = radial.feedback_time = 0.f;
        radial.pending = radial.command_latch = 0;
    }
    float step = FIELD(float, actor, 0x1c);
    if (radial.open || radial.fading_out) {
        radial.transition += step;
        if (radial.transition >= 7.f) {
            radial.transition = 7.f;
            radial.fading_out = false;
        }
    }
    if (radial.feedback_time > 0.f) radial.feedback_time -= step;
    update_radial_item(actor, step);
    unsigned buttons = FIELD(Word, pad, PAD_HELD), edges = FIELD(Word, pad, PAD_PRESSED);
    radial.command_latch &= buttons;
    int x = FIELD(int32_t, pad, RADIAL_AXIS_X), y = FIELD(int32_t, pad, RADIAL_AXIS_Y);
    unsigned tilt = radial_tilt_squared(x, y);
    bool neutral = tilt < RADIAL_CENTER * RADIAL_CENTER;
    if (neutral && !radial.open) radial.camera_until_neutral = false;
    if (!(buttons & RADIAL_L)) {
        radial.stick_armed = neutral;
        if (radial.open) {
            radial.fading_out = true;
            radial.transition = 0.f;
        }
        if (radial.open && !neutral) radial.camera_until_neutral = true;
        radial.open = false;
        radial.held = 0.f;
        return;
    }
    if (neutral) radial.stick_armed = true;
    radial.held += step;
    if (!radial.open && radial.held < RADIAL_HOLD && !radial_open_chord(pad)) return;
    if (!radial.open) {
        radial.open = true;
        radial.fading_out = false;
        radial.transition = 0.f;
        radial.selected = RADIAL_NONE;
        radial.suppress_release = !radial.stick_armed;
    }
    radial.command_latch = buttons & (RADIAL_ZR | PAD_ZL | PAD_X | PAD_A | PAD_B);
    unsigned page = radial.page;
    if (edges & RADIAL_UP) radial.page = 0;
    else if (edges & RADIAL_RIGHT) radial.page = 1;
    else if (edges & RADIAL_DOWN) radial.page = 2;
    else if (edges & RADIAL_LEFT) radial.page = 3;
    else if (edges & RADIAL_ZR) radial.page = (page + 1) % RADIAL_PAGES;
    if (page != radial.page) {
        radial.selected = RADIAL_NONE;
        radial.suppress_release = !neutral;
    }
    unsigned confirm = current_radial_profile()->confirm;
    if (neutral) {
        if (confirm == RADIAL_RELEASE && !radial.suppress_release) confirm_radial(actor);
        radial.selected = RADIAL_NONE;
        radial.suppress_release = false;
    } else {
        if (tilt >= RADIAL_TILT * RADIAL_TILT)
            radial.selected = radial_sector(x, y);
        if (confirm == RADIAL_CLICK && (edges & RADIAL_STICK_CLICK)) confirm_radial(actor);
    }
    for (unsigned i = 0; i < RADIAL_SLOTS; ++i) {
        unsigned item = current_radial_item(i);
        radial.counts[i] = radial_quantity(actor, item);
        radial.available[i] = !radial_use_problem(actor, item, radial.counts[i], true);
    }
}

static Word radial_camera(Word view, Word b, Word c, Word d)
{
    if (view && radial.actor && FIELD(Word, view, 0x85c) == radial.actor &&
        (radial.open || radial.camera_until_neutral || radial_open_chord(gameplay_pad())))
        return view;
    return native_radial_camera(view, b, c, d);
}

static void install_radial(void)
{
    if (!morph_weapon_entry(0x255cc, 0xe92d4ff0, 0xe24dd004) ||
        !morph_weapon_entry(0x28813c, 0xe92d4010, 0xe1a04001) ||
        !morph_weapon_entry(0x2f80f8, 0xe92d47f0, 0xe24dd008)) return;
    forge_hook_create((void *)(uintptr_t)(base + 0x255cc), (void *)radial_camera, (void **)&native_radial_camera);
    radial_ready = native_radial_camera != 0;
    if (radial_ready && morph_weapon_entry(0x19b7fc, 0xe92d4ff0, 0xe24dd004)) {
        forge_hook_create((void *)(uintptr_t)(base + 0x19b7fc), (void *)preserve_whetstone,
            (void **)&native_pouch_change);
        if (native_pouch_change)
            forge_hook_create((void *)(uintptr_t)(base + 0x28813c), (void *)wheel_item_count,
                (void **)&native_radial_quantity);
    }
    if (radial_ready && morph_weapon_entry(0x2d6634, 0xe92d4830, 0xe24dd008))
        forge_hook_create((void *)(uintptr_t)(base + 0x2d6634), (void *)sharpen_action, (void **)&native_sharpen);
    if (radial_ready) {
        radial_crafting_ready = morph_weapon_entry(RADIAL_POUCH_CHANGE, 0xe92d4070, 0xe1a04003) &&
            morph_weapon_entry(RADIAL_ITEM_DATA, 0xe590001c, 0xeafff8bf);
        forge_log(1, "[rise-items] quest item wheel ready (crafting %s)", radial_crafting_ready ? "ready" : "unavailable");
    }
}
