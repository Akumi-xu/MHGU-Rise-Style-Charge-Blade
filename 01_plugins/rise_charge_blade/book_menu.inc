/* Reuse the equipment box's native list, selection marker and descriptions. */
enum BookMenuRow {
    BOOK_ENHANCEMENT, BOOK_PHIAL, BOOK_MORPH, BOOK_ZLX, BOOK_ZLA, BOOK_SLIDE, BOOK_ROW_COUNT,
};
enum BookMenuView { BOOK_CLOSED, BOOK_PAGE, BOOK_PICKER, WHEEL_GROUP, WHEEL_SLOT, WHEEL_ITEM };
static enum BookMenuView book_view;
static unsigned edit_book, pick_row;
static bool book_art_window_visible, book_art_list_visible, book_detail_pages_visible;
static const unsigned book_nodes[BOOK_ROW_COUNT] = {7, 8, 9, 0xa, 0x46, 0x47};
static const char *const book_titles[] = {"红书替换技", "蓝书替换技"};
static const struct {
    const char *name, *description;
    unsigned count;
    const char *choices[3];
} book_rows[BOOK_ROW_COUNT] = {
    [BOOK_ENHANCEMENT] = {"剑斧强化", "选择高压回填后强化剑或斧。", 2, {"高压回填斩", "高压回填斧斩"}},
    [BOOK_PHIAL] = {"瓶追击", "选择剑强化后立即追击，或留下可引爆的撞针。", 2, {"瓶追击", "撞针"}},
    [BOOK_MORPH] = {"变形攻击", "在普通变形与反击特化变形之间选择。", 2, {"反击特化变形斩", "变形斩"}},
    [BOOK_ZLX] = {"铁虫丝技 ZL+X", "拔刀时按 ZL+X 发动。", 2, {"变形前进", "空中冲刺"}},
    [BOOK_ZLA] = {"铁虫丝技 ZL+A", "拔刀时按 ZL+A 发动。", 3, {"完全充能反击", "击斧跳跃", "随机应变之架势"}},
    [BOOK_SLIDE] = {"移动斩", "关闭后，剑式可移动斩的方向+A 按普通 A 派生。", 2, {"开启", "关闭"}},
};

static unsigned book_selection(unsigned page, unsigned slot);
static bool write_book_selection(unsigned page, unsigned slot, unsigned value);

static unsigned current_book_choice(unsigned row)
{
    uint16_t tag = current_tag();
    if (row == BOOK_ENHANCEMENT) return rise_tag_selects_saw(tag, edit_book);
    if (row == BOOK_PHIAL) return !!(tag & (edit_book ? RISE_PIN_BLUE : RISE_PIN_RED));
    if (row == BOOK_MORPH) return !!(tag & (edit_book ? RISE_MORPH_BLUE : RISE_MORPH_RED));
    return book_selection(edit_book, row - BOOK_ZLX);
}

static bool choose_book_option(unsigned row, unsigned value)
{
    if (current_book_choice(row) == value) return true;
    if (row >= BOOK_ZLX) return write_book_selection(edit_book, row - BOOK_ZLX, value);
    uint16_t tag = current_tag();
    if (row == BOOK_ENHANCEMENT)
        tag ^= edit_book ? RISE_BLUE_SAME : (RISE_TAG ^ RISE_SAW_TAG) | RISE_BLUE_SAME;
    else if (row == BOOK_PHIAL)
        tag ^= edit_book ? RISE_PIN_BLUE : RISE_PIN_RED;
    else
        tag ^= edit_book ? RISE_MORPH_BLUE : RISE_MORPH_RED;
    select_style(tag);
    return current_tag() == tag;
}

static void book_menu_prompt(Word box, const char *text)
{
    Word root = FIELD(Word, base, 0x1838bd8);
    Word gui = root ? FIELD(Word, root, 0) : 0;
    Word screen = gui ? call(0x55d2b4, gui, 0, 0, 0) : 0;
    Word help = screen ? call(0x65cb3c, screen, 4, 0, 0) : 0;
    if (!help) return;
    FIELD(uint16_t, help, 0x5a) = 0;
    call(0x54a7b0, box, 0, 0, 0);
    if (text) {
        Call draw = (Call)(uintptr_t)FIELD(Word, FIELD(Word, help, 0), 0x64);
        draw(help, (Word)(uintptr_t)text, 0, 0);
    }
}

static void describe_book_row(Word down, unsigned row)
{
    if (book_view == BOOK_PICKER) {
        set_text(down, 2, 2, book_rows[pick_row].choices[row]);
        set_text(down, 3, 2, book_rows[pick_row].description);
        return;
    }
    const char *parts[] = {"当前  ", book_rows[row].choices[current_book_choice(row)], "\n", book_rows[row].description};
    static char detail[192];
    char *out = detail;
    for (unsigned i = 0; i < sizeof(parts) / sizeof(*parts); ++i)
        for (const char *part = parts[i]; *part; ++part) *out++ = *part;
    *out = 0;
    set_text(down, 2, 2, book_rows[row].name);
    set_text(down, 3, 2, detail);
}

#ifdef RISE_LS_ITEMS
static void describe_wheel_row(Word down, unsigned row);
#endif

static Word describe(Word down, Word kind, Word row, Word page)
{
    if (!installed || !style_box || down != FIELD(Word, style_box, 8) || kind != 0)
        return native_description(down, kind, row, page);
    if (book_view != BOOK_CLOSED) {
        Word result = native_description(down, kind, 0, page);
#ifdef RISE_LS_ITEMS
        if (book_view >= WHEEL_GROUP) describe_wheel_row(down, row);
        else
#endif
        {
            unsigned count = book_view == BOOK_PICKER ? book_rows[pick_row].count : BOOK_ROW_COUNT;
            describe_book_row(down, row < count ? row : 0);
        }
        call(0x56e528, down, 6, 0, 0);
        return result;
    }
    if (row != STYLE_ROW) return native_description(down, kind, row, page);
    Word result = native_description(down, kind, 0, page);
    set_text(down, 2, 2, style_name);
    set_text(down, 3, 2, is_rise_tag(current_tag()) ? "A 设置替换技。" :
        "启用崛起风格后可在此设置两书的替换技。");
    return result;
}

/* All six rows share style_name. The unmodified GUI has three objects. */
static bool has_book_value_column(Word menu)
{
    Word layout = FIELD(Word, menu, 0x24);
    Word rows = FIELD(Word, layout, 0xf8);
    Word row = rows ? FIELD(Word, rows, book_nodes[0] * sizeof(Word)) : 0;
    Word root = row ? FIELD(Word, row, 0xdc) : 0;
    Word scene = root ? FIELD(Word, root, 0x9c) : 0;
    return scene && FIELD(uint16_t, scene, 4) == 4;
}

static void show_box_list(Word box, enum BookMenuView view, unsigned selected, unsigned count,
    const char *title, const char *const *rows, unsigned marked, const char *help)
{
    Word menu = FIELD(Word, box, 4);
    Word down = FIELD(Word, box, 8);
    if (book_view == BOOK_CLOSED) {
        /* menu_style: Anm_Window_sub00, Null_waza. menu_style_down: Null_arrow. */
        Word menu_layout = FIELD(Word, menu, 0x24), detail_layout = FIELD(Word, down, 0x24);
        book_art_window_visible = call(0x545600, menu_layout, 12, 0, 0);
        book_art_list_visible = call(0x545600, menu_layout, 13, 0, 0);
        book_detail_pages_visible = call(0x545600, detail_layout, 6, 0, 0);
        call(0x56e528, menu, 12, 0, 0);
        call(0x56e528, menu, 13, 0, 0);
        call(0x56e528, down, 6, 0, 0);
    }
    bool values = (book_view == BOOK_PAGE || view == BOOK_PAGE) && has_book_value_column(menu);
    if (values && book_view == BOOK_PAGE && view != BOOK_PAGE)
        for (unsigned i = 0; i < BOOK_ROW_COUNT; ++i) call(0x56e530, menu, book_nodes[i], 3, 0);
    book_view = view;
    call(0x54edec, box + 12, count, 1, 0);
    FIELD(uint8_t, box, 25) = selected;
    call(0x5c5500, FIELD(Word, menu, 88), count, 0, 0);
    set_text(menu, 5, 3, title);
    for (unsigned i = 0; i < count; ++i) {
        call(0x56e530, menu, book_nodes[i], 1, i == marked);
        set_text(menu, book_nodes[i], 2, rows[i]);
        if (values && view == BOOK_PAGE)
            set_text(menu, book_nodes[i], 3, book_rows[i].choices[current_book_choice(i)]);
    }
    call(0x548e24, box, 0, 0, 0);
    book_menu_prompt(box, help);
}

static void show_book_menu(Word box, enum BookMenuView view, unsigned selected)
{
    const char *rows[BOOK_ROW_COUNT];
    unsigned count = view == BOOK_PICKER ? book_rows[pick_row].count : BOOK_ROW_COUNT;
    for (unsigned i = 0; i < count; ++i)
        rows[i] = view == BOOK_PICKER ? book_rows[pick_row].choices[i] : book_rows[i].name;
    show_box_list(box, view, selected, count, book_titles[edit_book], rows,
        view == BOOK_PICKER ? current_book_choice(pick_row) : BOOK_ROW_COUNT,
        view == BOOK_PICKER ? "A 确定  B 返回" : "L/R 切换书页  A 选择  B 返回");
}

static void close_book_menu(Word box)
{
    Word menu = FIELD(Word, box, 4);
    if (book_view == BOOK_PAGE && has_book_value_column(menu))
        for (unsigned i = 0; i < BOOK_ROW_COUNT; ++i) call(0x56e530, menu, book_nodes[i], 3, 0);
    book_view = BOOK_CLOSED;
    call(0x56e528, menu, 12, book_art_window_visible, 0);
    call(0x56e528, menu, 13, book_art_list_visible, 0);
    call(0x56e528, FIELD(Word, box, 8), 6, book_detail_pages_visible, 0);
    Word root = FIELD(Word, base, 0x1838bd4);
    Word messages = root ? FIELD(Word, root, 0) : 0;
    if (messages) {
        for (unsigned i = 0; i < BOOK_ROW_COUNT; ++i) {
            Word message = FIELD(Word, base, 0x16398f0 + 4 * i);
            call(0x56e808, menu, book_nodes[i], 2, call(0x55bc4c, messages, 1, message, 0));
        }
    }
    set_text(menu, 5, 3, "选择风格");
    call(0x638c20, menu, FIELD(Word, menu, 100), FIELD(Word, menu, 104), 0);
    FIELD(uint8_t, box, 25) = STYLE_ROW;
#ifdef RISE_LS_ITEMS
    extern void ml_ls_restore_style_rows(Word);
    ml_ls_restore_style_rows(box);
#else
    refresh_list(box, false);
#endif
    book_menu_prompt(box, 0);
}

#ifdef RISE_LS_ITEMS
#include "radial_box_menu.inc"
#endif

static void update_book_menu(Word box, Word pressed)
{
    enum { CANCEL = 0x4000, UP_DOWN = 0x50 };
    unsigned row = FIELD(uint8_t, box, 25);
    if (pressed & CANCEL) {
        if (book_view == BOOK_PICKER) show_book_menu(box, BOOK_PAGE, pick_row);
        else close_book_menu(box);
        call(0x54f260, 0, 2, 0, 0);
    } else if (book_view == BOOK_PAGE && (pressed & (SETTINGS_BOOK_LEFT | SETTINGS_BOOK_RIGHT))) {
        edit_book ^= 1;
        show_book_menu(box, BOOK_PAGE, row);
        call(0x54f260, 0, 0, 0, 0);
    } else if (pressed & UP_DOWN) {
        call(0x54ee98, box + 12, pressed & UP_DOWN, 0, 0);
        call(0x548e24, box, 0, 0, 0);
    } else if (pressed & ACCEPT) {
        if (book_view == BOOK_PAGE && row < BOOK_ROW_COUNT) {
            pick_row = row;
            show_book_menu(box, BOOK_PICKER, current_book_choice(row));
            call(0x54f260, 0, 1, 0, 0);
        } else if (book_view == BOOK_PICKER && row < book_rows[pick_row].count) {
            bool saved = choose_book_option(pick_row, row);
            call(0x54f260, 0, saved ? 6 : 3, 0, 0);
            if (saved) show_book_menu(box, BOOK_PAGE, pick_row);
            else set_text(FIELD(Word, box, 8), 3, 2, "设置保存失败，请重试。");
        }
    }
}

static Word open_menu(Word box, Word menu, Word down, Word flags)
{
    Word result = native_open(box, menu, down, flags);
    if (installed && menu && down && FIELD(Word, box, 128) == 1 && is_charge_blade(local_record())) {
        style_box = box;
        edit_book = pick_row = 0;
        book_view = BOOK_CLOSED;
        pending_choice = false;
        refresh_list(box, true);
    }
    return result;
}

static void begin_confirmation(Word box, bool select_rise)
{
    pending_choice = select_rise;
    FIELD(uint8_t, box, 120) = 0;
    FIELD(Word, box, 128) = 2;
    call(0x54ecc0, box + 12, 0, 0, 0);
    call(0x54ecc0, box + 84, 0, 0, 0);
    call(0x54f260, 0, 1, 0, 0);
    call(0x54ecc0, box + 12, 1, 0, 0);
    call(0x54ecc0, box + 84, 1, 0, 0);
}

static Word tick_menu(Word box, Word b, Word c, Word d)
{
    if (!installed || box != style_box) return native_tick(box, b, c, d);
    unsigned state = FIELD(Word, box, 128);
    uint8_t row = FIELD(uint8_t, box, 25);
    if (state == 1) {
        Word pad = FIELD(Word, base, MENU_PAD);
        Word pressed = pad ? FIELD(Word, pad, PRESSED) : 0;
        bool selected = is_rise_tag(current_tag());
#ifdef RISE_LS_ITEMS
        if (book_view >= WHEEL_GROUP) {
            update_wheel_menu(box, pressed);
            return 1;
        }
#endif
        if (book_view != BOOK_CLOSED) {
            update_book_menu(box, pressed);
            return 1;
        }
#ifdef RISE_LS_ITEMS
        if ((pressed & PAD_Y) && row == STYLE_ROW && selected && FIELD(Word, FIELD(Word, box, 4), 104) == 0) {
            if (book_character() < BOOK_CHARACTERS && load_radial_settings()) {
                wheel_character = book_character();
                wheel_group = wheel_slot = wheel_page = 0;
                show_wheel_menu(box, WHEEL_GROUP, 0);
                call(0x54f260, 0, 1, 0, 0);
            } else call(0x54f260, 0, 3, 0, 0);
            return 1;
        }
#endif
        if ((pressed & (ACCEPT | SETTINGS)) && row == STYLE_ROW && selected &&
            FIELD(Word, FIELD(Word, box, 4), 104) == 0) {
            show_book_menu(box, BOOK_PAGE, 0);
            call(0x54f260, 0, 1, 0, 0);
            return 1;
        }
        if ((pressed & ACCEPT) && (row == STYLE_ROW || (row == 0 && selected))) {
            begin_confirmation(box, row == STYLE_ROW);
            return 1;
        }
    }
    if (state == 3 && row == STYLE_ROW) FIELD(uint8_t, box, 25) = 0;

    Word result = native_tick(box, b, c, d);
    unsigned next = FIELD(Word, box, 128);
    if (state == 3 && next == 4) {
        select_style(pending_choice ? RISE_TAG : 0);
        pending_choice = false;
    }
    if (next == 1 && next != state) {
        pending_choice = false;
        refresh_list(box, false);
    }
    if (next == 5 && next != state) label_current(FIELD(Word, box, 4));
    if (!next) {
        style_box = 0;
        book_view = BOOK_CLOSED;
        pending_choice = false;
    }
    return result;
}
