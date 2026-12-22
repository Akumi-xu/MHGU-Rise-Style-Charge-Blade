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
       HUNTER_HELD=20,BUTTON_X=1,RED_SHIELD=2,NO_ART_SLOT=0,SWORD_BUFF_LENGTH=60 };
static struct { Word actor; float time,gauge_fraction; bool boosted; } recovery;
struct CommandChord { unsigned x; };
static struct { unsigned end; } mount_clips[1];
static Word sword_buff_actor,stock,cap;
static float sword_buff_left;
#define cb_power_time(t) (t)
#define ex_slot(m) 0
#define contains_motion_set(...) true
#define play_blade_motion_blended(...) true
#define request_action(...) ((void)0)
#define ex_close_hit(...) ((void)0)
#define set_blade_form(a,v) (FIELD(Word,a,CB_FORM)=(v))
#define expansion_count(a) stock
#define change_phials(a,n) (stock+=(n))
#define expansion_set_capacity(a,t) (cap=(t)?10:5)
#define play_blade_rumble(...) ((void)0)
#define blade_exit_due(a,f,e) ((f)+1.001f>=(e))
#define CHECK(x) if(!(x))return __LINE__
''' + '\n'.join([
    'static '+function('expansion.inc','struct ExpansionState {')+' ex;',
    function('sword.inc','static bool expansion_red('),
    function('expansion.inc','static bool ex_play('),
    function('expansion.inc','static void ex_gauge('),
    function('expansion.inc','static void ex_charge('),
    function('pressure_gain.inc','static void pressure_gain('),
    function('native_charge.inc','static bool cb_full_pressure_cue('),
]) + r'''
__attribute__((section(".entry"))) int run(void) {
    recovery.actor=A;
    FIELD(Word,A,CB_FORM)=1;
    FIELD(Word,A,SHIELD_CHARGE)=RED_SHIELD;
    FIELD(float,A,SHIELD_TIME)=1000;
    for (unsigned release=0;release<=132;release++) {
        ex=(struct ExpansionState){.actor=A,.mot=641};
        stock=cap=5;
        recovery.time=0;
        recovery.boosted=false;
        for(unsigned f=0;f<=release;f++){
            FIELD(uint16_t,A,HUNTER_HELD)=f<release;
            ex_charge(A,f<109 ? f : (f-109)%10);
        }
        unsigned spent=release<49?0:1+(release-49)/20;
        CHECK(ex.spent==spent && stock==5-spent);
        CHECK(cap==(spent==5?10:5));
        CHECK(cb_full_pressure_cue(true)==(spent==5));
        CHECK(!cb_full_pressure_cue(false));
        CHECK(recovery.boosted==(spent==5));
        CHECK(recovery.time==(spent<2?0:spent==2?600:spent==3?1200:spent==4?2400:3600));
    }
    ex.jet_left=0;
    CHECK(!cb_full_pressure_cue(true));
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
    pressure_gain(A,0x1722a8,0,18);
    pressure_gain(A,0x1721a4,18,27);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==2);
    for(unsigned i=0;i<600;i++) ex_gauge(A,.05f);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==32);
    recovery.time=0;
    pressure_gain(A,0x1722a8,0,50);
    CHECK(FIELD(Word,A,SWORD_GAUGE)==32);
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
    u.emu_start(0x10000,0x3fff0,count=4000000)
    rc=u.reg_read(UC_ARM_REG_R0)
    assert u.reg_read(UC_ARM_REG_PC)==0x3fff0 and not rc, (rc,src.splitlines()[rc-1] if rc<len(src.splitlines()) else "")
print("PASS ARM: pressure release 0..132, red expiry, fifth pulse, gauge sources and fractions")
