"""Compile the plugin's charge, bonus and pulse logic with isolated ARM stand-ins."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess as sp
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM
from unicorn.arm_const import (UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_R0,
                               UC_ARM_REG_PC, UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC)

cb = Path(__file__).resolve().parent

def function(file, start):
    text=(cb/file).read_text(encoding='utf8')
    i=text.index(start)
    return text[i:text.index('\n}',i)+2]

src=r'''
#include <stdint.h>
#include <stdbool.h>
typedef unsigned Word;
void *memset(void *p,int v,unsigned n){
    for(unsigned i=0;i<n;i++) ((volatile unsigned char*)p)[i]=v;
    return p;
}
#define FIELD(type,a,k) (*(type*)((a)+(k)))
enum { A=0x40000,CB_FORM=4,SWORD_GAUGE=8,SHIELD_TIME=12,SHIELD_CHARGE=16,
       HUNTER_HELD=20,BUTTON_X=1,RED_SHIELD=2,NO_ART_SLOT=0,EX_QUICK_LOAD=660,SWORD_BUFF_LENGTH=60 };
static struct { Word actor; float time,gauge_fraction,auto_fraction,boost_left,entry_left,flash; unsigned chain_rank,over; float over_flash; bool boosted,enhanced; } recovery;
struct CommandChord { unsigned x; };
struct BladeEntryTurn { uint16_t from; int16_t delta; };
struct SaedPhial { uint8_t delay; int16_t side, forward; };
static struct {struct SaedPhial layout[10];} saed_phials;
static struct { unsigned end; } mount_clips[1];
static Word sword_buff_actor,stock,cap;
enum { PLAYER_MOTION_RATE=24, MAIN_MOTION_RATE=28, MAIN_FRAME=32 };
static unsigned mock_slot;
static Word saw_attack_actor;
static struct { unsigned slot; float frame; } clash;
#define current_blade_slot(a) mock_slot
static float sword_buff_left;
#define cb_passive_step(a) 1.f
#define sword_buff_active(a) (sword_buff_actor==(a) && sword_buff_left>0.f)
#define cb_power_time(t) (t)
#define ex_slot(m) 0
#define contains_motion_set(...) true
#define play_blade_motion_blended(...) true
#define request_action(...) ((void)0)
#define ex_close_hit(...) ((void)0)
#define set_blade_form(a,v) (FIELD(Word,a,CB_FORM)=(v))
#define expansion_count(a) stock
#define expansion_bound(a) ((a) && (a)==ex.actor)
static unsigned mock_skill;
#define expansion_enabled(a) true
static unsigned expansion_capacity(Word actor) { return cap; }
static Word stock_command(Word delta) {
    int n=(int)stock+(int)delta;
    stock=n<0 ? 0 : n>(int)cap ? cap : (unsigned)n;
    return 0;
}
enum { MOCK_DELTA = 0x2ad4f4 };
#define call(addr,a,skill,b,c) ((addr)==MOCK_DELTA ? stock_command(skill) : (mock_skill==(skill)))
#define expansion_set_capacity(a,t) (cap=(t)?10:5)
#define play_blade_rumble(...) ((void)0)
#define blade_exit_due(a,f,e) ((f)+1.001f>=(e))
#define CHECK(x) if(!(x))return __LINE__
''' + '\n'.join([
    'static '+function('expansion.inc','struct ExpansionState {')+' ex;',
    '#include "clash_rate.inc"',
    function('expansion_phials.inc','static unsigned over_count('),
    function('expansion_phials.inc','static unsigned change_phials('),
    function('expansion_phials.inc','static bool can_fill_phials('),
    function('expansion_phials.inc','static unsigned expansion_charge('),
    function('load.inc','static unsigned sword_load_action('),
    function('expansion_phials.inc','static unsigned full_release_load('),
    function('expansion_phials.inc','static unsigned auto_discharge_load('),
    function('phial_hit.inc','static unsigned over_damage('),
    function('expansion_phials.inc','static bool five_phial_active('),
    function('expansion_phials.inc','static bool boost_routes_active('),
    function('expansion_phials.inc','static void grant_boost_energy('),
    function('expansion_phials.inc','static void start_entry_boost('),
    'static bool morph_load_guard, morph_boost_started, morph_boost_requested;',
    function('morph.inc','static void commit_morph_boost('),
    function('sword.inc','static bool expansion_red('),
    function('charge_hud.inc','static Word phial_selection('),
    function('expansion_phials.inc','static float quick_reload_rate('),
    function('expansion.inc','static bool ex_play('),
    function('expansion.inc','static void ex_gauge('),
    function('expansion.inc','static void ex_charge('),
    function('expansion.inc','static unsigned pressure_blade_tier('),
    function('expansion.inc','static unsigned full_axe_tier('),
    function('release.inc','static const struct SaedPhial *full_release_layout('),
    'static void passive(Word actor,float step){' + function('expansion.inc','static void expansion_tick(').split('if (recovery.time > 0.f) {')[1].split('if (recovery.extended ||')[0],
    function('pressure_gain.inc','static void pressure_gain('),
    function('native_charge.inc','static bool cb_full_pressure_cue('),
]) + r'''
__attribute__((section(".entry"))) int run(void) {
    mock_slot=clash.slot=86;
    for(unsigned success=0;success<2;success++){
        FIELD(float,A,PLAYER_MOTION_RATE)=FIELD(float,A,MAIN_MOTION_RATE)=1.3f;
        begin_clash_rate(A,success);
        float last=0;
        for(unsigned f=0;f<(success?7:3);f++){
            tick_clash_rate(A);
            float rate=FIELD(float,A,MAIN_MOTION_RATE);
            CHECK(rate>last && rate<1.3f && rate==FIELD(float,A,PLAYER_MOTION_RATE));
            last=rate;
        }
        tick_clash_rate(A);
        CHECK(!clash_rate.actor && FIELD(float,A,PLAYER_MOTION_RATE)==1.3f && FIELD(float,A,MAIN_MOTION_RATE)==1.3f);
    }
    saw_attack_actor=A;
    begin_clash_rate(A,true);
    CHECK(!clash_rate.actor);
    saw_attack_actor=0;
    begin_clash_rate(A,true);
    tick_clash_rate(A);
    FIELD(float,A,MAIN_MOTION_RATE)=.07f;
    tick_clash_rate(A);
    CHECK(!clash_rate.actor && FIELD(float,A,MAIN_MOTION_RATE)==.07f && FIELD(float,A,PLAYER_MOTION_RATE)==1.3f);
    FIELD(float,A,MAIN_MOTION_RATE)=1.3f;
    begin_clash_rate(A,false);
    tick_clash_rate(A);
    mock_slot=83;
    tick_clash_rate(A);
    CHECK(!clash_rate.actor && FIELD(float,A,MAIN_MOTION_RATE)==1.3f);
    static const float speeds[]={1.3f,1.2f,1.1f,.9f,.8f,.7f};
    for(mock_skill=96;mock_skill<=101;mock_skill++)
        CHECK(quick_reload_rate(A)==speeds[mock_skill-96]);
    mock_skill=278; CHECK(quick_reload_rate(A)==1.3f);
    mock_skill=296; CHECK(quick_reload_rate(A)==1.3f);
    mock_skill=137; CHECK(quick_reload_rate(A)==1.f);
    mock_skill=0; CHECK(quick_reload_rate(A)==1.f);
    recovery.actor=A;
    for (cap=5;cap<=10;cap++) for (unsigned n=0;n<=cap;n++)
    for (unsigned charged=0;charged<=n;charged++) for (unsigned skill=0;skill<3;skill++)
    for (unsigned e=29;e<=46;e++) {
        stock=n; recovery.over=charged;
        mock_skill=skill==1 ? 137 : skill==2 ? 308 : 0;
        FIELD(Word,A,SWORD_GAUGE)=e;
        unsigned input=e<30 ? 0 : e<46 ? (skill?5:3) : (skill?10:5);
        unsigned fill=n+input>cap ? cap : n+input;
        unsigned over=charged+input-(fill-n);
        if (over>cap) over=cap;
        unsigned automatic=auto_discharge_load(A);
        CHECK(stock==(n==cap?n:fill) && over_count(A)==(n==cap?charged:over));
        CHECK(automatic==(n==cap?0:fill-n+over-charged));
        CHECK(FIELD(Word,A,SWORD_GAUGE)==(automatic?0:e));
        stock=n; recovery.over=charged;
        FIELD(Word,A,SWORD_GAUGE)=e;
        unsigned add=full_release_load(A);
        CHECK(add==fill-n+over-charged && stock==fill && recovery.over==over);
        CHECK(FIELD(Word,A,SWORD_GAUGE)==(add?0:e));
        if (stock) {
            CHECK(change_phials(A,-1)==(over?1:0));
            CHECK(over_count(A)==(over?over-1:0));
        }
        change_phials(A,-(int)stock);
        CHECK(!recovery.over && !stock);
    }
    CHECK(over_damage(17)==27 && over_damage(4)==6 && over_damage(0)==0);
    cap=5; mock_skill=0;
    FIELD(Word,A,CB_FORM)=1;
    FIELD(Word,A,SHIELD_CHARGE)=RED_SHIELD;
    FIELD(float,A,SHIELD_TIME)=1000;
    const unsigned edges[]={0,1,1,1,2,2,3,3,3,3,4,0};
    for (unsigned mot=656;mot<=659;mot++) {
        ex=(struct ExpansionState){.actor=A,.mot=mot};
        for (stock=0;stock<sizeof edges/sizeof *edges;stock++) {
            CHECK(full_axe_tier(A)==((mot==657||mot==658)?edges[stock]:0));
            CHECK(!pressure_blade_tier());
        }
        stock=10;
        ex.fired=true;
        CHECK(!full_axe_tier(A));
    }
    for (unsigned release=0;release<=132;release++) {
        ex=(struct ExpansionState){.actor=A,.mot=641};
        stock=cap=5;
        recovery.time=0;
        FIELD(Word,A,SWORD_GAUGE)=0;
        recovery.boosted=false;
        for(unsigned f=0;f<=release;f++){
            FIELD(uint16_t,A,HUNTER_HELD)=f<release;
            ex_charge(A,f<109 ? f : (f-109)%10);
        }
        unsigned spent=release<49?0:1+(release-49)/20;
        CHECK(ex.spent==spent && stock==5-spent);
        CHECK(pressure_blade_tier()==(spent+1)/2);
        FIELD(float,A,MAIN_FRAME)=1.f;
        CHECK((phial_selection(A)&15)==(spent ? spent+8 : 0));
        FIELD(float,A,MAIN_FRAME)=14.f;
        CHECK(!phial_selection(A));
        CHECK(cap==(spent==5?10:5));
        CHECK(cb_full_pressure_cue(true)==(spent==5));
        CHECK(!cb_full_pressure_cue(false));
        CHECK(recovery.boosted==(spent==5));
        CHECK(five_phial_active(A)==(spent==5) && !five_phial_active(A+128));
        CHECK(FIELD(Word,A,SWORD_GAUGE)==(spent==5?30:0));
        CHECK(recovery.time==(spent<2?0:spent==2?600:spent==3?1200:spent==4?2400:3600));
    }
    recovery.boost_left=0; CHECK(!five_phial_active(A));
    start_entry_boost(A);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==60 && recovery.entry_left==1800 && boost_routes_active(A));
    CHECK(!five_phial_active(A) && !boost_routes_active(A+128));
    FIELD(Word,A,SWORD_GAUGE)=80;
    start_entry_boost(A);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==100 && recovery.entry_left==1800);
    recovery.entry_left=0;
    CHECK(!boost_routes_active(A));
    FIELD(Word,A,SWORD_GAUGE)=0;
    commit_morph_boost(A);
    CHECK(!boost_routes_active(A) && !FIELD(Word,A,SWORD_GAUGE));
    morph_load_guard=true;
    commit_morph_boost(A);
    CHECK(!morph_boost_started);
    morph_boost_requested=true;
    commit_morph_boost(A);
    CHECK(boost_routes_active(A) && FIELD(Word,A,SWORD_GAUGE)==30);
    recovery.entry_left=1790;
    commit_morph_boost(A);
    CHECK(recovery.entry_left==1790 && FIELD(Word,A,SWORD_GAUGE)==30);
    recovery.entry_left=0;
    FIELD(Word,A,SWORD_GAUGE)=0;
    ex.jet_left=0;
    CHECK(!cb_full_pressure_cue(true));
    ex=(struct ExpansionState){.actor=A,.mot=641};
    stock=cap=5;
    FIELD(uint16_t,A,HUNTER_HELD)=1;
    for(unsigned f=0;f<=150;f++) ex_charge(A,f<109 ? f : (f-109)%10);
    CHECK(stock==5 && cap==5 && ex.spent==5);
    CHECK(!pressure_blade_tier());
    CHECK((phial_selection(A)&15)==5 && !phial_selection(A+128));
    stock=2; CHECK((phial_selection(A)&15)==2);
    stock=5;
    FIELD(float,A,SHIELD_TIME)=0;
    CHECK(!phial_selection(A));
    for(unsigned f=151;f<=240 && ex.mot==642;f++) ex_charge(A,(f-109)%10);
    CHECK(ex.mot==643 && !ex.spent && stock==5);
    CHECK(!pressure_blade_tier());
    sword_buff_actor=0; sword_buff_left=0;
    FIELD(float,A,SHIELD_TIME)=0;
    ex_play(A,643,0,0); ex_play(A,644,0,0);
    CHECK(!sword_buff_actor && !sword_buff_left);
    pressure_gain(A,0x2c60f8,0,30);
    pressure_gain(A,0x1722a8,40,0);
    pressure_gain(A+128,0x1722a8,0,30);
    FIELD(Word,A,CB_FORM)=0;
    pressure_gain(A,0x1722a8,0,30);
    CHECK(!FIELD(Word,A,SWORD_GAUGE) && recovery.gauge_fraction==0);
    FIELD(Word,A,CB_FORM)=1;
    FIELD(float,A,SHIELD_TIME)=100;
    recovery.time=0; recovery.enhanced=false;
    ex.spent=1;
    ex_play(A,643,0,0);
    CHECK(recovery.enhanced && !recovery.time && stock==4);
    pressure_gain(A,0x1722a8,0,18);
    pressure_gain(A,0x1721a4,18,27);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==2);
    recovery.time=3600;
    for(unsigned i=0;i<600;i++) passive(A,1);
    CHECK(recovery.time==3000);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==32);
    sword_buff_left=0;
    pressure_gain(A,0x1722a8,0,50);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==32);
    for(unsigned i=0;i<600;i++) passive(A,1);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==46);
    for(unsigned n=1;n<=10;n++){
        const struct SaedPhial *p=full_release_layout(n);
        CHECK(p[0].forward==330 && p[0].delay==(n==1?12:21));
        for(unsigned i=1;i<n;i++){
            CHECK(p[i].delay>p[i-1].delay && p[i].forward>p[i-1].forward);
            CHECK(p[i].forward<=690 && p[i].delay<=57);
            if(i+1<n) CHECK(i%2?p[i].side>0:p[i].side<0);
        }
        if(n>=5) CHECK(p[n-1].side==0 && p[n-1].delay==57);
    }
    return 0;
}
'''
with TemporaryDirectory(prefix="cb-pressure-") as temp:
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
    u.emu_start(0x10000,0x3fff0,count=12000000)
    rc=u.reg_read(UC_ARM_REG_R0)
    assert u.reg_read(UC_ARM_REG_PC)==0x3fff0 and not rc, (rc,src.splitlines()[rc-1] if rc<len(src.splitlines()) else "")
print("PASS ARM: overflow and spending at capacities 5..10, reload speeds, phial selection and fade, pressure release 0..132, full release reach tiers, red expiry, fifth pulse, gauge sources, red cap and 1..10 burst layouts, clash curves, saw and interruption")
