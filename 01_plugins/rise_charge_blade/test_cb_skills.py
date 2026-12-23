"""Execute the actual ARM timing and damage helpers against local stand-ins for GU."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess as sp
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM
from unicorn.arm_const import (UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_R0,
                               UC_ARM_REG_PC, UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC)

cb = Path(__file__).resolve().parent
src = r'''
#include <stdint.h>
#include <stdbool.h>
#include "cb_skill_ids.h"
typedef uint32_t Word;
#define FIELD(type, object, offset) (*(type *)(uintptr_t)((object) + (offset)))
enum { A=0x40000,B=0x48000,EQUIP=0x52000,MAIN_MOTION_RATE=0x50c,PLAYER_MOTION_RATE=0x14b0,
       MAIN_MOTION=0x4b4,PHIAL_CAPACITY=0x2b84,SHIELD_TIME=0x332c,EQUIP_RECORD=0x13c4,SAW_HIT_STRIDE=0xb8,
       PHIAL_CONTACT=0x13a8,SAED_SLAM_ROW=40,SAED_COUNTER_SLAM_ROW=41 };
static unsigned levels[CB_SKILL_COUNT];
static unsigned cb_skill_level(enum CbSkill s) {return levels[s];}
#include "cb_skills.inc"
static bool active=true;
static bool combat_active(Word actor){return active && actor==A;}
static unsigned cb_impact_morph, saw_parent_hit, saw_extra_hit;
static Word saw_attack_actor, base;
static bool saw_extra_live;
struct PhialHit { Word shell; unsigned row; };
static struct PhialHit area_hits[1];
static const struct PhialHit *find_area_hit(Word shell) {return area_hits;}
typedef void (*ImpactPhialPower)(Word,Word,Word,uint16_t*,uint8_t*,uint8_t*);
extern void forge_hook_create(void*,void*,void**);
extern void forge_log(int,const char*,...);
#include "cb_skill_damage.inc"
static Word reduced_damage_owner, hyper_armor_owner, flinch_owner;
static bool discharge_damage;
static Word original_airdash_hp(Word actor, Word delta, Word c, Word d) {return delta;}
static Word original_airdash_flinch(Word actor, Word b, Word c, Word d) {return 0;}
static Word original_hit_resistance(Word actor, Word type, Word c, Word d) {return 0;}
static struct {unsigned mot; bool boosted_full;} ex;
static bool expansion_bound(Word actor){return actor==A;}
/* CONTACT_CALLBACKS */
static unsigned calls;
static float __attribute__((pcs("aapcs-vfp"))) scale(Word collider) {calls++;return .8f;}
static void impact(Word actor, Word mode, Word hit, uint16_t *p, uint8_t *ko, uint8_t *ex) {
    calls++;
    *p = FIELD(uint16_t,FIELD(Word,actor,EQUIP_RECORD),0x320)*22/100;
    *ko=13; *ex=9;
}
enum {PHYSICS_MODE=0x104};
static struct {Word actor,wirefall_mask; float remaining[3];} book_session;
static Word sword_buff_actor;
static float sword_buff_left;
/* PASSIVE_CLOCKS */
#define CHECK(expr) do {if (!(expr)) return __LINE__;} while(0)
static bool NEAR(float a, float b) { return a-b<.00001f && b-a<.00001f; }
__attribute__((section(".entry"))) int run(void) {
    ex.mot=643;
    CHECK(expansion_armor(A,0.f) && expansion_armor(A,40.99f) && !expansion_armor(A,41.f));
    CHECK(!expansion_armor(B,10.f));
    ex.mot=644;
    CHECK(expansion_armor(A,0.f) && expansion_armor(A,26.99f) && !expansion_armor(A,27.f));
    CHECK(!cb_slam_armor(64.99f,false) && cb_slam_armor(65.f,false));
    CHECK(cb_slam_armor(110.99f,false) && !cb_slam_armor(111.f,false));
    for(unsigned mot=630;mot<=659;mot++){
        ex.mot=mot;
        CHECK(expansion_armor(A,1.f)==(mot==643 || mot==644));
        CHECK(!expansion_armor(A,64.99f) && !expansion_armor(B,70.f));
        CHECK(expansion_armor(A,65.f)==(mot==657 || mot==658));
        CHECK(expansion_armor(A,106.99f)==(mot==657 || mot==658));
        CHECK(!expansion_armor(A,107.f));
    }
    ex.mot=657;
    CHECK(!expansion_light_armor(A,10.f));
    ex.boosted_full=true;
    CHECK(expansion_light_armor(A,0.f) && expansion_light_armor(A,64.99f));
    CHECK(!expansion_light_armor(A,65.f) && !expansion_light_armor(B,8.f));
    ex.mot=658;
    CHECK(expansion_light_armor(A,10.f) && !expansion_light_armor(A,65.f));
    ex.mot=660;
    CHECK(!expansion_light_armor(A,40.f));
    book_session.actor=sword_buff_actor=A;
    book_session.remaining[0]=sword_buff_left=90.f;
    FIELD(uint8_t,A,PHYSICS_MODE)=1;
    FIELD(float,A,0x1c)=1.f;
    for(unsigned i=0;i<60;i++) cb_passive_timers(A,false);
    CHECK(sword_buff_left==30.f && book_session.remaining[0]==30.f);
    cb_passive_timers(A,true);
    CHECK(sword_buff_left==29.f && book_session.remaining[0]==30.f);
    const float invalid[]={0.f,-1.f,30.f,999.f,__builtin_nanf("")};
    for(unsigned i=0;i<5;i++){
        FIELD(float,A,0x1c)=invalid[i];
        cb_passive_timers(A,false);
        CHECK(sword_buff_left==29.f && book_session.remaining[0]==30.f);
    }
    FIELD(float,A,0x1c)=.5f;
    cb_passive_timers(A,false);
    CHECK(sword_buff_left==28.5f && book_session.remaining[0]==29.5f);
    FIELD(float,A,0x1c)=29.f;
    cb_passive_timers(A,false);
    CHECK(!sword_buff_actor && !sword_buff_left && book_session.remaining[0]==.5f);
    sword_buff_actor=A; sword_buff_left=10.f;
    FIELD(float,B,0x1c)=1.f;
    cb_passive_timers(B,false);
    CHECK(!sword_buff_actor && !sword_buff_left && book_session.remaining[0]==.5f);
    FIELD(uint8_t,A,PHYSICS_MODE)=0;
    FIELD(float,A,0x1c)=0.f;
    for(unsigned i=0;i<4;i++) {
        const unsigned ends[]={71,111,96,122};
        unsigned end=ends[i];
        CHECK(cb_discharge_strike(28.999f,end,false)==CB_DG_START);
        CHECK(cb_discharge_strike(29.f,end,false)==CB_DG_ARMOR);
        CHECK(cb_discharge_strike(end-.01f,end,false)==CB_DG_ARMOR);
        CHECK(cb_discharge_strike(end,end,true)==CB_DG_ARMOR);
        CHECK(cb_discharge_strike(end+1.f,end,true)==CB_DG_ARMOR);
        CHECK(cb_discharge_strike(end,end,false)==CB_DG_END);
    }
    FIELD(uint8_t,A,0x31e0)=1;
    for (unsigned type=0;type<=70;type++) {
        bool special=(type>=25 && type<=29) || type==58 || type==67 || type==68 || type==70;
        CHECK(hunter_contact_can_evade(A,type)==!special);
    }
    discharge_damage=true;
    hyper_armor_owner=flinch_owner=A;
    CHECK(silkbind_hit_resistance(A,2,0,0) && !silkbind_hit_resistance(B,2,0,0));
    CHECK(!silkbind_hit_resistance(A,25,0,0) && airdash_flinch(A,0,0,0));
    for (unsigned mode=1;mode<=2;mode++) {
        for (int loss=1;loss<128;loss++) {
            reduced_damage_owner=A;
            CHECK((int)airdash_hp(A,5,0,mode)==5);
            CHECK((int)airdash_hp(B,-loss,0,mode)==-loss);
            CHECK((int)airdash_hp(A,-loss,0,0)==-loss);
            CHECK((int)airdash_hp(A,-loss,0,4)==-loss);
            CHECK((int)airdash_hp(A,-loss,0,mode)==-(loss>1?loss/2:1));
            CHECK((int)airdash_hp(A,-loss,0,mode)==-loss);
        }
    }
    discharge_damage=false;
    reduced_damage_owner=A;
    CHECK((int)airdash_hp(A,-21,0,0)==-10 && (int)airdash_hp(A,-14,0,2)==-7);
    cb_native_scale=scale;
    cb_native_impact=impact;
    FIELD(Word,A,EQUIP_RECORD)=EQUIP;
    FIELD(Word,B,EQUIP_RECORD)=EQUIP;
    FIELD(uint16_t,EQUIP,0x320)=80;
    FIELD(uint16_t,A,MAIN_MOTION)=0x571;
    FIELD(uint16_t,A,0x3054)=33;
    const unsigned sword[]={3600,3960,4320,5040},shield[]={1800,1980,2160,2520};
    const unsigned speed[]={100,110,120,130},morph[]={100,100,110,120},og[]={100,105,110,115};
    CHECK(rise_wire_speed(false,false)==1.f && rise_wire_speed(true,false)==1.2f);
    CHECK(rise_wire_speed(false,true)==1.25f && rise_wire_speed(true,true)==1.5f);
    CHECK(rise_tumble_window(4,2,0x11c) && rise_tumble_window(4,3,0x11d));
    CHECK(!rise_tumble_window(4,1,0x105) && !rise_tumble_window(4,3,0x11c));
    CHECK(!rise_tumble_window(2,2,0x11c) && !rise_tumble_window(4,2,0x11d));
    enum { ZL=0x400, PAD_B=0x4000, BOTH=ZL|PAD_B };
    CHECK(rise_recovery_edge(BOTH,ZL,BOTH) && rise_recovery_edge(BOTH,PAD_B,BOTH));
    CHECK(!rise_recovery_edge(ZL,ZL,BOTH) && !rise_recovery_edge(BOTH,0,BOTH));
    CHECK(!rise_recovery_edge(ZL|0x80400000u,0x80400000u,BOTH));
    struct RiseWireRequest request={0};
    CHECK(!rise_request_ready(&request,25,0,1.f));
    for(unsigned tick=0;tick<7;++tick)CHECK(rise_request_ready(&request,25,!tick,1.f));
    CHECK(!rise_request_ready(&request,25,0,1.f));
    CHECK(rise_request_ready(&request,4,1,1.f) && rise_request_ready(&request,119,0,1.f));
    CHECK(!rise_request_ready(&request,120,0,1.f) && !rise_request_ready(&request,4,0,1.f));
    CHECK(rise_request_ready(&request,5,1,2.f) && rise_request_ready(&request,120,0,2.f));
    CHECK(!rise_request_ready(&request,25,0,1.f));
    for(unsigned i=0;i<4;i++) {
        for(unsigned loss=0;loss<=10;loss++) {
            CHECK(cb_grinder_delta(0,30,30-loss,100)==0);
            CHECK(cb_grinder_delta(1,30,30-loss,100)==loss);
            CHECK(cb_grinder_delta(2,30,30-loss,100)==loss+1);
            CHECK(cb_grinder_delta(2,100,100-loss,100)==loss);
        }
        CHECK(!cb_grinder_delta(2,30,31,100) && !cb_grinder_delta(2,0,0,0));
        CHECK(cb_grinder_delta(2,0,0,100)==1);
        levels[CB_POWER_PROLONGER]=i;
        CHECK(cb_power_time(3600)==sword[i]);
        FIELD(float,A,SHIELD_TIME)=120;
        cb_extend_shield(A,cb_power_time(1800));
        CHECK(FIELD(float,A,SHIELD_TIME)==120+shield[i]);
        cb_extend_shield(A,600);
        CHECK(FIELD(float,A,SHIELD_TIME)==720+shield[i]);
        cb_extend_shield(A,cb_power_time(12000));
        CHECK(FIELD(float,A,SHIELD_TIME)==cb_power_time(12000));
        FIELD(uint8_t,A,PHIAL_CAPACITY)=10;
        cb_extend_shield(A,cb_power_time(12000));
        CHECK(FIELD(float,A,SHIELD_TIME)==cb_power_time(24000));
        FIELD(uint8_t,A,PHIAL_CAPACITY)=5;
        cb_extend_shield(A,600);
        CHECK(FIELD(float,A,SHIELD_TIME)==cb_power_time(24000));
        for(unsigned j=0;j<4;j++) {
            levels[CB_RAPID_MORPH]=i;
            levels[CB_OFFENSIVE_GUARD]=j;
            cb_guard_tick(0,false,0);
            cb_guard_tick(A,true,20.99f);
            cb_just_guard(A);
            CHECK(cb_guard.level==j);
            CHECK(cb_guard.flash_pending==(j!=0) && cb_guard.sound_pending==(j!=0));
            cb_guard_tick(A,true,10);
            CHECK(!cb_guard.flash_pending && !cb_guard.sound_pending);
            cb_just_guard(A);
            CHECK(cb_guard.left==(j?710:0));
            CHECK(!cb_guard.flash_pending && !cb_guard.sound_pending);
            cb_guard_tick(A,false,0);
            cb_guard_tick(A,true,21);
            cb_just_guard(A);
            CHECK(cb_guard.left==(j?689:0));
            CHECK(!cb_guard.flash_pending && !cb_guard.sound_pending);
            cb_guard_tick(A,false,1);
            cb_guard_tick(A,true,1);
            cb_just_guard(A);
            CHECK(cb_guard.left==(j?720:0));
            CHECK(cb_guard.flash_pending==(j!=0) && cb_guard.sound_pending==(j!=0));
            cb_fast.actor=0;
            FIELD(float,A,MAIN_MOTION_RATE)=FIELD(float,A,PLAYER_MOTION_RATE)=1.f;
            cb_transform(A,false);
            CHECK(NEAR(cb_segment_step(A),speed[i]*.01f));
            cb_arm_transform_hit(A,33);
            float raw=.8f*og[j]*.01f;
            CHECK(NEAR(cb_raw_scale(A+0x3020),raw));
            cb_transform(A,true);
            cb_arm_transform_hit(A,33);
            calls=0;
            CHECK(NEAR(cb_raw_scale(A+0x3020),raw*morph[i]*.01f) && calls==1);
            CHECK(cb_raw_scale(B+0x3020)==.8f);
            saw_attack_actor=A;saw_parent_hit=33;saw_extra_live=true;saw_extra_hit=42;
            FIELD(uint16_t,A,0x3054+SAW_HIT_STRIDE)=42;
            CHECK(NEAR(cb_raw_scale(A+0x3020+SAW_HIT_STRIDE),raw*morph[i]*.01f));
            FIELD(uint16_t,A,0x3054)=32;
            CHECK(NEAR(cb_raw_scale(A+0x3020),raw));
            FIELD(uint16_t,A,0x3054)=33;
            area_hits[0]=(struct PhialHit){0x60000,SAED_SLAM_ROW};
            FIELD(Word,0x60000+PHIAL_CONTACT,0x70)=A;
            CHECK(NEAR(cb_raw_scale(0x60000+PHIAL_CONTACT),raw));
            CHECK(cb_guard_raw(A,80)==80+4*j && cb_guard_raw(B,80)==80);
            uint16_t p; uint8_t ko,ex;
            calls=0;
            cb_impact_morph=0;
            cb_impact_power(A,0,0,&p,&ko,&ex);
            CHECK(p==(80+4*j)*22/100 && ko==13 && ex==9 && calls==1);
            CHECK(FIELD(uint16_t,EQUIP,0x320)==80);
            cb_impact_morph=cb_transform_power_level(A);
            cb_impact_power(A,0,0,&p,&ko,&ex);
            CHECK(p==(((80+4*j)*morph[i]+50)/100)*22/100 && calls==2);
            CHECK(FIELD(uint16_t,EQUIP,0x320)==80);
            cb_impact_power(B,0,0,&p,&ko,&ex);
            CHECK(p==17 && calls==3);
            active=false;
            CHECK(cb_raw_scale(A+0x3020)==.8f);
            cb_impact_power(A,0,0,&p,&ko,&ex);
            CHECK(p==17 && calls==5);
            active=true;
            cb_guard_tick(A,false,719.5f);
            cb_guard_tick(A,false,0);
            CHECK(cb_guard.level==j);
            cb_guard_tick(A,false,.5f);
            CHECK(!cb_guard.level && !cb_guard.left);
            cb_just_guard(A);
            cb_guard_tick(B,true,1);
            CHECK(!cb_guard.flash_pending && !cb_guard.sound_pending);
            CHECK(!cb_guard.level && !cb_guard.left);
        }
    }
    return 0;
}
'''
style=(cb/"style.c").read_text(encoding="utf8")
books=(cb/"books.inc").read_text(encoding="utf8")
def function(text, start):
    i=text.index(start)
    return text[i:text.index("\n}",i)+2]
src=src.replace("/* PASSIVE_CLOCKS */", "\n".join((
    function(style,"static float cb_passive_step("),
    function(books,"static void tick_wirebugs(").replace("WIREBUG_COUNT","3"),
    function(style,"static void cb_passive_timers("))))
armor=(cb/"airdash.inc").read_text(encoding="utf8")
src=src.replace("/* CONTACT_CALLBACKS */",
    function((cb/"expansion.inc").read_text(encoding="utf8"),"static bool expansion_light_armor(") + "\n" +
    function((cb/"expansion.inc").read_text(encoding="utf8"),"static bool expansion_armor(") + "\n" +
    function(armor,"static bool hunter_evade_type(") + "\n" +
    function(armor,"static bool hunter_contact_can_evade(") + "\n" +
    armor[armor.index("static Word airdash_hp("):armor.index("/* Only one of these readers")])
with TemporaryDirectory(prefix="cb-skills-") as temp:
    d = Path(temp)
    (d/"check.c").write_text(src, encoding="utf8")
    (d/"test.ld").write_text("SECTIONS { . = 0x10000; .text : { *(.entry) *(.text*) *(.rodata*) } . = 0x20000; .data : { *(.data*) } .bss : { *(.bss*) } }")
    sp.run(["arm-none-eabi-gcc","-marm","-mcpu=cortex-a57","-mfpu=neon","-mfloat-abi=softfp",
            "-O2","-ffreestanding","-fno-builtin","-nostdlib","-I",str(cb),"-T","test.ld",
            "check.c","-o","check.elf"], cwd=d,check=True)
    sp.run(["arm-none-eabi-objcopy","-O","binary","check.elf","check.bin"],cwd=d,check=True)
    u=Uc(UC_ARCH_ARM, UC_MODE_ARM)
    u.mem_map(0x10000,0x60000)
    u.mem_write(0x10000,(d/"check.bin").read_bytes())
    u.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
    u.reg_write(UC_ARM_REG_FPEXC,0x40000000)
    u.reg_write(UC_ARM_REG_SP,0x3fe00)
    u.reg_write(UC_ARM_REG_LR,0x3fff0)
    u.emu_start(0x10000,0x3fff0,count=1000000)
    rc=u.reg_read(UC_ARM_REG_R0)
    assert u.reg_read(UC_ARM_REG_PC)==0x3fff0 and not rc, (rc,src.splitlines()[rc-1] if rc<len(src.splitlines()) else "")
print("PASS ARM: passive clocks, shared Wirefall windows, chord edges, 7 ticks, transitions, recovery rates, discharge boundaries, pending strike, special contacts, single HP debit and 1-127 damage, timers, duration cap, 21-tick boundary, held guard, refresh/expiry, actor change, 16 guard/morph combinations, primary, saw, slam, impact, unchanged equipment, inactive style")
