static struct {
    Word actor;
    float time, gauge_fraction, auto_fraction, boost_left, ring_age;
    unsigned ring_level;
    bool enhanced;
    unsigned original_capacity, original_level;
    float original_time;
    bool extended, boosted;
} recovery;
static Word expansion_meter;

/* Only a paid five-phial release grants this window. Neither the GU
   Limit Break art nor a longer passive recovery timer qualifies. */
static bool five_phial_active(Word actor)
{
    return actor && recovery.actor==actor && recovery.boosted && recovery.boost_left>0.f;
}

static void end_clash_rate(Word actor);
static bool saw_buff_active(Word actor);
static void close_saw_attack(Word actor);
static void update_saw_hit(Word actor, uint16_t parent, bool live, unsigned row, unsigned buttons, bool airdash);
static bool expansion_start(Word actor, unsigned mot);
static float full_push_weight(Word actor);
static bool expansion_bound(Word actor);
static bool expansion_release_input(Word actor, bool super, float frame);
static bool expansion_aed_input(Word actor, float frame);
static bool expansion_axe_input(Word actor, float frame);
static bool expansion_recoil_input(Word actor, float frame);
static bool expansion_armor(Word actor, float frame);
static bool expansion_counter(Word actor, float frame);
static unsigned expansion_direction(Word actor);
static unsigned ex_direction_from(Word actor, uint16_t heading);
static bool expansion_move(Word actor, unsigned from, float frame, unsigned direction);
static bool expansion_step(Word actor, uint16_t desired);
/* Original Limit Break III (13D5954). GU recomputes the cap during its
 * own update, so use all three fields and preserve an earlier active art. */
enum { LIMIT_LEVEL = 0x334c, LIMIT_TIMER = 0x3330 };
static unsigned expansion_capacity(Word actor)
{
    return FIELD(uint8_t, actor, PHIAL_CAPACITY);
}

static unsigned expansion_count(Word actor)
{
    return FIELD(uint8_t, actor, 0x2b82);
}

static void change_phials(Word actor, int delta)
{
    if (delta) call(0x2ad4f4, actor, (Word)delta, 0, 0);
}

static void expansion_set_capacity(Word actor, bool ten)
{
    if (!actor || recovery.actor != actor) return;
    unsigned current = expansion_capacity(actor);
    if (ten) {
        if (!current || current > 10) return;
        if (!recovery.extended) {
            recovery.original_capacity = current;
            recovery.original_level = FIELD(Word, actor, LIMIT_LEVEL);
            recovery.original_time = FIELD(float, actor, LIMIT_TIMER);
        }
        FIELD(uint8_t, actor, PHIAL_CAPACITY) = 10;
        FIELD(Word, actor, LIMIT_LEVEL) = 3;
        FIELD(float, actor, LIMIT_TIMER) = recovery.boost_left > 30.f ? recovery.boost_left + 2.f : 32.f;
    } else if (recovery.extended && FIELD(Word, actor, LIMIT_LEVEL) == 3) {
        bool expired = recovery.original_level && recovery.original_time <= 0.f;
        unsigned cap = expired ? 5 : recovery.original_capacity;
        FIELD(Word, actor, LIMIT_LEVEL) = expired ? 0 : recovery.original_level;
        FIELD(float, actor, LIMIT_TIMER) = expired ? 0.f : recovery.original_time;
        FIELD(uint8_t, actor, PHIAL_CAPACITY) = cap;
        if (expansion_count(actor) > cap) change_phials(actor, (int)cap - (int)expansion_count(actor));
    }
    recovery.extended = ten;
}

/* GU skillTypeData tree 45, plus Nightcloak Soul and its true variant.
   Only the inserted quick reload borrows these gunner speed tiers. */
static float quick_reload_rate(Word actor)
{
    if (call(0x2864c4,actor,96,0,0) || call(0x2864c4,actor,278,0,0) ||
        call(0x2864c4,actor,296,0,0)) return 1.3f;
    static const float rate[] = {1.2f,1.1f,.9f,.8f,.7f};
    for (unsigned i=0;i<5;i++)
        if (call(0x2864c4,actor,97+i,0,0)) return rate[i];
    return 1.f;
}

static void expansion_charge(Word actor, bool large)
{
    /* GU checks Load Up and its compound equivalent on both load tiers.
       The native phial update clamps the added amount to the active limit. */
    bool up = call(0x2864c4, actor, 0x89, 0, 0) || call(0x2864c4, actor, 0x134, 0, 0);
    change_phials(actor, large ? (up ? 10 : 5) : (up ? 5 : 3));
    FIELD(Word, actor, SWORD_GAUGE) = 0;
}

/* Both full-release FSMs select the normal small/large load. A dry
   action and an already-full magazine must leave the gauge untouched. */
static unsigned full_release_load(Word actor)
{
    unsigned count = expansion_count(actor);
    unsigned load = sword_load_action(actor);
    if (count >= expansion_capacity(actor) || (load != 35 && load != 3)) return 0;
    expansion_charge(actor, load == 35);
    return expansion_count(actor) - count;
}
