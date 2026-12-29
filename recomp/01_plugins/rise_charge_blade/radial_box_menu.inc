/* Four pages of eight shortcuts share the character profile used in quests. */
static unsigned wheel_group, wheel_slot, wheel_page, wheel_character;
static unsigned wheel_stick_slot;
enum { WHEEL_PAGE_ROWS = 4, WHEEL_ITEM_COUNT = sizeof(radial_catalog) / sizeof(*radial_catalog) };
static const char *const wheel_groups[] = {"第1组　上", "第2组　右", "第3组　下", "第4组　左"};
static const char *const wheel_directions[] = {"上", "右上", "右", "右下", "下", "左下", "左", "左上"};

/* GUI text can outlive the input callback. The longest catalog name fits
 * comfortably on one native menu row, including its direction prefix. */
static char wheel_slot_labels[WHEEL_PAGE_ROWS][64];
static char wheel_page_help[80];
static char wheel_item_title[48];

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

static void describe_wheel_row(Word down, unsigned row)
{
    const char *title = "道具轮盘预设", *detail = "";
    if (book_view == WHEEL_GROUP && row < RADIAL_PAGES) {
        title = wheel_groups[row];
        detail = "选择要编辑的轮盘组。任务中按住 L，用十字键切换到对应组。";
    } else if (book_view == WHEEL_SLOT && row < WHEEL_PAGE_ROWS) {
        unsigned slot = wheel_page * WHEEL_PAGE_ROWS + row;
        title = radial_catalog_item(wheel_entry(slot))->name;
        detail = "选中方向后按 A 选择道具。";
    } else if (book_view == WHEEL_ITEM && wheel_page * BOOK_ROW_COUNT + row < WHEEL_ITEM_COUNT) {
        const struct RadialItem *item = &radial_catalog[wheel_page * BOOK_ROW_COUNT + row];
        title = item->name;
        detail = !item->id ? "清空这个方向。" : (item->flags & RADIAL_CRAFT_ONLY) ?
            "这项是调合素材，缺货时调合一份。" : "有库存时直接使用，缺货时自动尝试调合。";
    }
    set_text(down, 2, 2, title);
    set_text(down, 3, 2, detail);
}

static void show_wheel_menu(Word box, enum BookMenuView view, unsigned selected)
{
    const char *rows[BOOK_ROW_COUNT];
    const char *title = "道具轮盘预设";
    const char *help = "A 选择  B 返回";
    unsigned count = RADIAL_PAGES, marked = BOOK_ROW_COUNT;
    if (view == WHEEL_GROUP) {
        for (unsigned i = 0; i < count; ++i) rows[i] = wheel_groups[i];
    } else if (view == WHEEL_SLOT) {
        title = wheel_groups[wheel_group];
        help = "右摇杆选方向  L/R 翻页  A 选道具";
        count = WHEEL_PAGE_ROWS;
        for (unsigned i = 0; i < count; ++i) {
            unsigned slot = wheel_page * WHEEL_PAGE_ROWS + i;
            const char *name = radial_catalog_item(wheel_entry(slot))->name;
            join_wheel_text(wheel_slot_labels[i], sizeof(wheel_slot_labels[i]), wheel_directions[slot], "　", name);
            rows[i] = wheel_slot_labels[i];
        }
    } else {
        unsigned first = wheel_page * BOOK_ROW_COUNT;
        count = WHEEL_ITEM_COUNT - first;
        if (count > BOOK_ROW_COUNT) count = BOOK_ROW_COUNT;
        join_wheel_text(wheel_item_title, sizeof(wheel_item_title), wheel_directions[wheel_slot], "　", "选择道具");
        title = wheel_item_title;
        help = "L/R 翻页  A 确定并保存  B 返回";
        for (unsigned i = 0; i < count; ++i) {
            const struct RadialItem *item = &radial_catalog[first + i];
            rows[i] = item->name;
            if (wheel_entry(wheel_slot) == item->id) marked = i;
        }
    }
    if (view == WHEEL_SLOT || view == WHEEL_ITEM) {
        unsigned page = wheel_page + 1;
        unsigned total = view == WHEEL_SLOT ? RADIAL_SLOTS / WHEEL_PAGE_ROWS :
            (WHEEL_ITEM_COUNT + BOOK_ROW_COUNT - 1) / BOOK_ROW_COUNT;
        char counter[] = {'0' + page / 10, '0' + page % 10, '/', '0' + total / 10, '0' + total % 10, 0};
        if (total < 10) { counter[3] = counter[4]; counter[4] = 0; }
        join_wheel_text(wheel_page_help, sizeof(wheel_page_help), counter + (page < 10), "  ", help);
        help = wheel_page_help;
    }
    show_box_list(box, view, selected < count ? selected : count - 1, count, title, rows, marked, help);
}

static void return_to_wheel_slot(Word box)
{
    wheel_page = wheel_slot / WHEEL_PAGE_ROWS;
    show_wheel_menu(box, WHEEL_SLOT, wheel_slot % WHEEL_PAGE_ROWS);
}

static bool assign_wheel_slot(uint16_t item)
{
    struct RadialProfile next = radial_save.profiles[wheel_character];
    if (next.items[wheel_group][wheel_slot] != item) {
        next.items[wheel_group][wheel_slot] = item;
        if (!save_radial_profile(wheel_character, &next)) return false;
    }
    if (radial_editor.character == wheel_character) {
        radial_editor.draft.items[wheel_group][wheel_slot] = item;
        if (radial_editor.save_requested) radial_editor.request.items[wheel_group][wheel_slot] = item;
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
        else return_to_wheel_slot(box);
    } else if ((pressed & (SETTINGS_BOOK_LEFT | SETTINGS_BOOK_RIGHT)) &&
               (book_view == WHEEL_SLOT || book_view == WHEEL_ITEM)) {
        unsigned pages = book_view == WHEEL_SLOT ? RADIAL_SLOTS / WHEEL_PAGE_ROWS :
            (WHEEL_ITEM_COUNT + BOOK_ROW_COUNT - 1) / BOOK_ROW_COUNT;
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
            wheel_stick_slot = RADIAL_NONE;
            show_wheel_menu(box, WHEEL_SLOT, 0);
        } else if (book_view == WHEEL_SLOT) {
            wheel_slot = wheel_page * WHEEL_PAGE_ROWS + row;
            unsigned index = radial_catalog_item(wheel_entry(wheel_slot)) - radial_catalog;
            wheel_page = index / BOOK_ROW_COUNT;
            show_wheel_menu(box, WHEEL_ITEM, index % BOOK_ROW_COUNT);
        } else {
            unsigned index = wheel_page * BOOK_ROW_COUNT + row;
            if (index >= WHEEL_ITEM_COUNT) return;
            if (assign_wheel_slot(radial_catalog[index].id)) {
                sound = 6;
                return_to_wheel_slot(box);
            } else {
                sound = 3;
                set_text(FIELD(Word, box, 8), 3, 2, "预设未保存，请重试。");
            }
        }
    } else if (book_view == WHEEL_SLOT) {
        Word pad = gameplay_pad();
        if (!pad) return;
        int x = FIELD(int32_t, pad, RADIAL_AXIS_X), y = FIELD(int32_t, pad, RADIAL_AXIS_Y);
        unsigned tilt = radial_tilt_squared(x, y);
        if (tilt < RADIAL_CENTER * RADIAL_CENTER) wheel_stick_slot = RADIAL_NONE;
        if (tilt < RADIAL_TILT * RADIAL_TILT) return;
        unsigned slot = radial_sector(x, y);
        if (slot == wheel_stick_slot) return;
        wheel_stick_slot = slot;
        if (slot == wheel_page * WHEEL_PAGE_ROWS + row) return;
        wheel_page = slot / WHEEL_PAGE_ROWS;
        show_wheel_menu(box, WHEEL_SLOT, slot % WHEEL_PAGE_ROWS);
    } else return;
    call(0x54f260, 0, sound, 0, 0);
}
