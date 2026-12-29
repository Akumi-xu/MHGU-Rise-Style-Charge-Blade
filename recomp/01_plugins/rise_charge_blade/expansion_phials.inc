static struct {
    Word actor;
    float time, gauge_fraction, auto_fraction, boost_left, entry_left, ring_age;
    unsigned ring_level, chain_rank;
    float flash;
    bool enhanced;
    unsigned original_capacity, original_level, over;
    float over_flash;
    float original_time;
    bool extended, boosted;
} recovery;
static Word expansion_meter, boost_icon;

/* Only a paid five-phial release grants this window. Neither the GU
   Limit Break art nor a longer passive recovery timer qualifies. */
static bool five_phial_active(Word actor)
{
    return actor && recovery.actor==actor && recovery.boosted && recovery.boost_left>0.f;
}

/* Entry grants the branches, never the five-phial capacity or passive gain. */
static bool boost_routes_active(Word actor)
{
    return five_phial_active(actor) || (actor && recovery.actor==actor && (recovery.entry_left>0.f || recovery.chain_rank));
}

#ifdef CB_RELINK_PILOT
static bool cb_float_update(Word op,Word actor,float *state,float step)
{
    union { float f; Word bits; } elapsed={.f=step}, value={.f=*state};
    value.bits=cb_native(op,actor,elapsed.bits,value.bits);
    if (value.bits==CB_UNHANDLED) return false;
    *state=value.f;
    return true;
}
#endif

static void cb_recovery_tick(Word actor,float *state,float step)
{
#ifdef CB_RELINK_PILOT
    if (cb_float_update(CB_TICK,actor,state,step)) return;
#else
    (void)actor;
#endif
    *state-=step;
}

static void grant_boost_energy(Word actor)
{
#ifdef CB_RELINK_PILOT
    if (cb_native(CB_GAIN,actor,0,0)!=CB_UNHANDLED) return;
#endif
    unsigned energy=FIELD(Word,actor,SWORD_GAUGE);
    if (energy<100) FIELD(Word,actor,SWORD_GAUGE)=energy>70 ? 100 : energy+30;
}

static void start_entry_boost(Word actor)
{
    recovery.entry_left=1800.f;
    recovery.chain_rank=0;
    recovery.flash=15.f;
    grant_boost_energy(actor);
}

static void end_clash_rate(Word actor);
static bool saw_buff_active(Word actor);
static void close_saw_attack(Word actor);
static void update_saw_hit(Word actor, uint16_t parent, bool live, unsigned row, unsigned buttons, bool airdash);
static bool expansion_start(Word actor, unsigned mot);
static float full_push_weight(Word actor);
static bool full_separation_active(Word actor);
static float full_visual_frame(float frame);
static bool expansion_bound(Word actor);
static bool expansion_release_input(Word actor, bool super, float frame);
static bool expansion_aed_input(Word actor, float frame);
static bool expansion_axe_input(Word actor, float frame);
static void ex_double(Word actor, uint16_t aim);
static unsigned discharge_buttons(Word actor, struct CommandChord *chord, unsigned press, unsigned held);
#ifndef RISE_LS_ITEMS
static bool guard_boost_waiting(Word actor);
static void reset_guard_boost(Word actor);
#else
#define guard_boost_waiting(actor) false
#define reset_guard_boost(actor) ((void)0)
#endif
static bool expansion_light_armor(Word actor, float frame);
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

/* Charged bottles form a prefix, always spent first. Capacity loss trims
   the opposite end and never counts as paying for an attack. */
/* Only shells made inside a paid attack inherit its charge. */
static Word over_spawn_actor;
static bool release_over, axe_over, air_over;

static bool paid_attached(Word actor, bool over, bool aed, bool counter)
{
    Word prior=over_spawn_actor;
    over_spawn_actor=over ? actor : 0;
    bool done=aed ? resolve_aed_phial(actor,counter) : resolve_axe_phial(actor);
    over_spawn_actor=prior;
    return done;
}

static bool paid_area(Word actor,const float point[3],enum PhialProfile profile,bool over)
{
    Word prior=over_spawn_actor;
    over_spawn_actor=over ? actor : 0;
    bool ok=spawn_phial_at(actor,point,profile);
    over_spawn_actor=prior;
    return ok;
}

static unsigned over_count(Word actor)
{
    if (!actor || recovery.actor!=actor) return 0;
    unsigned n=expansion_count(actor);
    return recovery.over<n ? recovery.over : n;
}

static unsigned change_phials(Word actor, int delta)
{
    unsigned before=expansion_count(actor), over=over_count(actor);
    if (delta) call(0x2ad4f4, actor, (Word)delta, 0, 0);
    unsigned after=expansion_count(actor);
    unsigned paid=after<before ? before-after : 0;
    if (paid>over) paid=over;
    if (actor==recovery.actor) recovery.over=over-paid;
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] Stock %u/%u -> %u/%u paid %u",before,over,after,over-paid,paid);
#endif
    return paid;
}

static bool can_fill_phials(Word actor)
{
    unsigned cap=expansion_capacity(actor);
    return cap && (expansion_count(actor)<cap ||
        (actor==recovery.actor && over_count(actor)<cap && expansion_enabled(actor)));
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
        if (expansion_count(actor)>cap)
            call(0x2ad4f4,actor,(Word)((int)cap-(int)expansion_count(actor)),0,0);
        recovery.over=over_count(actor);
    }
    recovery.extended = ten;
}

/* GU skillTypeData tree 45, plus Nightcloak Soul and its true variant.
   Only the ground SAED preparation borrows these gunner speed tiers. */
static float quick_reload_rate(Word actor)
{
    if (call(0x2864c4,actor,96,0,0) || call(0x2864c4,actor,278,0,0) ||
        call(0x2864c4,actor,296,0,0)) return 1.3f;
    static const float rate[] = {1.2f,1.1f,.9f,.8f,.7f};
    for (unsigned i=0;i<5;i++)
        if (call(0x2864c4,actor,97+i,0,0)) return rate[i];
    return 1.f;
}

static unsigned expansion_charge(Word actor, bool large)
{
    /* GU checks Load Up and its compound equivalent on both load tiers.
       The native phial update clamps the added amount to the active limit. */
    bool up = call(0x2864c4, actor, 0x89, 0, 0) || call(0x2864c4, actor, 0x134, 0, 0);
    if (!can_fill_phials(actor)) return 0;
    unsigned amount;
#ifdef CB_RELINK_PILOT
    amount=cb_native(CB_LOAD,actor,large,up);
    if (amount==CB_UNHANDLED)
#endif
        amount=large ? (up ? 10 : 5) : (up ? 5 : 3);
    unsigned cap=expansion_capacity(actor), before=expansion_count(actor);
    if (before>cap) return 0;
    unsigned space=cap-before;
    if (space) change_phials(actor,amount<space ? amount : space);
    unsigned added=expansion_count(actor)-before;
    if (amount>space && added==space && recovery.actor==actor && expansion_enabled(actor)) {
        unsigned over=over_count(actor), extra=amount-space;
#ifdef CB_RELINK_PILOT
        unsigned converted=cb_native(CB_OVER,actor,extra,cap-over);
        if (converted!=CB_UNHANDLED) extra=converted;
        else
#endif
        if (extra>cap-over) extra=cap-over;
        recovery.over=over+extra;
        if (extra) recovery.over_flash=10.f;
        added+=extra;
    }
    if (added) FIELD(Word, actor, SWORD_GAUGE) = 0;
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] Load %u stock %u over %u cap %u energy %u",amount,expansion_count(actor),over_count(actor),cap,FIELD(Word,actor,SWORD_GAUGE));
#endif
    return added;
}

/* Both full-release FSMs select the normal small/large load. A dry
   action and a fully overcharged magazine must leave the gauge untouched. */
static unsigned full_release_load(Word actor)
{
    unsigned load = sword_load_action(actor);
    if (load != 35 && load != 3) return 0;
    return expansion_charge(actor, load == 35);
}

/* Reserve a full rack for the next discharge. Manual reload and Boost
   activation still allow upgrading an already full rack. */
static unsigned auto_discharge_load(Word actor)
{
    if (expansion_count(actor)>=expansion_capacity(actor)) return 0;
    return full_release_load(actor);
}
