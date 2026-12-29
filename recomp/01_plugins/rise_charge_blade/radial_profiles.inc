enum RadialConfirm { RADIAL_RELEASE, RADIAL_CLICK };
enum {
    RADIAL_SAVE_MAGIC = 0x364c5752, RADIAL_SAVE_MODES = 0x354c5752,
    RADIAL_SAVE_HUD = 0x344c5752, RADIAL_SAVE_CRAFT = 0x334c5752,
    RADIAL_SAVE_DIRECT = 0x324c5752, RADIAL_SAVE_LEGACY = 0x314c5752,
    RADIAL_SLOTS = 8, LEGACY_RADIAL_ITEM_MASK = 0x3fff, LEGACY_RADIAL_USE_ONLY = 0x4000,
};

enum { RADIAL_USE_DRAWN = 1, RADIAL_CRAFT_ONLY = 2 };
struct RadialItem { uint16_t id; const char *name; unsigned flags; };
static const struct RadialItem radial_catalog[] = {
    {.name="空槽"},
    {.id=9,.name="回复药"}, {.id=10,.name="回复药G"}, {.id=28,.name="秘药"}, {.id=29,.name="古老秘药"},
    {.id=13,.name="解毒药"}, {.id=27,.name="汉方药"}, {.id=1717,.name="应急药G"}, {.id=1716,.name="应急药"},
    {.id=17,.name="鬼人药"}, {.id=18,.name="鬼人药G"}, {.id=19,.name="怪力药丸"}, {.id=14,.name="活力剂"},
    {.id=20,.name="硬化药"}, {.id=21,.name="硬化药G"}, {.id=22,.name="忍耐药丸"}, {.id=16,.name="狂奔药G"},
    {.id=31,.name="生命粉尘"}, {.id=32,.name="大生命粉尘"}, {.id=1725,.name="供应生命粉尘"}, {.id=1726,.name="供应大生命粉尘"},
    {.id=11,.name="营养剂"}, {.id=12,.name="营养剂G"}, {.id=15,.name="狂奔药"}, {.id=1724,.name="供应秘药"},
    /* ItemUserData action 25 and its GU supply equivalent. */
    {56,"磨刀石",RADIAL_USE_DRAWN}, {1720,"便携磨刀石",RADIAL_USE_DRAWN},
    /* Placed traps and bombs, including the quest supply forms. */
    {83,"落穴陷阱",false}, {84,"麻痹陷阱",false},
    {1727,"供应落穴陷阱",false}, {1721,"供应麻痹陷阱",false},
    {88,"小桶爆弹",false}, {89,"大桶爆弹",false},
    {90,"大桶爆弹G",false}, {1728,"供应大桶爆弹",false},
    {71,"闪光弹",false}, {72,"音爆弹",false}, {73,"捕获用麻醉球",false},
    {1722,"供应闪光弹",false}, {1723,"供应音爆弹",false},
    {74,"除臭球",false}, {76,"毒烟雾球",false}, {78,"异臭球",false},
    {77,"回归球",false}, {1735,"供应回归球",false},
    {65,"毒飞刀",false}, {66,"睡眠飞刀",false}, {67,"麻痹飞刀",false},
    {25,"消散剂",false}, {30,"元气饮料",false},
    {49,"半熟肉",false}, {50,"全熟肉",false}, {51,"烤焦肉",false}, {1718,"随身食物",false},
    {45,"生肉",false}, {46,"毒生肉",false}, {47,"麻痹生肉",false}, {48,"睡眠生肉",false},
    /* Common field items, matched by both games' item names and native use actions. */
    {305,"打消果实",false}, {303,"怪力种子",false}, {304,"忍耐种子",false},
    {361,"烤熟的鱼",false}, {363,"刺身鱼",false}, {362,"磨刀鲹鱼",RADIAL_USE_DRAWN}, {44,"烤肉组合",false},
    {34,"增强剂",RADIAL_CRAFT_ONLY}, {35,"炸药",RADIAL_CRAFT_ONLY}, {82,"网子",RADIAL_CRAFT_ONLY},
    {292,"蓝蘑菇",false}, {293,"硝化伞菇",false}, {294,"麻痹菇",false},
    {295,"毒菇",false}, {297,"心跳加速菇",false}, {298,"曼陀罗",false},
};

#include "radial_recipes.inc"

static const uint16_t radial_defaults[RADIAL_PAGES][RADIAL_SLOTS] = {
    {9,10,28,29,13,27,1717,1716},
    {17,18,19,14,20,21,22,16},
    {31,32,1725,1726,11,12,15,1724},
    {56,84,83,90,71,72,73,77},
};

enum { SCROLL_HUD_BOOK = 1, SCROLL_HUD_SKILLS = 2 };
struct ScrollHudOptions { uint8_t visible, dynamic_skills, seconds; };
static const struct ScrollHudOptions default_scroll_hud = {SCROLL_HUD_BOOK | SCROLL_HUD_SKILLS, 0, 15};
struct RadialProfile {
    uint16_t items[RADIAL_PAGES][RADIAL_SLOTS];
    uint8_t confirm;
    struct ScrollHudOptions hud;
};
struct RadialSave {
    Word magic, revision;
    struct RadialProfile profiles[BOOK_CHARACTERS];
};
_Static_assert(sizeof(struct RadialSave) == 212, "wheel save layout");

static struct RadialSave radial_save;
static bool radial_loaded;
/* Alternate copies so a failed write leaves the previous presets readable. */
#ifdef RISE_LS_ITEMS
static const char *const radial_paths[] = {"savedata:/rise_ls_wheel_a.bin", "savedata:/rise_ls_wheel_b.bin"};
#else
static const char *const radial_paths[] = {"savedata:/rise_cb_wheel_a.bin", "savedata:/rise_cb_wheel_b.bin"};
#endif
static unsigned radial_file;

static inline struct ScrollHudOptions scroll_hud_options(unsigned character)
{
    return radial_loaded && character < BOOK_CHARACTERS ? radial_save.profiles[character].hud : default_scroll_hud;
}

static const struct RadialItem *radial_catalog_item(unsigned item)
{
    for (unsigned i = 0; i < sizeof(radial_catalog) / sizeof(*radial_catalog); ++i)
        if (radial_catalog[i].id == item) return &radial_catalog[i];
    return &radial_catalog[0];
}

static void reset_radial_slots(struct RadialProfile *profile)
{
    for (unsigned page = 0; page < RADIAL_PAGES; ++page)
        for (unsigned slot = 0; slot < RADIAL_SLOTS; ++slot)
            profile->items[page][slot] = radial_defaults[page][slot];
    profile->confirm = RADIAL_RELEASE;
}

static bool valid_radial_save(const struct RadialSave *saved)
{
    if (saved->magic != RADIAL_SAVE_MAGIC && saved->magic != RADIAL_SAVE_MODES && saved->magic != RADIAL_SAVE_HUD &&
        saved->magic != RADIAL_SAVE_CRAFT && saved->magic != RADIAL_SAVE_DIRECT) return false;
    for (unsigned c = 0; c < BOOK_CHARACTERS; ++c) {
        const struct RadialProfile *profile = &saved->profiles[c];
        if (profile->confirm > RADIAL_CLICK) return false;
        if ((saved->magic == RADIAL_SAVE_MAGIC || saved->magic == RADIAL_SAVE_MODES || saved->magic == RADIAL_SAVE_HUD) &&
            ((profile->hud.visible & ~(SCROLL_HUD_BOOK | SCROLL_HUD_SKILLS)) || profile->hud.dynamic_skills > 1 ||
             !profile->hud.seconds || profile->hud.seconds > 20 || profile->hud.seconds % 5)) return false;
        for (unsigned p = 0; p < RADIAL_PAGES; ++p)
            for (unsigned s = 0; s < RADIAL_SLOTS; ++s) {
                unsigned entry = profile->items[p][s], item = entry & LEGACY_RADIAL_ITEM_MASK;
                const struct RadialItem *candidate = radial_catalog_item(item);
                if (candidate->id != item || (!item && entry)) return false;
                unsigned mode = entry & ~LEGACY_RADIAL_ITEM_MASK;
                if (saved->magic == RADIAL_SAVE_MAGIC) {
                    if (mode) return false;
                } else if ((mode && saved->magic == RADIAL_SAVE_DIRECT) ||
                    (mode == LEGACY_RADIAL_USE_ONLY && saved->magic != RADIAL_SAVE_MODES) ||
                    (mode > LEGACY_RADIAL_USE_ONLY ? !radial_recipe(item) : (candidate->flags & RADIAL_CRAFT_ONLY)))
                    return false;
            }
    }
    return true;
}

static bool read_radial_settings(const char *path, struct RadialSave *saved)
{
    if (!(read_save(path, saved, sizeof(*saved)) && valid_radial_save(saved))) {
        struct { Word magic, revision; struct RadialProfile profiles[BOOK_CHARACTERS][2]; } legacy;
        if (!read_save(path, &legacy, sizeof(legacy)) || legacy.magic != RADIAL_SAVE_LEGACY) return false;
        saved->magic = RADIAL_SAVE_DIRECT;
        saved->revision = legacy.revision;
        for (unsigned c = 0; c < BOOK_CHARACTERS; ++c) saved->profiles[c] = legacy.profiles[c][0];
        if (!valid_radial_save(saved)) return false;
    }
    if (saved->magic != RADIAL_SAVE_MAGIC && saved->magic != RADIAL_SAVE_MODES && saved->magic != RADIAL_SAVE_HUD) {
        for (unsigned c = 0; c < BOOK_CHARACTERS; ++c) saved->profiles[c].hud = default_scroll_hud;
    }
    for (unsigned c = 0; c < BOOK_CHARACTERS; ++c)
        for (unsigned p = 0; p < RADIAL_PAGES; ++p)
            for (unsigned s = 0; s < RADIAL_SLOTS; ++s)
                saved->profiles[c].items[p][s] &= LEGACY_RADIAL_ITEM_MASK;
    saved->magic = RADIAL_SAVE_MAGIC;
    return true;
}

static bool load_radial_settings(void)
{
    if (radial_loaded) return true;
    if (!forge_fs_mountSaveData()) return false;
    struct RadialSave other;
    bool first = read_radial_settings(radial_paths[0], &radial_save);
    bool second = read_radial_settings(radial_paths[1], &other);
    forge_fs_unmountSaveData();
    radial_file = 0;
    if (second && (!first || (int32_t)(other.revision - radial_save.revision) > 0)) {
        radial_save = other;
        radial_file = 1;
    } else if (!first) {
        radial_save.magic = RADIAL_SAVE_MAGIC;
        radial_save.revision = 0;
        radial_file = 1;
        for (unsigned c = 0; c < BOOK_CHARACTERS; ++c) {
            reset_radial_slots(&radial_save.profiles[c]);
            radial_save.profiles[c].hud = default_scroll_hud;
        }
    }
    radial_loaded = true;
    return true;
}

static bool save_radial_profile(unsigned character, const struct RadialProfile *profile)
{
    if (character >= BOOK_CHARACTERS || !radial_loaded || !forge_fs_mountSaveData()) return false;
    struct RadialSave next = radial_save;
    next.magic = RADIAL_SAVE_MAGIC;
    next.revision++;
    next.profiles[character] = *profile;
    unsigned slot = radial_file ^ 1u;
    void *file = fopen(radial_paths[slot], "wb");
    bool ok = false;
    if (file) {
        Word written = fwrite(&next, 1, sizeof(next), file);
        ok = !fclose(file) && written == sizeof(next);
    }
    forge_fs_unmountSaveData();
    if (ok) {
        radial_save = next;
        radial_file = slot;
    }
    return ok;
}
