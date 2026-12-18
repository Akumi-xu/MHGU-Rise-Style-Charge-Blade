#ifdef RISE_LS_ITEMS
#include "rise_ls_locale.h"
#define RISE_TEXT LS_TEXT
#else
#define RISE_TEXT CB_TEXT
#endif
extern bool igCollapsingHeader_TreeNodeFlags(const char *, int);
extern void igTextUnformatted(const char *, const char *);
extern bool igRadioButton_Bool(const char *, bool);
extern void igSameLine(float, float);
extern bool igBeginCombo(const char *, const char *, int);
extern void igEndCombo(void);
extern bool igSelectable_Bool(const char *, bool, int, Vec2);
extern bool igButton(const char *, Vec2);
extern bool igCheckbox(const char *, bool *);

enum { EDIT_WHEEL = 1, EDIT_SCROLL_HUD = 2 };
static struct {
    unsigned character, page, slot, save_requested;
    struct RadialProfile draft, request;
    const char *status, *hud_status;
} radial_editor = {.character = BOOK_CHARACTERS};

static void request_radial_save(unsigned section)
{
    if (!radial_editor.save_requested) radial_editor.request = radial_save.profiles[radial_editor.character];
    if (section == EDIT_WHEEL) {
        struct ScrollHudOptions hud = radial_editor.request.hud;
        radial_editor.request = radial_editor.draft;
        radial_editor.request.hud = hud;
    } else radial_editor.request.hud = radial_editor.draft.hud;
    radial_editor.save_requested |= section;
}

static void update_radial_settings(void)
{
    if (!current_box() || !local_record()) return;
    unsigned character = book_character();
    if (character >= BOOK_CHARACTERS || !load_radial_settings()) return;
    if (!radial_editor.save_requested) return;
    unsigned sections = radial_editor.save_requested;
    radial_editor.save_requested = 0;
    bool ok = character == radial_editor.character && save_radial_profile(character, &radial_editor.request);
    if (sections & EDIT_WHEEL) radial_editor.status = ok ? RISE_TEXT("轮盘预设已保存","Radial preset saved") : RISE_TEXT("预设未保存，请重试","Could not save preset. Try again.");
    if (sections & EDIT_SCROLL_HUD) radial_editor.hud_status = ok ? RISE_TEXT("HUD 设置已保存","HUD settings saved") : RISE_TEXT("设置未保存，请重试","Could not save settings. Try again.");
    if (ok) forge_log(1, "[rise-items/settings] saved character %u, sections %u", character, sections);
}

static bool prepare_radial_editor(void)
{
    unsigned character = book_character();
    if (!radial_loaded || !local_record() || character >= BOOK_CHARACTERS) {
        igTextUnformatted(RISE_TEXT("请先读取角色存档。","Load a character first."), 0);
        return false;
    }
    if (radial_editor.character != character) {
        radial_editor.character = character;
        radial_editor.page = radial_editor.slot = 0;
        radial_editor.save_requested = 0;
        radial_editor.status = radial_editor.hud_status = 0;
        radial_editor.draft = radial_save.profiles[character];
    }
    return true;
}

#ifdef RISE_LS_ITEMS
static void draw_wheel_editor(void)
{
    struct RadialProfile *profile = &radial_editor.draft;
    if (igRadioButton_Bool("回中确认", profile->confirm == RADIAL_RELEASE)) {
        profile->confirm = RADIAL_RELEASE;
        radial_editor.status = 0;
    }
    igSameLine(0.f, -1.f);
    if (igRadioButton_Bool("按右摇杆确认", profile->confirm == RADIAL_CLICK)) {
        profile->confirm = RADIAL_CLICK;
        radial_editor.status = 0;
    }

    const char *const groups[] = {"第 1 组", "第 2 组", "第 3 组", "第 4 组"};
    const char *const directions[] = {"上", "右上", "右", "右下", "下", "左下", "左", "左上"};
    for (unsigned page = 0; page < RADIAL_PAGES; ++page) {
        if (page) igSameLine(0.f, -1.f);
        if (igRadioButton_Bool(groups[page], radial_editor.page == page)) radial_editor.page = page;
    }
    const Vec2 usual = {0.f, 0.f};
    if (igBeginCombo("方向", directions[radial_editor.slot], 0)) {
        for (unsigned slot = 0; slot < RADIAL_SLOTS; ++slot)
            if (igSelectable_Bool(directions[slot], radial_editor.slot == slot, 0, usual)) radial_editor.slot = slot;
        igEndCombo();
    }
    uint16_t *selected = &profile->items[radial_editor.page][radial_editor.slot];
    const struct RadialItem *active = radial_catalog_item(*selected);
    if (igBeginCombo("道具", active->name, 0)) {
        for (unsigned i = 0; i < sizeof(radial_catalog) / sizeof(*radial_catalog); ++i) {
            const struct RadialItem *item = &radial_catalog[i];
            if (igSelectable_Bool(item->name, *selected == item->id, 0, usual)) {
                *selected = item->id;
                radial_editor.status = 0;
            }
        }
        igEndCombo();
    }
    if (igButton("保存轮盘预设", usual)) request_radial_save(EDIT_WHEEL);
    igSameLine(0.f, -1.f);
    if (igButton("恢复默认预设", usual)) {
        reset_radial_slots(profile);
        radial_editor.status = 0;
    }
    if (radial_editor.status) igTextUnformatted(radial_editor.status, 0);
}

#endif

static void draw_scroll_hud_editor(void)
{
    struct ScrollHudOptions *hud = &radial_editor.draft.hud;
    bool book = (hud->visible & SCROLL_HUD_BOOK) != 0, skills = (hud->visible & SCROLL_HUD_SKILLS) != 0;
    bool changed = igCheckbox(RISE_TEXT("显示疾替之书","Show Switch Skill Scroll"), &book);
    if (igCheckbox(RISE_TEXT("显示按键提示","Button Hints"), &skills)) changed = true;
    hud->visible = (book ? SCROLL_HUD_BOOK : 0) | (skills ? SCROLL_HUD_SKILLS : 0);
    if (skills) {
        if (igRadioButton_Bool(RISE_TEXT("拔刀时常显","Always show when drawn"), !hud->dynamic_skills)) {
            hud->dynamic_skills = 0;
            changed = true;
        }
        igSameLine(0.f, -1.f);
        if (igRadioButton_Bool(RISE_TEXT("按 ZL 时显示","Show while holding ZL"), hud->dynamic_skills)) {
            hud->dynamic_skills = 1;
            changed = true;
        }
        if (hud->dynamic_skills) {
            const char *const labels[] = {RISE_TEXT("5 秒","5 s"), RISE_TEXT("10 秒","10 s"), RISE_TEXT("15 秒","15 s"), RISE_TEXT("20 秒","20 s")};
            for (unsigned i = 0; i < 4; ++i) {
                unsigned seconds = 5 * (i + 1);
                if (i) igSameLine(0.f, -1.f);
                if (igRadioButton_Bool(labels[i], hud->seconds == seconds)) {
                    hud->seconds = (uint8_t)seconds;
                    changed = true;
                }
            }
        }
    }
    const Vec2 usual = {0.f, 0.f};
    if (igButton(RISE_TEXT("保存 HUD 设置","Save HUD settings"), usual)) request_radial_save(EDIT_SCROLL_HUD);
    igSameLine(0.f, -1.f);
    if (igButton(RISE_TEXT("恢复 HUD 默认","Reset HUD defaults"), usual)) {
        *hud = default_scroll_hud;
        changed = true;
    }
    if (changed) radial_editor.hud_status = 0;
    if (radial_editor.hud_status) igTextUnformatted(radial_editor.hud_status, 0);
}

#ifndef RISE_LS_ITEMS
EXPORT void forge_onImGuiRender(void)
{
    if (igCollapsingHeader_TreeNodeFlags(RISE_TEXT("盾斧崛起风格 HUD","Rise Charge Blade HUD"), 0) && prepare_radial_editor()) draw_scroll_hud_editor();
}

#endif
