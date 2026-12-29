// Texture and camera utilities for mods using Relink's optional scene API.
// Only this header knows the host vertex format. All clocks are caller-owned.
#pragma once
#include "efx.h"
#include "mod_native.h"

// Keep builds with the original v17 SDK working. Optional scene
// extensions are resolved at runtime and do not change RmHostApi.
#ifndef RM_SCENE_VERSION_V1
#define RM_SCENE_VERSION_V1 1u
#define RM_SCENE_ADDITIVE_V1 1u
#define RM_SCENE_MAX_VERTICES_V1 6144u
typedef struct RmSceneVertexV1 { float clip[4],uv[2]; uint32_t rgba; } RmSceneVertexV1;
typedef struct RmSceneBatchV1 {
    uint32_t size,version,flags,count;
    const RmSceneVertexV1 *vertices;
} RmSceneBatchV1;
typedef int (*RmSceneSubmitFnV1)(const RmHostApi *,const RmSceneBatchV1 *);
#endif
#ifndef RM_SCENE_TEXTURED_V1
#define RM_SCENE_TEXTURED_V1 4u
#define RM_SCENE_MAX_SIDE_V1 2048u
typedef struct RmSceneAtlasV1 {
    uint32_t size,version,width,height,bytes;
    const uint8_t *rgba;
} RmSceneAtlasV1;
typedef int (*RmSceneAtlasFnV1)(const RmHostApi *,const RmSceneAtlasV1 *);
#endif
// Optional additive depth falloff. Hosts predating this flag reject the
// extended batch as a whole. The v17 dispatch table is unchanged.
#ifndef RM_SCENE_DEPTH_FADE_V1
#define RM_SCENE_DEPTH_FADE_V1 8u
typedef struct RmSceneDepthFadeV1 {
    RmSceneBatchV1 batch;
    float depth_span;
} RmSceneDepthFadeV1;
#endif
#ifndef RM_SCENE_SOFT_EDGE_V1
#define RM_SCENE_SOFT_EDGE_V1 16u
#endif
_Static_assert(sizeof(RmSceneDepthFadeV1)==32,"Expected depth extension layout");
_Static_assert(sizeof(RmSceneVertexV1)==28 && sizeof(RmSceneAtlasV1)==32 &&
               sizeof(RmSceneBatchV1)==24,"Expected x64/arm64 scene layout");

typedef struct {float x,y,z;} ReVec;
typedef struct {
    float far_z,near_z,aspect,fov;
    ReVec eye; float padding0;
    ReVec up; float padding1;
    ReVec target;
} ReCamera;
typedef struct {
    ReVec eye,x,y,z;
    float sx,sy,near_z,far_z;
} ReView;
typedef struct {
    float u,v,w,h;
    const uint8_t *row;
    float v_min,v_max; // transparent rows, including the bilinear footprint
} ReTile;
typedef struct {
    uint32_t n,count;
    const uint8_t *name,*vertices,*indices;
    uint16_t opposite[512]; // same V, opposite U, connected by an actual edge
} ReMesh;
#ifndef RE_ATLAS_TILE_LIMIT
#define RE_ATLAS_TILE_LIMIT 96
#endif
typedef struct {
    uint32_t w,h,n,m;
    const uint8_t *pixels;
    ReTile tiles[RE_ATLAS_TILE_LIMIT];
    ReMesh mesh[8];
} ReAtlas;
typedef struct {
    ReView view;
    unsigned n;
    bool overflow,compact;
    RmSceneVertexV1 vertices[RM_SCENE_MAX_VERTICES_V1];
} ReDraw;

static inline bool re_atlas(ReAtlas *out,const void *raw,size_t size) {
    ReCursor r={raw,size};
    const uint8_t *h=raw ? re_get(&r,20):NULL;
    if(!h || memcmp(h,"RXA1",4)) return false;
    unsigned w=re_u(h+4),height=re_u(h+8),n=re_u(h+12),m=re_u(h+16);
    if(!w || !height || w>RM_SCENE_MAX_SIDE_V1 || height>RM_SCENE_MAX_SIDE_V1 || !n || n>RE_ATLAS_TILE_LIMIT || m>8) return false;
    for(unsigned i=0;i<n;i++){
        const uint8_t *row=re_get(&r,120);
        if(!row || !row[0] || row[95]) return false;
        uint32_t x=re_u(row+104),y=re_u(row+108),tw=re_u(row+112),th=re_u(row+116);
        if(x>=w || y>=height || !tw || !th || tw>w-x || th>height-y) return false;
        out->tiles[i]=(ReTile){(x+.5f)/w,(y+.5f)/height,(tw-1.f)/w,(th-1.f)/height,row,0,1};
    }
    for(unsigned i=0;i<m;i++){
        const uint8_t *row=re_get(&r,104);
        if(!row || !row[0] || row[95]) return false;
        unsigned nv=re_u(row+96),nc=re_u(row+100);
        if(!nv || nv>512 || nc>2048 || !nc || nc%3) return false;
        ReMesh *mesh=out->mesh+i;
        *mesh=(ReMesh){nv,nc,row,re_get(&r,nv*24),NULL,{0}};
        mesh->indices=re_get(&r,nc*2);
        if(!mesh->vertices || !mesh->indices) return false;
        for(unsigned j=0;j<nc;j++)
            if ((unsigned)(mesh->indices[j*2]+256*mesh->indices[j*2+1])>=nv) return false;
        for(unsigned j=0;j<nv;j++)mesh->opposite[j]=(uint16_t)j;
        for(unsigned j=0;j<nc;j++){
            unsigned k=j%3==2?j-2:j+1;
            unsigned ia=mesh->indices[j*2]+256u*mesh->indices[j*2+1];
            unsigned ib=mesh->indices[k*2]+256u*mesh->indices[k*2+1];
            const uint8_t *a=mesh->vertices+24*ia,*b=mesh->vertices+24*ib;
            if(re_f(a+12)==-re_f(b+12) && re_f(a+16)==re_f(b+16)){
                mesh->opposite[ia]=(uint16_t)ib;
                mesh->opposite[ib]=(uint16_t)ia;
            }
        }
    }
    if(r.left!=4*w*height) return false;
    out->w=w;out->h=height;out->n=n;out->m=m;out->pixels=r.p;
    for(unsigned i=0;i<n;i++){
        ReTile *t=out->tiles+i;
        const uint8_t *row=t->row;
        uint32_t x=re_u(row+104),y=re_u(row+108),tw=re_u(row+112),th=re_u(row+116);
        if(th<=1 || th>64 || tw<=th)continue;
        unsigned top=th,bottom=0;
        for(unsigned j=0;j<th;j++)for(unsigned k=0;k<tw;k++)
            if(r.p[4*((y+j)*w+x+k)+3]){
                if(top==th)top=j;
                bottom=j;
                break;
            }
        if(top==th)continue;
        t->v_min=(top-(top>0))/(th-1.f);
        t->v_max=(bottom+(bottom+1<th))/(th-1.f);
    }
    return true;
}
static inline bool re_path(const uint8_t *row,const uint8_t *s,unsigned bytes){
    if(!bytes || bytes>192 || bytes%2 || s[bytes-1] || s[bytes-2])return false;
    for(unsigned i=0;i<bytes/2;i++){
        unsigned c=s[i*2];
        if (c>='A'&&c<='Z') c+=32;
        if (s[i*2+1] || c!=row[i] || (!c && i+1!=bytes/2))return false;
    }
    return true;
}
static inline const ReTile *re_lookup(const ReAtlas *a,const ReLayer *l,unsigned pattern){
    const uint8_t *uv=re_field(l,RE_UV),*mesh=re_field(l,RE_MESH);
    if (!uv && !mesh) return NULL;
    unsigned seq=uv?re_u(uv):0;
    unsigned bound=uv?re_u(uv+12):1;
    if(!bound || bound>64) return NULL;
    unsigned frame=uv?re_u(uv+8)+pattern%bound:0;
    for(unsigned i=0;i<a->n;i++){
        const uint8_t *row=a->tiles[i].row;
        if(re_u(row+96)!=seq || re_u(row+100)!=frame)continue;
        if(uv?re_path(row,uv+32,re_u(uv+28)*2):re_path(row,mesh+136,re_u(mesh+132)))return &a->tiles[i];
    }
    return NULL;
}
static inline const ReMesh *re_geometry(const ReAtlas *a,const ReLayer *l){
    const uint8_t *mesh=re_field(l,RE_MESH);
    if (mesh)for(unsigned i=0;i<a->m;i++)if(re_path(a->mesh[i].name,mesh+136,re_u(mesh+132)))return a->mesh+i;
    return NULL;
}

static inline float re_clip(float t,float lo,float hi){return fminf(hi,fmaxf(lo,t));}
static inline float re_unit(float t){return re_clip(t,0,1);}
// FadeByDepth uses positive camera depth (clip.w) and four distances in
// metres. This is independent of the scene depth buffer and intersection
// softness. A pair of zeroes leaves that side open. At an authored hard
// step keep the near endpoint and reject the far endpoint.
static inline float re_camera_fade(float gu_depth,float near_start,float near_end,
                                   float far_start,float far_end){
    if(!(gu_depth>0.f)||!isfinite(gu_depth))return 0.f;
    if(!(near_start>=0.f&&near_start<=near_end&&isfinite(near_end)&&
         far_start>=0.f&&far_start<=far_end&&isfinite(far_end)))return 1.f;
    float depth=gu_depth/100.f;
    if(depth<near_start||(far_end>0.f&&depth>=far_end))return 0.f;
    float a=depth>=near_end?1.f:re_unit((depth-near_start)/(near_end-near_start));
    float b=far_end==0.f||depth<=far_start?1.f:re_unit((far_end-depth)/(far_end-far_start));
    return a*b;
}
static inline float re_layer_fade(const ReLayer *layer,float gu_depth){
    const ReAttr *a=layer?re_record(layer,RE_CAMERA_FADE):NULL;
    if(!a||a->length!=16||!a->data)return 1.f;
    const uint8_t *p=a->data;
    return re_camera_fade(gu_depth,re_f(p),re_f(p+4),re_f(p+8),re_f(p+12));
}
static inline float re_smoothstep(float t){
    float x=re_unit(t);
    return x*x*(3.f-2.f*x);
}
static inline float re_lerp(float a,float b,float t){return a+(b-a)*t;}
static inline ReVec re_vec(float x,float y,float z){return (ReVec){x,y,z};}
static inline ReVec re_v3(const uint8_t *p){return re_vec(re_f(p),re_f(p+4),re_f(p+8));}
static inline ReVec re_mul(ReVec a,float s){return re_vec(a.x*s,a.y*s,a.z*s);}
static inline ReVec re_mad(ReVec a,ReVec b,float s){return re_vec(a.x+b.x*s,a.y+b.y*s,a.z+b.z*s);}
static inline float re_dot(ReVec a,ReVec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static inline ReVec re_cross(ReVec a,ReVec b){
    return re_vec(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);
}
static inline bool re_normalize(ReVec *a){
    float d=re_dot(*a,*a);
    if (!isfinite(d) || d<1e-9f) return false;
    *a=re_mul(*a,1.f/sqrtf(d));return true;
}
static inline bool re_begin(ReDraw *d,const ReCamera *c) {
    d->n=0;d->overflow=false;d->compact=false;
    if(!(c->far_z>c->near_z && c->far_z<1.e8f && c->near_z>0 &&
         c->aspect>.1f && c->aspect<10 && c->fov>1 && c->fov<179))return false;
    ReVec z=re_mad(c->target,c->eye,-1);
    if(!re_normalize(&z))return false;
    ReVec x=re_cross(z,c->up);
    if(!re_normalize(&x))return false;
    float sy=1.f/tanf(c->fov*.00872664626f);
    d->view=(ReView){c->eye,x,re_cross(x,z),z,sy/c->aspect,sy,c->near_z,c->far_z};
    return true;
}
static inline RmSceneVertexV1 re_vertex(const ReView *v,ReVec p,const ReTile *t,float u,float y,uint32_t color) {
    ReVec d=re_mad(p,v->eye,-1);
    float w=re_dot(v->z,d),z=(w-v->near_z)*(v->far_z/(v->far_z-v->near_z));
    return (RmSceneVertexV1){{v->sx*re_dot(v->x,d),v->sy*re_dot(v->y,d),z,w},{t->u+t->w*u,t->v+t->h*y},color};
}
// Convert an emitter's thickness to the same [0,1] projection as the
// scene vertices. The near side is the visible face of the volume.
static inline float re_depth_span(const ReView *v,ReVec centre,float thickness){
    float z=re_dot(re_mad(centre,v->eye,-1),v->z);
    if(!(z>v->near_z && z<v->far_z && thickness>0 && isfinite(thickness)))return 0;
    float travel=fminf(thickness,v->far_z-z);
    return re_unit((v->near_z/z)*(v->far_z/(v->far_z-v->near_z))*(travel/(z+travel)));
}
// Negotiation uses the first real draw, never an empty probe. Treat a
// refusal as missing support only after the same geometry fits on a
// simpler path. Cache edge filtering and depth fade independently.
typedef struct {int depth,edge;} ReSceneSupport;
static inline int re_submit_scene(ReSceneSupport *support,const RmHostApi *api,RmSceneSubmitFnV1 submit,
                                  const RmSceneBatchV1 *batch,float span){
    if(support->depth<0 || !(batch->flags&RM_SCENE_ADDITIVE_V1) || !(span>0 && span<=1))
        return submit(api,batch);
    RmSceneDepthFadeV1 ext={*batch,span};
    ext.batch.size=sizeof ext;
    ext.batch.flags|=RM_SCENE_DEPTH_FADE_V1;
    bool filter=(batch->flags&RM_SCENE_TEXTURED_V1) && support->edge>=0;
    if(filter){
        ext.batch.flags|=RM_SCENE_SOFT_EDGE_V1;
        int rc=submit(api,&ext.batch);
        if(!rc)support->edge=support->depth=1;
        if(support->edge)return rc;
        ext.batch.flags&=~RM_SCENE_SOFT_EDGE_V1;
    }
    int rc=submit(api,&ext.batch);
    if(!rc){
        support->depth=1;
        if(filter)support->edge=-1;
    }
    if(support->depth)return rc;
    rc=submit(api,batch);
    if(!rc)support->depth=-1;
    return rc;
}
static inline uint32_t re_color(ReVec c,float a){
    return ((unsigned)(re_unit(c.x)*255+.5f)<<24)|((unsigned)(re_unit(c.y)*255+.5f)<<16)|
           ((unsigned)(re_unit(c.z)*255+.5f)<<8)|(unsigned)(re_unit(a)*255+.5f);
}
static inline ReVec re_rgb(uint32_t c){
    return re_vec((c&255)/255.f,((c>>8)&255)/255.f,((c>>16)&255)/255.f);
}
static inline ReVec re_mix(ReVec a,ReVec b,float t){return re_mad(re_mul(a,1-t),b,t);}
static inline ReVec re_sdr(ReVec c,float mix){
    float m=fmaxf(.001f,fmaxf(c.x,fmaxf(c.y,c.z)));
    return re_mix(re_vec(sqrtf(c.x/m),sqrtf(c.y/m),sqrtf(c.z/m)),re_vec(1,1,1),mix);
}
static inline bool re_room(ReDraw *d,unsigned n){
    if(n<=RM_SCENE_MAX_VERTICES_V1-d->n)return true;
    d->overflow=true;return false;
}
static inline void re_quad(ReDraw *d,const RmSceneVertexV1 q[4]) {
    if(!re_room(d,6))return;
    static const unsigned index[]={0,1,2,2,3,0};
    for(unsigned i=0;i<6;i++)d->vertices[d->n++]=q[index[i]];
}
static inline void re_sprite(ReDraw *d,ReVec p,float w,float h,float angle,const ReTile *t,uint32_t color) {
    if(!t || !(color&255) || w<=0 || h<=0)return;
    const ReView *v=&d->view;
    float depth=re_dot(re_mad(p,v->eye,-1),v->z);
    if(!(depth>v->near_z && depth<v->far_z))return;
    float sn=sinf(angle),cs=cosf(angle);
    ReVec r=re_mul(re_mad(re_mul(v->x,cs),v->y,sn),w*.5f);
    ReVec up=re_mul(re_mad(re_mul(v->y,cs),v->x,-sn),h*.5f);
    RmSceneVertexV1 q[4];
    for(unsigned i=0;i<4;i++){
        float x=i==1||i==2,y=i>=2;
        ReVec point=re_mad(re_mad(p,r,x*2-1),up,1-y*2);
        q[i]=re_vertex(v,point,t,x,y,color);
    }
    re_quad(d,q);
}
// A filtered companion has the same source path and UV frame. Only the
// sequence bit changes. See STREAK_SEQUENCE and CORONA_SEQUENCE in assets.py.
static inline const ReTile *re_companion(const ReAtlas *atlas,const ReTile *base,uint32_t bit){
    if(!base || (re_u(base->row+96)&bit))return NULL;
    uint32_t seq=re_u(base->row+96)|bit;
    for(unsigned i=0;i<atlas->n;i++){
        const uint8_t *row=atlas->tiles[i].row;
        if(re_u(row+96)==seq && re_u(row+100)==re_u(base->row+100) && !memcmp(row,base->row,96))
            return atlas->tiles+i;
    }
    return NULL;
}
static inline const ReTile *re_streak_tile(const ReAtlas *atlas,const ReTile *base){
    const ReTile *t=re_companion(atlas,base,0x80000000u);
    return t?t:base;
}
// Position both ends in the scene. A streak travelling near the view
// axis foreshortens to a small head. Per-vertex alpha tapers the tail
// without adding triangles to the compact path.
static inline void re_spark(ReDraw *d,const ReTile *tile,ReVec p,ReVec dir,
                            float width,float length,ReVec rgb,float fade,bool soft){
    if(!tile || !(width>0 && length>0 && fade>0))return;
    const ReView *v=&d->view;
    float z=re_dot(re_mad(p,v->eye,-1),v->z);
    if(!(z>v->near_z && z<v->far_z))return;
    ReVec side=re_cross(v->z,dir);
    if(!re_normalize(&side))side=v->y;
    ReVec tangent=re_cross(side,v->z);
    if(soft){
        // The wider scatter occupies a little depth behind the head.
        // Keep XY/W and angular size stable. It can be hidden before the
        // sharp centre, including on hosts with just the original API.
        float back=fminf(.095f,3.5f*width/z);
        p=re_mad(p,re_mad(p,v->eye,-1),back);
        width*=1.f+back;
        length*=1.f+back;
    }
    float size=width*(soft?4.17f:1.f);
    float span=length*(soft?1.09f:1.f);
    ReVec tip=re_mad(re_mad(p,tangent,.53f*size),dir,.21f*span);
    ReVec back=re_mad(re_mad(p,tangent,-.48f*size),dir,-.79f*span);
    float rear=soft?.18f:.079f;
    RmSceneVertexV1 quad[4];
    for(unsigned i=0;i<4;i++){
        bool head=i==1 || i==2;
        float s=(i<2?.5f:-.5f)*size*(head?1.f:.53f);
        quad[i]=re_vertex(v,re_mad(head?tip:back,side,s),tile,(float)head,(float)(i>=2),
                          re_color(rgb,fade*(head?1.f:rear)));
    }
    re_quad(d,quad);
}
// Variable-width camera-facing tape. Keep a shared cross-section at each
// interior point, interpolate alpha along both arms, never cross tile edges.
static inline void re_strip(ReDraw *d,const ReVec *p,const float *alpha,unsigned n,float width,const float *taper,ReVec rgb,
                           const ReTile *tile,float v0,float v1) {
    if(!tile || n<2 || width<=0)return;
    RmSceneVertexV1 edge[2];
    ReVec last=d->view.x;
    for(unsigned k=0;k<n;k++){
        ReVec tangent=re_mad(p[k+(k+1<n)],p[k-(k>0)],-1);
        ReVec side=re_cross(tangent,d->view.z);
        if(!re_normalize(&side))side=last;
        if(k && re_dot(side,last)<0)side=re_mul(side,-1);
        last=side;
        uint32_t c=re_color(rgb,alpha[k]);
        float v=re_lerp(v0,v1,(float)k/(n-1));
        float half=.5f*width*(taper?taper[k]:1.f);
        RmSceneVertexV1 lo=re_vertex(&d->view,re_mad(p[k],side,-half),tile,0,v,c);
        RmSceneVertexV1 hi=re_vertex(&d->view,re_mad(p[k],side, half),tile,1,v,c);
        if(k)re_quad(d,(RmSceneVertexV1[]){edge[0],edge[1],hi,lo});
        edge[0]=lo;edge[1]=hi;
    }
}
static inline void re_tape(ReDraw *d,const ReVec *p,const float *alpha,unsigned n,float width,ReVec rgb,
                           const ReTile *tile,float v0,float v1) {
    re_strip(d,p,alpha,n,width,NULL,rgb,tile,v0,v1);
}
