// World-space mesh bursts with UV motion from the embedded material block.
#pragma once
#include "player.h"
typedef struct {
    uint32_t serial;
    bool valid[64];
    ReVec mount[64];
} ReMounts;
static inline const uint8_t *re_property(const ReLayer *layer,unsigned index) {
    const ReAttr *attr=re_record(layer,RE_MESH);
    if(!attr || attr->length<136)return NULL;
    ReCursor c={attr->data+132,attr->length-132};
    for(int i=0;i<3;i++)if(!re_block(&c,0,1))return NULL;
    const uint8_t *count=re_get(&c,4);
    if(!count || re_u(count)%32 || re_u(count)>c.left)return NULL;
    for(unsigned i=0;i<re_u(count);i+=32)
        if(re_u(c.p+i+4)==index)return c.p+i+16;
    return NULL;
}
static inline void re_crossed(ReDraw *d,const ReMesh *mesh,const ReTile *tile,const ReLayer *l,
                              ReVec anchor,float scale,ReParticle ev) {
    const uint8_t *b=re_field(l,RE_MESH),*shape=re_field(l,RE_SHAPE),*rot=re_field(l,RE_ROTATE);
    const uint8_t *pose=re_field(l,RE_TRANSFORM),*param=re_property(l,4),*offset=re_property(l,21);
    if(!mesh || !tile || !shape || !pose || !rot || !b || !param || !offset || !ev.fade)return;
    uint32_t seed=ev.seed;
    float az=6.2831853f*re_rand(&seed);
    ReVec center=re_mad(anchor,re_v3(pose),scale);
    center.x+=re_f(shape)*cosf(az)*scale;
    center.y+=re_lerp(re_f(shape+8),re_f(shape+12),re_rand(&seed))*scale;
    center.z+=re_f(shape+16)*sinf(az)*scale;
    float rx=re_range(&seed,b+64),ry=re_range(&seed,b+72),rz=re_range(&seed,b+80);
    ry+=re_series(re_f(rot+12),re_f(rot+36),ev.age);
    ReVec sine=re_vec(sinf(rx),sinf(ry),sinf(rz)),cosine=re_vec(cosf(rx),cosf(ry),cosf(rz));
    float size=scale*re_range(&seed,b+112);
    float scroll=re_f(offset+8);
    scroll=scroll-floorf(scroll)+re_f(param+4)*ev.age/60.f;
    ReVec rgb=re_sdr(re_rgb(re_u(b+4)),.56f);
    RmSceneVertexV1 points[512];
    float uv[512];
    for(unsigned j=0;j<mesh->n;j++) {
        const uint8_t *v=mesh->vertices+j*24;
        float u=.5f+re_f(v+12)*re_f(param+8);
        float t=scroll+re_f(v+16)*re_f(param+12);
        // The narrow crossed sheets are subpixel on GU. Widen along the
        // authored edges only. This leaves the centreline and depth intact.
        ReVec local=re_v3(v),mate=re_v3(mesh->vertices+24*mesh->opposite[j]);
        local=re_mad(local,re_mad(local,mate,-1),1.01f);
        ReVec p=re_mad(center,re_rotate(local,sine,cosine),size);
        uv[j]=re_unit(t);
        uint32_t color=re_color(rgb,ev.fade*(v[23]/255.f));
        points[j]=re_vertex(&d->view,p,tile,re_unit(u),re_unit(t),color);
    }
    for(unsigned j=0;j<mesh->count;j+=3){
        unsigned tri[3];
        float low=1,high=0;
        for(unsigned k=0;k<3;k++){
            const uint8_t *index=mesh->indices+2*(j+k);
            tri[k]=index[0]+256u*index[1];
            low=fminf(low,uv[tri[k]]);
            high=fmaxf(high,uv[tri[k]]);
        }
        if(high<=tile->v_min || low>=tile->v_max)continue;
        if(!re_room(d,3))return;
        for(unsigned k=0;k<3;k++)d->vertices[d->n++]=points[tri[k]];
    }
}
// Capture a new bone position only at birth. Closing the emitter stops new
// births but lets already spawned geometry settle in the world.
static inline bool re_mesh_burst(ReDraw *d,const ReClip *clip,ReMounts *state,const ReInstance *inst,bool emitting) {
    if(!inst->seed || state->serial!=inst->seed) {
        memset(state,0,sizeof *state);
        state->serial=inst->seed;
    }
    unsigned slot=0;
    for(unsigned i=0;i<clip->scene->n;i++){
        const ReLayer *l=clip->scene->layer+i;
        if(!(clip->layers&(UINT64_C(1)<<i)) || !re_field(l,RE_MESH) || re_field(l,RE_HIDDEN))continue;
        const ReMesh *mesh=re_geometry(clip->atlas,l);
        const ReTile *tile=re_lookup(clip->atlas,l,0);
        const uint8_t *sp=re_field(l,RE_SPAWN),*life=re_field(l,RE_LIFE);
        if (!sp || !life || !mesh || !tile || !re_property(l,4) || !re_property(l,21))return false;
        uint32_t seed=re_noise(inst->seed+(unsigned)l->id*4147u);
        float t=inst->age-re_frames(&seed,sp+44);
        for(unsigned j=0;j<re_u(sp+36);j++,slot++){
            if(slot>=64)return false;
            ReParticle ev=re_event(life,seed,j,t);
            t-=re_frames(&seed,sp+16);
            if(ev.fade<=0)continue;
            if(!state->valid[slot]){
                if(!emitting)continue;
                state->mount[slot]=inst->origin;
                state->valid[slot]=true;
            }
            re_crossed(d,mesh,tile,l,state->mount[slot],inst->scale,ev);
        }
    }
    return true;
}

static inline bool re_strain(ReDraw *d,const ReClip *clip,const ReVec *paths,unsigned count,unsigned steps,float t,float opacity) {
    for(unsigned i=0;i<clip->scene->n;i++){
        const ReLayer *l=clip->scene->layer+i;
        const uint8_t *b=re_field(l,RE_TETHER),*spawn=re_field(l,RE_SPAWN);
        if(!(clip->layers&(UINT64_C(1)<<i)) || !b || !spawn || re_field(l,RE_HIDDEN))continue;
        const ReTile *tile=re_lookup(clip->atlas,l,0);
        if(!tile || steps<2 || steps>32 || count>re_u(spawn))return false;
        if(t<re_u(spawn+44))return true;
        ReVec c=re_sdr(re_rgb(re_u(b+4)),.58f);
        float alpha[32];
        for(unsigned j=0;j<steps;j++)
            alpha[j]=opacity*(j==0 || j+1==steps?.55f:1.f);
        float haze[32];
        for(unsigned j=0;j<steps;j++)haze[j]=alpha[j]*.20f;
        for(unsigned k=0;k<count;k++){
            re_tape(d,paths+steps*k,haze,steps,32.f,re_mul(c,.65f),tile,0,1);
            re_tape(d,paths+steps*k,alpha,steps,11.5f,c,tile,0,1);
        }
        return true;
    }
    return false;
}
