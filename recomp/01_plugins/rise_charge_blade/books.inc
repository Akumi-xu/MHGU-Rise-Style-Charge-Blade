#include "cb_skill_ids.h"

/* Silkbinds, reload follow-ups and Sliding Slash are per scroll. Shoulder controls and skill
 * levels are per hunter. Equipment choices are carried by the style tag. */
enum { BOOK_CHARACTERS = 3, BOOK_SLOTS = 2, BOOK_MAGIC = 0x33424352,
    BOOK_V2_MAGIC = 0x32424352, LEGACY_MAGIC = 0x31424352 };
struct SkillPage { uint8_t skill[BOOK_SLOTS]; };
/* Keep the original 20-byte RCB3 prefix. Bits 0..5 are Sliding Slash, 6..8
 * are shoulder controls, 9..26 are three two-bit levels per hunter.
 * The optional extension adds two more two-bit levels per hunter.
 * Extra bits 12..17 select shield thrust on each hunter/scroll. */
enum {
    BOOK_SPLIT = BOOK_SLOTS + 1, BOOK_SPLIT_BIT = BOOK_CHARACTERS * 2,
    BOOK_RELOAD_SLOT = BOOK_SPLIT + 1, BOOK_SKILL_SLOT = BOOK_RELOAD_SLOT + 1, BOOK_SKILL_BIT = BOOK_SPLIT_BIT + BOOK_CHARACTERS,
    BOOK_BASE_SKILLS = CB_DEFENSE_GRINDER, BOOK_EXTRA_SKILLS = CB_SKILL_COUNT - BOOK_BASE_SKILLS,
    BOOK_OPTION_BITS = BOOK_SKILL_BIT + BOOK_CHARACTERS * BOOK_BASE_SKILLS * 2,
    BOOK_RELOAD_BIT = BOOK_CHARACTERS * BOOK_EXTRA_SKILLS * 2,
    BOOK_EXTRA_BITS = BOOK_RELOAD_BIT + 2 * BOOK_CHARACTERS, BOOK_SKILL_LIMIT = 3
};
_Static_assert(BOOK_OPTION_BITS == 27 && BOOK_EXTRA_BITS < 32, "RCB3 option layout");
struct SkillSave { Word magic; struct SkillPage pages[BOOK_CHARACTERS][2]; Word options, extra; };
_Static_assert(sizeof(struct SkillSave) == 24, "RCB3 save size");
static const unsigned book_skill_max[CB_SKILL_COUNT] = {3, 3, 3, 2, 1};
static struct SkillSave skill_save;
static bool books_loaded;
static const char book_settings_path[] = "savedata:/rise_cb_skills.bin";
static Call native_book_id, native_book_gain;
static const unsigned silk_recast[] = {400, 300, 800, 800, 420};
static struct {
    Word actor;
    unsigned character, page, wirefall_mask;
    float remaining[WIREBUG_COUNT], duration[WIREBUG_COUNT];
} book_session;

static unsigned book_character(void)
{
    Word manager = FIELD(Word, base, 0x188c76c);
    return manager ? FIELD(Word, manager, 64) : BOOK_CHARACTERS;
}

static Word read_save_bytes(const char *path, void *out, unsigned size)
{
    void *file = fopen(path, "rb");
    if (!file) return 0;
    Word n = fread(out, 1, size, file);
    return fclose(file) ? 0 : n;
}

static bool read_save(const char *path, void *out, unsigned size)
{
    return read_save_bytes(path, out, size) == size;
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

static unsigned book_skill_shift(unsigned character, unsigned skill)
{
    if (skill < BOOK_BASE_SKILLS) return BOOK_SKILL_BIT + 2 * (character * BOOK_BASE_SKILLS + skill);
    return 2 * (character * BOOK_EXTRA_SKILLS + skill - BOOK_BASE_SKILLS);
}

static unsigned saved_skill_level(unsigned character, unsigned skill)
{
    Word bits = skill < BOOK_BASE_SKILLS ? skill_save.options : skill_save.extra;
    return (bits >> book_skill_shift(character, skill)) & 3u;
}

static bool load_skills(void)
{
    if (books_loaded) return true;
    if (!forge_fs_mountSaveData()) return false;
    struct { Word magic; uint16_t slot[BOOK_CHARACTERS][2][2]; } legacy;
    Word size = read_save_bytes(book_settings_path, &skill_save, sizeof(skill_save));
    bool v3 = size >= 20 && skill_save.magic == BOOK_MAGIC;
    bool current = v3 || (size >= 16 && skill_save.magic == BOOK_V2_MAGIC);
    skill_save.options = v3 ? skill_save.options & ((1u << BOOK_OPTION_BITS) - 1) : 0;
    skill_save.extra = v3 && size == sizeof(skill_save) ? skill_save.extra & ((1u << BOOK_EXTRA_BITS) - 1) : 0;
    bool old = !current && read_save("savedata:/rise_cb_books.bin", &legacy, sizeof(legacy)) &&
        legacy.magic == LEGACY_MAGIC;
    forge_fs_unmountSaveData();
    for (unsigned c = 0; c < BOOK_CHARACTERS; ++c) {
        /* A malformed extension must never displace a valid older choice. */
        unsigned active = 0;
        for (unsigned i = 0; i < CB_SKILL_COUNT; ++i) {
            unsigned level = saved_skill_level(c, i);
            if (!level) continue;
            if (level > book_skill_max[i] || active >= BOOK_SKILL_LIMIT)
                skill_save.extra &= ~(3u << book_skill_shift(c, i));
            else ++active;
        }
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
    if (page > 1 || slot >= BOOK_SKILL_SLOT + CB_SKILL_COUNT) return 0;
    unsigned c = book_character();
    if (c >= BOOK_CHARACTERS || !load_skills()) return 0;
    if (slot >= BOOK_SKILL_SLOT) return saved_skill_level(c, slot - BOOK_SKILL_SLOT);
    if (slot == BOOK_RELOAD_SLOT) return (skill_save.extra >> (BOOK_RELOAD_BIT + 2 * c + page)) & 1u;
    if (slot == BOOK_SPLIT) return !!(skill_save.options & (1u << (BOOK_SPLIT_BIT + c)));
    if (slot == BOOK_SLOTS) return !!(skill_save.options & (1u << (2 * c + page)));
    return skill_save.pages[c][page].skill[slot] - (slot ? SILK_COUNTER : SILK_ADVANCE);
}

static unsigned cb_skill_level(enum CbSkill skill)
{
    return (unsigned)skill < CB_SKILL_COUNT ? book_selection(0, BOOK_SKILL_SLOT + skill) : 0;
}

static unsigned book_active_skills(void)
{
    unsigned active = 0;
    for (unsigned i = 0; i < CB_SKILL_COUNT; ++i) active += cb_skill_level(i) != 0;
    return active;
}

static bool book_skill_full(unsigned slot, unsigned value)
{
    return slot >= BOOK_SKILL_SLOT && value && !book_selection(0, slot) &&
        book_active_skills() >= BOOK_SKILL_LIMIT;
}

static bool write_book_selection(unsigned page, unsigned slot, unsigned value)
{
    if (page > 1 || slot >= BOOK_SKILL_SLOT + CB_SKILL_COUNT) return false;
    unsigned max_value = slot >= BOOK_SKILL_SLOT ? book_skill_max[slot - BOOK_SKILL_SLOT] : (slot == 1 ? 2u : 1u);
    if (value > max_value) return false;
    unsigned c = book_character();
    if (c >= BOOK_CHARACTERS || !load_skills() || book_skill_full(slot, value) || !forge_fs_mountSaveData())
        return false;
    struct SkillSave next = skill_save;
    if (slot >= BOOK_SKILL_SLOT) {
        unsigned skill = slot - BOOK_SKILL_SLOT, shift = book_skill_shift(c, skill);
        Word *bits = skill < BOOK_BASE_SKILLS ? &next.options : &next.extra;
        *bits = (*bits & ~(3u << shift)) | (value << shift);
    } else if (slot == BOOK_RELOAD_SLOT) {
        Word mask = 1u << (BOOK_RELOAD_BIT + 2 * c + page);
        next.extra = (next.extra & ~mask) | (value ? mask : 0);
    } else if (slot >= BOOK_SLOTS) {
        Word mask = 1u << (slot == BOOK_SPLIT ? BOOK_SPLIT_BIT + c : 2 * c + page);
        next.options = (next.options & ~mask) | (value ? mask : 0);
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
    unsigned page = actor && actor == scroll_book_actor && scroll_blue ? 1u : 0u;
    /* A missing character is not an explicit On choice. Never queue a
       slide using another hunter's cached page during a session change. */
    unsigned c = book_character();
    if (!actor || c >= BOOK_CHARACTERS || !load_skills()) return false;
    return !(skill_save.options & (1u << (2 * c + page)));
}

static bool book_reload_thrust(Word actor)
{
    return book_selection(actor == scroll_book_actor && scroll_blue, BOOK_RELOAD_SLOT);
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
    book_session.wirefall_mask = 0;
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
    Word actor = book_session.actor;
    if (!actor || !(step > 0.f)) return;
    /* Wirebug Whisperer 3. All three bugs are permanent. The grounded
       rate stacks with the Wirefall modifier on that gauge alone. */
    bool grounded = !FIELD(uint8_t, actor, PHYSICS_MODE) && !(FIELD(Word, actor, 0x2514) & 0x400);
    for (unsigned i = 0; i < WIREBUG_COUNT; ++i) {
        if (book_session.remaining[i] <= 0.f) continue;
        bool fall = (book_session.wirefall_mask & (1u << i)) != 0;
        float rate = rise_wire_speed(grounded, fall);
        float left = book_session.remaining[i] - step * rate;
        book_session.remaining[i] = left > 0.f ? left : 0.f;
#ifdef RISE_CB_TRACE_FEEDBACK
        static float last_rate[WIREBUG_COUNT];
        if (last_rate[i] != rate || left <= 0.f) {
            forge_log(1, "[rise-cb] Whisperer bug %u fall %u ground %u speed %.2f left %.2f",
                      i, fall, grounded, (double)rate, (double)book_session.remaining[i]);
            last_rate[i] = left > 0.f ? rate : 0.f;
        }
#endif
    }
}

static void spend_bug(unsigned bug, enum SilkSkill skill)
{
    book_session.wirefall_mask &= ~(1u << bug);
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

