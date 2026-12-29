/* Reuse the equipment box's native list, selection marker and descriptions. */
enum BookMenuRow {
    BOOK_ENHANCEMENT, BOOK_PHIAL, BOOK_MORPH, BOOK_ZLX, BOOK_ZLA, BOOK_SETTINGS, BOOK_ROW_COUNT,
    BOOK_BUTTONS = BOOK_ROW_COUNT, BOOK_SLIDE, BOOK_HINTS, BOOK_SKILLS, BOOK_RELOAD, BOOK_SKILL_FIRST,
    BOOK_OPTION_COUNT = BOOK_SKILL_FIRST + CB_SKILL_COUNT,
};
_Static_assert(BOOK_SKILL_FIRST - BOOK_BUTTONS <= BOOK_ROW_COUNT && (unsigned)CB_SKILL_COUNT <= BOOK_ROW_COUNT,
    "Too many settings for the GU list");
enum BookMenuView { BOOK_CLOSED, BOOK_PAGE, BOOK_SETUP, BOOK_SKILL_LIST, BOOK_PICKER,
    WHEEL_GROUP, WHEEL_SLOT, WHEEL_ITEM };
static enum BookMenuView book_view;
static unsigned edit_book, pick_row;
static bool book_art_hidden, book_art_window_visible, book_art_list_visible, book_detail_pages_visible;
static const unsigned book_nodes[BOOK_ROW_COUNT] = {7, 8, 9, 0xa, 0x46, 0x47};
static const char *const book_titles[][2] = {{"红书替换技", "蓝书替换技"}, {"Red Scroll", "Blue Scroll"}};
static const char *const book_skill_titles[2][BOOK_SKILL_LIMIT + 1] = {
    {"盾斧技能 0/3", "盾斧技能 1/3", "盾斧技能 2/3", "盾斧技能 3/3"},
    {"CB Skills 0/3", "CB Skills 1/3", "CB Skills 2/3", "CB Skills 3/3"},
};
static const char *const book_full_hint[2] = {
    "已选满 3 项，请先关闭一项。", "3 skills active. Turn one off first."
};
static const struct BookRow {
    const char *name, *description;
    unsigned count;
    const char *choices[4];
} book_rows_zh[BOOK_OPTION_COUNT] = {
    [BOOK_ENHANCEMENT] = {"剑斧强化", "装瓶时长按 X，蓄力后松开。\n选择强化剑或启动电锯。", 2, {"高压属性斩", "高压回填斩"}},
    [BOOK_PHIAL] = {"瓶追击", "选择剑强化后立即追击，或留下可引爆的撞针。", 2, {"瓶追击", "撞针"}},
    [BOOK_MORPH] = {"变形攻击", "在普通变形与反击特化变形之间选择。", 2, {"反击特化变形斩", "变形斩"}},
    [BOOK_ZLX] = {"铁虫丝技 ZL+X", "拔刀时按 ZL+X 发动。", 2, {"变形前进", "空中冲刺"}},
    [BOOK_ZLA] = {"铁虫丝技 ZL+A", "拔刀时按 ZL+A 发动。", 3, {"完全充能反击", "击斧跳跃", "随机应变之架势"}},
    [BOOK_SETTINGS] = {"盾斧设置", "设置两书共用的肩键、提示和技能，\n或调整本书的移动斩和装瓶派生。", 0, {0}},
    [BOOK_BUTTONS] = {"冲刺与武器键", "两书共用。R 冲刺或防御。\n拔刀后 ZR+X+A 启动增幅。", 2,
        {"原生模式", "分离模式"}},
    [BOOK_HINTS] = {"显示按键提示", "两书共用。显示疾替之书旁的按键和\n战斗操作提示。关闭后保留书和翔虫槽。", 2, {"关闭", "开启"}},
    [BOOK_SLIDE] = {"移动斩", "仅对本书生效。关闭后，剑、斧模式的\n方向+A 均按普通 A 派生。", 2, {"开启", "关闭"}},
    [BOOK_RELOAD] = {"装瓶后派生", "仅对本书生效。剑模式装瓶后按 X+A。\n选盾突时，再按一次 X+A 使出大解或超解。", 2, {"大解 / 超解", "盾突"}},
    [BOOK_SKILLS] = {"盾斧技能", "两书共用。五项技能中最多开启三项。\n选择技能可预览各等级效果。", 0, {0}},
    [BOOK_SKILL_FIRST + CB_RAPID_MORPH] = {"高速变形", "两书共用。加快剑与斧之间的变形。", 4,
        {"关闭", "高速变形 Lv1", "高速变形 Lv2", "高速变形 Lv3"}},
    [BOOK_SKILL_FIRST + CB_POWER_PROLONGER] = {"强化持续", "两书共用。延长剑和盾的强化时间。", 4,
        {"关闭", "强化持续 Lv1", "强化持续 Lv2", "强化持续 Lv3"}},
    [BOOK_SKILL_FIRST + CB_OFFENSIVE_GUARD] = {"攻击守势", "两书共用。在攻击命中前一刻防御成功，\n短时间内提高攻击力。", 4,
        {"关闭", "攻击守势 Lv1", "攻击守势 Lv2", "攻击守势 Lv3"}},
    [BOOK_SKILL_FIRST + CB_DEFENSE_GRINDER] = {"防御打磨术", "两书共用。防御成功时保护锋利度。", 3,
        {"关闭", "防御打磨术 Lv1", "防御打磨术 Lv2"}},
    [BOOK_SKILL_FIRST + CB_DISCHARGE_GUARD] = {"解放防御强化", "大解、超解起手与收招自动正面 GP。\n挥斧下砸时获得霸体，受到的伤害减半。\n防住后可按反震程度派生。两书共用。", 2,
        {"关闭", "开启"}},
};
static const struct BookRow book_rows_en[BOOK_OPTION_COUNT] = {
    [BOOK_ENHANCEMENT] = {"Charge Up", "Charge the sword or spin the axe\nafter loading phials.", 2,
        {"Condensed Element Slash", "Condensed Spinning Slash"}},
    [BOOK_PHIAL] = {"Phial Follow-up", "Strike immediately or leave a Firing Pin\nto detonate with the axe.", 2,
        {"Phial Follow-up", "Firing Pin"}},
    [BOOK_MORPH] = {"Morph Attack", "Choose between a counter and a\nregular morph attack.", 2,
        {"Counter Morph Slash", "Morph Slash"}},
    [BOOK_ZLX] = {"Silkbind ZL+X", "Press ZL + X with your weapon drawn.", 2, {"Morphing Advance", "Air Dash"}},
    [BOOK_ZLA] = {"Silkbind ZL+A", "Press ZL + A with your weapon drawn.", 3,
        {"Counter Peak Performance", "Axe Hopper", "Ready Stance"}},
    [BOOK_SETTINGS] = {"Charge Blade Settings", "Set controls, hints and shared skills\nor scroll-specific follow-ups.", 0, {0}},
    [BOOK_BUTTONS] = {"Dash / Weapon", "Both scrolls. R to dash or guard.\nBoost with ZR+X+A while drawn.", 2,
        {"Native", "Split"}},
    [BOOK_HINTS] = {"Button Hints", "Both scrolls. Hide or show button prompts\nand attack guides. The scroll and\nWirebug gauges are unaffected.", 2, {"Off", "On"}},
    [BOOK_SLIDE] = {"Sliding Slash", "This scroll only. When off, direction\n+ A uses the normal A follow-up in\nboth Sword and Axe Mode.", 2,
        {"On", "Off"}},
    [BOOK_RELOAD] = {"After Reload", "This scroll only. Press X+A after\nloading in Sword Mode. With Shield\nThrust, press X+A again for (S)AED.", 2, {"AED / SAED", "Shield Thrust"}},
    [BOOK_SKILLS] = {"CB Skills", "Both scrolls. Choose up to 3 of 5 skills.\nSelect a skill to preview its effects.", 0, {0}},
    [BOOK_SKILL_FIRST + CB_RAPID_MORPH] = {"Rapid Morph", "Both scrolls. Morph faster between\nSword Mode and Axe Mode.", 4,
        {"Off", "Rapid Morph Lv1", "Rapid Morph Lv2", "Rapid Morph Lv3"}},
    [BOOK_SKILL_FIRST + CB_POWER_PROLONGER] = {"Power Prolonger", "Both scrolls. Keep your sword and\nshield charged for longer.", 4,
        {"Off", "Power Prolonger Lv1", "Power Prolonger Lv2", "Power Prolonger Lv3"}},
    [BOOK_SKILL_FIRST + CB_OFFENSIVE_GUARD] = {"Offensive Guard", "Both scrolls. Guard just before a hit\nto briefly raise attack power.", 4,
        {"Off", "Offensive Guard Lv1", "Offensive Guard Lv2", "Offensive Guard Lv3"}},
    [BOOK_SKILL_FIRST + CB_DEFENSE_GRINDER] = {"Defense Grinder", "Both scrolls. Preserve sharpness\nwhen guarding.", 3,
        {"Off", "Defense Grinder Lv1", "Defense Grinder Lv2"}},
    [BOOK_SKILL_FIRST + CB_DISCHARGE_GUARD] = {"Discharge Guard", "AED and SAED guard in front during\nstartup and recovery. The swing has\nhyper armor and halves damage.\nFollow-ups depend on knockback.\nApplies to both scrolls.", 2, {"Off", "On"}},
};
/* Only the two-column overview needs abbreviated English labels. */
static const char *const book_summary_en[BOOK_OPTION_COUNT][4] = {
    [BOOK_ENHANCEMENT] = {"Element Slash", "Spinning Slash"},
    [BOOK_PHIAL] = {"Follow-up", "Firing Pin"},
    [BOOK_MORPH] = {"Counter Morph", "Morph Slash"},
    [BOOK_ZLX] = {"Advance", "Air Dash"},
    [BOOK_ZLA] = {"Counter Peak", "Axe Hopper", "Ready Stance"},
    [BOOK_BUTTONS] = {"Native", "Split"},
    [BOOK_HINTS] = {"Off", "On"},
    [BOOK_SLIDE] = {"On", "Off"},
    [BOOK_RELOAD] = {"AED / SAED", "Shield Thrust"},
    [BOOK_SKILL_FIRST + CB_RAPID_MORPH] = {"Off", "Lv 1", "Lv 2", "Lv 3"},
    [BOOK_SKILL_FIRST + CB_POWER_PROLONGER] = {"Off", "Lv 1", "Lv 2", "Lv 3"},
    [BOOK_SKILL_FIRST + CB_OFFENSIVE_GUARD] = {"Off", "Lv 1", "Lv 2", "Lv 3"},
    [BOOK_SKILL_FIRST + CB_DEFENSE_GRINDER] = {"Off", "Lv 1", "Lv 2"},
    [BOOK_SKILL_FIRST + CB_DISCHARGE_GUARD] = {"Off", "On"},
};
static const struct BookRow *book_rows = book_rows_zh;

static unsigned book_selection(unsigned page, unsigned slot);
static bool write_book_selection(unsigned page, unsigned slot, unsigned value);

/* All lists reuse the same widgets. Keep pick_row as a logical option
 * so the same picker can return to its parent and restore the cursor. */
static unsigned book_view_count(enum BookMenuView view)
{
    if (view == BOOK_PICKER) return book_rows[pick_row].count;
    if (view == BOOK_SKILL_LIST) return CB_SKILL_COUNT;
    return view == BOOK_SETUP ? BOOK_SKILL_FIRST - BOOK_BUTTONS : BOOK_ROW_COUNT;
}

static unsigned book_option(enum BookMenuView view, unsigned row)
{
    if (view == BOOK_SKILL_LIST) return BOOK_SKILL_FIRST + row;
    return view == BOOK_SETUP ? BOOK_BUTTONS + row : row;
}

static unsigned book_slot(unsigned option)
{
    if (option == BOOK_BUTTONS) return BOOK_SPLIT;
    if (option == BOOK_RELOAD) return BOOK_RELOAD_SLOT;
    if (option == BOOK_SLIDE) return BOOK_SLOTS;
    if (option >= BOOK_SKILL_FIRST) return BOOK_SKILL_SLOT + option - BOOK_SKILL_FIRST;
    return option - BOOK_ZLX;
}

static unsigned current_book_choice(unsigned row)
{
    if (row == BOOK_HINTS) return rise_button_hints();
    if (row >= BOOK_SKILL_FIRST) return cb_skill_level((enum CbSkill)(row - BOOK_SKILL_FIRST));
    uint16_t tag = current_tag();
    if (row == BOOK_ENHANCEMENT) return rise_tag_selects_saw(tag, edit_book);
    if (row == BOOK_PHIAL) return !!(tag & (edit_book ? RISE_PIN_BLUE : RISE_PIN_RED));
    if (row == BOOK_MORPH) return !!(tag & (edit_book ? RISE_MORPH_BLUE : RISE_MORPH_RED));
    return book_selection(edit_book, book_slot(row));
}

static bool choose_book_option(unsigned row, unsigned value)
{
    if (current_book_choice(row) == value) return true;
    if (row == BOOK_HINTS) return rise_set_button_hints(value);
    if (row >= BOOK_ZLX) return write_book_selection(edit_book, book_slot(row), value);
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

/* Keep the short setup labels visible as the selection moves.
 * Picker text previews the highlighted level before it is saved. */
static const char *const cb_level_details[2][CB_SKILL_COUNT][3] = {
    {
        {"两书共用。变形速度提高 10%。\n此等级不增加伤害。",
         "两书共用。变形速度提高 20%。\n变形攻击的物理伤害提高 10%。",
         "两书共用。变形速度提高 30%。\n变形攻击的物理伤害提高 20%。"},
        {"两书共用。剑强化持续 66 秒。\n盾强化每瓶 33 秒，最多 165 秒。",
         "两书共用。剑强化持续 72 秒。\n盾强化每瓶 36 秒，最多 180 秒。",
         "两书共用。剑强化持续 84 秒。\n盾强化每瓶 42 秒，最多 210 秒。"},
        {"两书共用。在命中前一刻防御成功，\n攻击力提高 5%，持续 12 秒。",
         "两书共用。在命中前一刻防御成功，\n攻击力提高 10%，持续 12 秒。",
         "两书共用。在命中前一刻防御成功，\n攻击力提高 15%，持续 12 秒。"},
        {"两书共用。防御成功时不消耗锋利度。",
         "两书共用。防御成功时不消耗锋利度，\n并回复 1 点锋利度。"},
    }, {
        {"Both scrolls. Morph speed +10%.\nNo damage bonus.",
         "Both scrolls. Morph speed +20%.\nPhysical morph damage +10%.",
         "Both scrolls. Morph speed +30%.\nPhysical morph damage +20%."},
        {"Both scrolls. Sword boost 66s.\nShield 33s per phial, up to 165s.",
         "Both scrolls. Sword boost 72s.\nShield 36s per phial, up to 180s.",
         "Both scrolls. Sword boost 84s.\nShield 42s per phial, up to 210s."},
        {"Both scrolls. Guard just before a\nhit for +5% attack for 12s.",
         "Both scrolls. Guard just before a\nhit for +10% attack for 12s.",
         "Both scrolls. Guard just before a\nhit for +15% attack for 12s."},
        {"Both scrolls. Guarding no longer\ncosts sharpness.",
         "Both scrolls. Guarding costs no\nsharpness and restores 1 point."},
    }
};

static void describe_book_row(Word down, unsigned row)
{
    bool picker = book_view == BOOK_PICKER;
    unsigned option = picker ? pick_row : book_option(book_view, row);
    const struct BookRow *skill = &book_rows[option];
    const char *title = skill->name;
    unsigned choice = !skill->count ? 0 : picker ? row : current_book_choice(option);
    if (skill->count) title = skill->choices[choice];
    const char *description = skill->description;
    if (option == BOOK_BUTTONS && choice)
        description = book_rows == book_rows_en ?
            "Both scrolls. R to dash or sheathe.\nZR to draw the axe or guard.\nBoost with R+X+A while drawn." :
            "两书共用。R 冲刺或收刀，ZR 拔斧或防御。\n拔刀后 R+X+A 启动增幅。";
    else if (option == BOOK_BUTTONS && dash_button() == HUNTER_ZR)
        description = book_rows == book_rows_en ?
            "Both scrolls. ZR to dash or guard.\nBoost with R+X+A while drawn." :
            "两书共用。ZR 冲刺或防御。\n拔刀后 R+X+A 启动增幅。";
    if (option == BOOK_ZLX && choice == SILK_DASH)
        description = book_rows == book_rows_en ?
            "ZL+X to launch. With red shield,\nrelease ZL and press X+A for SAED." :
            "拔刀时按 ZL+X 发动。红盾下松开 ZL，\n空中按 X+A 派生超解。";
    if (option >= BOOK_SKILL_FIRST && skill->count > 2 && choice)
        description = cb_level_details[book_rows == book_rows_en][option - BOOK_SKILL_FIRST][choice - 1];
    set_text(down, 2, 2, title);
    set_text(down, 3, 2, description);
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
            describe_book_row(down, row < book_view_count(book_view) ? row : 0);
        }
        call(0x56e528, down, 6, 0, 0);
        return result;
    }
    if (row != rise_row) return native_description(down, kind, row, page);
    Word result = native_description(down, kind, 0, page);
    set_text(down, 2, 2, style_name);
    set_text(down, 3, 2, is_rise_tag(current_tag()) ?
        CB_TEXT("按 A 设置替换技。", "Press A to choose Switch Skills.") :
        CB_TEXT("装备凌光风格后可设置朱之书和苍之书的替换技。", "Equip Radiant Ascension to edit both scrolls."));
    return result;
}

/* All six rows share style_name. The unmodified GUI has three objects. */
static bool has_book_value_column(Word menu)
{
    Word layout = FIELD(Word, menu, 0x24);
    Word rows = layout ? FIELD(Word, layout, 0xf8) : 0;
    Word row = rows ? FIELD(Word, rows, book_nodes[0] * sizeof(Word)) : 0;
    Word root = row ? FIELD(Word, row, 0xdc) : 0;
    Word scene = root ? FIELD(Word, root, 0x9c) : 0;
    return scene && FIELD(uint16_t, scene, 4) == 4;
}

/* The native Arts preview overlaps an eighth style row. Keep its original
 * visibility across style navigation, scrolls and the nested picker. */
static void book_art_panel(Word menu, bool hide)
{
    if (hide && !book_art_hidden) {
        Word layout = FIELD(Word, menu, 0x24);
        book_art_window_visible = call(0x545600, layout, 12, 0, 0);
        book_art_list_visible = call(0x545600, layout, 13, 0, 0);
        book_art_hidden = true;
    }
    if (!book_art_hidden) return;
    call(0x56e528, menu, 12, !hide && book_art_window_visible, 0);
    call(0x56e528, menu, 13, !hide && book_art_list_visible, 0);
    book_art_hidden = hide;
}

static void show_box_list(Word box, enum BookMenuView view, unsigned selected, unsigned count,
    const char *title, const char *const *rows, unsigned marked, const char *help)
{
    Word menu = FIELD(Word, box, 4);
    Word down = FIELD(Word, box, 8);
    if (book_view == BOOK_CLOSED)
        book_detail_pages_visible = call(0x545600, FIELD(Word, down, 0x24), 6, 0, 0);
    book_art_panel(menu, true);
    call(0x56e528, down, 6, 0, 0);
    bool was_list = book_view == BOOK_PAGE || book_view == BOOK_SETUP || book_view == BOOK_SKILL_LIST;
    bool is_list = view == BOOK_PAGE || view == BOOK_SETUP || view == BOOK_SKILL_LIST;
    bool values = (was_list || is_list) && has_book_value_column(menu);
    if (values && was_list && book_view != view)
        for (unsigned i = 0; i < BOOK_ROW_COUNT; ++i) call(0x56e530, menu, book_nodes[i], 3, 0);
    book_view = view;
    call(0x54edec, box + 12, count, 1, 0);
    FIELD(uint8_t, box, 25) = selected;
    call(0x5c5500, FIELD(Word, menu, 88), count, 0, 0);
    set_text(menu, 5, 3, title);
    for (unsigned i = 0; i < count; ++i) {
        call(0x56e530, menu, book_nodes[i], 1, i == marked);
        set_text(menu, book_nodes[i], 2, rows[i]);
        if (values && is_list) {
            unsigned option = book_option(view, i);
            if (!book_rows[option].count) {
                call(0x56e530, menu, book_nodes[i], 3, 0);
                continue;
            }
            unsigned choice = current_book_choice(option);
            call(0x56e530, menu, book_nodes[i], 3, 1);
            set_text(menu, book_nodes[i], 3, book_rows == book_rows_en ?
                book_summary_en[option][choice] : book_rows[option].choices[choice]);
        }
    }
    call(0x548e24, box, 0, 0, 0);
    book_menu_prompt(box, help);
}

static void show_book_menu(Word box, enum BookMenuView view, unsigned selected)
{
    bool english = cb_menu_english();
    book_rows = english ? book_rows_en : book_rows_zh;
    const char *rows[BOOK_ROW_COUNT];
    unsigned count = book_view_count(view);
    for (unsigned i = 0; i < count; ++i)
        rows[i] = view == BOOK_PICKER ? book_rows[pick_row].choices[i] : book_rows[book_option(view, i)].name;
    bool setup = view == BOOK_SETUP || (view == BOOK_PICKER && pick_row >= BOOK_BUTTONS);
    const char *title = setup ? book_rows[BOOK_SETTINGS].name : book_titles[english][edit_book];
    const char *help = CB_TEXT("A 选择  B 返回", "A Select   B Back");
    unsigned marked = BOOK_ROW_COUNT;
    if (view == BOOK_PAGE)
        help = CB_TEXT("L/R 切换书页  X 盾斧设置  A 选择  B 返回", "L/R Scroll   X Setup   A Edit   B Back");
    else if (view == BOOK_SETUP)
        rows[BOOK_SKILLS - BOOK_BUTTONS] = book_skill_titles[english][book_active_skills()];
    else if (view == BOOK_SKILL_LIST)
        title = book_skill_titles[english][book_active_skills()];
    else if (view == BOOK_PICKER) {
        title = book_rows[pick_row].name;
        marked = current_book_choice(pick_row);
        help = pick_row >= BOOK_SKILL_FIRST && book_skill_full(book_slot(pick_row), 1) ?
            book_full_hint[english] : CB_TEXT("A 确定  B 返回", "A Confirm   B Back");
    }
    show_box_list(box, view, selected, count, title, rows, marked, help);
}

static void return_from_picker(Word box)
{
    if (pick_row >= BOOK_SKILL_FIRST) show_book_menu(box, BOOK_SKILL_LIST, pick_row - BOOK_SKILL_FIRST);
    else if (pick_row >= BOOK_BUTTONS) show_book_menu(box, BOOK_SETUP, pick_row - BOOK_BUTTONS);
    else show_book_menu(box, BOOK_PAGE, pick_row);
}

static void close_book_menu(Word box)
{
    Word menu = FIELD(Word, box, 4);
    if (book_view == BOOK_PAGE && has_book_value_column(menu))
        for (unsigned i = 0; i < BOOK_ROW_COUNT; ++i) call(0x56e530, menu, book_nodes[i], 3, 0);
    book_view = BOOK_CLOSED;
    call(0x56e528, FIELD(Word, box, 8), 6, book_detail_pages_visible, 0);
    Word root = FIELD(Word, base, 0x1838bd4);
    Word messages = root ? FIELD(Word, root, 0) : 0;
    if (messages) {
        for (unsigned i = 0; i < BOOK_ROW_COUNT; ++i) {
            Word message = FIELD(Word, base, 0x16398f0 + 4 * i);
            call(0x56e808, menu, book_nodes[i], 2, call(0x55bc4c, messages, 1, message, 0));
        }
    }
    set_text(menu, 5, 3, CB_TEXT("选择风格", "Select Style"));
    call(0x638c20, menu, FIELD(Word, menu, 100), FIELD(Word, menu, 104), 0);
    FIELD(uint8_t, box, 25) = rise_row;
#ifdef RISE_LS_ITEMS
    extern void ml_ls_restore_style_rows(Word);
    book_art_panel(menu, false);
    ml_ls_restore_style_rows(box);
#else
    refresh_list(box, false);
    book_art_panel(menu, true);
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
        if (book_view == BOOK_PICKER) return_from_picker(box);
        else if (book_view == BOOK_SKILL_LIST) show_book_menu(box, BOOK_SETUP, BOOK_SKILLS - BOOK_BUTTONS);
        else if (book_view == BOOK_SETUP) show_book_menu(box, BOOK_PAGE, BOOK_SETTINGS);
        else close_book_menu(box);
        call(0x54f260, 0, 2, 0, 0);
    } else if (book_view == BOOK_PAGE && (pressed & (SETTINGS_BOOK_LEFT | SETTINGS_BOOK_RIGHT))) {
        edit_book ^= 1;
        show_book_menu(box, BOOK_PAGE, row);
        call(0x54f260, 0, 0, 0, 0);
    } else if (book_view == BOOK_PAGE && ((pressed & SETTINGS) || ((pressed & ACCEPT) && row == BOOK_SETTINGS))) {
        show_book_menu(box, BOOK_SETUP, 0);
        call(0x54f260, 0, 1, 0, 0);
    } else if (pressed & UP_DOWN) {
        call(0x54ee98, box + 12, pressed & UP_DOWN, 0, 0);
        call(0x548e24, box, 0, 0, 0);
    } else if (pressed & ACCEPT) {
        if (book_view == BOOK_SETUP && row == BOOK_SKILLS - BOOK_BUTTONS) {
            show_book_menu(box, BOOK_SKILL_LIST, 0);
            call(0x54f260, 0, 1, 0, 0);
        } else if ((book_view == BOOK_PAGE || book_view == BOOK_SETUP || book_view == BOOK_SKILL_LIST)
                   && row < book_view_count(book_view)) {
            pick_row = book_option(book_view, row);
            show_book_menu(box, BOOK_PICKER, current_book_choice(pick_row));
            call(0x54f260, 0, 1, 0, 0);
        } else if (book_view == BOOK_PICKER && row < book_rows[pick_row].count) {
            bool saved = choose_book_option(pick_row, row);
            call(0x54f260, 0, saved ? 6 : 3, 0, 0);
            if (saved) return_from_picker(box);
            else if (pick_row >= BOOK_SKILL_FIRST && book_skill_full(book_slot(pick_row), row))
                set_text(FIELD(Word, box, 8), 3, 2, book_full_hint[book_rows == book_rows_en]);
            else set_text(FIELD(Word, box, 8), 3, 2,
                CB_TEXT("设置保存失败，请重试。", "Could not save settings. Please try again."));
        }
    }
}

static Word open_menu(Word box, Word menu, Word down, Word flags)
{
    style_box = 0;
    book_art_hidden = false;
    Word result = native_open(box, menu, down, flags);
    if (!installed || !menu || !down || FIELD(Word, box, 128) != 1 ||
        FIELD(Word, menu, 100) != CHARGE_BLADE || !is_charge_blade(local_record())) return result;
    /* SDK configures its own rows inside native_open. Do not expand a
     * registered weapon's single row, or take over a full eight-row page.
     * Only SDK calls 54ee34 with page mode 3 after extending the list. The
     * older World menu leaves mode 0 and shares the seventh row with us. */
    unsigned total = FIELD(uint16_t, box, 32);
    if (total == 1 || total > 7 || !cb_choice_available(current_box())) return result;
    rise_row = total == 7 && FIELD(Word, box, 40) == 3 ? 7 : STOCK_STYLES;
    style_box = box;
    edit_book = pick_row = 0;
    book_view = BOOK_CLOSED;
    pending_choice = false;
    refresh_list(box, true);
    book_art_panel(menu, rise_row > STOCK_STYLES || FIELD(uint8_t, box, 25) == rise_row);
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
    Word menu = FIELD(Word, box, 4);
    if (state == 1) {
        Word pad = FIELD(Word, base, MENU_PAD);
        Word pressed = pad ? FIELD(Word, pad, PRESSED) : 0;
        bool selected = FIELD(Word, menu, 104) == 0 && is_rise_tag(current_tag());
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
        if ((pressed & PAD_Y) && row == rise_row && selected) {
            if (book_character() < BOOK_CHARACTERS && load_radial_settings()) {
                wheel_character = book_character();
                wheel_group = wheel_slot = wheel_page = 0;
                show_wheel_menu(box, WHEEL_GROUP, 0);
                call(0x54f260, 0, 1, 0, 0);
            } else call(0x54f260, 0, 3, 0, 0);
            return 1;
        }
#endif
        if ((pressed & (ACCEPT | SETTINGS)) && row == rise_row && selected) {
            show_book_menu(box, BOOK_PAGE, 0);
            call(0x54f260, 0, 1, 0, 0);
            return 1;
        }
        if ((pressed & ACCEPT) && (row == rise_row || (row == 0 && selected))) {
            begin_confirmation(box, row == rise_row);
            return 1;
        }
    }
    /* GU indexes a six-entry table while applying the choice. */
    if (state == 3 && row == rise_row) FIELD(uint8_t, box, 25) = 0;

    Word result = native_tick(box, b, c, d);
    unsigned next = FIELD(Word, box, 128);
    if (state == 3 && next == 4)
        select_style(pending_choice ? RISE_TAG : 0);
    if (state == 4 && next == 5 && pending_choice && is_rise_tag(current_tag()) &&
        FIELD(Word, menu, 100) == CHARGE_BLADE) {
        /* Let GU finish applying Guild, then leave the Arts controller in
         * this same tick. A first selection opens the Red Scroll directly. */
        pending_choice = false;
        call(0x548f94, box, 1, 0, 0);
        edit_book = 0;
        show_book_menu(box, BOOK_PAGE, 0);
        return result;
    }
    if (next == 5 && next != state) {
        /* SDK-confirmed styles skip GU's apply phase. */
        if (state == 1 || state == 2) select_style(0);
        pending_choice = false;
        book_art_panel(menu, false);
        label_current(menu);
    }
    if (next == 1 && next != state) {
        pending_choice = false;
        refresh_list(box, false);
    }
    if (next == 1) {
        unsigned cursor = FIELD(uint8_t, box, 25);
        /* SDK navigation leaves the description of non-SDK extras untouched. */
        if (state == 1 && rise_row > STOCK_STYLES && cursor == rise_row && row != cursor)
            call(0x548e24, box, 0, 0, 0);
        book_art_panel(menu, rise_row > STOCK_STYLES || cursor == rise_row);
    }
    if (!next) {
        style_box = 0;
        book_view = BOOK_CLOSED;
        pending_choice = false;
    }
    return result;
}
