"""Run the ground-input C handlers with synthetic GU samples on ARM Unicorn.
From gumod after enter.ps1: python -B 01_plugins/rise_charge_blade/input_link_test.py
No game, staged assets or NRO are required. Actions, arts and physics are stubbed.
"""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_SP

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def section(module, start="", stop=""):
    text = (HERE / f"{module}.inc").read_text(encoding="utf-8")
    pos = text.index(start)
    return text[pos:text.index(stop, pos) if stop else None]


def function(module, start):
    body = section(module, start)
    return body[:body.index("\n}") + 2]


def build_test():
    return "\n".join([
        r"""
#include <stdint.h>
#include <stdbool.h>
typedef uint32_t Word, Call;
static uint8_t mem[0x4000];
#define FIELD(type, actor, offset) (*(type *)(mem + ((offset)==0x2126764 ? 4 : (offset))))
static unsigned out, weapon;
static bool capture, slides, reload_thrust, reload_expansion;
enum { ROLL_STAMINA=0x13e0, STICK_MAGNITUDE=0x1410, HEADING=0xfec,
       MORPH_PRESSURE, MORPH_ED2_NORMAL, MORPH_ED2_COUNTER, SILK_READY, PHYSICS_MODE=0x2505,
       SHIELD_CHARGE=0x3344, RED_SHIELD=2 };
struct HunterArtAction { unsigned action; };
#define forge_log(...) ((void)0)
static unsigned weapon_button(void) { return weapon; }
#define weapon_commands_suppressed(a) capture
#define book_slide_enabled(a) slides
#define weapon_action_sample(e) false
#define sheathe_requested(a) false
#define blade_sheathe_action(a) 161
#define scroll_waits_for_face(a,s) false
#define scroll_selects_normal_morph(a) false
#define scroll_chord(a,b) false
#define current_skill(i) 0
#define radial_owns_input(a) false
#define buffer_hunter_art(a,s) ((void)0)
#define prepare_hunter_art(a,s,r) false
#define perform_hunter_art(a,r) ((void)0)
#define commit_sword_art(a) false
#define pressure_follow(a,c) false
#define close_sword_hit(a) ((void)0)
#define close_morph_hit(a) ((void)0)
#define close_axe_hit(a) ((void)0)
#define set_blade_form(a,f) ((void)0)
#define request_action(a,g,n) (out=(g)*1000+(n))
#define request_rise_roll(a,d) (out=100000+(uint16_t)(d))
#define finish_sword(a,g,n) request_action(a,g,n)
#define finish_morph(a,g,n) request_action(a,g,n)
#define finish_axe(a,g,n) request_action(a,g,n)
#define start_combo_morph(a,n,s) request_action(a,16,n)
#define next_sword(a,m) (out=100+(m))
#define next_sword_at_blended(a,m,...) next_sword(a,m)
#define next_axe_turning(a,m,h) (out=200+(m))
#define next_axe_at_blended(a,m,...) (out=200+(m))
#define face_heading(a,h) (FIELD(uint16_t,a,HEADING)=(h))
#define input_heading(a) 0
#define roll_follow_sword(a,m) next_sword(a,m)
#define roll_follow_axe(a,m) (out=200+(m))
#define load_x_follow(a,held) stage_load(a,(held)?PRESSURE_START:LOAD_TO_UP)
#define stage_load(a,p) ((out=300+(p)),true)
#define contains_motion_set(a,s,c) true
#define stage_release(a,s) ((out=400+(s)),true)
#define release_active(a) true
#define is_action(...) true
#define play_blade_rumble(...) ((void)0)
#define update_release_hits(...) ((void)0)
#define update_release_recovery(...) ((void)0)
#define step_blade_entry_turn(...) ((void)0)
#define charge_ground_shield(...) ((void)0)
/* No extension motion bank or animation player in this fixture. Record
   input decisions but never simulate loading a missing animation. */
#define expansion_enabled(a) reload_expansion
#define book_reload_thrust(a) reload_thrust
#define cb_passive_step(a) 1.f
/* No quick-load animation or gauge transaction in this input fixture. */
#define update_saed_reload(a,f) ((void)0)
#define expansion_start(a,m) ((out=500+(m)),true)
#define expansion_aed_input(a,f) false
#define expansion_step(a,h) false
#define expansion_move(a,from,f,d) false
#define arm_guard_link(a,p) ((void)0)
#define can_rise_roll(a) (!FIELD(uint8_t,a,PHYSICS_MODE))
static unsigned roll_actor;
""",
        section("counter", "enum {", '#include "rumble.inc"'),
        "#define cb_segment_step(actor) 1.f",
        section("counter", "static bool blade_exit_due", "static bool is_action"),
        section("cb_skills", "enum { CB_RELEASE_COMMIT", "static enum CbDischargePhase"),
        section("counter", "static bool weapon_pressed", "static bool sheathe_requested"),
        section("counter", "enum { BLADE_ENTRY_TURN_FRAMES", "static void step_blade_entry_turn"),
        section("counter", "struct CommandChord {", "static struct CommandChord counter_success_chord"),
        section("advance", "static uint16_t action_input_heading_from", "static void face_heading"),
        section("expansion", "static unsigned ex_direction_from", "static bool expansion_step"),
        section("expansion_phials", stop="static void grant_boost_energy"),
        function("expansion_phials", "static unsigned expansion_count("),
        section("sword", stop="static bool emit_sword_charge_flash"),
        function("sword", "static bool expansion_red("),
        section("load", stop="static bool contains_load_motions"),
        section("sword", "static bool in_input_window", "static void buffer_hunter_art"),
        section("sword", "static enum SwordMove sword_slide_move", "static bool update_sword("),
        section("release", stop="/* ChargeAxeShell003"),
        section("release", "static int16_t release_turn_from", "static void charge_ground_shield"),
        section("release", "static bool update_ground_release"),
        section("axe", stop="static bool contains_saw_motions"),
        r"""
static void follow_axe(Word a, const struct AxeTransition *t) {
    if (t->target == AXE_RELEASE)
        follow_ground_release(a, axe_move == AXE_ELEMENT_TWO ? RELEASE_ED2_CUE : RELEASE_AXE_CUE, axe_release_turn);
    else out=200+t->target;
}
""",
        section("axe", "static bool forward_attack_heading", "static bool update_axe("),
        function("load", "static bool update_loading_commands("),
        section("morph", stop="static bool contains_morph_motions"),
        section("morph", "static void buffer_morph_recoil", "static Word update_morph_recoil"),
        section("morph", "static void read_morph_commands", "static bool bind_morph"),
        section("roll_follow", stop="static enum RollDraw"),
        section("roll_follow", "static bool roll_input_open", "static void roll_follow_sword"),
        section("roll_follow", "static bool commit_roll_follow", "static void update_sheathed_roll"),
        CASES,
    ])


CASES = r"""
#define CHECK(condition) do { if (!(condition)) return __LINE__; ++checks; } while(0)
enum { X=BUTTON_X, A=BUTTON_A, B=BUTTON_B };
static void pad(unsigned fresh, unsigned held, int angle) {
    FIELD(uint16_t,1,HUNTER_PRESSED)=fresh;
    FIELD(uint16_t,1,HUNTER_HELD)=held;
    FIELD(uint16_t,1,STICK_MAGNITUDE)=angle?100:0;
    FIELD(uint16_t,1,0x140c)=0x4000+angle;
}
static void sword(float frame, unsigned edge, unsigned held, int angle) {
    const struct SwordMotion *m=&sword_motions[sword_move];
    pad(edge,held,angle);
    read_sword_commands(1,m,frame);
    commit_sword_command(1,m,frame);
}
static void reset(enum SwordMove move) {
    out=0; capture=false; slides=true;
    recovery=(typeof(recovery)){0};
    gp_full_hold=saed_load_hold=saed_chord_age=0.f;
    FIELD(Word,1,SHIELD_CHARGE)=0; FIELD(float,1,SHIELD_TIME)=0;
    sword_move=move; sword_buffer=0; sword_link=(struct InputLink){0};
    roll_commands=0; roll_link=(struct InputLink){0}; roll_art=NO_ART_SLOT;
    load_buffer=0; load_link=(struct InputLink){0}; load_phase=LOAD_NORMAL; load_action=35;
    axe_commands=0; axe_link=(struct InputLink){0};
    morph_buffer=0; morph_link=(struct InputLink){0};
    FIELD(float,1,0x1c)=1; FIELD(float,1,0x68)=1;
    FIELD(float,1,ROLL_STAMINA)=150;
}
unsigned replay(void) {
    unsigned checks=0;
    FIELD(Word,1,4)=1; FIELD(Word,1,0x2540)=1;
    for (unsigned split=0;split<=1;++split) {
        weapon=split?HUNTER_WEAPON_R:HUNTER_R;
        reset(SWORD_RUSH);
        sword(34,A,A,0); sword(39,0,A,0); sword(43,0,A,0);
        CHECK(!out && !sword_buffer);
        sword(44,0,A,0); CHECK(out==100+SWORD_CHARGE_START);
        reset(SWORD_RUSH);
        sword(30,0,A,0); sword(44,0,0,0); CHECK(!out);
        sword(45,0,X|A,0); sword(46,0,A|weapon,0); CHECK(!out);
        sword(47,0,A,16384); CHECK(!out);
        sword(48,0,A,0); CHECK(out==100+SWORD_CHARGE_START);
        reset(SWORD_RUSH); slides=false;
        sword(44,0,A,16384); CHECK(out==100+SWORD_CHARGE_START);
        reset(SWORD_RUSH); capture=true;
        sword(44,0,A,0); CHECK(!out);
        capture=false; sword(81,0,A,0); CHECK(!out);
        reset(SWORD_RUSH);
        sword(44,A,A,0); CHECK(!out);
        sword(46,X,X|A,0); CHECK(out==100+SWORD_TO_SHIELD);
        reset(SWORD_RUSH);
        sword(44,B,B|A,0); CHECK(out==100000);
        reset(SWORD_VERTICAL);
        sword(36,0,A,0); CHECK(!out);
        for (unsigned reverse=0;reverse<=1;++reverse) {
            unsigned first=reverse?A:X, second=reverse?X:A;
            reset(SWORD_VERTICAL);
            sword(17,first,first,0);
            CHECK(!sword_buffer && !sword_link.chord.first);
            sword(20,first,first,0);
            sword(21,0,0,0);
            sword(22,second,second,0);
            CHECK(sword_buffer==(1u<<SWORD_COMBO) && !out);
            sword(36,0,0,0);
            CHECK(out==100+SWORD_TO_SHIELD);
            reset(SWORD_SHIELD);
            sword(30,first,first,0);
            sword(31,0,0,0);
            sword(32,second,second,-16384);
            sword(40,0,0,0);
            CHECK(out==400+RELEASE_SWORD_CUE && (int16_t)release_aim==-RELEASE_TURN_LIMIT);
            for (unsigned load=0;load<=1;++load) {
                unsigned face=load?A:X;
                reset(SWORD_VERTICAL);
                sword(25,reverse?weapon:face,reverse?weapon:face,0);
                sword(26,0,0,0);
                sword(27,reverse?face:weapon,reverse?face:weapon,0);
                FIELD(Word,1,SWORD_GAUGE)=load?46:0;
                sword(36,0,0,0);
                CHECK(out==16000+(load?35:MORPH_TO_AXE));
                reset(SWORD_VERTICAL);
                const struct RollFollowWindows *w=&roll_follows[true][1];
                for (unsigned i=18;i<=28;++i) {
                    unsigned edge=i==19?(reverse?weapon:face):i==22?(reverse?face:weapon):0;
                    pad(edge,edge,0);
                    read_roll_commands(1,w,i,true);
                    commit_roll_follow(1,w,i,true);
                }
                CHECK(out==16000+(load?35:MORPH_TO_AXE));
            }
            reset(SWORD_VERTICAL);
            for (unsigned i=40;i<=50;++i) {
                unsigned edge=i==41?first:i==44?second:0;
                pad(edge,edge,0);
                update_loading_commands(1,i);
            }
            CHECK(out==300+LOAD_TO_SHIELD);
            reset(SWORD_VERTICAL);
            axe_move=AXE_DOWN;
            for (unsigned i=40;i<=50;++i) {
                unsigned edge=i==41?first:i==45?second:0;
                pad(edge,edge,edge==second?12000:0);
                read_axe_commands(1,&axe_motions[axe_move],i);
                commit_axe_command(1,&axe_motions[axe_move],i);
            }
            CHECK(out==400+RELEASE_AXE_CUE && release_aim==RELEASE_TURN_LIMIT);
            for (unsigned form=0;form<=1;++form) {
                reset(SWORD_VERTICAL);
                float start=form?126:150;
                for (int i=-8;i<=0;++i) {
                    unsigned edge=i==-6?first:i==-3?second:0;
                    pad(edge,edge,0);
                    read_morph_commands(1,form,start+i,start);
                    commit_morph_command(1,form,start+i,start);
                }
                CHECK(out==(form?100+SWORD_SHIELD:400+RELEASE_AXE_CUE));
            }
            reset(SWORD_VERTICAL);
            morph_recoil=(typeof(morph_recoil)){.reaction=3,.counter=true};
            for (unsigned i=30;i<=33;++i) {
                unsigned edge=i==30?first:i==33?second:0;
                pad(edge,edge,0); buffer_morph_recoil(1,i,30); commit_morph_recoil(1,i);
                if (i<33) CHECK(!out);
            }
            CHECK(out==400+RELEASE_SWORD_CUE && release_counter_morph);
        }
    }
    reset(SWORD_VERTICAL);
    FIELD(float,1,0x1c)=0;
    sword(25,X,X,0);
    for (int i=1;i<5;++i) sword(25,0,0,0);
    sword(25,A,A,0);
    CHECK(sword_buffer==(1u<<SWORD_COMBO) && !out);
    reset(SWORD_VERTICAL);
    FIELD(float,1,0x1c)=0;
    sword(25,X,X,0);
    for (int i=1;i<6;++i) sword(25,0,0,0);
    sword(25,A,A,0);
    CHECK(!(sword_buffer&(1u<<SWORD_COMBO)) && !out);
    reset(SWORD_VERTICAL);
    for (int i=0;i<5;++i) { sword(36+i,i%2?0:X,i%2?0:X,0); CHECK(!out); }
    sword(41,0,0,0); CHECK(out==100+SWORD_UP);
    reset(SWORD_VERTICAL);
    for (int i=20;i<=36;++i) {
        unsigned edge=i==20 || i==35 ? X : 0;
        sword(i,edge,edge,0);
    }
    CHECK(out==100+SWORD_UP);
    reset(SWORD_VERTICAL);
    sword(36,weapon,weapon,0); sword(37,0,0,0);
    CHECK(!out);
    sword(38,X,X,0); CHECK(out==16000+MORPH_TO_AXE);
    reset(SWORD_VERTICAL);
    for (int i=40;i<=50;++i) {
        unsigned edge=i==40 || i==49 ? X : 0;
        pad(edge,edge,0);
        update_loading_commands(1,i);
    }
    CHECK(out==300+LOAD_TO_UP);
    for (unsigned thrust=0;thrust<2;++thrust) {
        reset(SWORD_VERTICAL);
        reload_expansion=true;
        reload_thrust=thrust;
        for(unsigned i=40;i<=50;++i) {
            pad(i==40?X|A:0,X|A,0);
            update_loading_commands(1,i);
        }
        CHECK(out==(thrust?300+LOAD_TO_SHIELD:400+RELEASE_WINDUP));
    }
    reload_thrust=reload_expansion=false;
    reset(SWORD_SHIELD);
    sword(30,A,A,16384); sword(31,0,0,0); sword(32,weapon|X,weapon|X,0); sword(40,0,0,0);
    CHECK(out==100+SWORD_SLIDE_LEFT);
    reset(SWORD_SHIELD);
    sword(30,A|weapon,A|weapon,0); sword(31,0,0,0); sword(32,weapon|X,weapon|X,0); sword(40,0,0,0);
    CHECK(out==16035);
    reset(SWORD_VERTICAL);
    sword(26,X,X,0); capture=true; sword(27,0,0,0); capture=false; sword(36,0,0,0);
    CHECK(!out);
    reset(SWORD_VERTICAL);
    sword(24,B,B,-16384); sword(36,0,0,0);
    CHECK(out==100000+(uint16_t)-16384);
    reset(SWORD_VERTICAL);
    sword(24,B,B,-16384); FIELD(float,1,ROLL_STAMINA)=149; sword(36,0,0,0);
    CHECK(!out);
    reset(SWORD_VERTICAL);
    pad(B,B,16384); update_loading_commands(1,41); pad(0,0,0); update_loading_commands(1,50);
    CHECK(out==100000+16384);
    reset(SWORD_VERTICAL);
    const struct RollFollowWindows *w=&roll_follows[true][1];
    pad(0,A,16384); read_roll_commands(1,w,19,true);
    CHECK(!roll_commands);
    pad(A,A,16384); read_roll_commands(1,w,20,true);
    for (int i=21;i<=28;++i) { pad(0,A,-16384); read_roll_commands(1,w,i,true); }
    commit_roll_follow(1,w,28,true);
    CHECK(out==100+SWORD_SLIDE_LEFT);
    reset(SWORD_VERTICAL); slides=false;
    pad(A,A,16384); read_roll_commands(1,w,19,true);
    CHECK(roll_commands==(1u<<ROLL_A));
    for (int i=0;i<4;++i) {
        reset(SWORD_VERTICAL); release_stage=RELEASE_SAED; release_facing=0;
        FIELD(float,1,MAIN_FRAME)=i==0?20.5f:i==1?21.f:i==2?28.5f:29.f;
        pad(i<2?X:weapon,i<2?X:weapon,-32768); update_ground_release(1);
        CHECK(out==(i==0?400+RELEASE_AED:i==2?400+RELEASE_SHIELD_CUE:0));
    }
    /* Distinguish a continuous hold from a repeated tap or another command. */
    reset(SWORD_VERTICAL);
    for (int duration=11;duration<=13;duration++) {
        pad(X|A,X|A,0); sample_saed_hold(1,true);
        pad(0,X|A,0);
        for (int i=1;i<duration;i++) sample_saed_hold(1,false);
        pad(0,0,0); sample_saed_hold(1,false);
        CHECK((saed_load_hold>=12)==(duration>=12));
    }
    for (int cause=0;cause<4;cause++) {
        pad(X|A,X|A,0); sample_saed_hold(1,true);
        pad(cause==0?X:0,(X|A)|(cause==1?B:0)|(cause==2?weapon:0),0);
        capture=cause==3; sample_saed_hold(1,false); capture=false;
        pad(0,X|A,0);
        for (int i=0;i<20;i++) sample_saed_hold(1,false);
        CHECK(!saed_load_hold);
    }
    for (int length=11;length<=12;length++) {
        for (int f=0;f<length;f++) {
            pad(f?0:X|A,X|A,0);
            track_saed_chord(1,X|A,f?0:X|A,false);
            if (f>=4) sample_saed_hold(1,f==4);
        }
        CHECK((saed_load_hold>=12)==(length==12));
        track_saed_chord(1,0,0,false);
        CHECK(!saed_chord_age);
    }
    /* GP shortcut needs both an active Boost on this hunter and red shield.
       Neutral stick inherits the counter turn. Movement uses the live aim. */
    reset(SWORD_VERTICAL);
    pad(0,0,0);
    FIELD(Word,1,SHIELD_CHARGE)=RED_SHIELD;
    FIELD(float,1,SHIELD_TIME)=1.f;
    CHECK(!five_guard_release(1,900) && !out);
    recovery.actor=2; recovery.entry_left=1.f;
    CHECK(!five_guard_release(1,900) && !out);
    recovery.actor=1;
    FIELD(float,1,SHIELD_TIME)=0.f;
    CHECK(!five_guard_release(1,900) && !out);
    FIELD(float,1,SHIELD_TIME)=1.f;
    CHECK(five_guard_release(1,900) && out==400+RELEASE_SAED);
    CHECK(release_counter_morph && release_aim==(uint16_t)(release_facing+900));
    pad(0,0,16384);
    CHECK(five_guard_release(1,900) && release_aim!=(uint16_t)(release_facing+900));
    for (int step=1;step<=2;++step) {
        FIELD(float,1,0x1c)=FIELD(float,1,0x68)=step;
        for (int until=10;until<=14;until+=2) {
            pad(X|A,X|A,0);
            CHECK(five_guard_release(1,0));
            CHECK(!saed_load_hold);
            bool full=false;
            for (int f=step;f<18;f+=step) {
                pad(0,f<until ? X|A : X,0);
                if (gp_full_requested(1,f)) { CHECK(f+step==12); full=true; }
            }
            CHECK(full==(until>=12));
        }
    }
    /* A release, re-press, another command or a lost buff cannot revive
       the pending hold, even if X+A stays down afterwards. */
    for (int cause=0;cause<6;++cause) {
        FIELD(float,1,0x68)=1.f;
        FIELD(float,1,SHIELD_TIME)=1.f;
        recovery.entry_left=1.f;
        pad(X|A,X|A,0);
        CHECK(five_guard_release(1,0));
        if (cause==0) FIELD(float,1,SHIELD_TIME)=0.f;
        if (cause==1) recovery.entry_left=0.f;
        capture=cause==2;
        pad(cause==3 ? B : cause==4 ? X : 0,cause==5 ? A : X|A,0);
        CHECK(!gp_full_requested(1,1.f) && !gp_full_hold);
        capture=false;
    }
    return 0x80000000u|checks;
}
"""


def main():
    cc = os.environ.get("ARM_CC") or shutil.which("arm-none-eabi-gcc")
    if not cc:
        cc = next((ROOT / ".tools/arm-embedded-gcc").glob("*/bin/arm-none-eabi-gcc.exe"))
    source = build_test()
    vm = Uc(UC_ARCH_ARM, UC_MODE_ARM)
    vm.mem_map(0x10000, 0xf0000)
    with tempfile.NamedTemporaryFile(dir=ROOT / "02_build/latest", prefix="cbinput-", suffix=".elf",
                                     delete_on_close=False) as tmp:
        tmp.close()
        subprocess.run([cc, "-mcpu=cortex-a9", "-marm", "-mfloat-abi=soft", "-Os", "-ffreestanding",
                        "-fno-strict-aliasing", "-nostdlib", "-Wl,-e,replay,-Ttext=0x10000", "-I", HERE,
                        "-o", tmp.name, "-x", "c", "-", "-lgcc", "-lc"], check=True, input=source.encode())
        with open(tmp.name, "rb") as stream:
            elf = ELFFile(stream)
            start = elf.header.e_entry
            for segment in elf.iter_segments("PT_LOAD"):
                vm.mem_write(segment.header.p_vaddr, segment.data())
    vm.reg_write(UC_ARM_REG_SP, 0xffff0)
    vm.reg_write(UC_ARM_REG_LR, 0xf0000)
    vm.emu_start(start, 0xf0000, count=1_000_000)
    if vm.reg_read(UC_ARM_REG_PC) != 0xf0000:
        raise RuntimeError("ARM replay did not return")
    result = vm.reg_read(UC_ARM_REG_R0)
    if result < 0x80000000:
        raise AssertionError(f"replay line {result}: {source.splitlines()[result - 1]}")
    print(f"Ground input ARM replay passed {result & 0x7fffffff} assertions")


if __name__ == "__main__":
    main()
