/* Four pages of eight shortcuts share the character profile used in quests. */
static unsigned wheel_group, wheel_slot, wheel_page, wheel_character;
static unsigned wheel_mode, wheel_count;
static const char *const wheel_groups[] = {"第1组　上", "第2组　右", "第3组　下", "第4组　左"};
static const char *const wheel_directions[] = {"上", "右上", "右", "右下", "下", "左下", "左", "左上"};
static const char *const wheel_modes[] = {"使用道具", "调合一次", "批量调合", "清空栏位"};
static const unsigned wheel_flags[] = {RADIAL_USE, RADIAL_CRAFT_ONE, RADIAL_CRAFT_ALL};
static const struct RadialItem *wheel_choices[sizeof(radial_catalog) / sizeof(*radial_catalog)];

/* GUI text can outlive the input callback. The longest catalog name fits
 * comfortably on one native menu row, including its direction prefix. */
static char wheel_slot_labels[4][64];
static char wheel_page_help[80];

static void join_wheel_text(char *out, unsigned size, const char *a, const char *b, const char *c)
{
    const char *parts[] = {a, b, c};
    for (unsigned i = 0; i < 3; ++i)
        for (const char *p = parts[i]; *p && size > 1; ++p, --size) *out++ = *p;
    *out = 0;
}

static unsigned wheel_entry(unsigned slot)
{
    return radial_save.profiles[wheel_character].items[wheel_group][slot];
}

static unsigned wheel_entry_mode(unsigned entry)
{
    unsigned flags = entry & ~RADIAL_ITEM_MASK;
    if (!entry) return 3;
    return flags == RADIAL_CRAFT_ALL ? 2 : flags == RADIAL_CRAFT_ONE ? 1 : 0;
}

static unsigned make_wheel_choices(void)
{
    unsigned current = wheel_entry(wheel_slot) & RADIAL_ITEM_MASK, selected = 0;
    wheel_count = 0;
    for (unsigned i = 1; i < sizeof(radial_catalog) / sizeof(*radial_catalog); ++i) {
        const struct RadialItem *item = &radial_catalog[i];
        if (wheel_mode ? !radial_recipe(item->id) : (item->flags & RADIAL_CRAFT_ONLY)) continue;
        if (item->id == current) selected = wheel_count;
        wheel_choices[wheel_count++] = item;
    }
    return selected;
}

static void describe_wheel_row(Word down, unsigned row)
{
    const char *title = "道具轮盘预设", *detail = "";
    if (book_view == WHEEL_GROUP && row < RADIAL_PAGES) {
        title = wheel_groups[row];
        detail = "选择要编辑的轮盘组。任务中按住 L，用十字键切换到对应组。";
    } else if (book_view == WHEEL_SLOT && row < 4) {
        unsigned slot = wheel_page * 4 + row;
        unsigned entry = wheel_entry(slot);
        title = radial_catalog_item(entry & RADIAL_ITEM_MASK)->name;
        detail = entry ? wheel_modes[wheel_entry_mode(entry)] : "该方向尚未分配。";
    } else if (book_view == WHEEL_MODE && row < 4) {
        static const char *const help[] = {"指定该方向使用的道具。", "用背包中的素材调合一次。",
            "用背包中的素材尽量调合。", "按 A 清空并保存这个方向。"};
        title = wheel_directions[wheel_slot];
        detail = help[row];
    } else if (book_view == WHEEL_ITEM && wheel_page * BOOK_ROW_COUNT + row < wheel_count) {
        title = wheel_choices[wheel_page * BOOK_ROW_COUNT + row]->name;
        detail = "按 A 将道具分配到选中的方向并保存。";
    }
    set_text(down, 2, 2, title);
    set_text(down, 3, 2, detail);
}

static void show_wheel_menu(Word box, enum BookMenuView view, unsigned selected)
{
    const char *rows[BOOK_ROW_COUNT];
    const char *title = "道具轮盘预设";
    const char *help = "A 选择  B 返回";
    unsigned count = 4, marked = BOOK_ROW_COUNT;
    if (view == WHEEL_GROUP) {
        for (unsigned i = 0; i < count; ++i) rows[i] = wheel_groups[i];
    } else if (view == WHEEL_SLOT) {
        title = wheel_groups[wheel_group];
        help = "L/R 翻页  A 编辑栏位  B 返回";
        for (unsigned i = 0; i < count; ++i) {
            unsigned slot = wheel_page * 4 + i;
            const char *name = radial_catalog_item(wheel_entry(slot) & RADIAL_ITEM_MASK)->name;
            join_wheel_text(wheel_slot_labels[i], sizeof(wheel_slot_labels[i]), wheel_directions[slot], "　", name);
            rows[i] = wheel_slot_labels[i];
        }
    } else if (view == WHEEL_MODE) {
        title = wheel_directions[wheel_slot];
        marked = wheel_entry_mode(wheel_entry(wheel_slot));
        for (unsigned i = 0; i < count; ++i) rows[i] = wheel_modes[i];
    } else {
        unsigned first = wheel_page * BOOK_ROW_COUNT;
        count = wheel_count - first;
        if (count > BOOK_ROW_COUNT) count = BOOK_ROW_COUNT;
        title = wheel_modes[wheel_mode];
        help = "L/R 翻页  A 确定并保存  B 返回";
        for (unsigned i = 0; i < count; ++i) {
            const struct RadialItem *item = wheel_choices[first + i];
            rows[i] = item->name;
            if (wheel_entry(wheel_slot) == (item->id | wheel_flags[wheel_mode])) marked = i;
        }
    }
    if (view == WHEEL_SLOT || view == WHEEL_ITEM) {
        unsigned page = wheel_page + 1;
        unsigned total = view == WHEEL_SLOT ? 2 : (wheel_count + BOOK_ROW_COUNT - 1) / BOOK_ROW_COUNT;
        char counter[] = {'0' + page / 10, '0' + page % 10, '/', '0' + total / 10, '0' + total % 10, 0};
        if (total < 10) { counter[3] = counter[4]; counter[4] = 0; }
        join_wheel_text(wheel_page_help, sizeof(wheel_page_help), counter + (page < 10), "  ", help);
        help = wheel_page_help;
    }
    show_box_list(box, view, selected < count ? selected : count - 1, count, title, rows, marked, help);
}

static void return_to_wheel_slot(Word box)
{
    wheel_page = wheel_slot / 4;
    show_wheel_menu(box, WHEEL_SLOT, wheel_slot % 4);
}

static bool assign_wheel_slot(unsigned entry)
{
    struct RadialProfile next = radial_save.profiles[wheel_character];
    if (next.items[wheel_group][wheel_slot] != entry) {
        next.items[wheel_group][wheel_slot] = (uint16_t)entry;
        if (!save_radial_profile(wheel_character, &next)) return false;
    }
    if (radial_editor.character == wheel_character) {
        radial_editor.draft.items[wheel_group][wheel_slot] = (uint16_t)entry;
        if (radial_editor.save_requested) radial_editor.request.items[wheel_group][wheel_slot] = (uint16_t)entry;
        if (radial_editor.page == wheel_group && radial_editor.slot == wheel_slot)
            radial_editor.mode = entry & ~RADIAL_ITEM_MASK;
    }
    return true;
}

static void update_wheel_menu(Word box, Word pressed)
{
    unsigned row = FIELD(uint8_t, box, 25);
    unsigned sound = 0;
    if (wheel_character != book_character()) { close_book_menu(box); return; }
    if (pressed & 0x4000) {
        sound = 2;
        if (book_view == WHEEL_GROUP) close_book_menu(box);
        else if (book_view == WHEEL_SLOT) show_wheel_menu(box, WHEEL_GROUP, wheel_group);
        else if (book_view == WHEEL_MODE) return_to_wheel_slot(box);
        else show_wheel_menu(box, WHEEL_MODE, wheel_mode);
    } else if ((pressed & (SETTINGS_BOOK_LEFT | SETTINGS_BOOK_RIGHT)) &&
               (book_view == WHEEL_SLOT || book_view == WHEEL_ITEM)) {
        unsigned pages = book_view == WHEEL_SLOT ? 2 : (wheel_count + BOOK_ROW_COUNT - 1) / BOOK_ROW_COUNT;
        wheel_page = (wheel_page + (pressed & SETTINGS_BOOK_RIGHT ? 1 : pages - 1)) % pages;
        show_wheel_menu(box, book_view, row);
    } else if (pressed & 0x50) {
        call(0x54ee98, box + 12, pressed & 0x50, 0, 0);
        call(0x548e24, box, 0, 0, 0);
        return;
    } else if (pressed & ACCEPT) {
        sound = 1;
        if (book_view == WHEEL_GROUP) {
            wheel_group = row;
            wheel_page = 0;
            show_wheel_menu(box, WHEEL_SLOT, 0);
        } else if (book_view == WHEEL_SLOT) {
            wheel_slot = wheel_page * 4 + row;
            show_wheel_menu(box, WHEEL_MODE, wheel_entry_mode(wheel_entry(wheel_slot)));
        } else if (book_view == WHEEL_MODE && row < 3) {
            wheel_mode = row;
            unsigned index = make_wheel_choices();
            wheel_page = index / BOOK_ROW_COUNT;
            show_wheel_menu(box, WHEEL_ITEM, index % BOOK_ROW_COUNT);
        } else {
            unsigned entry = book_view == WHEEL_ITEM ?
                wheel_choices[wheel_page * BOOK_ROW_COUNT + row]->id | wheel_flags[wheel_mode] : 0;
            if (assign_wheel_slot(entry)) {
                sound = 6;
                return_to_wheel_slot(box);
            } else {
                sound = 3;
                set_text(FIELD(Word, box, 8), 3, 2, "预设未保存，请重试。");
            }
        }
    } else return;
    call(0x54f260, 0, sound, 0, 0);
}
