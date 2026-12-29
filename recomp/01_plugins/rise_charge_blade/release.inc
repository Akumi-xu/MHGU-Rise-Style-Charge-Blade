/* Ground discharge from ChargeAxe.motfsm2.43, nodes 4008–4010 and 4252–4283. */
enum ReleaseStage {
    RELEASE_AXE_CUE, RELEASE_SWORD_CUE, RELEASE_ED2_CUE, RELEASE_WINDUP,
    RELEASE_AED, RELEASE_SAED, RELEASE_AED_END, RELEASE_SAED_END,
    RELEASE_SHIELD_CUE, RELEASE_SCROLL_BRIDGE, RELEASE_SCROLL_WINDUP,
};
enum {
    GROUND_RELEASE_ACTION = 40, GROUND_AED_ACTION = 46, GROUND_SAED_ACTION = 59,
    DISCHARGE_FLAGS = 0x3340, DISCHARGE_PHIALS = 0x3354,
    LOADED_PHIALS = 0x2b82,
    RELEASE_CANCEL_SHIELD = 1, RELEASE_CANCEL_TO_AED = 2,
    RELEASE_SHIELD_CUE_SLOT = 79,
    RELEASE_TURN_LIMIT = 10923, /* 60 degrees. */
    RELEASE_REAR_INPUT = 24576, /* 135 degrees. */
};

struct ReleaseMotion { uint8_t action, slot, length; };
static const struct ReleaseMotion release_motions[] = {
    [RELEASE_AXE_CUE]       = {GROUND_RELEASE_ACTION, 89,  62},
    [RELEASE_SWORD_CUE]     = {GROUND_RELEASE_ACTION, 82,  38},
    [RELEASE_ED2_CUE]       = {GROUND_RELEASE_ACTION, 88,  62},
    [RELEASE_WINDUP]        = {GROUND_RELEASE_ACTION, 87,  14},
    [RELEASE_AED]           = {GROUND_AED_ACTION,     86, 114},
    [RELEASE_SAED]          = {GROUND_SAED_ACTION,    84, 142},
    [RELEASE_AED_END]       = {GROUND_AED_ACTION,     85,  90},
    [RELEASE_SAED_END]      = {GROUND_SAED_ACTION,    83, 116},
    [RELEASE_SHIELD_CUE]    = {GROUND_RELEASE_ACTION, RELEASE_SHIELD_CUE_SLOT,  28},
    [RELEASE_SCROLL_BRIDGE] = {GROUND_RELEASE_ACTION, 228, 41},
    [RELEASE_SCROLL_WINDUP] = {GROUND_RELEASE_ACTION, 87,  14},
};
static Word release_actor;
static enum ReleaseStage release_stage;
static unsigned release_cancel, release_art;
static uint16_t release_facing, release_aim, release_evade_heading, release_hit_id;
static struct BladeEntryTurn release_entry_turn;
static bool release_evade, release_hit_live, release_phial_pending, release_counter_morph;
static bool release_advance_locked, release_rumbled, release_loaded, release_slam_done;
static unsigned release_hits_started;
static bool release_from_full, release_from_guard;
struct AedFollow {
    struct CommandChord chord;
    int16_t turn;
    bool extra, finish;
};
static struct AedFollow aed_follow;
/* Owned by the accepted X+A, across all its ground windup clips. */
static float saed_load_hold, saed_chord_age;
enum { DISCHARGE_HOLD_STEPS = 12 };
/* Release input goes through one of three windups. Keep the ED II and
 * swap paths distinct even though all three use the same MOT130. */
static uint16_t cb_windup_node;
static bool cb_release_stow;
static unsigned release_follow;
static uint16_t release_follow_heading;

static unsigned cb_release_main(bool super, bool stocked, bool counter)
{
    if (super) return stocked ? (counter ? 4279 : 4276) : (counter ? 4281 : 4277);
    return stocked ? (counter ? 4271 : 4268) : (counter ? 4274 : 4269);
}

static enum ReleaseStage cb_windup_choice(unsigned node, bool red, unsigned cancel)
{
    /* The user-variable gate is satisfied only after the carrier has
     * reached its cut. Successive nodes test shield, then rear + X. */
    unsigned test = node == 4257 ? 4258 : node == 4263 ? 4266 : 4254;
    if ((cancel & RELEASE_CANCEL_SHIELD) && cb_command(test,8)) return RELEASE_SHIELD_CUE;
    if (!red) return RELEASE_AED;
    unsigned super = test == 4258 ? 4260 : 4255;
    if ((cancel & RELEASE_CANCEL_TO_AED) && cb_command(super,62)) return RELEASE_AED;
    return RELEASE_SAED;
}

/* ChargeAxeShell003: grounded and flying move parameters, one to six bottles. */
enum SaedPhialPath { SAED_GROUND, SAED_COUNTER, SAED_AIR, SAED_FULL };
struct SaedPhial { uint8_t delay; int16_t side, forward; };
static const struct SaedPhial impact_phials[] = {
    {0, 0, 230}, {9, 0, 340}, {18, 0, 450}, {27, 0, 560}, {36, 0, 670}, {45, 0, 780},
};
static const struct SaedPhial element_phials[] = {
    {26, 0, 200}, {42, 100, 350}, {42, -100, 350},
    {56, 200, 500}, {56, -200, 500}, {56, 0, 620},
};
static const struct SaedPhial air_impact_phials[] = {
    {0, 0, 180}, {9, 0, 250}, {18, 0, 320}, {27, 0, 390}, {36, 0, 460}, {45, 0, 530},
};
static const struct SaedPhial air_element_phials[] = {
    {26, 0, 200}, {42, 70, 280}, {42, -70, 280},
    {56, 100, 360}, {56, -100, 360}, {56, 0, 500},
};
static struct {
    Word owner;
    const struct SaedPhial *path;
    struct SaedPhial layout[10];
    bool full, ground;
    enum PhialProfile profile;
    float origin[3], sine, cosine, elapsed;
    unsigned next, count, area, over, blade_id;
} saed_phials;

static struct {
    float rate;
    bool checked, added;
} saed_reload;

static unsigned discharge_feedback_slot(Word actor)
{
    return current_blade_slot(actor);
}

static bool release_active(Word actor)
{
    const struct ReleaseMotion *motion = &release_motions[release_stage];
    return actor && release_actor == actor && is_action(actor, 16, motion->action) &&
        FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + motion->slot;
}

static void close_release_hit(Word actor)
{
    if (release_hit_live) close_saw_attack(actor);
    if (release_hit_live && FIELD(uint16_t, actor, HIT_ID) == release_hit_id)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    release_hit_live = release_phial_pending = false;
}

static void finish_release(Word actor, unsigned group, unsigned action)
{
    close_release_hit(actor);
    release_actor = 0;
    request_action(actor, group, action);
}

static bool stage_release_at(Word actor, enum ReleaseStage stage, unsigned entry)
{
    const struct ReleaseMotion *motion = &release_motions[stage];
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    bool from_super = release_actor == actor && release_stage == RELEASE_SAED;
    if (!is_action(actor, 16, motion->action)) finish_release(actor, 16, motion->action);
    else close_release_hit(actor);
    unsigned slot = motion->slot;
    float start = entry ? entry : stage <= RELEASE_ED2_CUE || stage == RELEASE_SCROLL_BRIDGE ? 1.f : 0.f;
    unsigned blend = stage == RELEASE_SWORD_CUE || stage == RELEASE_AXE_CUE ? 8 :
        stage == RELEASE_SHIELD_CUE ? 6 : 0;
    if (stage == RELEASE_AED && from_super) blend = BLADE_ENTRY_TURN_FRAMES;
    if (!is_action(actor, 16, motion->action) || !contains_motion_set(actor, &slot, 1) ||
        !play_blade_motion_blended(actor, private_motion_slot(actor,slot), start, 1.f, blend)) return false;
    /* T11 belongs to the sword / block entry only. T4 is a new
       transform on shield cancel, regardless of the phial count. */
    if (stage>=RELEASE_AED && stage<=RELEASE_SAED_END && expansion_enabled(actor))
        cb_transform(actor,stage==RELEASE_AED || stage==RELEASE_SAED);
    else if (stage == RELEASE_SWORD_CUE || stage == RELEASE_SHIELD_CUE ||
        (stage == RELEASE_WINDUP && release_actor == actor && release_stage == RELEASE_SWORD_CUE))
        cb_transform(actor, false);
    if (stage == RELEASE_WINDUP || stage == RELEASE_SCROLL_WINDUP) {
        cb_windup_node = stage == RELEASE_SCROLL_WINDUP ? 4263 :
            release_actor == actor && release_stage == RELEASE_ED2_CUE ? 4257 : 4252;
    }
    cb_release_stow = false;
    release_actor = actor;
    release_stage = stage;
    release_from_full = false;
    /* The last AED input can straddle the transition into its recovery. */
    if (stage!=RELEASE_AED_END) aed_follow=(struct AedFollow){0};
    release_follow = 0;
    if (stage == RELEASE_AED || stage == RELEASE_SHIELD_CUE) {
        uint16_t target = release_advance_locked ? release_facing : release_aim;
        /* Back + X commits the queued aim even if SAED is still turning. */
        if (stage == RELEASE_AED && from_super) target = release_aim;
        release_entry_turn = (struct BladeEntryTurn){heading, (int16_t)(target - heading)};
        face_heading(actor, heading);
    } else if (stage == RELEASE_SAED) {
        face_heading(actor, heading);
    }
    release_hits_started = 0;
    release_slam_done = false;
    saed_reload=(__typeof__(saed_reload)){0};
    release_loaded = (stage == RELEASE_AED || stage == RELEASE_SAED) && FIELD(uint8_t, actor, LOADED_PHIALS);
    release_rumbled = false;
    release_evade = false;
    release_art = NO_ART_SLOT;
    return true;
}

static bool stage_release(Word actor, enum ReleaseStage stage)
{
    return stage_release_at(actor,stage,0);
}

static int16_t release_turn_from(Word actor, uint16_t facing)
{
    return (int16_t)(action_input_heading_from(actor, facing) - facing);
}

static int16_t release_input_turn(Word actor)
{
    if (FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50) return 0;
    int turn = release_turn_from(actor, FIELD(uint16_t, actor, HEADING));
    if (turn >= RELEASE_REAR_INPUT || turn <= -RELEASE_REAR_INPUT) return 0;
    return limit_blade_turn(turn, RELEASE_TURN_LIMIT);
}

static void sample_release_aim(Word actor)
{
    if (FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50 || weapon_commands_suppressed(actor)) return;
    int turn = release_turn_from(actor, release_facing);
    if (turn >= RELEASE_REAR_INPUT || turn <= -RELEASE_REAR_INPUT) return;
    release_aim = release_facing + limit_blade_turn(turn, RELEASE_TURN_LIMIT);
}

/* Include the frames while GU buffers the original chord. Never change
   this attack's decision for a later press in the recovery window. */
static void track_saed_chord(Word actor, unsigned held, unsigned pressed, bool busy)
{
    const unsigned xa=BUTTON_X|BUTTON_A;
    if (busy || (held&(xa|BUTTON_B|weapon_button()))!=xa) {
        saed_chord_age=0.f;
        return;
    }
    if (pressed&xa) saed_chord_age=0.f;
    else if (saed_chord_age<=0.f) return;
    if (saed_chord_age<DISCHARGE_HOLD_STEPS) saed_chord_age+=command_input_step(actor);
}

static void sample_saed_hold(Word actor, bool first)
{
    const unsigned xa=BUTTON_X|BUTTON_A;
    if (first) saed_load_hold=0.f;
    else if (saed_load_hold<=0.f || saed_load_hold>=DISCHARGE_HOLD_STEPS) return;
    unsigned held=FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned block=BUTTON_B | (release_from_guard ? 0 : weapon_button());
    if (weapon_commands_suppressed(actor) || (held&(xa|block))!=xa ||
        (!first && (FIELD(uint16_t,actor,HUNTER_PRESSED)&xa))) {
        saed_load_hold=0.f;
        return;
    }
    if (first && saed_chord_age>0.f) saed_load_hold=saed_chord_age;
    else saed_load_hold+=command_input_step(actor);
}

static bool start_ground_release_at(Word actor, enum ReleaseStage cue, unsigned entry)
{
    static const unsigned slots[] = {89, 82, 88, 87, 86, 84, 85, 83, 228, RELEASE_SHIELD_CUE_SLOT, 208};
    if (!contains_motion_set(actor, slots, sizeof(slots) / sizeof(*slots))) return false;
    release_cancel = 0;
    release_counter_morph = false;
    release_from_guard = false;
    release_advance_locked = false;
    release_aim = release_facing = FIELD(uint16_t, actor, HEADING);
    sample_release_aim(actor);
    if (!stage_release_at(actor,cue,entry)) return false;
    sample_saed_hold(actor,true);
    if (cue != RELEASE_SWORD_CUE) set_blade_form(actor, 0);
    return true;
}

static bool start_ground_release(Word actor, enum ReleaseStage cue)
{
    return start_ground_release_at(actor,cue,0);
}

static bool follow_ground_release(Word actor, enum ReleaseStage cue, int16_t turn)
{
    if (!start_ground_release(actor, cue)) {
        request_action(actor, 16, GROUND_RELEASE_ACTION);
        return false;
    }
    /* A short direction tap belongs to the accepted discharge. Current
     * lever input and the normal windup/SAED steering windows still win. */
    if (FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50) release_aim = release_facing + turn;
    return true;
}

/* EX40 and confirmed guard points share the aimed Full Release entry.
   Each caller decides whether its own route is eligible. */
static bool start_aimed_full_release(Word actor, int16_t turn)
{
    uint16_t yaw = FIELD(uint16_t,actor,HEADING);
    if (turn && FIELD(uint16_t,actor,STICK_MAGNITUDE)<50) face_heading(actor,yaw+turn);
    if (expansion_start(actor,657)) return true;
    face_heading(actor,yaw);
    return false;
}

static bool five_guard_release(Word actor, int16_t turn)
{
    return boost_routes_active(actor) && expansion_red(actor) && start_aimed_full_release(actor,turn);
}

/* Perfect guards, GPs, CPP and a light Ready Stance use the direct route.
 * The counter-morph phial profile is a separate property of the source. */
static void guard_discharge(Word actor, int16_t turn, bool direct, bool counter)
{
    bool fast = direct && expansion_red(actor) && expansion_enabled(actor);
    if (fast && five_guard_release(actor, turn)) return;
    if (follow_ground_release(actor, fast ? RELEASE_SAED : RELEASE_SWORD_CUE, turn)) {
        release_counter_morph = counter;
        /* A shoulder already held through the block is not a new cancel. */
        if (FIELD(uint16_t,actor,HUNTER_HELD) & weapon_button()) {
            release_from_guard = true;
            sample_saed_hold(actor,true);
        }
    }
}

static void follow_shield_release(Word actor, int16_t turn)
{
    follow_ground_release(actor, RELEASE_SWORD_CUE, turn);
}

static bool begin_wound_release(Word actor)
{
    return start_ground_release(actor, RELEASE_WINDUP);
}

static bool rear_release_pressed(Word actor, uint16_t facing)
{
    if (!(FIELD(uint16_t, actor, HUNTER_PRESSED) & BUTTON_X) ||
            FIELD(uint16_t, actor, STICK_MAGNITUDE) < 50) return false;
    int delta = release_turn_from(actor, facing);
    return delta >= RELEASE_REAR_INPUT || delta <= -RELEASE_REAR_INPUT;
}

static unsigned read_release_cancel(Word actor)
{
    if (weapon_commands_suppressed(actor)) return 0;
    if (weapon_pressed(actor)) return RELEASE_CANCEL_SHIELD;
    return rear_release_pressed(actor, release_facing) ? RELEASE_CANCEL_TO_AED : 0;
}

static void step_saed_aim(Word actor)
{
    /* A ten-frame sweep can cover both limits. Finish a late change before the first hit. */
    uint16_t heading = FIELD(uint16_t, actor, HEADING);
    float step = FIELD(float, actor, 0x1c);
    if (!(step > 0.f)) return;
    int limit = (int)(step * (2.f * RELEASE_TURN_LIMIT / BLADE_ENTRY_TURN_FRAMES) + .5f);
    int turn = limit_blade_turn((int16_t)(release_aim - heading), limit);
    face_heading(actor, heading + turn);
}

static void charge_ground_shield(Word actor)
{
    unsigned phials = expansion_count(actor);
    if (phials) {
        unsigned over=change_phials(actor,-(int)phials);
        cb_extend_shield(actor,cb_power_time(1500*phials+900*over));
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] Shield %u over %u ticks %.1f",phials,over,(double)FIELD(float,actor,SHIELD_TIME));
#endif
        call(0x11df970, actor, RED_SHIELD, 0, 0);
    }
    set_blade_form(actor, 1);
    finish_release(actor, 16, 13);
    const struct CbFsmEdge *end = cb_end(phials ? 4209 : 4212);
    if (is_action(actor,16,13) && end && bind_sword_blended(actor,SWORD_ELEMENT_ROUND,end->entry,4)) {
        cb_sword_node = end->to;
        shield_paid = phials != 0;
    }
}

static void spawn_area_phial(Word actor, unsigned phials)
{
    /* GU's area discharge supplies collision and effects. Rise keeps the
     * existing shield charge when its own phials are expended. */
    float remaining = FIELD(float, actor, SHIELD_TIME);
    Word flags = FIELD(Word, actor, DISCHARGE_FLAGS);
    Word cached = FIELD(Word, actor, DISCHARGE_PHIALS);
    FIELD(Word, actor, DISCHARGE_PHIALS) = phials;
    call(0x11de7e4, actor, 0, 0, 0);
    FIELD(float, actor, SHIELD_TIME) = remaining;
    FIELD(Word, actor, DISCHARGE_FLAGS) = flags;
    FIELD(Word, actor, DISCHARGE_PHIALS) = cached;
}

/* charge_axe_phials/layout.lua uses a separate forward chain for each
 * impact lane and a centred partial last row for element. */
static void expand_phial_layout(const struct SaedPhial *src, bool element, unsigned count)
{
    if (!element) {
        int step = src[1].forward - src[0].forward;
        for (unsigned i = 0; i < count; ++i) {
            int x = (i & 1) ? step / 2 : i + 1 == count ? 0 : -step / 2;
            saed_phials.layout[i] = (struct SaedPhial){
                src[0].delay + (i/2)*(src[1].delay-src[0].delay), x, src[0].forward + (int)(i/2)*step};
        }
        return;
    }
    struct SaedPhial rows[] = {src[0],src[1],src[3],
        {2*src[3].delay-src[1].delay, (3*src[3].side-src[1].side)/2,
         (3*src[3].forward-src[1].forward)/2}};
    unsigned i = 0;
    for (unsigned r = 0; r < 4 && i < count; ++r) {
        unsigned n = count-i < r+1 ? count-i : r+1;
        for (unsigned j = 0; j < n; ++j) {
            struct SaedPhial point = rows[r];
            point.side = r ? ((int)(2*j+1)-(int)n)*point.side/(int)r : 0;
            saed_phials.layout[i++] = point;
        }
    }
}

/* Ascendance 2ad91002 BoostSuperDischarge: metres to GU centimetres,
   absolute elapsed time in 60 Hz steps. Both phial types use this path. */
static const struct SaedPhial *full_release_layout(unsigned count)
{
    static const struct SaedPhial one[] = {{12,0,330}};
    static const struct SaedPhial two[] = {{21,-50,330},{30,0,500}};
    static const struct SaedPhial three[] = {{21,-50,330},{30,50,420},{39,0,510}};
    static const struct SaedPhial five[] = {
        {21,-150,330},{30,150,420},{39,-50,510},{48,50,600},{57,0,690}
    };
    if (count == 1) return one;
    if (count == 2) return two;
    if (count == 3) return three;
    if (count <= 5) return five;
    /* GU extension: interleave additional strikes inside the same footprint
       and time window, converging on the centre for the final burst. */
    for (unsigned i = 0; i < count; ++i) {
        unsigned end = count - 1;
        int width = 150 - (int)(100 * (i / 2) / ((end + 1) / 2));
        saed_phials.layout[i] = (struct SaedPhial){
            21 + (36*i + end/2)/end, i == end ? 0 : (i & 1) ? width : -width,
            330 + (360*i + end/2)/end};
    }
    return saed_phials.layout;
}

/* GU hunter floor ray (type 1). The climb wrapper forces wall type 2.
   Start each vertical probe at the preceding floor. Reject cliffs, walls
   and unloaded areas without moving the hunter or the horizontal path. */
static void full_release_ground(Word actor, float point[3])
{
    Word world = FIELD(Word,base,0x21270e0), area = saed_phials.area;
    if (!area || area >= 32 || !world || (world & 3) || FIELD(uint8_t,actor,0x2505)) return;
    Word site = base + 0x182ee4;
    Word entry = FIELD(Word,site,0), tail = FIELD(Word,site,4);
    if (!((entry == 0xe92d4bf0 && tail == 0xe24dd018) ||
          (entry == 0xe51ff004 && tail && !(tail & 3)))) return;
    typedef Word (*Ray)(Word,Word,float*,float*,Word,float*,float*,Word,Word);
    float from[4] __attribute__((aligned(16))) = {point[0],point[1]+180.f,point[2],0};
    float to[4] __attribute__((aligned(16))) = {point[0],point[1]-180.f,point[2],0};
    float hit[4] __attribute__((aligned(16))) = {0}, normal[4] __attribute__((aligned(16))) = {0};
    Word result;
#ifdef CB_RELINK_PILOT
    Word args[]={world,actor,(Word)(uintptr_t)from,(Word)(uintptr_t)to,area,
        (Word)(uintptr_t)hit,(Word)(uintptr_t)normal,0,0};
    result=cb_native(CB_RAY,actor,(Word)(uintptr_t)args,0);
    if (result==CB_UNHANDLED)
#endif
        result=((Ray)(uintptr_t)site)(world,actor,from,to,area,hit,normal,0,0);
    if (result == 1 &&
        normal[1] >= .64f && normal[1] <= 1.001f && hit[1] >= to[1] && hit[1] <= from[1])
        saed_phials.origin[1] = point[1] = hit[1];
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] Full ground x %.1f y %.1f z %.1f normalY %.2f",
        (double)point[0],(double)point[1],(double)point[2],(double)normal[1]);
#endif
}

static void emit_saed_phials(Word actor)
{
    while (saed_phials.next < saed_phials.count) {
        const struct SaedPhial *step = &saed_phials.path[saed_phials.next];
        /* The table's zero-delay child is created on the next shell
           update, never on the parent call. Other times are absolute. */
        if (saed_phials.elapsed + .001f < (step->delay ? (float)step->delay : 1.f)) return;
        float point[] = {
            saed_phials.origin[0] + saed_phials.sine * step->forward + saed_phials.cosine * step->side,
            saed_phials.origin[1],
            saed_phials.origin[2] + saed_phials.cosine * step->forward - saed_phials.sine * step->side,
        };
        if (saed_phials.full) full_release_ground(actor, point);
        bool spawned = paid_area(actor,point,saed_phials.profile,saed_phials.next<saed_phials.over);
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] SAED bottle %u/%u elapsed %.2f slot %u F%.2f spawned %u",
            saed_phials.next+1,saed_phials.count,(double)saed_phials.elapsed,
            current_blade_slot(actor),(double)FIELD(float,actor,MAIN_FRAME),spawned);
#else
        (void)spawned;
#endif
        ++saed_phials.next;
    }
    saed_phials.owner = 0;
}

static void update_saed_phials(Word actor)
{
    if (!saed_phials.owner) return;
    if (saed_phials.owner != actor || saed_phials.area != FIELD(uint8_t, actor, ROLL_AREA)) {
        saed_phials.owner = 0;
        return;
    }
    saed_phials.elapsed += cb_passive_step(actor);
    emit_saed_phials(actor);
}

static void start_saed_phials(Word actor, unsigned count, enum SaedPhialPath path, unsigned over,
                              unsigned blade_id)
{
    saed_phials.over=over;
    if (!observes_phial_shells() || count > 10 || (count > 6 && !expansion_enabled(actor))) {
        spawn_area_phial(actor, count > 6 ? 6 : count);
        return;
    }
    uint16_t direction = FIELD(uint16_t, actor, HEADING);
    Word equip = FIELD(Word, actor, EQUIP_RECORD);
    saed_phials.owner = actor;
    saed_phials.blade_id = blade_id;
    saed_phials.area = FIELD(uint8_t, actor, ROLL_AREA);
    /* The native discharge also uses equipment attribute 27 for phial type. */
    bool element = FIELD(int16_t, equip, 0x356) != 0;
    saed_phials.full = path == SAED_FULL;
    saed_phials.ground = path == SAED_GROUND;
    saed_phials.path = path == SAED_AIR ? (element ? air_element_phials : air_impact_phials) :
        (element ? element_phials : impact_phials);
    if (saed_phials.full) {
        saed_phials.path = full_release_layout(count);
    } else if (count > 5 && expansion_enabled(actor)) {
        expand_phial_layout(saed_phials.path, element, count);
        saed_phials.path = saed_phials.layout;
    }
    if (path == SAED_COUNTER)
        saed_phials.profile = element ? PHIAL_SAED_COUNTER_ELEMENT : PHIAL_SAED_COUNTER_IMPACT;
    else
        saed_phials.profile = element ? PHIAL_SAED_ELEMENT : PHIAL_SAED_IMPACT;
    saed_phials.origin[0] = FIELD(float, actor, 0x40);
    saed_phials.origin[1] = FIELD(float, actor, FLOOR_Y);
    saed_phials.origin[2] = FIELD(float, actor, 0x48);
    saed_phials.sine = hopper_sine(direction);
    saed_phials.cosine = hopper_sine(direction + 16384u);
    saed_phials.elapsed = 0.f;
    saed_phials.next = 0;
    saed_phials.count = count;
    if (count) {
        float distance = saed_phials.full ? 300.f : 250.f;
        float slam[] = {
            saed_phials.origin[0] + distance * saed_phials.sine,
            saed_phials.origin[1],
            saed_phials.origin[2] + distance * saed_phials.cosine,
        };
        if (saed_phials.full) full_release_ground(actor, slam);
        spawn_phial_at(actor, slam, path == SAED_COUNTER ? PHIAL_SAED_COUNTER_SLAM : PHIAL_SAED_SLAM);
    }
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] SAED commit %u slot %u F%.2f",count,current_blade_slot(actor),
        (double)FIELD(float,actor,MAIN_FRAME));
#endif
}

static void release_phials(Word actor, bool super)
{
    unsigned phials = expansion_count(actor);
    if (!phials) return;
    unsigned over=change_phials(actor, super ? -(int)phials : -1);
    if (super) start_saed_phials(actor, phials, release_counter_morph ? SAED_COUNTER : SAED_GROUND, over,
                                  release_hits_started == 2 && release_hit_live ? release_hit_id : 0x10000u);
    else { release_over=over!=0; release_phial_pending=true; }
}

static void update_release_hits(Word actor, bool super, float frame)
{
    static const struct WeaponHit aed_hit = {58, CB_AED_HIT_END, 90, 21};
    static const struct WeaponHit saed_hits[] = {{40, 47, 15, 23}, {108, CB_SAED_HIT_END, 90, 24}};
    const struct WeaponHit *hits = super ? saed_hits : &aed_hit;
    if (!release_rumbled && release_hit_live && (!super || release_hits_started == 2) &&
            FIELD(uint16_t, actor, HIT_ID) == release_hit_id && FIELD(Word, actor, WEAPON_HIT_TARGET)) {
        release_rumbled = true;
        play_blade_rumble(actor, rumble_discharge);
    }
    if (release_phial_pending && FIELD(uint16_t, actor, HIT_ID) == release_hit_id &&
        FIELD(uint8_t, actor, HIT_ENABLE) && paid_attached(actor,release_over,true,release_counter_morph))
        release_phial_pending = false;
    if (!super && release_hit_live && saw_buff_active(actor) && expansion_enabled(actor))
        update_saw_hit(actor,release_hit_id,true,12,BUTTON_X,false);
    if (release_hit_live && frame >= hits[release_hits_started - 1].end) {
        close_release_hit(actor);
    }
    if (release_hits_started >= (super ? 2u : 1u)) return;
    const struct WeaponHit *hit = &hits[release_hits_started];
    if (frame < hit->start) return;
    ++release_hits_started;
    bool second_saed_hit = super && release_hits_started == 2;
    if (frame < hit->end) {
        release_hit_id = start_weapon_hit(actor, hit, 6, frame);
        /* RCOL 28 doubles element only on the loaded, standard second strike. */
        if (second_saed_hit && !release_counter_morph && FIELD(uint8_t, actor, LOADED_PHIALS))
            scale_weapon_hit_element(actor, 2, 1);
        release_hit_live = true;
    }
    if (!super) release_phials(actor, false);
}

static void update_release_recovery(Word actor, bool super, float frame)
{
    if (expansion_release_input(actor, super, frame)) return;
    unsigned node = super ? 4275 : 4267;
    const struct CbFsmEdge *evade = cb_command(node,24);
    if (cb_open(cb_command(node,196),frame)) buffer_hunter_art(actor, &release_art);
    if (!weapon_commands_suppressed(actor) && cb_open(evade,frame)) {
        if (cb_ground_press(actor) & BUTTON_B) {
            release_evade = true;
            release_evade_heading = action_input_heading(actor);
        }
        if (sheathe_requested(actor)) cb_release_stow = true;
    }
    if (cb_due(evade,frame)) {
        if (release_evade && FIELD(float, actor, ROLL_STAMINA) >= 150.f) {
            release_actor = 0;
            cb_evade(actor,evade,release_evade_heading);
            return;
        }
        struct HunterArtAction art = {.node=node};
        if (prepare_hunter_art(actor, &release_art, &art)) {
            release_actor = 0;
            perform_hunter_art(actor, &art);
            return;
        }
    }
    if (cb_release_stow && cb_due(evade,frame)) {
        finish_release(actor,1,blade_sheathe_action(actor));
        return;
    }
    if (blade_exit_due(actor,frame,release_motions[release_stage].length)) {
        const struct CbFsmEdge *end = cb_end(node);
        close_release_hit(actor);
        release_actor = 0;
        if (release_follow || !cb_finish_ready(actor,end)) request_action(actor,1,0);
    }
}

static void end_saed_reload_rate(Word actor)
{
    float rate=saed_reload.rate;
    if (rate>0.f && rate!=1.f && release_actor==actor) {
        if (FIELD(float,actor,MAIN_MOTION_RATE)==rate) FIELD(float,actor,MAIN_MOTION_RATE)=1.f;
        if (FIELD(float,actor,PLAYER_MOTION_RATE)==rate) FIELD(float,actor,PLAYER_MOTION_RATE)=1.f;
    }
    saed_reload.rate=0.f;
}

static bool saed_reload_cue(Word actor,float frame)
{
    return release_stage==RELEASE_SAED && saed_reload.added &&
        frame>=64.f && frame<76.f && release_active(actor);
}

/* Keep the original sweep and both hit windows. Only adjust the gap
   after the first hit. Recheck energy at the single load event. */
static void update_saed_reload(Word actor,float frame)
{
    if (frame<48.f || !expansion_enabled(actor)) return;
    bool reload=saed_load_hold>=DISCHARGE_HOLD_STEPS || !expansion_count(actor);
    if (!saed_reload.checked && !saed_reload.rate && frame<64.f &&
        reload && can_fill_phials(actor)) {
        unsigned load=sword_load_action(actor);
        if (load==3 || load==35) {
            saed_reload.rate=quick_reload_rate(actor)*(boost_routes_active(actor) ? 1.2f : 1.f);
            if (saed_reload.rate!=1.f) set_main_motion_rate(actor,saed_reload.rate);
        }
    }
    if (!saed_reload.checked && frame>=64.f) {
        saed_reload.checked=true;
        saed_reload.added=reload && full_release_load(actor)!=0;
        release_loaded=expansion_count(actor)>0;
        if (saed_reload.added) play_blade_rumble(actor,rumble_windup);
    }
    if (frame>=84.f && saed_reload.rate) end_saed_reload_rate(actor);
}

static bool update_ground_release(Word actor)
{
    if (!release_active(actor)) {
        if (!is_action(actor, 16, GROUND_RELEASE_ACTION) ||
            FIELD(uint8_t, actor, PHYSICS_MODE) != 0 || !(FIELD(uint8_t, actor, DRAWN) & 1)) return false;
        return start_ground_release(actor, FIELD(Word, actor, CB_FORM) ? RELEASE_SWORD_CUE : RELEASE_AXE_CUE);
    }
    float frame = FIELD(float, actor, MAIN_FRAME);
    unsigned length = release_motions[release_stage].length;
    if (release_stage<=RELEASE_WINDUP || release_stage==RELEASE_SAED ||
        release_stage==RELEASE_SCROLL_BRIDGE || release_stage==RELEASE_SCROLL_WINDUP)
        sample_saed_hold(actor,false);
    if (release_stage <= RELEASE_ED2_CUE || release_stage == RELEASE_SCROLL_BRIDGE) {
        unsigned source = release_stage == RELEASE_ED2_CUE ? 4244 : release_stage == RELEASE_SCROLL_BRIDGE ? 4262 :
            release_stage == RELEASE_SWORD_CUE ? 4161 : 4021;
        const struct CbFsmEdge *end = cb_end(source);
        if (end && end->cut) length = end->cut;
        if (frame >= length - 20) {
            sample_release_aim(actor);
            release_cancel |= read_release_cancel(actor);
        }
        if (end && blade_exit_due(actor, frame, length) &&
            stage_release(actor,end->to == 4263 ? RELEASE_SCROLL_WINDUP : RELEASE_WINDUP))
            set_blade_form(actor,0);
    } else if (release_stage == RELEASE_WINDUP || release_stage == RELEASE_SCROLL_WINDUP) {
        sample_release_aim(actor);
        if (release_advance_locked) face_heading(actor, release_facing);
        if (!release_rumbled && frame >= 6.f) {
            release_rumbled = true;
            play_blade_rumble(actor, rumble_windup);
        }
        release_cancel |= read_release_cancel(actor);
        if (blade_exit_due(actor, frame, length)) {
            bool red = FIELD(Word,actor,SHIELD_CHARGE) == RED_SHIELD;
            stage_release(actor,cb_windup_choice(cb_windup_node,red,release_cancel));
        }
    } else if (release_stage == RELEASE_AED || release_stage == RELEASE_SAED) {
        bool super = release_stage == RELEASE_SAED;
        /* Keep the whole authored F28 open on Recomp's fractional motion clock. */
        unsigned node = cb_release_main(super,release_loaded,release_counter_morph);
        float tick = frame > 0.f ? (float)(unsigned)frame : 0.f;
        const struct CbFsmEdge *shield = cb_command_at(node,8,tick);
        bool shield_window = shield && frame < CB_RELEASE_COMMIT;
        const struct CbFsmEdge *turn = super ? cb_route(node,CB_FSM_CMD,8,4283) : 0;
        bool saed_turn = turn && frame >= turn->begin;
        unsigned cancel = read_release_cancel(actor);
#ifdef RISE_CB_TRACE_FEEDBACK
        if (super && (cancel & RELEASE_CANCEL_SHIELD) && frame < 32.f)
            forge_log(1, "[rise-cb] SAED shield input at %.3f, accepted %u", (double)frame, shield_window);
#endif
        if (shield_window && (cancel & RELEASE_CANCEL_SHIELD)) {
            sample_release_aim(actor);
            /* SAED's F11–28 FSM node only sets the turn before the shield cue. */
            stage_release(actor, RELEASE_SHIELD_CUE);
        } else if (super && cb_command_at(node,62,tick) && (cancel & RELEASE_CANCEL_TO_AED)) {
            stage_release(actor, RELEASE_AED);
        } else {
            if (saed_turn) {
                if (shield_window) sample_release_aim(actor);
                step_saed_aim(actor);
            } else if (!super) {
                step_blade_entry_turn(actor, &release_entry_turn, frame);
            } else if (release_advance_locked) {
                face_heading(actor, release_facing);
            }
            if (super) update_saed_reload(actor,frame);
            update_release_hits(actor, super, frame);
            if (!super && expansion_aed_input(actor, frame)) return true;
            if (blade_exit_due(actor, frame, length) && stage_release(actor, super ? RELEASE_SAED_END : RELEASE_AED_END))
                set_blade_form(actor, 1);
        }
    } else if (release_stage == RELEASE_AED_END || release_stage == RELEASE_SAED_END) {
        update_release_recovery(actor, release_stage == RELEASE_SAED_END, frame);
    } else {
        if (release_stage == RELEASE_SHIELD_CUE) step_blade_entry_turn(actor, &release_entry_turn, frame);
        if (blade_exit_due(actor, frame, length)) charge_ground_shield(actor);
    }
    return true;
}
