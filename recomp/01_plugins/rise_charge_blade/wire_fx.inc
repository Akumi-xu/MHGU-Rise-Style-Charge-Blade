/* CB-only visuals are RE scenes. Only water and CPP refraction use
   separate private GU PELs. The shared traversal and scroll bank is global. */
enum { WATER_LENS_UID=0x3e75, CPP_LENS_UID=16503 };
static Word wire_manager,wire_handle,lens_handle,cpp_lens_resource;
static struct CbLensBank { Word archive; bool failed; } cb_lenses[2];
#ifdef CB_TRACE_SCENE
static CbEffectAudit cb_audit;
#endif
static void (*native_wirebug_draw)(Word, Word, Word, Word);
static void (*native_wirebug_glow_draw)(Word, Word, Word, Word);
#if defined(RISE_CB_TRACE_FEEDBACK) || defined(CB_TRACE_REFRACTION)
static Call native_textured_scene_sampler, native_untextured_scene_sampler;
static bool traced_textured_water, traced_untextured_water;

static Word trace_textured_scene_sampler(Word queue, Word context, Word packet, Word args)
{
    Word result = native_textured_scene_sampler(queue, context, packet, args);
    if (!traced_textured_water && (FIELD(Word, packet, 4) & 0x200001u) == 0x200001u) {
        traced_textured_water = true;
        if ((FIELD(Word, context, 0x4110) & 0xfff)==2026)
            forge_log(1,"[rise-cb] textured distortion program 2026");
        else forge_log(1, "[rise-cb] textured distortion program %u texture slot %u",
            FIELD(Word, context, 0x4110) & 0xfff, FIELD(uint16_t, packet, 2) & 0x3ff);
    }
    return result;
}

static Word trace_untextured_scene_sampler(Word queue, Word context, Word packet, Word mode)
{
    Word result = native_untextured_scene_sampler(queue, context, packet, mode);
    if (!traced_untextured_water && mode == 12) {
        traced_untextured_water = true;
        forge_log(1, "[rise-cb] secondary distortion program %u texture slot %u",
            FIELD(Word, context, 0x4110) & 0xfff, FIELD(uint16_t, packet, 2) & 0x3ff);
    }
    return result;
}
#endif

static bool wire_path_matches(Word object, const char *path)
{
    const char *stored = (const char *)(uintptr_t)(object + 8);
    for (unsigned i = 0; i < 64; ++i) {
        char c = stored[i] == '\\' ? '/' : stored[i];
        if (c != path[i]) return false;
        if (!c) return true;
    }
    return false;
}

#include "../rise_shared_wire/runtime.inc"
#define wire_resource shared_effect[SW_WIREBUG]
#define wire_hang_resource shared_effect[SW_WIREBUG_HANG]
#define wire_glow_resource shared_effect[SW_WIREBUG_GLOW]
#define wire_hang_glow_resource shared_effect[SW_WIREBUG_HANG_GLOW]

static Word cb_lens_bank(unsigned index,Word manager)
{
    const char *name=index?"arc/forge/rise_cb_line":"arc/forge/rise_cb_wire";
    const char *pel_name=index?"effect/pel/pl/rise_cb_line":"effect/pel/pl/rise_cb_wire";
    const char *image=index?"effect/rise_cb/sb_refract":"effect/rise_cb/saed_element_2";
    struct CbLensBank *bank=cb_lenses+index;
    if (bank->failed || !manager || FIELD(Word, base, 0x188a0d4)!=manager ||
        FIELD(Word, manager, 0)!=base+0x1731534) return 0;
    if (!bank->archive) {
        Word resources = FIELD(Word, base, 0x2126a64);
        if (!resources) return 0;
        typedef Word (*Load)(Word, Word, const char *, unsigned);
        Load load = (Load)(uintptr_t)FIELD(Word, FIELD(Word, resources, 0), 0x30);
        bank->archive=load(resources,base+0x2124df0,name,1);
        if (!bank->archive) { bank->failed=true; return 0; }
    }
    unsigned flags=FIELD(uint8_t,bank->archive,0x50);
    if (flags&0x50) { bank->failed=true; return 0; }
    if (!(flags&1)) return 0;
    Word objects=FIELD(Word,bank->archive,0x64);
    unsigned count=FIELD(Word,bank->archive,0x68);
    if (!objects || !count) return 0;
    Word pel=0,resource=0;
    if (count==4) for (unsigned i=0;i<count;i++) {
        Word object=FIELD(Word,objects,4*i);
        if (!object) return 0;
        unsigned child=FIELD(uint8_t,object,0x50);
        if (child&0x50) { bank->failed=true; return 0; }
        if (!(child&1)) return 0;
        if (FIELD(Word,object,0)==base+0x175261c && wire_path_matches(object,pel_name)) pel=object;
        if (wire_path_matches(object,image)) resource=object;
    }
    if (!pel || !resource) {
        forge_log(2,index?"[rise-cb] skipped unmatched CPP bank":"[rise-cb] skipped unmatched water bank");
        bank->failed=true;
        return 0;
    }
    Word handle=call(0x3268d8,manager,pel,0,0);
    if (!handle || FIELD(Word,handle,4)>=FIELD(Word,manager,0x5c)) {
        bank->failed=true;
        return 0;
    }
    if (index) cpp_lens_resource=resource;
    forge_log(1,index?"[rise-cb] refraction only CPP (4 members)":"[rise-cb] refraction only water (4 members)");
    return handle;
}

static bool travel_wire_is_skill(void);
static Word emit_blade_pel(Word actor, Word handle, const float point[3], unsigned uid)
{
    if (!handle) return 0;
    if (handle==shared_handle && uid==SW_UID_WIREBUG_GLOW && travel_wire_is_skill()) {
#ifdef CB_TRACE_SCENE
        ++cb_audit.blocked;
#endif
        return 0;
    }
    if (handle!=shared_handle) {
        bool water=handle==wire_handle && uid==WATER_LENS_UID;
        bool lens=handle==lens_handle && uid==CPP_LENS_UID;
#ifdef CB_TRACE_SCENE
        cb_audit.blocked+=!(water||lens);
        cb_audit.water+=water;
        cb_audit.lens+=lens;
#endif
        if (!water && !lens) return 0;
    }
    if (!point && FIELD(Word,actor,0xfd4)!=actor) return 0;
    uint8_t storage[0x110] __attribute__((aligned(16)));
    Word request = (Word)(uintptr_t)storage;
    call(0x40b10, request, 0, 0, 0);
    FIELD(Word, request, 8) = 2;
    /* Match LS stock_body_emit for the scroll and Redirection requests. */
    bool pose = handle == shared_handle && uid >= SW_UID_AIKI;
    if (point) FIELD(Word, request, 20) |= pose ? 3u : 1u;
    if (pose)
        for (unsigned i=0; i<3; ++i) FIELD(float,request,48+4*i)=0.f;
    if (point) {
        for (unsigned i = 0; i < 3; ++i) FIELD(float, request, 32 + 4 * i) = point[i];
        FIELD(Word, request, 44) = 0;
    } else {
        /* Resolve the PEL joint through the hunter's parent interface. */
        FIELD(Word,request,0x1c)|=2;
        FIELD(Word,request,0xd0)=actor+0xfd0;
    }
    typedef Word (*Spawn)(Word, Word, Word, Word, Word, Word);
    Spawn spawn = (Spawn)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x138);
    Word proof = spawn(actor, handle, point ? 2 : 1, uid, request, FIELD(Word, actor, 0x3310));
    call(0x40b50, request, 0, 0, 0);
    return proof;
}

static Word emit_group2_fx(Word actor, Word handle, const float point[3], unsigned uid)
{
    return emit_blade_pel(actor,handle,point,uid);
}

static bool is_wirebug_effect(Word effect)
{
    if (!effect) return false;
    Word resource = FIELD(Word, effect, 0xf4);
    return resource && (resource == wire_resource || resource == wire_hang_resource);
}

static bool wirebug_child_matches(Word effect, Word resource)
{
    return resource && effect && FIELD(Word, effect, 0) == base + 0x17317dc &&
        FIELD(Word, effect, 0xf4) == resource;
}

static Word wirebug_child(Word proof, Word resource)
{
    /* The PEL instance is uMHEffectCore and owns a uMHProofEffect child. */
    if (!proof || FIELD(Word, proof, 0) != base + 0x1731578) return 0;
    Word effect = FIELD(Word, proof, 0x150);
    return wirebug_child_matches(effect, resource) ? effect : 0;
}

static void finish_wirebug_child(Word effect, Word resource)
{
    if (wire_manager != FIELD(Word, base, 0x18509e8)) return;
    if (!wirebug_child_matches(effect, resource)) return;
    /* uEffect::Finish closes the native generators before their full lifetime. */
    Word finish = FIELD(Word, FIELD(Word, effect, 0), 0x70);
    if (finish == base + 0x9bd2d4) call(0x9bd2d4, effect, 0, 0, 0);
}

static void finish_hanging_wirebug(Word effect)
{
    finish_wirebug_child(effect, wire_hang_resource);
}


/* The original gameplay result never depends on scene acceptance. */
static Word cb_scene_result(Word actor,const CbSceneRequest *request)
{
    Word cameras=FIELD(Word,base,0x184d750);
    Word view=cameras?FIELD(Word,cameras,0x54):0;
    Word result=cb_relink_v1[8] && view && FIELD(Word,view,0x85c)==actor ?
        cb_native(CB_SCENE_DRAW,actor,(Word)(uintptr_t)request,view) : 0;
#ifdef CB_TRACE_SCENE
    cb_audit.accepted+=result==1;
    cb_audit.deferred+=result==CB_SCENE_DEFERRED;
    cb_audit.skipped+=result!=1 && result!=CB_SCENE_DEFERRED;
#endif
    return result;
}
static bool cb_scene(Word actor,const CbSceneRequest *request)
{
    Word result=cb_scene_result(actor,request);
    return result==1 || result==CB_SCENE_DEFERRED;
}
#include "pin_fx.inc"
#include "pin_burst.inc"
#include "cpp_quads.inc"
#include "charge_fx.inc"
#include "body_feedback.inc"
#include "travel_wire.inc"
static bool travel_wire_is_skill(void){return travel_wire.kind&&!common_travel(travel_wire.kind);}
/* Program 160 belongs to PlayerHunterWireObj, not the weapon. Keep
   the GU bug model, but delegate only these three skill lines to it.
   A field cast, wirefall and hanging never enter this path. */
static bool cb_travel_scene;
static void cb_travel_update(Word actor){
    static struct {
        Word actor,manager;
        unsigned area,seed;
        enum TravelWireKind kind;
        float last,hand[3],point[3];
    } prev;
    enum TravelWireKind kind=travel_wire.kind;
    bool skill=actor&&kind&&!common_travel(kind);
    bool same=actor&&prev.actor==actor&&prev.manager==travel_wire.manager&&prev.area==travel_wire.area;
    bool carry=same&&skill&&prev.kind==kind&&travel_wire.age+.01f>=prev.last;
    if(same&&!kind&&prev.kind&&cb_travel_scene&&prev.last>=WIRE_FLY_DURATION&&
        (FIELD(uint8_t,actor,DRAWN)&1)){
        /* Finish uses the last valid world segment, not the next
           attack's equipment sockets. Never leave a persistent line. */
        CbWeaponRequest cut=cb_at(CB_SCENE_DETACH,prev.kind,prev.point,next_effect_seed(),0);
        for(unsigned k=0;k<3;k++)cut.scene.attach[k]=prev.hand[k];
        cb_emit_at(actor,&cut,48.f);
    }
    cb_travel_scene=false;
    prev.kind=WIRE_NONE;
    if(!skill)return;
    Word wrist=pin_joint_matrix(actor,travel_wire.wrist);
    if(!wrist)return;
    if(!carry)prev.seed=next_effect_seed();
    prev.actor=actor;prev.manager=travel_wire.manager;prev.area=travel_wire.area;
    prev.kind=kind;prev.last=travel_wire.age;
    CbWeaponRequest p=cb_at(CB_SCENE_TRAVEL,kind,travel_wire.point,prev.seed,prev.last);
    for(unsigned k=0;k<3;k++){
        prev.hand[k]=p.scene.attach[k]=FIELD(float,wrist,48+4*k);
        prev.point[k]=p.scene.center[k];
        p.axis[0][k]=travel_wire.start[k];
        p.axis[1][k]=travel_wire.end[k];
    }
    cb_travel_scene=cb_weapon_request(actor,&p);
}
static struct {
    Word actor, manager, resource, proof, effect;
    unsigned area;
    enum TravelWireKind kind;
} wirebug_glow;

static Word wirebug_glow_child(void)
{
    if (wirebug_glow.manager != shared_manager || shared_manager != FIELD(Word, base, 0x18509e8)) return 0;
    if (wirebug_glow.proof) {
        Word child = wirebug_child(wirebug_glow.proof, wirebug_glow.resource);
        if (child) {
            wirebug_glow.effect = child;
            wirebug_glow.proof = 0;
        }
    }
    return wirebug_glow.effect;
}

static void update_wirebug_glow(Word actor)
{
    enum TravelWireKind next = actor ? travel_wire.kind : WIRE_NONE;
    if (wirebug_glow.actor != actor || wirebug_glow.manager != travel_wire.manager ||
        wirebug_glow.area != travel_wire.area || wirebug_glow.kind != next) {
        if (wirebug_glow.manager == travel_wire.manager && wirebug_glow.area == travel_wire.area)
            finish_wirebug_child(wirebug_glow_child(), wirebug_glow.resource);
        wirebug_glow.actor = actor;
        wirebug_glow.manager = travel_wire.manager;
        wirebug_glow.area = travel_wire.area;
        wirebug_glow.kind = next;
        wirebug_glow.resource = wirebug_glow.proof = wirebug_glow.effect = 0;
    }
    /* Keep the selected GU insect mesh. Skill light and powder are
       owned by the 160 provider, even when that scene is unavailable. */
    if (!next || !common_travel(next) || !native_wirebug_glow_draw || wirebug_glow.resource ||
        shared_manager != wirebug_glow.manager || !shared_handle) return;
    bool hanging = next == WIRE_HANG;
    if (!hanging && travel_wire.age < WIRE_FLY_DURATION) return;
    Word resource = hanging ? wire_hang_glow_resource : wire_glow_resource;
    if (!resource) return;
    wirebug_glow.proof = emit_group2_fx(actor, shared_handle, travel_wire.point, hanging ? SW_UID_WIREBUG_HANG_GLOW : SW_UID_WIREBUG_GLOW);
    if (wirebug_glow.proof) {
        wirebug_glow.resource = resource;
        forge_log(1, "[rise-cb] %s wirebug glow at %.1f", travel_specs[next].name, (double)travel_wire.age);
    }
}

static void draw_wirebug_glow(Word generator, Word render, Word pass, Word output)
{
    Word effect = FIELD(Word, generator, 8);
    Word resource = effect ? FIELD(Word, effect, 0xf4) : 0;
    float mark[3];
    const float *point = 0;
    Word scaled_particle = 0;
    float guard_scale[2] = {1.f, 1.f};
    float original_scale[2][3];
    if (resource && resource==cpp_lens_resource) {
        if (!cpp_lens_position(effect,mark,guard_scale)) return;
        point=mark;
    } else if (wirebug_glow.kind == travel_wire.kind && wirebug_child_matches(effect, wirebug_glow.resource) &&
            wirebug_glow_child() == effect) {
        point = travel_wire.point;
    }
    if (point) {
        Word particle = FIELD(Word, generator, 0xb0);
        if (particle) {
            /* Like the model generator, the native billboard interpolates two
               position samples. Keep both at the shared world-space endpoint. */
            for (unsigned sample = 0; sample < 2; ++sample)
                for (unsigned i = 0; i < 3; ++i)
                    FIELD(float, particle, 0x20 + 16 * sample + 4 * i) = point[i];
            if (guard_scale[0]!=1.f && FIELD(uint8_t,generator,0x46)==0) {
                scaled_particle=particle;
                for (unsigned sample=0;sample<2;++sample) {
                    unsigned at=0x70+16*sample;
                    original_scale[sample][0]=FIELD(float,particle,at);
                    original_scale[sample][1]=FIELD(float,particle,at+8);
                    original_scale[sample][2]=FIELD(float,particle,at+4);
                    FIELD(float,particle,at)*=guard_scale[0];
                    FIELD(float,particle,at+8)*=guard_scale[1];
                }
            }
        }
    }
    native_wirebug_glow_draw(generator, render, pass, output);
    if (scaled_particle) {
        for (unsigned sample = 0; sample < 2; ++sample) {
            unsigned at = 0x70 + 16 * sample;
            FIELD(float, scaled_particle, at) = original_scale[sample][0];
            FIELD(float, scaled_particle, at + 4) = original_scale[sample][2];
            FIELD(float, scaled_particle, at + 8) = original_scale[sample][1];
        }
    }
}


#include "../../06_tools/sunbreak_fx/native.inc"
static Call native_pel;
static struct SbNativeInstance cpp_guard;
static Word cpp_guard_pel(Word proof,Word pts,Word group,Word unused)
{
    /* The collision queue sets up the core a tick BEFORE guard_contact.
       Observe the initialized core and let GU process the original PTS. */
    if (counter_actor && group==2 && proof && counter_phase==HOLD_GUARD) {
        Word uid=FIELD(Word,proof,0x1b4);
        if ((uid==20 || uid==21) && counter_window(counter_actor) &&
            sb_native_owner(proof,counter_actor))
            cpp_guard=(struct SbNativeInstance){FIELD(Word,base,0x18509e8),counter_actor,counter_serial,proof,uid,0};
    }
    return native_pel(proof,pts,group,unused);
}

static Word cb_visual_owner;
static bool cb_replaces_weapon(Word effect)
{
    if (!effect || !cb_visual_owner) return false;
    Word weapon=FIELD(Word,effect,0x30), r=FIELD(Word,effect,0xf4);
    if (weapon && r && weapon==FIELD(Word,cb_visual_owner,0x23a0) &&
        FIELD(Word,weapon,0x30)==cb_visual_owner &&
        (wire_path_matches(r,"effect/pl/w14/w14_006") || wire_path_matches(r,"effect/pl/w14/w14_005"))) {
#ifdef CB_TRACE_SCENE
        ++cb_audit.glints;
#endif
        return true;
    }
    if (cb_visual_owner!=counter_actor || counter_phase!=COUNTER_SUCCESS ||
        FIELD(uint16_t,counter_actor,MAIN_MOTION)!=0x500+COUNTER_SUCCESS_SLOT) return false;
    float frame=FIELD(float,counter_actor,MAIN_FRAME);
    if (frame<40.f && cpp_guard.proof) {
        bool first=!cpp_guard.child;
        if (sb_native_child(&cpp_guard,counter_actor,counter_serial,effect,"effect/cm/cm103_000",frame<=4.f)) {
            if (first) forge_log(1,"[rise-cb] CPP local GU guard visual masked");
            return true;
        }
    }
    return false;
}
static void draw_wirebug(Word generator, Word render, Word pass, Word unused)
{
    Word effect = FIELD(Word, generator, 8);
    if (cb_replaces_weapon(effect)) return;
    if (effect && shared_effect[SW_AIKI] && FIELD(Word,effect,0xf4) == shared_effect[SW_AIKI]) {
        if (!draw_ls_aiki(generator)) return;
    } else if (is_wirebug_effect(effect)) {
        if (travel_wire_effect() != effect) return;
        Word particle = FIELD(Word, generator, 0xb0);
        if (!particle) return;
        if (!travel_wire.drawn) {
            travel_wire.drawn = true;
            forge_log(1, "[rise-cb] %s wirebug model draw at %.1f",
                travel_specs[travel_wire.kind].name, (double)travel_wire.age);
        }
        uint16_t heading = common_travel(travel_wire.kind) && travel_wire.actor ?
            FIELD(uint16_t,travel_wire.actor,HEADING) : travel_wire.heading;
        float yaw = (int16_t)heading * (3.14159265f / 32768.f);
        float roll = 0.18f * hopper_sine((uint16_t)(travel_wire.age * 5900.f));
        for (unsigned sample = 0; sample < 2; ++sample) {
            unsigned next = sample * 16;
            /* Model interpolation reads world position, Euler angles,
             * offsets and scale from the native type-5 particle samples. */
            for (unsigned i = 0; i < 3; ++i) {
                FIELD(float, particle, 0x20 + next + 4 * i) = travel_wire.point[i];
                FIELD(float, particle, 0x80 + next + 4 * i) = 0.f;
                FIELD(float, particle, 0xd0 + next + 4 * i) = 2.f;
            }
            FIELD(float, particle, 0x40 + 4 * sample) = 1.f;
            FIELD(float, particle, 0x60 + next) = 0.f;
            FIELD(float, particle, 0x64 + next) = yaw;
            FIELD(float, particle, 0x68 + next) = roll;
        }
    }
    native_wirebug_draw(generator, render, pass, unused);
}
static void update_wire_fx(Word actor)
{
    cb_visual_owner=actor;
    Word manager=FIELD(Word,base,0x18509e8);
    if (manager!=wire_manager) {
        wire_handle=lens_handle=cpp_lens_resource=0;
        wire_manager=manager;
    }
    if (actor) {
        load_shared_wire();
        if (!wire_handle) wire_handle=cb_lens_bank(0,manager);
        if (!lens_handle) lens_handle=cb_lens_bank(1,manager);
    }
    update_ls_scroll(actor);
    update_travel_wire(actor);
    cb_tick_effects(actor);
    cb_travel_update(actor);
    update_wirebug_glow(actor);
    update_charge_glows(actor);
    update_attached_phial_buildup(actor);
    update_phial_visuals(actor);
    update_pin_bursts(actor);
    if (actor && cb_guard.actor==actor && cb_guard.flash_pending) {
        cb_guard.flash_pending=false;
        cb_at_cog(actor,CB_CUE_GUARD,62.f);
    }
#ifdef CB_TRACE_SCENE
    static unsigned ticks;
    if (actor && !(ticks++%60))
        cb_native(CB_AUDIT_DRAW,actor,(Word)(uintptr_t)&cb_audit,(!!wire_handle)|((!!lens_handle)<<1));
#endif
}

/* A renderer may already be chained by the SDK. Verify the two original
   instructions beyond Forge's jump before forwarding foreign effects. */
static bool cb_renderer(Word offset, Word first, Word second, Word third, Word fourth)
{
    return morph_weapon_entry(offset, first, second) &&
        FIELD(Word, base, offset+8) == third && FIELD(Word, base, offset+12) == fourth;
}

static void install_wire_fx(void)
{
#if defined(RISE_CB_TRACE_FEEDBACK) || defined(CB_TRACE_REFRACTION)
    unsigned textured = 0xbb2b0c, secondary = 0xbb4dd8;
    if (morph_weapon_entry(textured, 0xe92d4ff0u, 0xe5927004u))
        forge_hook_create((void *)(uintptr_t)(base + textured), (void *)trace_textured_scene_sampler,
            (void **)&native_textured_scene_sampler);
    if (morph_weapon_entry(secondary, 0xe92d4ff0u, 0xe28db01cu))
        forge_hook_create((void *)(uintptr_t)(base + secondary), (void *)trace_untextured_scene_sampler,
            (void **)&native_untextured_scene_sampler);
#endif
#ifdef CB_RUNTIME_ONLY
    if (morph_weapon_entry(0x42f08,0xe92d4ff0u,0xe24dd01cu))
        forge_hook_create((void *)(uintptr_t)(base+0x42f08),(void *)cpp_guard_pel,(void **)&native_pel);
#endif
    unsigned address = 0xa956d8;
    if (cb_renderer(address,0xe5d03046,0xe353001e,0x0a000002,0xe3530005))
        forge_hook_create((void *)(uintptr_t)(base + address), (void *)draw_wirebug, (void **)&native_wirebug_draw);
    unsigned sprite = 0xa7b580;
    if (cb_renderer(sprite,0xe5d03046,0xe3530018,0xca000004,0xe3530000))
        forge_hook_create((void *)(uintptr_t)(base + sprite), (void *)draw_wirebug_glow,
            (void **)&native_wirebug_glow_draw);
}
