// A missing API, rejected scene or incomplete mount skips the affected
// weapon layer. The private PEL banks contain only approved refractions.
#define RE_ATLAS_TILE_LIMIT 192
#include "../../../../06_tools/re_efx/wire.h"
#include "../../../../06_tools/re_efx/weapon_rim.h"
static ReWeaponRim shield_rim;
_Static_assert(sizeof(ReCamera)==0x3c && sizeof(CbSceneRequest)==44,"Scene ABI");

enum { RE_CHARGE, RE_FLASH, RE_PIN, RE_WIRE, RE_TETHER_FX, RE_IMPACT, RE_ELEMENT, RE_FILES, RE_INPUTS=RE_FILES+3 };
static struct {
    RmSceneAtlasFnV1 atlas;
    RmSceneSubmitFnV1 submit;
    void *data[RE_INPUTS];
    ReAtlas sheet;
    ReEfx fx[RE_FILES],pin_action;
    ReClip clip[RE_FILES];
    uint64_t slow[RE_FILES];
    ReParams pin_colors[2],burst_colors[6];
    ReClip burst[6];
    ReDraw draw;
    ReSceneSupport support;
    int center[3][2]; // alpha, plain additive, depth fade; independent flat/indexed formats
    ReMounts birth;
    bool ready,uploaded;
    unsigned logged,failed,reduced;
} cb_re;

#include "weapon_effects.inc"
#include "weapon_index.inc"
#include "ascendance_data.inc"

static void cb_free_efx(const RmHostApi *api){
    cba_free(api);
    cbx_clear();
    memset(&shield_rim,0,sizeof shield_rim);
    for(unsigned i=0;i<RE_INPUTS;i++)if(cb_re.data[i])api->asset_free(cb_re.data[i]);
    memset(&cb_re,0,sizeof cb_re);
}
static int cb_init_efx(const RmHostApi *api){
    static const char *files[RE_INPUTS]={
        "efx/charge.efx.2818730","efx/flash.efx.2818730","efx/pin.efx.2818730",
        "efx/guard.efx.2818730","efx/tether.efx.2818730",
        "efx/burst.efx.2818730","efx/element.efx.2818730",
        "efx/textures.rxa","efx/pin.epvcolors","efx/burst.epvcolors"};
    cb_re.atlas=(RmSceneAtlasFnV1)cb_lookup(api,"rm_native_scene_atlas_v1");
    cb_re.submit=(RmSceneSubmitFnV1)cb_lookup(api,"rm_native_scene_submit_v1");
    if(!cb_re.atlas || !cb_re.submit || !api->asset_read || !api->asset_free){
        api->log(api,1,"[rise-cb] EFX skipped (no textured scene API)");
        return 0;
    }
    const char *where="bind";
    for(unsigned i=0;i<RE_INPUTS;i++){
        int len=0;
        where=files[i];
        if(api->asset_read(api,files[i],&cb_re.data[i],&len) || len<1)goto fail;
        const uint8_t *raw=cb_re.data[i];
        if(i<RE_FILES){
            if(!re_read(cb_re.fx+i,raw,(size_t)len,RE_EFX_VERSION))goto fail;
        }else if(i==RE_FILES){
            if(!re_atlas(&cb_re.sheet,raw,(size_t)len))goto fail;
        }else if(i==RE_FILES+1){
            if(len!=24)goto fail;
            for(unsigned k=0;k<2;k++)for(unsigned j=0;j<2;j++){
                cb_re.pin_colors[k].key[j]=re_u(raw+4*j);
                cb_re.pin_colors[k].color[j]=re_u(raw+8+k*8+4*j);
            }
        }else if(len!=52)goto fail;
    }
    where="pin action";
    if(!re_child(&cb_re.pin_action,cb_re.fx+RE_PIN,0))goto fail;
    for(unsigned k=0;k<RE_FILES;k++){
        where=files[k];
        if(!re_bind(cb_re.clip+k,cb_re.fx+k,&cb_re.sheet,k==RE_CHARGE?0:-1,k==RE_PIN?&cb_re.pin_action:NULL))goto fail;
    }
    where="burst variants";
    for(unsigned k=0;k<6;k++){
        const uint8_t *row=(const uint8_t*)cb_re.data[RE_INPUTS-1]+8*k;
        if((!k && re_u(row)!=UINT32_MAX) || (k && re_u(row)>=5))goto fail;
        cb_re.burst_colors[k].key[0]=cb_re.pin_colors[0].key[0];
        cb_re.burst_colors[k].color[0]=re_u(row+4);
        if(!re_variant(cb_re.burst+k,cb_re.clip+(k?RE_ELEMENT:RE_IMPACT),k?(int)re_u(row):-1))goto fail;
    }
    // Surface-only flame is not part of the ground impact.
    uint32_t surface=re_u((const uint8_t*)cb_re.data[RE_INPUTS-1]+48);
    if(surface>=cb_re.fx[RE_ELEMENT].n ||
       !(cb_re.fx[RE_ELEMENT].group[re_u((const uint8_t*)cb_re.data[RE_INPUTS-1]+8)]&(UINT64_C(1)<<surface)))goto fail;
    cb_re.burst[1].layers&=~(UINT64_C(1)<<surface);
    for(unsigned k=RE_CHARGE;k<=RE_FLASH;k++){
        const ReEfx *fx=cb_re.clip[k].scene;
        for(unsigned i=0;i<fx->n;i++){
            const ReLayer *l=fx->layer+i;
            if(re_field(l,RE_NODES))cb_re.slow[k]|=UINT64_C(1)<<i;
        }
    }
    if(!cbx_load(api)){
        cbx_clear();
        api->log(api,1,"[rise-cb] optional weapon.cbe not active, P7 only");
    }
    if(cbx.ready)cba_load(api);
    cb_re.ready=true;
    api->log(api,1,"[rise-cb] EFX 2818730 loaded: charge group 0, success, pin + nested arc, guard, tether, bursts 510-515");
    return 1;
fail:
    api->log(api,2,"[rise-cb] EFX data unavailable, weapon scenes skipped");
    api->log(api,2,where);
    cb_free_efx(api);
    return 0;
}
static ReVec cb_point(const float p[3]){return re_vec(p[0],p[1],p[2]);}
#include "weapon_visibility.inc"
static inline bool cbx_broad(float area,float limit){
    return area>limit||cbx.filtered+area>1.48f;
}
static int cb_submit_scoped(const RmHostApi *api,ReDraw *d,unsigned flags,unsigned kind,float span,float edge_area,const uint64_t *hidden){
    if(d->overflow)return -2;
    bool prepared=cbx.ready&&(kind==CB_SCENE_ASCEND||kind==CB_SCENE_PHIAL);
    float area=prepared?cbx_prepare_visible(d,hidden):0.f;
    if(!d->n)return 0;
    if(d->n>cbx_space()&&!(kind==CB_SCENE_ASCEND&&cbx.indexed>0))return -2;
    // Relink blends before GU exposure. Leave headroom for additive overlaps.
    float exposure=kind==CB_SCENE_BURST?.51f:kind==CB_SCENE_PIN?.347f:kind==CB_SCENE_WIRE?.72f:
                   kind==CB_SCENE_TETHER?.74f:kind==CB_SCENE_STEAM?.155f:
                   kind==CB_SCENE_STANCE?.41f:kind==CB_SCENE_POWER?.395f:
                   kind==CB_SCENE_PROGRAM?.35f:.59f;
    if(!prepared)for(unsigned i=0;i<d->n;i++){
        uint32_t c=d->vertices[i].rgba;
        ReVec v=re_vec((c>>24)/255.f,((c>>16)&255)/255.f,((c>>8)&255)/255.f);
        d->vertices[i].rgba=re_color(re_mul(re_vec(v.x*v.x,v.y*v.y,v.z*v.z),exposure),(c&255)/255.f);
    }
    RmSceneBatchV1 batch={sizeof batch,RM_SCENE_VERSION_V1,flags,d->n,d->vertices};
    int before=cb_re.support.depth,edge=cb_re.support.edge;
    /* Request center fade for broad secondary passes at the original
       span. The host selects the actual path for the whole scene queue.
       Plain DEPTH_FADE alone does not imply single-sample rendering. */
    bool lean=edge_area>=0.f&&span>0.f&&(flags&RM_SCENE_ADDITIVE_V1)&&
              cbx_broad(area,edge_area);
    ReSceneSupport centre={before,-1};
    int rc=re_submit_scene(lean?&centre:&cb_re.support,api,lean?cbx_send_broad:cbx_send,&batch,span);
    if(!rc&&prepared){
        cbx.projected+=area;
        if(!lean&&span>0&&(flags&RM_SCENE_ADDITIVE_V1)&&cb_re.support.edge>0)
            cbx.filtered+=area;
    }
    cbx_record(cbx.source,d->n,rc);
    if(!edge && cb_re.support.edge>0)api->log(api,1,"[rise-cb] EFX depth edge request accepted");
    if(!before && cb_re.support.depth)
        api->log(api,1,cb_re.support.depth>0?"[rise-cb] EFX additive depth fade accepted":
                                            "[rise-cb] EFX additive depth fade unavailable, using standard scene");
    return rc;
}
static int cb_submit_efx(const RmHostApi *api,ReDraw *d,unsigned flags,unsigned kind,float span){
    return cb_submit_scoped(api,d,flags,kind,span,-1.f,NULL);
}
static void cb_draw_mark(ReDraw *d,const ReInstance *inst){
    re_play_layers(d,cb_re.clip+RE_PIN,inst,false);
    // PlayEmitter embeds a finite lightning clip. Trigger it when a mark
    // begins or stacks. The exact RE action trigger remains unverified.
    re_play_layers(d,cb_re.clip+RE_PIN,inst,true);
}
#include "weapon_draw.inc"


/* The scene queue may already contain a burst, insects or pins. Submit
   material passes last, against the active model and remaining budget.
   A renderer may support an indexed batch, or only a plain vertex batch. */
static int cb_draw_material(const RmHostApi *api,uint32_t actor,uint32_t model,
                            const CbRimRequest *p,const CbxRimSample *s,unsigned part){
    if(!model||!cbx_space()||cbx.rim_frame[part]==cbx.frame+1)return 0;
    cbx.rim_frame[part]=cbx.frame+1;
    const ReView *view=&cb_re.draw.view;
    int n=part==2?re_arm_rim(&shield_rim,api,cbx_rim_send,view,actor,model,s->color,
                             s->blur,s->intensity,s->blend,cbx_space()):
                  re_weapon_rim(&shield_rim,api,cbx_rim_send,view,actor,model,s->color,
                                s->blur,s->intensity,s->blend,cbx_space());
    if(n>0)cbx_record((unsigned)n,cbx.rim_indices,0);
    else if(n<0)cbx_record(0,0,n);
#ifdef CB_TRACE_SCENE
    unsigned key=1u<<(3*p->track+part);
    if((!(cbx.rim_seen&key)&&n)||!(cbx.frame%20)||p->age<=3.f||p->release>0.f||n<0){
        const uint8_t *row=cbx.rim[p->track];
        char msg[220];
        snprintf(msg,sizeof msg,"[rise-cb] CB34 %u:%u model=%x age=%.2f release=%.2f rgb=%.0f/%.0f/%.0f blur=%.2f strength=%.2f blend=%.5f path=%u vertices=%d part=%u",
                 re_u(row),re_u(row+4),model,p->age,p->release,s->color.x,s->color.y,s->color.z,
                 s->blur,s->intensity,s->blend,(unsigned)shield_rim.path,n,part);
        api->log(api,n<0?2:1,msg);
        if(n>0)cbx.rim_seen|=key;
    }
#else
    (void)p;
#endif
    return n>0;
}
static int cb_rim_efx(const RmHostApi *api,uint32_t actor,uint32_t address,uint32_t camera){
    if(!cb_re.ready||!cbx.ready||!actor||!address||!camera||camera>UINT32_MAX-0x6c||
       actor>UINT32_MAX-0x23a4||address>UINT32_MAX-sizeof(CbRimRequest)||!cbx_space())return 0;
    CbRimRequest p;
    ReCamera view;
    uint32_t model,owner;
    if(api->guest_read_bytes(api,address,&p,sizeof p)||p.track>=CBX_RIMS||
       !p.model||p.model>UINT32_MAX-0x30)return 0;
    const uint8_t *row=cbx.rim[p.track];
    unsigned mask=re_u(row+8),part=(mask&0x100)?0:1;
    if(api->guest_read_bytes(api,actor+(part?0x23a0:0x23a4),&model,sizeof model)||model!=p.model||
       api->guest_read_bytes(api,model+0x30,&owner,sizeof owner)||owner!=actor||
       api->guest_read_bytes(api,camera+0x30,&view,sizeof view)||!re_begin(&cb_re.draw,&view))return 0;
    CbxRimSample s;
    if(!cbx_rim_sample(row,p.age,p.release,&s)||s.blend<=0)return 0;
    int rendered=cb_draw_material(api,actor,model,&p,&s,part);
    uint32_t arm;
    if((mask&2u)&&!api->guest_read_bytes(api,actor+0x2388,&arm,sizeof arm)&&arm!=model)
        rendered|=cb_draw_material(api,actor,arm,&p,&s,2);
    return rendered;
}

static int cb_play_efx(const RmHostApi *api,uint32_t address,uint32_t camera){
    if(!cb_re.ready || !address || !camera || camera>UINT32_MAX-0x6c)return 0;
    CbSceneRequest p;
    ReCamera view;
    ReDraw *d=&cb_re.draw;
    if(api->guest_read_bytes(api,address,&p,sizeof p) ||
       api->guest_read_bytes(api,camera+0x30,&view,sizeof view) || !re_begin(d,&view) ||
       !(p.scale>0 && p.scale<=200 && p.age>=0 && p.age<4000))return 0;
    if(!cb_re.uploaded){
        const ReAtlas *a=&cb_re.sheet;
        RmSceneAtlasV1 atlas={sizeof atlas,RM_SCENE_VERSION_V1,a->w,a->h,4*a->w*a->h,a->pixels};
        if(cb_re.atlas(api,&atlas))return 0;
        cb_re.uploaded=true;
    }
    ReInstance inst={.origin=cb_point(p.center),.attached=cb_point(p.attach),.age=p.age,
                     .scale=p.scale,.seed=p.seed};
    if(p.kind>=CB_SCENE_PHIAL)return cbx_play(api,address,&p,d,inst);
    unsigned flags=RM_SCENE_TEXTURED_V1;
    float span=0;
    switch(p.kind){
    case CB_SCENE_CHARGE:
        for(int k=RE_CHARGE;k<=RE_FLASH;k++){
            ReClip bit=cb_re.clip[k];
            // The two engine families have distinct clocks at 60 Hz. Keep
            // the slower world nodes alive beyond the flash.
            bit.layers&=~cb_re.slow[k];
            ReInstance fast=inst;
            // Place the contact flash above the GU shield joint without
            // moving the slower 3-D debris away from the impact point.
            if(k==RE_FLASH){
                fast.origin.y+=.165f*inst.scale;
                fast.attached.y+=.165f*inst.scale;
            }
            fast.age=p.age*.9f;
            re_play_layers(d,&bit,&fast,false);
            bit.layers=cb_re.clip[k].layers&cb_re.slow[k];
            inst.age=p.age*.45f;
            re_play_layers(d,&bit,&inst,false);
        }
        break;
    case CB_SCENE_WIRE:
        if(!re_mesh_burst(d,cb_re.clip+RE_WIRE,&cb_re.birth,&inst,p.variant!=0))return 0;
        break;
    case CB_SCENE_TETHER:{
        ReVec paths[6*12];
        if(!p.variant || p.seed<1 || p.seed>6 || api->guest_read_bytes(api,p.variant,paths,p.seed*12*sizeof(ReVec)))return 0;
        if(!re_strain(d,cb_re.clip+RE_TETHER_FX,paths,p.seed,12,p.age,p.scale))return 0;
        break;
    }
    case CB_SCENE_BURST:
        if(p.variant>5)return 0;
        inst.params=cb_re.burst_colors[p.variant];
        inst.impulse=true;
        // The contact can be inside a rotating capsule. Move this visual
        // alone toward its near surface, bounded by re_visible_plane.
        // Projection compensation keeps the same apparent burst diameter.
        inst.origin=re_visible_plane(&d->view,inst.origin,1.5f*inst.scale,&inst.scale);
        inst.attached=inst.origin;
        // A thin initial flash opens into a deeper volume. Use one
        // thickness for the whole batch, including a compact retry.
        float open=re_smoothstep(inst.age*.1875f);
        span=re_depth_span(&d->view,inst.origin,(.792f+.301f*open)*inst.scale);
        flags|=RM_SCENE_ADDITIVE_V1;
        re_play_layers(d,cb_re.burst+p.variant,&inst,false);
        break;
    case CB_SCENE_PIN:
        inst.attached=inst.origin;
        inst.params=cb_re.pin_colors[p.variant!=0];
        flags|=RM_SCENE_ADDITIVE_V1;
        cb_draw_mark(d,&inst);
        break;
    default: return 0;
    }
    if(!d->n && !d->overflow)return 1; // timed gap or natural expiry
    int rc=cb_submit_efx(api,d,flags,p.kind,span);
    if(rc && (p.kind==CB_SCENE_PIN || p.kind==CB_SCENE_BURST)){
        // Rejection is atomic. Retry with the same event times and seed.
        // Drop the extra halo around each spark when bursts overlap.
        d->n=0;d->overflow=false;d->compact=true;
        if(p.kind==CB_SCENE_PIN)cb_draw_mark(d,&inst);
        else re_play_layers(d,cb_re.burst+p.variant,&inst,false);
        if(d->n)rc=cb_submit_efx(api,d,flags,p.kind,span);
        if(!rc && !cb_re.reduced++)api->log(api,1,"[rise-cb] EFX compact batch accepted");
    }
    unsigned bit=1u<<(p.kind*2+(p.variant!=0));
    if((rc && cb_re.failed++<3) || (!rc && !(cb_re.logged&bit))){
        char buf[180];
        snprintf(buf,sizeof buf,"[rise-cb] EFX scene kind=%u variant=%u age=%.2f scale=%.2f seed=%u vertices=%u rc=%d",
                 p.kind,p.kind==CB_SCENE_TETHER?0u:p.variant,p.age,p.scale,p.seed,d->n,rc);
        api->log(api,1,buf);
        if(!rc)cb_re.logged|=bit;
    }
    return rc==0;
}
