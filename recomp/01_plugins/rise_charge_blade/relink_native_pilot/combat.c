// Windows x64 and Android arm64 Runtime Mod. CB_RUNTIME_ONLY embeds the ARM gameplay image.
// The older paired pilot is built separately for comparison only.
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__ANDROID__) && defined(CB_RUNTIME_ONLY)
#define _GNU_SOURCE 1
#include <dlfcn.h>
#else
#error Unsupported Runtime Mod target
#endif
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include "mod_native.h"
#ifdef CB_RUNTIME_ONLY
typedef RmGuestFrame Cpu;
#else
#include "cpu.h"
#endif
#include "protocol.h"

#ifndef CB_RUNTIME_ONLY
typedef uint32_t (*Lookup)(const char *);
typedef uint32_t (*Register)(const char *, void (*)(Cpu *));
#endif
static const RmHostApi *host;
static uint32_t slot, stub;
static RmCallOriginFn origin;
static RmF32SetFn set_f32;
static RmGuestCallExFn invoke;
static RmGuestCallFpExFn invoke_fp;
static unsigned seen[10];

static int local_actor(uint32_t actor) {
    uint32_t mgr, local, type;
    return actor && !host->guest_read_u32(host,0x1a85b58,&mgr) && mgr &&
        !host->guest_read_u32(host,mgr+0x1c,&local) && local==actor &&
        !host->guest_read_u32(host,actor,&type) && type==0x1950d20;
}

#ifdef CB_RUNTIME_ONLY
#include "standalone/platform.h"
#include "standalone/re_effects.inc"
#endif

static uint32_t decide(uint32_t op, uint32_t actor, uint32_t a, uint32_t b) {
    uint32_t energy;
    if (!host) return CB_UNHANDLED;
    // Root-motion sampling can run before the optional slope bank is bound.
    if (op==CB_TRACK && !actor) {
        uint32_t mgr;
        if (host->guest_read_u32(host,0x1a85b58,&mgr) || !mgr ||
            host->guest_read_u32(host,mgr+0x1c,&actor)) return CB_UNHANDLED;
    }
    if (!local_actor(actor)) return CB_UNHANDLED;
    switch (op) {
#ifdef CB_RUNTIME_ONLY
    case CB_SCENE_DRAW: return cb_play_efx(host,a,b);
    case CB_RIM_DRAW: return cb_rim_efx(host,actor,a,b);
#ifdef CB_TRACE_SCENE
    case CB_AUDIT_DRAW:{
        CbEffectAudit counts;
        if(!a || host->guest_read_bytes(host,a,&counts,sizeof counts))return 0;
        char msg[212];
        snprintf(msg,sizeof msg,"[rise-cb] CB34 scene=%u skipped=%u forbidden=%u water=%u lens=%u tint_mask=%u glint_mask=%u banks=%u deferred=%u",
            counts.accepted,counts.skipped,counts.blocked,counts.water,counts.lens,counts.masked,counts.glints,b,counts.deferred);
        host->log(host,1,msg);
        return 1;
    }
    case CB_AUDIT_SHELL:{
        char msg[115];
        snprintf(msg,sizeof msg,"[rise-cb] CB34 masked shell=%x row=%u attached=%u",a,b&65535u,b>>16);
        host->log(host,1,msg);
        return 1;
    }
    case CB_AUDIT_RIM:{
        char msg[105];
        snprintf(msg,sizeof msg,"[rise-cb] CB34 shield %s model=%x",b==1?"start":b==2?"fade end":"hidden",a);
        host->log(host,1,msg);
        return 1;
    }
#endif
#endif
    case CB_GAIN:
    case CB_TIER:
        if (host->guest_read_u32(host,actor+0x2780,&energy)) return CB_UNHANDLED;
        if (op==CB_TIER) return energy>=46 ? 35 : energy>=30 ? 3 : 36;
        if (energy>=100) return energy;
        energy=energy>70 ? 100 : energy+30;
        if (host->guest_write_u32(host,actor+0x2780,energy)) return CB_UNHANDLED;
        return energy;
    case CB_LOAD: return a ? (b ? 10 : 5) : (b ? 5 : 3);
    case CB_OVER: return a<b ? a : b;
    case CB_AUTO:
    case CB_TICK: {
        union { uint32_t bits; float value; } step={a}, state={b};
        if (!isfinite(step.value) || !isfinite(state.value) ||
            step.value<0 || step.value>3600) return CB_UNHANDLED;
        if (op==CB_TICK) {
            state.value-=step.value;
            return state.bits;
        }
        if (state.value<0 || state.value>=1 ||
            host->guest_read_u32(host,actor+0x2780,&energy)) return CB_UNHANDLED;
        if (energy>=46) return b;
        state.value+=step.value*.05f;
        unsigned n=(unsigned)(state.value+.0001f);
        if (n) {
            state.value-=n;
            if (state.value<0) state.value=0;
            if (host->guest_write_u32(host,actor+0x2780,energy+n>46 ? 46 : energy+n))
                return CB_UNHANDLED;
        }
        return state.bits;
    }
    case CB_RAY: {
        uint32_t words[9];
        if (!invoke || host->guest_read_bytes(host,a,words,sizeof words) ||
            words[1]!=actor || words[7] || words[8]) return CB_UNHANDLED;
        RmGuestArg args[9]={0};
        for (int i=0;i<9;i++) {
            args[i].kind=RM_GUEST_U32;
            args[i].value.u32=words[i];
        }
        RmGuestCall call={sizeof call,1,0x382ee4,9,args,0,0};
        if (invoke(host,&call)) return CB_UNHANDLED;
        return call.r0==1;
    }
    case CB_TRACK: {
        float frame;
        if (!invoke_fp || host->guest_read_bytes(host,a+16,&frame,4)) return CB_UNHANDLED;
        RmGuestArg args[2]={{.kind=RM_GUEST_U32,.value.u32=a},
                            {.kind=RM_GUEST_F32,.value.f32=frame}};
        RmGuestCall call={sizeof call,1,0xcfe6d4,2,args,0,0};
        RmGuestFpResult out={.size=sizeof out,.version=1,.kind=RM_GUEST_F32,.count=4};
        if (invoke_fp(host,&call,&out) || host->guest_write_bytes(host,a+20,out.values.f32,16))
            return CB_UNHANDLED;
        return 1;
    }
    case CB_AXE: {
        unsigned weapon=b&0xffff;
        /* Match boost_axe_branch: sustained X+A must keep A eligible. */
        int carry=(b&0x10000) && !(b&0x20000) && !(a&weapon);
        return a & (0x20 | ((carry || (b&0x40000)) ? 0x100 : 0));
    }
    default: return CB_UNHANDLED;
    }
}

static void dispatch_cb(Cpu *cpu) {
    uint32_t op=cpu->r[0], a=cpu->r[2], b=cpu->r[3];
    cpu->r[0]=decide(op,cpu->r[1],a,b);
    if (!host || op<1 || op>9) return;
    char msg[128];
    if (++seen[op]<=8 || op==CB_GAIN) {
        snprintf(msg,sizeof msg,"op=%u count=%u inputs=%u,%u result=%u",op,seen[op],a,b,cpu->r[0]);
        host->log(host,1,msg);
    }
}

// Direct hook on the original game function. The pilot NRO skips its
// vtable detour only when this callback and the origin export are available.
static int pressure_bound;
static void pressure(RmCallHandle *call,const RmHostApi *api,void *user) {
    (void)user;
    RmCallOrigin o={.size=sizeof o,.version=RM_CALL_ORIGIN_VERSION};
    uint32_t actor, before, after;
    int eligible=pressure_bound && !api->call_arg(api,call,0,&actor) && local_actor(actor) &&
        !origin(api,call,&o) && (o.entry_lr==0x3721a4 || o.entry_lr==0x3722a8) &&
        !api->guest_read_u32(api,actor+0x2780,&before);
    if (api->call_next(api,call) || !eligible ||
        api->guest_read_u32(api,actor+0x2780,&after) || after<=before || after>100) return;
    uint32_t state[5], owner, buff, form;
    uint8_t enhanced;
    float left, remainder;
    if (api->guest_read_bytes(api,slot+12,state,sizeof state) ||
        api->guest_read_u32(api,state[0],&owner) || owner!=actor ||
        api->guest_read_bytes(api,state[1],&enhanced,1) ||
        api->guest_read_u32(api,state[2],&buff) ||
        api->guest_read_bytes(api,state[3],&left,4) ||
        api->guest_read_bytes(api,state[4],&remainder,4) ||
        api->guest_read_u32(api,actor+0x3328,&form)) return;
    uint32_t bonus=0;
    if (enhanced && form && buff==actor && left>0 && after<100 && remainder>=0 && remainder<1) {
        float gain=remainder+(after-before)*.1f;
        bonus=(uint32_t)(gain+.0001f);
        float fraction=gain-bonus;
        if (fraction<0) fraction=0;
        if (bonus>100-after) bonus=100-after;
        if (api->guest_write_bytes(api,state[4],&fraction,4)) return;
        if (bonus && api->guest_write_u32(api,actor+0x2780,after+bonus)) {
            api->guest_write_bytes(api,state[4],&remainder,4);
            return;
        }
    }
    char msg[128];
    snprintf(msg,sizeof msg,"pressure lr=%08x before=%u after=%u enhanced=%u bonus=%u",
             o.entry_lr,before,after,enhanced,bonus);
    api->log(api,1,msg);
}

// The existing Forge detour remains the fallback when this hook passes
// through. Only short-circuit shells whose live setup matches our NRO ring.
static void phial_time(RmCallHandle *call,const RmHostApi *api,void *user) {
    (void)user;
    uint32_t shell,index,type,setup,table[4];
    uint8_t live;
    if (api->call_arg(api,call,1,&index) || index>=3 ||
        api->call_arg(api,call,0,&shell) || !shell ||
        api->guest_read_u32(api,shell,&type) || type!=0x1962f4c ||
        api->guest_read_bytes(api,shell+5,&live,1) || !live ||
        api->guest_read_u32(api,shell+0x136c,&setup) ||
        api->guest_read_bytes(api,slot+32,table,sizeof table) || !table[0] ||
        table[1]>128 || table[2]!=20 || table[3]!=10) goto original;
    uint32_t rows[128][5];
    if (api->guest_read_bytes(api,table[0],rows,table[1]*20)) goto original;
    for (unsigned i=0;i<table[1];i++) {
        if (rows[i][0]!=shell || rows[i][1]!=setup) continue;
        RmF32 result={sizeof result,1,RM_FP_RESULT,0,index==2 ? (float)table[3] : 0.f};
        if (set_f32(api,call,&result)) break;
        static unsigned logged,full_logged;
        unsigned full_row=rows[i][3]>>16;
        if (full_row && index==2 && full_logged++<16) {
            char msg[96];
            snprintf(msg,sizeof msg,"Full Release row=%u active=%u",full_row,table[3]);
            api->log(api,1,msg);
        }
        if (logged++<12) {
            char msg[96];
            snprintf(msg,sizeof msg,"phial phase=%u frames=%.0f",index,result.value);
            api->log(api,1,msg);
        }
        return;
    }
original:
    api->call_next(api,call);
}

#ifdef CB_RUNTIME_ONLY
#include "standalone/adapter.inc"
#else
RM_NATIVE_EXPORT int rmod_init(const RmHostApi *api) {
    if (!api || api->version!=17 || api->size!=992) return -1;
    HMODULE exe=GetModuleHandleW(NULL);
    Lookup lookup=(Lookup)GetProcAddress(exe,"loader_find_symbol");
    Register reg=(Register)GetProcAddress(exe,"hle_register");
    origin=(RmCallOriginFn)GetProcAddress(exe,"rm_native_call_origin");
    invoke=(RmGuestCallExFn)GetProcAddress(exe,"rm_native_guest_call_ex");
    invoke_fp=(RmGuestCallFpExFn)GetProcAddress(exe,"rm_native_guest_call_fp_ex");
    if (!lookup || !reg) return -1;
    slot=lookup("cb_relink_v1");
    uint32_t tag, prior;
    if (!slot || api->guest_read_u32(api,slot,&tag) || tag!=CB_LINK_TAG ||
        api->guest_read_u32(api,slot+4,&prior) || prior) return -1;
    char name[80];
    snprintf(name,sizeof name,"cb_relink_v1_%p",(void *)dispatch_cb);
    stub=reg(name,dispatch_cb);
    if (!stub || api->guest_write_u32(api,slot+4,stub)) return -1;
    host=api;
    host->log(host,1,"combat adapter bound");
    int handle;
    uint32_t target;
    set_f32=(RmF32SetFn)GetProcAddress(exe,"rm_native_call_f32_set");
    if (set_f32 && !api->hook_add_addr(api,0x6a3164,RM_HOOK_AROUND,0,phial_time,NULL,0,&handle))
        api->log(api,1,"phial timer ready");
    if (origin && !api->guest_read_u32(api,0x1950d20+0x474,&target) && target==0x4a309c &&
        !api->hook_add_addr(api,target,RM_HOOK_AROUND,0,pressure,NULL,0,&handle) &&
        !api->guest_write_u32(api,slot+8,1)) {
        pressure_bound=1;
        api->log(api,1,"pressure direct");
    }
    return 0;
}

RM_NATIVE_EXPORT void rmod_shutdown(void) {
    uint32_t current;
    if (host && !host->guest_read_u32(host,slot+4,&current) && current==stub)
        host->guest_write_u32(host,slot+4,0);
    if (host) host->guest_write_u32(host,slot+8,0);
    host=NULL;
}
#endif
