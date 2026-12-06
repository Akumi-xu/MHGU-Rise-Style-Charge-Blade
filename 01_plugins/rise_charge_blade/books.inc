/* The skill selections and the sliding slash preference belong to each
 * hunter and scroll. Equipment choices are still carried by the style tag. */
enum { BOOK_CHARACTERS = 3, BOOK_SLOTS = 2, BOOK_MAGIC = 0x33424352,
    BOOK_V2_MAGIC = 0x32424352, LEGACY_MAGIC = 0x31424352 };
struct SkillPage { uint8_t skill[BOOK_SLOTS]; };
struct SkillSave { Word magic; struct SkillPage pages[BOOK_CHARACTERS][2]; Word slide_disabled; };
static struct SkillSave skill_save;
static bool books_loaded;
static const char book_settings_path[] = "savedata:/rise_cb_skills.bin";
static Call native_book_id, native_book_gain;
static const char *const silk_names[] = {"变形前进", "空中冲刺", "完全充能反击", "击斧跳跃", "随机应变之架势"};
static const unsigned silk_recast[] = {400, 300, 800, 800, 420};
static struct {
    Word actor;
    unsigned character, page;
    float remaining[WIREBUG_COUNT], duration[WIREBUG_COUNT];
} book_session;

static unsigned book_character(void)
{
    Word manager = FIELD(Word, base, 0x188c76c);
    return manager ? FIELD(Word, manager, 64) : BOOK_CHARACTERS;
}

static bool read_save(const char *path, void *out, unsigned size)
{
    void *file = fopen(path, "rb");
    if (!file) return false;
    Word n = fread(out, 1, size, file);
    return !fclose(file) && n == size;
}

static int legacy_skill(unsigned choice)
{
    unsigned id = choice & 255;
    if (id >= 179 && id <= 181) return SILK_ADVANCE;
    if (id == 182 || id == 183) return SILK_HOPPER;
    if (id == 184) return SILK_DASH;
    if (id >= 185 && id <= 187) return SILK_COUNTER;
    if (id >= 188 && id <= 190) return SILK_READY;
    return -1;
}

static bool load_skills(void)
{
    if (books_loaded) return true;
    if (!forge_fs_mountSaveData()) return false;
    struct { Word magic; uint16_t slot[BOOK_CHARACTERS][2][2]; } legacy;
    bool current = read_save(book_settings_path, &skill_save, sizeof(skill_save)) &&
        skill_save.magic == BOOK_MAGIC;
    if (current) skill_save.slide_disabled &= (1u << (BOOK_CHARACTERS * 2)) - 1;
    else {
        current = read_save(book_settings_path, &skill_save, sizeof(skill_save) - sizeof(Word)) &&
            skill_save.magic == BOOK_V2_MAGIC;
        skill_save.slide_disabled = 0;
    }
    bool old = !current && read_save("savedata:/rise_cb_books.bin", &legacy, sizeof(legacy)) &&
        legacy.magic == LEGACY_MAGIC;
    forge_fs_unmountSaveData();
    for (unsigned c = 0; c < BOOK_CHARACTERS; ++c) {
        for (unsigned p = 0; p < 2; ++p) {
            struct SkillPage *page = &skill_save.pages[c][p];
            for (unsigned i = 0; i < 2; ++i) {
                unsigned lo = i ? SILK_COUNTER : SILK_ADVANCE;
                unsigned hi = i ? SILK_READY : SILK_DASH;
                if (current && page->skill[i] >= lo && page->skill[i] <= hi) continue;
                page->skill[i] = lo;
                if (!old || !(legacy.slot[c][p][0] & 0x8000)) continue;
                for (unsigned k = 0; k < 2; ++k) {
                    int skill = legacy_skill(legacy.slot[c][p][i ^ k]);
                    if (skill >= (int)lo && skill <= (int)hi) {
                        page->skill[i] = skill;
                        break;
                    }
                }
            }
        }
    }
    skill_save.magic = BOOK_MAGIC;
    books_loaded = true;
    return true;
}

static unsigned book_selection(unsigned page, unsigned slot)
{
    unsigned c = book_character();
    if (c >= BOOK_CHARACTERS || !load_skills()) return 0;
    if (slot == BOOK_SLOTS) return !!(skill_save.slide_disabled & (1u << (2 * c + page)));
    return skill_save.pages[c][page].skill[slot] - (slot ? SILK_COUNTER : SILK_ADVANCE);
}

static bool write_book_selection(unsigned page, unsigned slot, unsigned value)
{
    unsigned c = book_character();
    if (c >= BOOK_CHARACTERS || !load_skills() || !forge_fs_mountSaveData()) return false;
    struct SkillSave next = skill_save;
    if (slot == BOOK_SLOTS) {
        Word mask = 1u << (2 * c + page);
        next.slide_disabled = (next.slide_disabled & ~mask) | (value ? mask : 0);
    } else {
        next.pages[c][page].skill[slot] = (slot ? SILK_COUNTER : SILK_ADVANCE) + value;
    }
    void *file = fopen(book_settings_path, "wb");
    bool ok = false;
    if (file) {
        unsigned written = fwrite(&next, 1, sizeof(next), file);
        ok = !fclose(file) && written == sizeof(next);
    }
    forge_fs_unmountSaveData();
    if (ok) skill_save = next;
    return ok;
}

static bool book_slide_enabled(Word actor)
{
    return actor != book_session.actor ||
        !(skill_save.slide_disabled & (1u << (2 * book_session.character + book_session.page)));
}

static void update_book_arts(Word actor)
{
    if (book_session.actor == actor) return;
    book_session.actor = 0;
    if (!actor || !load_skills()) return;
    unsigned c = book_character();
    if (c >= BOOK_CHARACTERS) return;
    book_session.actor = actor;
    book_session.character = c;
    book_session.page = 0;
    for (unsigned i = 0; i < WIREBUG_COUNT; ++i)
        book_session.remaining[i] = book_session.duration[i] = 0.f;
}

static void switch_book_arts(Word actor, unsigned page)
{
    if (book_session.actor == actor) book_session.page = page;
}

static enum SilkSkill current_skill(unsigned slot)
{
    return skill_save.pages[book_session.character][book_session.page].skill[slot];
}

static unsigned available_bug(void)
{
    if (book_session.actor)
        for (unsigned i = 0; i < WIREBUG_COUNT; ++i) if (book_session.remaining[i] <= 0.f) return i;
    return WIREBUG_COUNT;
}

static void tick_wirebugs(float step)
{
    if (!(step > 0.f)) return;
    for (unsigned i = 0; i < WIREBUG_COUNT; ++i) {
        float left = book_session.remaining[i] - step;
        book_session.remaining[i] = left > 0.f ? left : 0.f;
    }
}

static void spend_bug(unsigned bug, enum SilkSkill skill)
{
    book_session.remaining[bug] = book_session.duration[bug] = silk_recast[skill];
    forge_log(1, "[rise-cb] silk %u bug %u recast %u", skill, bug, silk_recast[skill]);
}

static bool silk_motion_available(Word actor, enum SilkSkill skill)
{
    if (!combat_active(actor) || FIELD(uint8_t, actor, PHYSICS_MODE)) return false;
    switch (skill) {
    case SILK_ADVANCE: return contains_advance_motions(actor);
    case SILK_DASH: return hopper_ready && contains_airdash_motions(actor);
    case SILK_COUNTER: return contains_counter_motions(actor);
    case SILK_HOPPER: return hopper_ready && contains_hopper_motions(actor);
    case SILK_READY: return contains_ready_motions(actor);
    }
    return false;
}

static Word book_id(Word equipment, Word slot, Word c, Word d)
{
    Word record = local_record();
    if (record && slot < 3 && (equipment == record + 4 ||
        (book_session.actor && equipment == FIELD(Word, book_session.actor, EQUIP_RECORD) + 4)) &&
        shows_rise(record)) return 0;
    return native_book_id(equipment, slot, c, d);
}

static Word book_gain(Word actor, Word points, Word c, Word d)
{
    return combat_active(actor) ? 0 : native_book_gain(actor, points, c, d);
}

static void install_book_arts(void)
{
    if (morph_weapon_entry(0xe79c8, 0xe1a02000, 0xe3a00000))
        forge_hook_create((void *)(uintptr_t)(base + 0xe79c8), (void *)book_id, (void **)&native_book_id);
    if (morph_weapon_entry(0x2a2720, 0xe92d47f0, 0xed2d8b04))
        forge_hook_create((void *)(uintptr_t)(base + 0x2a2720), (void *)book_gain, (void **)&native_book_gain);
}

