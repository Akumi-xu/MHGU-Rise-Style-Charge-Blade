/* Bank 100 additions in the PC action expansion. The GU carrier is
 * 16:8, with the full slot resolved through the existing alias table. */
enum { EX_GP = 665, EX_FULL_MOVE = 666, EXP_CARRIER = 8, EXP_XA = BUTTON_X | BUTTON_A };
struct ExpansionState {
    Word actor;
    unsigned mot, slot, end, hit_index, art, keys, direction;
    unsigned spent, over, checkpoint, sounded, used;
    float loop_time;
    bool contacted;
    uint16_t hit, heading, entry_yaw;
    int16_t finish_turn;
    unsigned refilled;
    float charged, last_frame, jet_left, voice_delay, follow_frame;
    float impact[3];
    bool ring, step_extended;
    bool live, loaded, pending, fired, early, delay_armed, charged_once;
    bool guard_counter, release_queued, delay_step, fast_prep;
    bool boosted_full, travel_checked, boost_gp, boost_wait;
    struct CommandChord chord;
};
static struct ExpansionState ex;
static struct { Word actor; unsigned slot; float frame; } clash;
static struct { Word actor; float left; bool cue, placed; float point[3]; } clash_flash;
static unsigned ex_slot(unsigned mot) { return mot == 409 ? 462 : mot - 198; }

static unsigned axe_gp_motion(Word actor)
{
#ifdef CB_BOOST_GP
    const unsigned slot = CB_BOOST_GP;
    if (contains_motion_set(actor,&slot,1)) return EX_GP;
#else
    (void)actor;
#endif
    return 409; // Legacy player ARC: never drive the short clip on the EX41 clock.
}

static bool expansion_enabled(Word actor)
{
#ifdef CB_EXPANSION_MOUNTS
    static const unsigned slots[] = {432, 433, 443, 459, 462};
    return actor && contains_motion_set(actor, slots, sizeof(slots)/sizeof(*slots));
#else
    (void)actor;
    return false;
#endif
}

static bool expansion_bound(Word actor)
{
    return actor && actor == ex.actor && is_action(actor, 16, EXP_CARRIER) &&
        current_blade_slot(actor) == ex.slot;
}

static bool full_motion(unsigned mot)
{
    return mot==657 || mot==658 || mot==EX_FULL_MOVE;
}

/* EX51 has its own attack clock. Only equipment and effects sample
   the old Full Release track, aligned at the handoff and impact. */
static float full_visual_frame(float frame)
{
    if (ex.mot!=EX_FULL_MOVE) return frame;
    if (frame<27.f) return 86.f+frame*(8.f/27.f);
    if (frame<33.f) return 94.f+(frame-27.f)*(10.f/6.f);
    return frame+71.f;
}

static bool full_separation_active(Word actor)
{
    if (release_from_full && release_stage==RELEASE_SAED_END && release_active(actor))
        return FIELD(float,actor,MAIN_FRAME)<76.f; /* shared recovery starts at F34 */
    if (axe_full_exit>0.f && !axe_transition && axe_active(actor))
        return FIELD(float,actor,MAIN_FRAME)<42.f;
    return expansion_bound(actor) && full_motion(ex.mot);
}

static float full_push_weight(Word actor)
{
    if (!actor) return 1.f;
    float f = FIELD(float,actor,MAIN_FRAME);
    /* The buffered X branch can leave Full before separation is restored.
       Carry only the remaining fade into that one axe action. */
    if (axe_full_exit>0.f && !axe_transition && axe_active(actor)) f+=axe_full_exit;
    else if (!expansion_bound(actor) || !full_motion(ex.mot)) return 1.f;
    else f=full_visual_frame(f);
    if (f <= 108.f) return 0.f;
    if (f >= 138.f) return 1.f;
    float u=(f-108.f)/30.f;
    return u*u*(3.f-2.f*u);
}

static void ex_close_hit(Word actor)
{
    if (ex.live && FIELD(uint16_t, actor, HIT_ID) == ex.hit)
        FIELD(uint8_t, actor, HIT_ENABLE) = 0;
    close_saw_attack(actor);
    ex.live = ex.pending = false;
}

/* Restore only the rate that this setup owns. A native hitstop or
   subsequent action may already own either clock. */
static const float full_prep_rate=1.2f;
static void end_full_rate(Word actor)
{
    if (ex.actor!=actor || !actor) return;
    float rate = ex.fast_prep ? full_prep_rate : 0.f;
    if (rate>0.f && rate!=1.f) {
        if (FIELD(float,actor,MAIN_MOTION_RATE)==rate)
            FIELD(float,actor,MAIN_MOTION_RATE)=1.f;
        if (FIELD(float,actor,PLAYER_MOTION_RATE)==rate)
            FIELD(float,actor,PLAYER_MOTION_RATE)=1.f;
    }
    ex.fast_prep=false;
}

static void ex_leave(Word actor)
{
    end_full_rate(actor);
    if (ex.actor == actor) ex_close_hit(actor);
    ex.actor = 0;
}

static bool ex_play(Word actor, unsigned mot, float start, unsigned blend)
{
    unsigned slot = ex_slot(mot);
    if (!contains_motion_set(actor, &slot, 1)) return false;
    ex_close_hit(actor);
    if (!play_blade_motion_blended(actor, private_motion_slot(actor, slot), start, 1.f, blend)) {
        ex.actor = 0;
        request_action(actor, 1, 0);
        return false;
    }
    ex.actor = actor;
    ex.mot = mot;
    ex.slot = slot;
    ex.end = slot < sizeof(mount_clips)/sizeof(*mount_clips) ? mount_clips[slot].end : 0;
    ex.art = NO_ART_SLOT;
    ex.hit_index = ex.keys = ex.direction = 0;
    ex.chord = (struct CommandChord){0};
    ex.fired = false;
    ex.last_frame = start;
    bool sword = mot == 630 || (mot >= 641 && mot <= 645);
    if (!!FIELD(Word, actor, CB_FORM) != sword) set_blade_form(actor, sword);
    if (mot == 643 || mot == 644) {
        static const unsigned seconds[] = {0,0,10,20,40,60};
        /* Charge cues reserve whole phials. Commit only after a successful
           transition, never on cancellation or loss of the red shield. */
        unsigned available = expansion_count(actor);
        if (mot != 643 || !expansion_red(actor)) ex.spent = 0;
        if (ex.spent > available) ex.spent = available;
        if (ex.spent) {
            ex.over=change_phials(actor,-(int)ex.spent);
            unsigned left = expansion_count(actor);
            ex.spent = left < available && available-left <= ex.spent ? available-left : 0;
            if (ex.spent) recovery.enhanced = true;
        }
        if (expansion_red(actor)) {
            sword_buff_actor = actor;
            sword_buff_left = cb_power_time(SWORD_BUFF_LENGTH);
        }
        recovery.time += cb_power_time(60 * seconds[ex.spent]);
        float limit = cb_power_time(3600);
        if (recovery.time > limit) recovery.time = limit;
        if (ex.spent == 5) {
            grant_boost_energy(actor);
            recovery.boost_left = 3600.f;
            recovery.chain_rank=0;
            recovery.flash=15.f;
            recovery.boosted = true;
            expansion_set_capacity(actor,true);
        }
    }
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] Expansion MOT%u F%.1f bottles %u/%u spent %u timer %.1f",
        mot,(double)start,expansion_count(actor),expansion_capacity(actor),ex.spent,(double)recovery.time);
#endif
    return true;
}

static bool expansion_start(Word actor, unsigned mot)
{
    if (!expansion_enabled(actor) || FIELD(uint8_t, actor, PHYSICS_MODE) ||
        !(FIELD(uint8_t, actor, DRAWN) & 1)) return false;
    if (axe_actor == actor) { close_axe_hit(actor); axe_actor = 0; }
    if (release_actor == actor) { close_release_hit(actor); release_actor = 0; }
    if (air_actor == actor) finish_air(actor);
    if (morph_actor == actor) { close_morph_hit(actor); morph_actor = 0; }
    if (actor == load_actor) load_actor = 0;
    if (actor == ready_actor) ready_actor = 0;
    if (actor == morph_recoil.actor) morph_recoil.actor = 0;
    ex_leave(actor);
    ex = (struct ExpansionState){0};
    if (!is_action(actor,16,EXP_CARRIER)) request_action(actor,16,EXP_CARRIER);
    if (!is_action(actor,16,EXP_CARRIER)) return false;
    if (!ex_play(actor, mot, 0.f, mot == 630 ? 4 : 8)) return false;
    ex.entry_yaw = FIELD(uint16_t,actor,HEADING);
    if ((mot==657 || mot==658) && boost_routes_active(actor)) {
        ex.boosted_full=true;
        ex.fast_prep=true;
        set_main_motion_rate(actor,full_prep_rate);
    }
    if (mot == 631 || (mot >= 632 && mot <= 635) || (mot >= 649 && mot <= 656) || mot == 646) {
        ex.loaded = expansion_count(actor) != 0;
        ex.over=ex.loaded ? change_phials(actor,-1) : 0;
    }
    return true;
}

/* For AED and ordinary guard-load only A can delay. The Boost GP uses
 * its own EX44 preparation before this slash, including uncharged X+A. */
static bool start_a_followup(Word actor)
{
    bool held = (FIELD(uint16_t,actor,HUNTER_HELD) & EXP_XA) == BUTTON_A;
    if (!expansion_start(actor,631)) return false;
    ex.delay_armed = held;
    return true;
}

static void ex_gauge(Word actor, float value)
{
    unsigned current = FIELD(Word, actor, SWORD_GAUGE);
    if (current >= 100) return;
    recovery.gauge_fraction += value;
    unsigned amount = (unsigned)(recovery.gauge_fraction+.0001f);
    if (!amount) return;
    recovery.gauge_fraction -= amount;
    if (recovery.gauge_fraction < 0.f) recovery.gauge_fraction = 0.f;
    FIELD(Word, actor, SWORD_GAUGE) = current+amount > 100 ? 100 : current+amount;
}

#include "pressure_gain.inc"

/* Snapshot each actual blade contact before the normal sword shell or
   Firing Pin consumes it. Never retain or dereference a monster pointer. */
struct PressureVolley { unsigned area, left, over; float point[3], delay; };
static struct PressureVolley volleys[2];

static void pressure_contact(Word actor)
{
    if (ex.mot != 643 || !ex.spent || ex.contacted || !FIELD(Word,actor,WEAPON_HIT_TARGET)) return;
    unsigned n = ex.spent-ex.used, limit = ex.hit_index == 1 ? 2 : 3;
    if (!n) return;
    if (n > limit) n = limit;
    struct PressureVolley v = {.area=FIELD(uint8_t,actor,ROLL_AREA),.left=n,.delay=18.f};
    float d2 = 0.f;
    for (unsigned i=0; i<3; ++i) {
        v.point[i] = FIELD(float,actor,PIN_CONTACT_POINT+4*i);
        float d = v.point[i]-FIELD(float,actor,0x40+4*i);
        d2 += d*d;
    }
    if (!(d2 < 550.f*550.f)) return;
    v.over=ex.over>ex.used ? ex.over-ex.used : 0;
    volleys[ex.hit_index-1] = v;
    ex.used += n;
    ex.contacted = true;
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] Pressure contact %u extra %u",ex.hit_index,n);
#endif
    play_blade_rumble(actor,rumble_condensed);
}

#include "clash_rate.inc"

/* Keep only the current chain on timeout, never capacity or recovery. */
static unsigned boost_rank(Word actor)
{
    if (expansion_bound(actor)) {
        unsigned m=ex.mot;
        if (full_motion(m) || m==640 || m==631 || m==659) return 4;
        if (m==646) return 2;
        if ((m>=632 && m<=635) || (m>=649 && m<=656)) return 1;
        if (m==EX_GP || (m==409 && ex.guard_counter)) return 3;
        if (m>=641 && m<=645) return 5;
    }
    if (release_active(actor)) {
        if (release_stage<=RELEASE_WINDUP || release_stage==RELEASE_AED ||
            (release_stage==RELEASE_AED_END && FIELD(float,actor,MAIN_FRAME)<=20.f)) return 3;
        if (release_stage==RELEASE_SAED || (release_stage==RELEASE_SAED_END && !release_from_full)) return 4;
    }
    if (axe_active(actor)) {
        if (axe_move==AXE_ELEMENT_ONE) return 1;
        if (axe_move==AXE_ELEMENT_TWO) return 2;
    }
    /* Native reload and failed reload can still enter sword charge.
       Exclude the saw, shield thrust, roll and other unrelated exits. */
    if (load_bound(actor) && (load_phase==LOAD_NORMAL || load_phase==LOAD_DRY_START ||
        load_phase==LOAD_DRY || load_phase==LOAD_DRY_END ||
        load_phase==PRESSURE_START || load_phase==PRESSURE_LOOP)) return 5;
    return 0;
}

static void expansion_tick(Word actor)
{
    tick_clash_rate(actor);
    if (ex.actor && !expansion_bound(actor)) {
        end_full_rate(actor);
        if (ex.actor == actor) ex_close_hit(actor);
        ex.actor = 0;
    }
    if (!actor || actor != recovery.actor) volleys[0].left = volleys[1].left = 0;
    if (actor != recovery.actor) {
        if (recovery.extended) {
            Word manager = FIELD(Word,base,PLAYER_MANAGER);
            Word local = manager ? call(LOCAL_ACTOR,manager,0,0,0) : 0;
            if (local && local == recovery.actor && FIELD(Word,local,0) == base+CHARGE_BLADE_VTABLE)
                expansion_set_capacity(local,false);
        }
        recovery = (__typeof__(recovery)){.actor=actor};
        clash_flash = (__typeof__(clash_flash)){0};
        clash.actor = ex_bonus.actor = 0;
        __atomic_store_n(&boost_icon,0,__ATOMIC_RELEASE);
        __atomic_store_n(&expansion_meter, 0, __ATOMIC_RELEASE);
    }
    if (!actor) return;
    float step = cb_passive_step(actor);
    recovery.over=over_count(actor);
    if (recovery.over_flash>0.f) recovery.over_flash-=step;
    if (ex.actor == actor && ex.jet_left > 0.f) ex.jet_left -= step;
    if (clash_flash.actor == actor && (clash_flash.left -= step) <= 0.f)
        clash_flash = (__typeof__(clash_flash)){0};
    if (recovery.extended && recovery.original_time > 0.f)
        recovery.original_time -= cb_passive_step(actor);
    if (clash.actor && (current_blade_slot(actor) != clash.slot || FIELD(float,actor,MAIN_FRAME) < clash.frame))
        clash.actor = 0;
    if (ex_bonus.actor && current_blade_slot(actor) != ex_bonus.slot) ex_bonus.actor = 0;
    for (unsigned i=0;i<2;++i) {
        struct PressureVolley *v = volleys+i;
        if (!v->left) continue;
        if (v->area != FIELD(uint8_t,actor,ROLL_AREA)) { v->left=0; continue; }
        if ((v->delay -= step) > 0.f) continue;
        bool ok = paid_area(actor,v->point,PHIAL_HIGH_PRESSURE,v->over!=0);
        if (v->over) --v->over;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] Pressure extra %u left %u spawned %u",i+1,v->left,ok);
#else
        (void)ok;
#endif
        --v->left;
        v->delay += 18.f;
    }
    if (!sword_buff_active(actor)) {
        recovery.enhanced = false;
        recovery.gauge_fraction = 0.f;
    }
    bool had_boost=boost_routes_active(actor);
    if (recovery.boosted) {
        cb_recovery_tick(actor,&recovery.boost_left,step);
        if (recovery.boost_left<=0.f) recovery.boosted=false;
    }
    if (recovery.entry_left>0.f) cb_recovery_tick(actor,&recovery.entry_left,step);
    if (had_boost && !recovery.boosted && recovery.entry_left<=0.f) {
        unsigned rank=boost_rank(actor);
        recovery.chain_rank=rank>=recovery.chain_rank ? rank : 0;
    }
    if (recovery.flash>0.f) recovery.flash-=step;
    float left=recovery.boosted && recovery.boost_left>recovery.entry_left ?
        recovery.boost_left : recovery.entry_left;
    Word icon=boost_routes_active(actor) ? (left>0.f ? (Word)left+1 : 1) : 0;
    __atomic_store_n(&boost_icon,icon,__ATOMIC_RELEASE);
    if (recovery.time > 0.f) {
        if (step > recovery.time) step = recovery.time;
#ifdef CB_RELINK_PILOT
        if (!cb_float_update(CB_AUTO,actor,&recovery.auto_fraction,step))
#endif
        {
            unsigned energy = FIELD(Word,actor,SWORD_GAUGE);
            if (energy < 46) {
                recovery.auto_fraction += step*.05f;
                unsigned amount = (unsigned)(recovery.auto_fraction+.0001f);
                if (amount) {
                    recovery.auto_fraction -= amount;
                    if (recovery.auto_fraction < 0.f) recovery.auto_fraction = 0.f;
                    FIELD(Word,actor,SWORD_GAUGE) = energy+amount > 46 ? 46 : energy+amount;
                }
            }
        }
        recovery.time -= step;
        if (recovery.time <= 0.f) recovery.auto_fraction = 0.f;
    }
    if (recovery.extended || recovery.boosted) expansion_set_capacity(actor, recovery.boosted);
    /* Index zero hides the panel. Energy zero still shows the empty gauge. */
    unsigned meter = 0;
    if (recovery.time > 0.f) {
        unsigned gauge = FIELD(Word,actor,SWORD_GAUGE);
        unsigned level = gauge < 30 ? 1 : gauge < 46 ? 2 : 3;
        if (level != recovery.ring_level) recovery.ring_age = 0.f;
        recovery.ring_level = level;
        if (recovery.ring_age < 8.f) recovery.ring_age += step;
        unsigned alpha = recovery.ring_age >= 8.f ? 255 : (unsigned)(96.f + 19.f*recovery.ring_age);
        unsigned cap = expansion_capacity(actor);
        if (cap < 5 || cap > 10) cap = 5;
        /* Publish a single snapshot for the render thread. */
        meter = (1 + (gauge < 46 ? gauge : 46)) | (cap << 8) | (alpha << 24);
    } else recovery.ring_level = 0;
    __atomic_store_n(&expansion_meter, meter, __ATOMIC_RELEASE);
}

/* Stock Energy Blade HTS groups 6/7/8, corresponding to PEL 1020/21/22.
 * Only a committed debit can change the reach of the two sword contacts. */
static unsigned pressure_blade_tier(void)
{
    return ex.mot==643 && ex.spent && ex.spent<=5 ? (ex.spent+1)/2 : 0;
}

/* Full release auto-loads at F67 before the sweep. Re-read the available stock
   on each contact, including a capacity expiry between the two hits. */
static unsigned full_axe_tier(Word actor)
{
    if (!full_motion(ex.mot) || ex.fired) return 0;
    unsigned n=expansion_count(actor);
    if (!n || n>10) return 0;
    return n==10 ? 4 : n>=6 ? 3 : n>=4 ? 2 : 1;
}

/* Scale only the three release rows. Spare energy and phial hit data
 * are independent of the contact power of the blade. */
static void ex_hits(Word actor, float frame, const struct WeaponHit *hits, unsigned count, unsigned mode)
{
    if (ex.live && FIELD(uint16_t, actor, HIT_ID) == ex.hit) {
        pressure_contact(actor);
        if (ex.pending && FIELD(uint8_t, actor, HIT_ENABLE)) {
            bool done=mode==0 && ex.mot!=631 ? resolve_sword_phial(actor) :
                paid_attached(actor,ex.over!=0,ex.mot==631,false);
            if (done) ex.pending = false;
        }
        const struct WeaponHit *prior = &hits[ex.hit_index-1];
        if ((mode == 3 || ex.mot == 631) && (ex.mot!=EX_GP || frame>=92.f)) update_saw_hit(actor,ex.hit,true,prior->row,BUTTON_A,false);
        if (frame >= prior->end) ex_close_hit(actor);
    }
    if (ex.hit_index >= count) return;
    const struct WeaponHit *hit = &hits[ex.hit_index];
    if (frame < hit->start) return;
    ++ex.hit_index;
    if (frame >= hit->end) return;
    if (ex.live) ex_close_hit(actor);
    ex.hit = start_weapon_hit(actor,hit,mode,frame);
    unsigned tier=pressure_blade_tier();
    if (tier && mode==0 && (hit->row==6 || hit->row==7) &&
        FIELD(Word,actor,0x30a8)==0) {
        /* Read_HDPfile stores the per-contact shape group at +0x88.
           Both source rows use group 0. Never edit the shared HTS. */
        FIELD(Word,actor,0x30a8)=5+tier;
    }
    if (mode==6 && full_motion(ex.mot)) {
        /* EX50 set 910 uses two shapes under one ID. Both 908 and 909
           use group 0 regardless of the phial-driven visual length. */
        Word sizes=FIELD(Word,actor,0x30a4);
        if (sizes && (FIELD(Word,sizes,0x54)==0x648 || FIELD(Word,sizes,0x54)==CB_AXE_BOOST_HTS_SIZE))
            FIELD(Word,actor,0x30a8)=hit->row==23 ? 17 : 18;
        FIELD(float,actor,WEAPON_HIT_DELAY)=0.f;
        FIELD(uint8_t,actor,HIT_ENABLE)=1;
    }
    /* Advancing ED1 and EX41 use row 18 on a different GU carrier.
       Its window belongs to this clip. Keep the original hit ID and let
       ex_close_hit close it on exit, interruption or the authored end. */
    if (ex.mot == 632 || ex.mot == 649 || (ex.mot==EX_GP && hit->row==18)) {
        FIELD(Word,actor,AIR_HIT_FLAGS) &= ~HIT_CANCEL_ON_MOTION_CHANGE;
        FIELD(float,actor,WEAPON_HIT_DELAY) = 0.f;
        FIELD(uint8_t,actor,HIT_ENABLE) = 1;
    }
    ex.live = true;
    ex.contacted = false;
    ex.pending = mode == 0 ? sword_buff_active(actor) && ex.mot != 641 : ex.loaded;
    if (ex.mot == 643 || ex.mot == 644)
        FIELD(uint16_t,actor,HIT_MOTION_VALUE) = (hit->power*(100+5*ex.spent)+50)/100;
    if ((ex.mot == 657 || ex.mot == 658) && ex.hit_index == 1) {
        /* Request 910 scales element and abnormal buildup separately.
           GU stores either amount in the current contact. */
        Word equip=FIELD(Word,actor,EQUIP_RECORD);
        unsigned type=equip ? FIELD(uint16_t,equip,0x342) : 0;
        scale_weapon_hit_element(actor,type>=6 && type<=9 ? 3 : 2,10);
    }
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] Expansion hit MOT%u F%.2f power %u bottles %u",ex.mot,(double)frame,
        FIELD(uint16_t,actor,HIT_MOTION_VALUE),expansion_count(actor));
#endif
}

static void ex_charge(Word actor, float frame)
{
    static const unsigned at[] = {49,69,89,109,129};
    float previous = ex.charged;
    if (ex.mot == 641) ex.charged = frame < 109.f ? frame : 109.f;
    else {
        ex.loop_time += cb_passive_step(actor);
        float delta = frame-ex.last_frame;
        ex.charged += delta < 0.f ? delta+10.f : delta;
    }
    ex.last_frame = frame;
    while (ex.checkpoint < 5 && ex.charged >= at[ex.checkpoint]) {
        unsigned threshold = at[ex.checkpoint++];
        if (previous >= threshold || !expansion_red(actor) || !expansion_count(actor)) continue;
        if (expansion_count(actor) <= ex.spent) continue;
        ++ex.spent;
        ex.jet_left = 12.f;
        play_blade_rumble(actor, rumble_windup);
    }
    if (ex.loop_time >= 120.f || !(FIELD(uint16_t,actor,HUNTER_HELD) & BUTTON_X)) {
        ex.early = ex.charged < 26.f;
        ex_play(actor,ex.charged < 33.f ? 645 : 643,0.f,4);
    } else if (ex.mot == 641 && blade_exit_due(actor,frame,109)) {
        /* The exit test predicts the next frame. Reserve only once 642 is
           actually sampled, including any unsampled tail of 641. */
        if (ex_play(actor,642,0.f,0)) ex.last_frame=ex.charged-109.f;
    }
}

static bool expansion_light_armor(Word actor, float frame)
{
    if (morph_slot==MORPH_BOOST_AXE && frame>=0.f && frame<142.f && morph_active(actor)) return true;
    if (ex.mot==659 && ex.boost_wait) return frame>=1.f && frame<130.f && expansion_bound(actor);
    if (ex.mot==EX_FULL_MOVE) return frame>=30.f && frame<80.f && expansion_bound(actor);
    if (ex.mot==EX_GP) return frame>=100.f && frame<168.f && expansion_bound(actor);
    return ex.boosted_full && full_motion(ex.mot) && frame>=0.f && frame<65.f && expansion_bound(actor);
}

static bool expansion_armor(Word actor, float frame)
{
    return expansion_bound(actor) && ((ex.mot==EX_FULL_MOVE && frame<33.f) || (ex.mot==EX_GP && frame<101.f) || (ex.mot == 643 && frame < 41.f) || (ex.mot == 644 && frame < 27.f) ||
        ((ex.mot == 657 || ex.mot == 658) && cb_slam_armor(frame, true)));
}

static bool expansion_counter(Word actor, float frame)
{
    if (actor == clash.actor || !(frame >= 0.f && frame <= 80.f)) return false;
    bool possible = (actor == axe_actor && axe_move == AXE_UP && !axe_transition && frame >= 30.f && axe_active(actor)) ||
        (actor == release_actor && release_stage == RELEASE_AED && frame >= 40.f && release_active(actor)) ||
        (actor == ex.actor && ((ex.mot == 631 && frame >= 43.f && frame <= 78.f) ||
            (ex.mot == 643 && frame <= 36.f)) && expansion_bound(actor));
    return possible && combat_active(actor) && expansion_enabled(actor);
}

/* Only match the actual collision owner against the current area list.
   Never substitute a nearby enemy for a projectile, roar or stale owner. */
static Word ex_body_owner(Word actor, Word source)
{
    Word enemies = FIELD(Word,base,PIN_ENEMIES);
    if (!enemies || !source) return 0;
    for (unsigned i=0;i<10;i++) {
        if (FIELD(Word,enemies,0x1c+4*i) != source) continue;
        if (FIELD(uint8_t,source,ROLL_AREA) != FIELD(uint8_t,actor,ROLL_AREA) ||
            FIELD(int32_t,source,0x17b0)<=0) return 0;
        return source;
    }
    return 0;
}

static bool ex_clash_reaction(Word actor, Word enemy, bool up)
{
    Word info=FIELD(Word,enemy,0x1428);
    Word players=FIELD(Word,base,PLAYER_MANAGER), quest=FIELD(Word,base,0x188ae38);
    if (!info || !players || (quest && FIELD(Word,quest,0xd750)>1)) return false;
    for (unsigned i=0;i<4;++i) {
        Word p=FIELD(Word,players,0x1c+4*i);
        if (p && p!=actor) return false;
    }
    float dist=0.f;
    for (unsigned i=0;i<3;++i) {
        float d=FIELD(float,enemy,0x40+4*i)-FIELD(float,actor,0x40+4*i);
        dist+=d*d;
    }
    unsigned group=FIELD(uint8_t,enemy,0x73e0);
    /* Native category 3 -> common short reaction. Keep GU's state,
       direction and action request logic without exhausting a break part. */
    if ((up && !(dist<=1000.f*1000.f)) || group>=10 ||
        !(FIELD(Word,info,0x3a8)&2) || FIELD(uint8_t,info,0x1ba)>3 ||
        call(0x81fe0,enemy,0,0,0) || FIELD(Word,base,0x9e5e4)!=0xe92d4830) return false;
    uint16_t old=FIELD(uint16_t,info,0x486);
    FIELD(uint16_t,info,0x486)=FIELD(uint16_t,actor,HEADING);
    /* The short-reaction dispatcher ORs the direction into a fresh action
       parameter. Leave that new direction available for the requested move. */
    FIELD(uint8_t,info,0x5ccb)=0;
    call(0x9e5e4,enemy,0,0,0);
    FIELD(uint16_t,info,0x486)=old;
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] clash reaction %x group %u -> %x",enemy,group,FIELD(uint16_t,enemy,0x73e0));
#endif
    return FIELD(uint8_t,enemy,0x73e0)==10;
}

static void expansion_contact(Word actor, Word attack)
{
    if (!hunter_contact_can_evade(actor,FIELD(uint8_t,actor,0x3216))) return;
    bool up=axe_active(actor) && axe_move==AXE_UP;
    /* Projectiles can retain the monster in the secondary owner field.
       Only the upswing accepts them. Other windows require its actual body. */
    Word body=FIELD(uint8_t,attack,0x10)==1 ? FIELD(Word,attack,0x0c) : 0;
    Word enemy=ex_body_owner(actor,body);
    if (!enemy && up && FIELD(uint8_t,attack,0x6e)==1)
        enemy=ex_body_owner(actor,FIELD(Word,attack,0x70));
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] clash body %x owner %x enemy %x kind %u/%u at %.1f %.1f %.1f",
        body,FIELD(Word,attack,0x70),enemy,FIELD(uint8_t,attack,0x10),FIELD(uint8_t,attack,0x6e),
        (double)FIELD(float,attack,0x20),(double)FIELD(float,attack,0x24),(double)FIELD(float,attack,0x28));
#endif
    if (!up && !enemy) return;
    FIELD(uint8_t,actor,0x31e0) = 0;
    clash.actor = actor;
    clash.slot = current_blade_slot(actor);
    clash.frame = FIELD(float,actor,MAIN_FRAME);
    clash_flash = (__typeof__(clash_flash)){.actor=actor,.left=11.f,.cue=true};
    float distance=0.f;
    for (unsigned i=0;i<3;++i) {
        float v=FIELD(float,attack,0x20+i*4);
        clash_flash.point[i]=v;
        float dx=v-FIELD(float,actor,0x40+i*4);
        distance+=dx*dx;
    }
    clash_flash.placed=distance<310.f*310.f && clash_flash.point[1]>FIELD(float,actor,0x44)+10.f;
    bool stagger = enemy && ex_clash_reaction(actor,enemy,up);
    if (!up && (clash.slot == 86 || clash.slot == ex_slot(631)))
        begin_clash_rate(actor,stagger);
    if (up && expansion_start(actor,409)) {
        change_phials(actor,1);
        spawn_guard_phial(actor,FIELD(uint16_t,actor,HEADING),0);
    }
    set_saw_buff(actor);
    play_blade_rumble(actor,rumble_discharge);
    forge_log(1,"[rise-cb] Expansion clash slot %u F%.1f",clash.slot,(double)clash.frame);
}
/* Direction indices match the four RCOL move rows 67..70. */
static unsigned ex_direction_from(Word actor, uint16_t heading)
{
    int delta = (int16_t)(heading - FIELD(uint16_t,actor,HEADING));
    if (delta >= 24576 || delta <= -24576) return 2;
    if (delta <= -8192) return 3;
    if (delta >= 8192) return 4;
    return 1;
}

static unsigned expansion_direction(Word actor)
{
    return FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50 ? ex_direction_from(actor,action_input_heading(actor)) : 0;
}

static bool expansion_step(Word actor, uint16_t desired)
{
    static const unsigned steps[] = {636,639,638,637};
    if (FIELD(float,actor,ROLL_STAMINA)<150.f ||
        !expansion_start(actor,steps[ex_direction_from(actor,desired)-1])) return false;
    /* Same single-action cost as GU roll (2DF700). Its final stamina
       adjustment also passes through the shared Dash Juice hook. */
    typedef void (__attribute__((pcs("aapcs-vfp"))) *StepCost)(Word,Word,float);
    ((StepCost)(uintptr_t)(base+0x2a5ebc))(actor,0,-150.f);
    float prior = FIELD(float,actor,ROLL_INVULNERABILITY);
    call(0x2a6844,actor,0,0,0);
    float timer = FIELD(float,actor,ROLL_INVULNERABILITY) + rise_roll_invulnerability - 12.f;
    FIELD(float,actor,ROLL_INVULNERABILITY) = prior > timer ? prior : timer;
#ifndef RISE_LS_ITEMS
    /* Four-way axe steps replace GU's short evade, not the full roll. */
    cb_reduce_debuff(actor,1);
#endif
    /* GU 2E00F4 checks Extender and three compound skills. */
    ex.step_extended = call(0x2864c4,actor,0xa6,0,0) || call(0x2864c4,actor,0x10b,0,0) ||
        call(0x2864c4,actor,0x11d,0,0) || call(0x2864c4,actor,0x13e,0,0);
    return true;
}

static bool expansion_move(Word actor, unsigned from, float frame, unsigned direction)
{
    static const unsigned moves[][4] = {
        {632,633,634,635},{649,650,651,635},{632,652,653,654},{632,655,634,656}
    };
    if (!direction || direction>4 || !book_slide_enabled(actor)) return false;
    unsigned row = from == 126 && frame < 120.f ? 1 : from == 129 || from == 646 ? 2 :
        from == 631 && frame < 156.f ? 3 : 0;
    return expansion_start(actor,moves[row][direction-1]);
}

static unsigned ex_move_kind(unsigned mot)
{
    static const unsigned variants[] = {1,2,3,2,3,4,2,4};
    return mot >= 632 && mot <= 635 ? mot-631 : mot >= 649 && mot <= 656 ? variants[mot-649] : 0;
}

static bool expansion_axe_input(Word actor, float frame)
{
    if (!axe_move_direction || !(axe_commands & (1u<<AXE_A)) ||
        (axe_commands & ((1u<<AXE_EVADE)|(1u<<AXE_AED))) || axe_art_slot != NO_ART_SLOT ||
        !cb_queued_due(cb_command(cb_axe_node,1),frame) ||
        link_waiting(actor,&axe_link,axe_commands) || !expansion_enabled(actor)) return false;
    if (axe_commands & (1u<<AXE_MORPH)) {
        if (!book_slide_enabled(actor)) return false;
        close_axe_hit(actor);
        axe_actor = 0;
        set_blade_form(actor,1);
        next_sword_at_blended(actor,sword_slide_move(actor),0.f,8);
        return true;
    }
    return expansion_move(actor,axe_move == AXE_UP ? 126 : axe_move == AXE_ELEMENT_TWO ? 129 : 0,
        frame,axe_move_direction);
}

/* The discharge buffer can outlive the key grouping window. Two short
   taps only form a chord within 90 ms. A physical overlap is also valid. */
static unsigned discharge_buttons(Word actor, struct CommandChord *chord, unsigned press, unsigned held)
{
    unsigned recent=recent_chord_press(actor,chord,chord->first);
    unsigned fresh=press & EXP_XA;
    if (!fresh) return 0;
    unsigned attack=(held & EXP_XA)==EXP_XA ? EXP_XA : fresh|recent;
    if (attack==EXP_XA) *chord=(struct CommandChord){0};
    else if (!recent) remember_chord_press(chord,fresh);
    return attack;
}

/* Both AED cuts have the same red-shield finisher. Enter Full directly
   while boosted. The ordinary bridge keeps the original tap/hold choice. */
static bool red_finisher(Word actor, int16_t turn)
{
    if (boost_routes_active(actor)) return start_aimed_full_release(actor,turn);
    uint16_t yaw=FIELD(uint16_t,actor,HEADING);
    if (turn && FIELD(uint16_t,actor,STICK_MAGNITUDE)<50) face_heading(actor,yaw+turn);
    if (expansion_start(actor,640)) return true;
    face_heading(actor,yaw);
    return false;
}

static bool expansion_aed_input(Word actor, float frame)
{
    if (frame<59.f || !expansion_enabled(actor)) return false;
    if (weapon_commands_suppressed(actor)) {
        aed_follow=(struct AedFollow){0};
        return false;
    }
    unsigned press=FIELD(uint16_t,actor,HUNTER_PRESSED);
    unsigned held=FIELD(uint16_t,actor,HUNTER_HELD);
    if (!aed_follow.finish) {
        unsigned keys=discharge_buttons(actor,&aed_follow.chord,press,held);
        if (keys==EXP_XA) {
            aed_follow.finish=true;
            aed_follow.turn=release_input_turn(actor);
            sample_saed_hold(actor,true);
        } else if (keys==BUTTON_A && !(held&weapon_button())) aed_follow.extra=true;
    } else sample_saed_hold(actor,false);
    if (aed_follow.finish && expansion_red(actor))
        return frame>=87.f && red_finisher(actor,aed_follow.turn);
    if (frame<95.f) return false;
    /* Uncharged AED keeps its follow-up. A chord must never wait just
       because only A is still held by the time the cut can start. */
    if (aed_follow.finish) return expansion_start(actor,631);
    if (!aed_follow.extra || (expansion_red(actor) && waiting_for_chord(actor,&aed_follow.chord))) return false;
    return start_a_followup(actor);
}

static void ex_end_release(Word actor)
{
    if (air_actor == actor) finish_air(actor);
    if (release_actor == actor) { close_release_hit(actor); release_actor = 0; }
    set_blade_form(actor,1);
}

static void ex_turn_short(Word actor,uint16_t target)
{
    uint16_t yaw=FIELD(uint16_t,actor,HEADING);
    face_heading(actor,yaw+limit_blade_turn((int16_t)(target-yaw),5461));
}

static void ex_turn_art(Word actor,const struct HunterArtAction *art)
{
    /* Dash, hopper and advance use the raw camera heading at startup. */
    if (!art->swap && (art->skill==SILK_COUNTER || art->skill==SILK_READY))
        face_heading(actor,action_input_heading(actor));
}

static bool expansion_release_input(Word actor, bool super, float frame)
{
    if (!expansion_enabled(actor)) return false;
    unsigned press = FIELD(uint16_t,actor,HUNTER_PRESSED);
    unsigned held = FIELD(uint16_t,actor,HUNTER_HELD);
    unsigned cancel = super ? 20 : 30;
    if (frame >= cancel-10) buffer_hunter_art(actor,&release_art);
    struct HunterArtAction art = {0};
    if (frame >= cancel && prepare_hunter_art(actor,&release_art,&art)) {
        ex_end_release(actor);
        ex_turn_art(actor,&art);
        perform_hunter_art(actor,&art);
        return true;
    }
    if (weapon_commands_suppressed(actor)) return false;
    if (super && release_from_full && (press & EXP_XA) && (held & EXP_XA)==EXP_XA &&
        !(held & weapon_button()) && !(press & BUTTON_B)) {
        uint16_t heading = action_input_heading(actor);
        ex_end_release(actor);
        ex_turn_short(actor,heading);
        next_sword_at_blended(actor,SWORD_RUSH,0.f,8);
        return true;
    }
    if (!super && release_actor==actor && frame<=20.f &&
        expansion_aed_input(actor,release_motions[RELEASE_AED].length+frame)) return true;
    /* Only a fresh chord in SAED recovery can enter Full Release. */
    if (super && !release_from_full && frame <= 97.f && (press & EXP_XA) &&
        (held & (EXP_XA | weapon_button())) == EXP_XA && !(press & BUTTON_B))
        return expansion_start(actor,frame <= 70.f ? 657 : 658);
    if (frame >= 10.f && (press & BUTTON_B) && FIELD(float,actor,ROLL_STAMINA) >= 150.f) {
        if (super && frame < 20.f) {
            release_evade = true;
            release_evade_heading = action_input_heading(actor);
            return false;
        }
        uint16_t target = action_input_heading(actor);
        ex_end_release(actor);
        if (!super) set_blade_form(actor,0);
        request_rise_roll(actor,target);
        return true;
    }
    if (super && release_evade && frame >= 20.f && FIELD(float,actor,ROLL_STAMINA) >= 150.f) {
        release_evade = false;
        ex_end_release(actor);
        request_rise_roll(actor,release_evade_heading);
        return true;
    }
    /* MOT132 and 134 accept ten frames of advance input. Preserve a
       one-tick stick tap, with the original 30 degree turn on both exits. */
    if (frame>=10.f && (press & BUTTON_X) && !(held & BUTTON_A)) {
        release_follow=BUTTON_X | (held & weapon_button());
        release_follow_heading=action_input_heading(actor);
    }
    if (frame>=cancel-10 && (press & BUTTON_A) && (held & weapon_button())) {
        release_follow=BUTTON_A;
        release_follow_heading=action_input_heading(actor);
    }
    if (frame >= 20.f && (release_follow & BUTTON_X)) {
        ex_end_release(actor);
        ex_turn_short(actor,release_follow_heading);
        if (release_follow & weapon_button()) request_action(actor,16,MORPH_TO_AXE);
        else next_sword_at_blended(actor,SWORD_ROUND,0.f,8);
        return true;
    }
    if (frame >= cancel && release_follow==BUTTON_A) {
        ex_end_release(actor);
        ex_turn_short(actor,release_follow_heading);
        request_action(actor,16,sword_load_action(actor));
        return true;
    }
    return false;
}

static void ex_double(Word actor, uint16_t aim)
{
    face_heading(actor,aim);
    next_sword_at_blended(actor,SWORD_DOUBLE,0.f,6);
    ex_bonus = (__typeof__(ex_bonus)){actor,167,3};
}

static void ex_commands(Word actor, float frame, unsigned start, unsigned pre)
{
    bool ordinary=frame >= (int)start-(int)pre;
    /* MOT527 admits only a discharge pair at F20. X, A, rolls and
       arts keep their normal F85 pre-input and F105 execution. */
    if (!ordinary && (ex.mot!=631 || frame<20.f)) return;
    if (ordinary) buffer_hunter_art(actor,&ex.art);
    if (weapon_commands_suppressed(actor)) {
        ex.keys=0;
        ex.chord=(struct CommandChord){0};
        return;
    }
    unsigned press=FIELD(uint16_t,actor,HUNTER_PRESSED);
    unsigned held=FIELD(uint16_t,actor,HUNTER_HELD);
    if ((ex.keys & EXP_XA)!=EXP_XA) {
        unsigned attack=discharge_buttons(actor,&ex.chord,press,held);
        if (attack && (ordinary || attack==EXP_XA)) ex.keys=(ex.keys & ~EXP_XA) | attack;
        if (ex.mot==630 && attack==EXP_XA) ex.finish_turn=release_input_turn(actor);
        if (ex.mot==631 && attack==EXP_XA) {
            ex.finish_turn=release_input_turn(actor);
            sample_saed_hold(actor,true);
        }
    } else if (ex.mot==631) sample_saed_hold(actor,false);
    if (ordinary && (press & (EXP_XA|BUTTON_B|weapon_button()))) {
        ex.keys |= press & (BUTTON_B|weapon_button());
        if ((held & weapon_button()) && (press & (ex.mot==630 ? EXP_XA : BUTTON_A))) ex.keys |= weapon_button();
        ex.direction = expansion_direction(actor);
        ex.heading = action_input_heading(actor);
    }
}

#include "axe_boost.inc"
#include "gp41.inc"

static void ex_follow_window(unsigned mot, unsigned *start, unsigned *pre)
{
    bool step=mot>=636 && mot<=639;
    *start=mot==630 ? 24 : mot==409 ? 10 : mot==631 ? 105 :
        mot==643 ? 60 : mot==644 ? 53 : mot==646 ? 120 : step ? 30 : 93;
    *pre=mot==631 || mot==630 ? 20 : mot==646 ? 36 : mot==409 ? 0 : 10;
}

static bool ex_follow(Word actor, float frame)
{
    unsigned mot = ex.mot, move = ex_move_kind(mot);
    bool step = mot >= 636 && mot <= 639;
    bool sword = mot == 630 || mot == 643 || mot == 644;
    unsigned start,pre;
    ex_follow_window(mot,&start,&pre);
    ex_commands(actor,frame,start,pre);
    unsigned keys = ex.keys;
    if (mot==631 && (keys&EXP_XA)==EXP_XA && !(keys&BUTTON_B)) start=99;
    if (mot == 630 && guard_boost_waiting(actor)) return false;
    if (mot == 630 && frame >= 5.f && (keys & (EXP_XA|weapon_button())) == BUTTON_A &&
        !waiting_for_chord(actor,&ex.chord)) {
        ex_leave(actor);
        ex_double(actor,ex.heading);
        return true;
    }
    if (frame < start) return false;
    struct HunterArtAction art = {0};
    if (frame >= (step ? 36.f : mot == 409 ? 20.f : 0.f) && prepare_hunter_art(actor,&ex.art,&art)) {
        ex_leave(actor);
        if (mot==409) ex_turn_art(actor,&art);
        perform_hunter_art(actor,&art);
        return true;
    }
    if (keys & BUTTON_B && FIELD(float,actor,ROLL_STAMINA) >= 150.f) {
        if (step && mot != 636 && frame < 36.f) return false;
        if (!step && !sword && mot != 409) return expansion_step(actor,ex.heading);
        ex_leave(actor);
        request_rise_roll(actor,ex.heading);
        return true;
    }
    if ((keys & EXP_XA) != EXP_XA && waiting_for_chord(actor,&ex.chord) &&
        !blade_exit_due(actor,frame,ex.end)) return false;
    if (mot==409 && ex.guard_counter) {
        if ((keys&EXP_XA)==BUTTON_A) return start_a_followup(actor);
        if ((keys&EXP_XA)==BUTTON_X) {
            ex_leave(actor);
            next_axe_turning(actor,AXE_UP,ex.heading);
            return true;
        }
    }
    if (sword) {
        if (mot == 630 && (keys & EXP_XA)==EXP_XA) {
            ex_leave(actor);
            guard_discharge(actor,ex.finish_turn,true,false);
        } else if (mot == 630 && (keys & weapon_button()) && (keys & BUTTON_X) && contains_load_motions(actor)) {
            ex_leave(actor);
            if (!perfect_charge(actor)) request_action(actor,1,0);
        } else if (keys & weapon_button() && (keys & EXP_XA)) {
            ex_leave(actor);
            request_action(actor,16,keys & BUTTON_A ? sword_load_action(actor) : MORPH_TO_AXE);
        } else if ((keys & EXP_XA) == EXP_XA) {
            ex_leave(actor);
            next_sword_at_blended(actor,SWORD_SHIELD,0.f,6);
        } else if (keys & BUTTON_X) {
            ex_leave(actor);
            if (mot == 630) request_action(actor,16,MORPH_TO_AXE);
            else next_sword_at_blended(actor,SWORD_ROUND,0.f,8);
        } else if (keys & BUTTON_A) {
            ex_leave(actor);
            next_sword_at_blended(actor,SWORD_CHARGE_START,0.f,6);
        } else if ((mot == 630 || frame >= 60) && !weapon_commands_suppressed(actor) && (FIELD(uint16_t,actor,HUNTER_HELD)&weapon_button())) {
            ex_leave(actor);
            request_action(actor,32,0);
            if (mot == 630) arm_guard_link(actor, true);
        } else return false;
        return true;
    }
    if ((keys & EXP_XA) == EXP_XA) {
        if (mot == 409) {
            face_heading(actor,ex.heading);
            if (ex.guard_counter && !expansion_red(actor)) return expansion_start(actor,631);
            /* Old player banks only have the short recoil. */
            if (ex.guard_counter && boost_routes_active(actor)) {
                ex_leave(actor);
                if (five_guard_release(actor,0)) return true;
                follow_ground_release(actor,RELEASE_AXE_CUE,release_input_turn(actor));
                return true;
            }
        }
        if (mot == 646) {
            ex_leave(actor);
            follow_ground_release(actor,RELEASE_ED2_CUE,release_input_turn(actor));
            return true;
        }
        if (mot==631 && expansion_red(actor)) return red_finisher(actor,ex.finish_turn);
        ex_leave(actor);
        follow_ground_release(actor,RELEASE_AXE_CUE,release_input_turn(actor));
    } else if (keys & weapon_button()) {
        ex_leave(actor);
        if ((keys & BUTTON_A) && ex.direction && book_slide_enabled(actor)) {
            set_blade_form(actor,1);
            next_sword_at_blended(actor,sword_slide_move(actor),0,8);
        } else request_action(actor,16,MORPH_TO_SWORD);
    } else if (keys & BUTTON_X) {
        if (move == 2) return ex_play(actor,frame < 110 ? 647 : 648,0,6);
        ex_leave(actor);
        if (mot == 409) {
            face_heading(actor,ex.heading);
            next_axe_at_blended(actor,AXE_SAW_CUT,21.f,8);
            if (!ex.guard_counter) {
                ex_bonus = (__typeof__(ex_bonus)){actor,40,3};
                sword_buff_actor = actor;
                sword_buff_left += 3600.f;
            }
        } else if (move) {
            static const struct AxeTransition up = {AXE_UP,99,41,46,10,10,false};
            axe_actor = actor;
            axe_move = AXE_UP;
            axe_turn.delta = 0;
            follow_axe(actor,&up);
        } else next_axe_turning(actor,AXE_UP,ex.heading);
    } else if (keys & BUTTON_A) {
        if (mot == 646 && !ex.direction) {
            ex_leave(actor);
            follow_ground_release(actor,RELEASE_ED2_CUE,release_input_turn(actor));
            return true;
        }
        if ((step || mot == 631 || mot == 646) && expansion_move(actor,mot,frame,ex.direction)) return true;
        if (move == 1 && frame <= 150.f && book_slide_enabled(actor)) return expansion_start(actor,646);
        ex_leave(actor);
        if (step) next_axe_at_blended(actor,AXE_ELEMENT_ONE,0.f,8);
        else next_axe_at_blended(actor,AXE_ELEMENT_TWO,move > 1 ? 15.f : 0.f,8);
        if (mot == 409 && !ex.guard_counter) ex_bonus = (__typeof__(ex_bonus)){actor,101,2};
    } else return false;
    return true;
}
static bool full_axe_follow(Word actor, float frame)
{
    bool moving=ex.mot==EX_FULL_MOVE;
    if (!ex.fired || frame<(moving ? 68.f : 110.f)) return false;
    if (weapon_commands_suppressed(actor)) {
        ex.keys=0;
        return false;
    }
    unsigned press = FIELD(uint16_t,actor,HUNTER_PRESSED);
    unsigned held = FIELD(uint16_t,actor,HUNTER_HELD);
    if ((press & (BUTTON_A | BUTTON_B | weapon_button())) ||
        (held & (BUTTON_A | BUTTON_B | weapon_button()))) {
        ex.keys = 0;
        return false;
    }
    if (press & BUTTON_X) {
        ex.keys = BUTTON_X;
        ex.follow_frame = frame;
        ex.direction = 0;
    }
    if (!ex.keys) return false;
    /* Accept the stick just after X. Keep short taps through neutral. */
    if (frame<=ex.follow_frame+4.f && FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50) {
        ex.heading=action_input_heading(actor);
        ex.direction=ex_direction_from(actor,ex.heading);
    }
    if (moving) {
        if (!blade_exit_due(actor,frame,ex.end)) return false;
    } else if (frame<124.f || (frame<ex.follow_frame+2.f && frame+2.f<ex.end)) return false;
    unsigned dir = ex.direction;
    uint16_t goal = ex.heading;
    ex_leave(actor);
    if (!dir) next_axe_at_blended(actor,AXE_UP,0.f,8);
    else if (dir == 1) next_axe_turning(actor,AXE_RUSH,goal);
    else {
        next_axe_at_blended(actor,AXE_DOWN,0.f,8);
        if (axe_active(actor) && axe_move==AXE_DOWN) axe_exit_step=dir;
    }
    if (axe_active(actor)) axe_full_exit=moving ? frame+71.f : frame;
    return true;
}

/* The first few frames of the hold still use the paid cut's motion.
   Carry an early step across the clip swap at F10 without spending again. */
static void remember_delay_step(Word actor, float frame)
{
    if (weapon_commands_suppressed(actor)) ex.delay_step=false;
    else if (frame>=7.f && (FIELD(uint16_t,actor,HUNTER_PRESSED)&BUTTON_B)) {
        ex.delay_step=true;
        ex.heading=action_input_heading(actor);
    }
}

static Word expansion_update(Word actor)
{
    unsigned mot = ex.mot, kind = ex_move_kind(mot);
    float frame = FIELD(float,actor,MAIN_FRAME);
    if (mot >= 636 && mot <= 639 && ex.step_extended && frame > ex.last_frame && ex.last_frame < 20.f) {
        /* Integrate only elapsed motion frames. GU movement handles collision. */
        typedef void (__attribute__((pcs("aapcs-vfp"))) *StepMove)(Word,float,float);
        bool side = mot == 637 || mot == 638;
        float speed = side ? 4.f : 5.f;
        if (mot == 639 || mot == 638) speed = -speed;
        float until = frame < 20.f ? frame : 20.f;
        ((StepMove)(uintptr_t)(base+(side ? 0x280254 : 0x280310)))(actor,speed,until-ex.last_frame);
        ex.last_frame = until;
    }
    bool end = blade_exit_due(actor,frame,ex.end);
    bool held = !weapon_commands_suppressed(actor) && (FIELD(uint16_t,actor,HUNTER_HELD)&BUTTON_A);
    if (mot == 641 || mot == 642) {
        static const struct WeaponHit windup = {17,37,40,6};
        if (mot == 641) ex_hits(actor,frame,&windup,1,0);
        ex_charge(actor,frame);
        return 0;
    }
    if (mot == 645) {
        if (end) ex_play(actor,ex.early ? 644 : 643,0,0);
        return 0;
    }
    if (mot == 643 || mot == 644) {
        static const struct WeaponHit full[] = {{16,21,45,6},{30,36,70,7}};
        static const struct WeaponHit early = {18,27,26,6};
        ex_hits(actor,frame,mot == 643 ? full : &early,mot == 643 ? 2 : 1,0);
        if (!ex.fired && frame >= (mot == 643 ? 30 : 18)) {
            ex.fired = true;
            if (!ex.spent && expansion_red(actor)) {
                spawn_positioned_phial(actor,100.f,150.f,PHIAL_HIGH_PRESSURE);
                play_blade_rumble(actor,rumble_condensed);
            }
        }
    } else if (mot == 631) {
        if (!held) ex.delay_armed = false;
        if (ex.delay_armed) remember_delay_step(actor,frame);
        if (ex.delay_armed && frame >= 10.f) {
            ex.delay_armed = false;
            ex_play(actor,659,8.f,4);
            return 0;
        }
        static const struct WeaponHit slash = {55,73,90,21};
        ex_hits(actor,frame,&slash,1,6);
    } else if (mot == 659) {
        /* Queue early A releases until F21. EX40 has not paid yet. The
           other entries resume the original paid slash without a second debit. */
        if (!held) ex.release_queued = true;
        /* EX44 on the Boost counter accepts dodge from F36. Other
           Radiant delay entries keep their earlier step and paid slash. */
        if (ex.boost_wait && (!cb_wire_input_open(actor) || cb_sample.blocked)) ex.delay_step=false;
        else remember_delay_step(actor,frame);
        if (frame>=(ex.boost_wait ? 36.f : 21.f) && frame<=130.f && ex.delay_step) {
            ex.delay_step=false;
            if (expansion_step(actor,ex.heading)) return 0;
        }
        if (end || frame >= 130.f || (frame >= 21.f && ex.release_queued)) {
            if (ex.boost_wait) {
                /* The EX40 counter is still preparing. Debit only when
                   the follow-up axe slash really starts, never on evade. */
                if (!expansion_start(actor,631)) request_action(actor,1,0);
            } else ex_play(actor,631,frame < 36.f ? 21.f : frame < 84.f ? 36.f : 40.f,4);
        }
        return 0;
    } else if (mot == 640) {
        sample_saed_hold(actor,false);
        if (end) {
            float hold=saed_load_hold;
            ex_leave(actor);
            if (start_ground_release(actor,RELEASE_SAED)) {
                saed_load_hold=hold;
                play_blade_motion(actor,84,33.f,1.f);
                release_hits_started = 0;
            } else request_action(actor,1,0);
        }
        return 0;
    } else if (kind) {
        static const struct WeaponHit front = {67,78,21,18}, other = {37,48,21,18};
        ex_hits(actor,frame,kind == 1 ? &front : &other,1,3);
    } else if (mot == 646) {
        ex_hits(actor,frame,axe_motions[AXE_ELEMENT_TWO].hits,2,3);
    } else if (mot == 647 || mot == 648) {
        if (end) {
            ex_leave(actor);
            next_axe_at_blended(actor,AXE_UP,46.f,8);
        }
        return 0;
    } else if (full_motion(mot)) {
        bool moving=mot==EX_FULL_MOVE;
        if (ex.fast_prep && frame<CB_RELEASE_COMMIT && !weapon_commands_suppressed(actor)) {
            bool shield=weapon_pressed(actor);
            if (shield || (frame<21.f && rear_release_pressed(actor,ex.entry_yaw))) {
                ex_leave(actor);
                if (!start_ground_release(actor,shield ? RELEASE_SHIELD_CUE : RELEASE_AED))
                    request_action(actor,1,0);
                return 0;
            }
        }
        if (ex.fast_prep && (frame>=60.f || !boost_routes_active(actor))) end_full_rate(actor);
        /* Type 2 input uses a stable reference throughout the windup. */
        bool steering=FIELD(uint16_t,actor,STICK_MAGNITUDE)>=50 && !weapon_commands_suppressed(actor);
        if (!moving && frame < 86.f && steering) {
            uint16_t goal = action_input_heading_from(actor,ex.entry_yaw);
            int delta = (int16_t)(goal-ex.entry_yaw);
            if (delta > -8192 && delta < 8192) {
                uint16_t facing = FIELD(uint16_t,actor,HEADING);
                int speed = (int)(cb_passive_step(actor)*(32768.f/60.f)+.5f);
                face_heading(actor,facing+limit_blade_turn((int16_t)(goal-facing),speed));
            }
        }
        if (!moving && !ex.charged_once && frame>=67.f) {
            ex.charged_once=true;
            ex.refilled=auto_discharge_load(actor);
        }
        /* ActionTrg3 samples the stick once. EX51 owns all displacement;
           no fixed lateral slide and no second reload on its local clock. */
        if (!moving && !ex.travel_checked && frame>=86.f) {
            ex.travel_checked=true;
#ifdef CB_FULL_MOVE
            if (steering && frame<94.f && !FIELD(uint8_t,actor,PHYSICS_MODE)) {
                uint16_t goal=action_input_heading_from(actor,ex.entry_yaw);
                uint16_t facing=FIELD(uint16_t,actor,HEADING);
                int delta=(int16_t)(goal-facing);
                unsigned slot=CB_FULL_MOVE;
                if (delta>=-16384 && delta<=16384 && contains_motion_set(actor,&slot,1)) {
                    if (ex_play(actor,EX_FULL_MOVE,0.f,6)) {
                        ex.entry_yaw=goal;
                        face_heading(actor,goal);
                    }
                    return 0;
                }
            }
#endif
        }
        static const struct WeaponHit cuts[] = {{36,52,18,23},{94,100,32,24},{100,105,43,24}};
        static const struct WeaponHit advance[] = {{27,33,32,24},{33,38,43,24}};
        if (moving) ex_hits(actor,frame,advance,2,6);
        else ex_hits(actor,frame,cuts,3,6);
        if (!ex.fired && frame >= (moving ? 33.f : 104.f)) {
            ex.fired = true;
            unsigned count = expansion_count(actor);
            if (count) {
                unsigned over=change_phials(actor,-(int)count);
                start_saed_phials(actor, count, SAED_FULL, over,
                                  ex.live && ex.hit_index == (moving ? 2u : 3u) ? ex.hit : 0x10000u);
                uint16_t face=FIELD(uint16_t,actor,HEADING);
                ex.impact[0]=FIELD(float,actor,0x40)+300.f*hopper_sine(face);
                ex.impact[1]=(saed_phials.owner==actor && saed_phials.full ?
                    saed_phials.origin[1] : FIELD(float,actor,FLOOR_Y))+54.f;
                ex.impact[2]=FIELD(float,actor,0x48)+300.f*hopper_sine(face+16384u);
                ex.ring = true;
            }
            play_blade_rumble(actor,rumble_discharge);
        }
        if (full_axe_follow(actor,frame)) return 0;
        if (end) {
            ex_leave(actor);
            if (stage_release(actor,RELEASE_SAED_END)) {
                play_blade_motion_blended(actor,83,34.f,1.f,8);
                release_from_full = true;
                set_blade_form(actor,1);
            } else request_action(actor,1,0);
        }
        return 0;
    }
    if (mot==EX_GP ? gp41_update(actor,frame) : ex_follow(actor,frame)) return 0;
    if (end) {
        /* Keep Radiant's own attack order through its last pose. A clean
         * end, including all four axe steps, rejoins the actual form. */
        bool clean = mot != EX_GP && !ex.keys && ex.art == NO_ART_SLOT;
        ex_leave(actor);
        if (!clean || !cb_finish_form(actor,FIELD(Word,actor,CB_FORM) ? 241 : 3987,0))
            request_action(actor,1,0);
    }
    return 0;
}
