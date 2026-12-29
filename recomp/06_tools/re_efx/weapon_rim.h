// Optional PlayerMaterialParts rim for MHGU 1.4.0. The caller supplies the
// original clip channels. Read the equipped surface, never a proxy weapon,
// a shared material, a saved mesh, or an effect archive.
#pragma once
#include "scene.h"

#ifndef RM_SCENE_INDEXED_V1
#define RM_SCENE_INDEXED_V1 32u
#define RM_SCENE_MAX_INDICES_V1 (3u*RM_SCENE_MAX_VERTICES_V1)
typedef struct RmSceneIndexedV1 {
    RmSceneBatchV1 batch;
    float depth_span;
    uint32_t index_count;
    const uint16_t *indices;
} RmSceneIndexedV1;
#endif
#ifndef RM_SCENE_RIM_V1
#define RM_SCENE_RIM_V1 64u
typedef struct RmSceneRimV1 {
    RmSceneIndexedV1 mesh;
    float power,gain,inv_projection[2];
} RmSceneRimV1;
#endif
_Static_assert(sizeof(RmSceneIndexedV1)==40 && sizeof(RmSceneRimV1)==56,"scene rim ABI");

// Covers native w07, w08, w11, w14 and equipped clothing (up to 28 joints).
// The largest stock torso strip has 6301 entries before degenerate faces are
// removed. The actual submitted batches still obey both host limits.
// Keep this off the hook stack. Nothing from the guest survives as a pointer.
enum { RE_RIM_NV=4096, RE_RIM_NI=6400, RE_RIM_NB=32, RE_RIM_NM=32 };
typedef struct {
    int path;                    // 0 skipped, 1 per pixel, 2 per vertex
    int capability;              // learn only on successful submission
    unsigned n,i;
    RmSceneVertexV1 v[RE_RIM_NV],plain[RM_SCENE_MAX_VERTICES_V1];
    uint16_t tri[RE_RIM_NI*3],strip[RE_RIM_NI];
    uint8_t alpha[RE_RIM_NV],back[RE_RIM_NV],null_normal[RE_RIM_NV],raw[RE_RIM_NV*36];
} ReWeaponRim;

typedef struct { ReVec axis[4]; } ReRimTransform;

static inline bool re_rim_read(const RmHostApi *api,uint32_t addr,void *dst,unsigned bytes){
    if(addr<0x200000 || bytes>UINT32_MAX-addr)return false;
    uint8_t *p=dst;
    while(bytes){
        unsigned n=bytes>4096?4096:bytes;
        if(api->guest_read_bytes(api,addr,p,(int)n))return false;
        p+=n;addr+=n;bytes-=n;
    }
    return true;
}
static inline uint32_t re_rim_word(const RmHostApi *api,uint32_t addr,unsigned off){
    uint32_t x=0;
    if(addr<0x200000 || off>UINT32_MAX-addr || api->guest_read_u32(api,addr+off,&x))return 0;
    return x;
}
static inline uint16_t re_rim_ushort(const uint8_t *p){
    return (uint16_t)(p[0]+256u*p[1]);
}
// Positive finite half, only used for weights and zero-based joint indices.
static inline float re_rim_half(const uint8_t *p){
    unsigned h=re_rim_ushort(p);
    if(h>=0x7c00)return h==0x8000?0.f:-1.f;
    return h<1024?h*(1.f/16777216.f):ldexpf((float)(1024+(h&1023)),(int)(h>>10)-25);
}
static inline ReVec re_rim_mul(const ReRimTransform *m,ReVec p){
    return re_mad(re_mad(re_mul(m->axis[0],p.x),m->axis[1],p.y),m->axis[2],p.z);
}
static inline bool re_rim_pose(const RmHostApi *api,uint32_t model,uint32_t res,
                               ReRimTransform *palette,unsigned nb){
    // The count belongs to uModel's active palette. +0x104 can appear to
    // equal the joint stride on one item but actually varies across gear.
    unsigned nj=re_rim_word(api,model,0x490);
    uint32_t joints=re_rim_word(api,model,0x494),bind=re_rim_word(api,res,0x70);
    if(!nb||nb>RE_RIM_NB||nb>nj||nj>256||!bind||!joints||
       joints>UINT32_MAX-nb*160||bind>UINT32_MAX-nb*64)return false;
    for(unsigned b=0;b<nb;b++){
        uint8_t inverse[64],current[64];
        if(!re_rim_read(api,bind+64*b,inverse,64) ||
           !re_rim_read(api,joints+160*b+16,current,64))return false;
        ReRimTransform j;
        for(unsigned k=0;k<4;k++)j.axis[k]=re_v3(current+16*k);
        for(unsigned k=0;k<4;k++){
            ReVec a=re_rim_mul(&j,re_v3(inverse+16*k));
            if(k==3)a=re_mad(a,j.axis[3],1);
            float d=re_dot(a,a);
            if(!(d<1.e14f) || (k!=3&&d<1.e-8f))return false;
            palette[b].axis[k]=a;
        }
    }
    return true;
}
static inline bool re_rim_skin(const uint8_t *v,unsigned stride,const ReRimTransform *pose,
                               unsigned nb,ReVec *world,ReVec *normal){
    ReVec p=re_vec((int16_t)re_rim_ushort(v),(int16_t)re_rim_ushort(v+2),(int16_t)re_rim_ushort(v+4));
    p=re_mul(p,1.f/32767.f);
    ReVec n=re_vec((int8_t)v[8],(int8_t)v[9],(int8_t)v[10]);
    unsigned num=1,ids[8]={re_rim_ushort(v+6)};
    float w[8]={1};
    if(stride==24 || stride==36){
        unsigned start=stride==36?16:20;
        num=2;
        w[0]=(int16_t)re_rim_ushort(v+6)*(1.f/32767.f);w[1]=1-w[0];
        for(unsigned k=0;k<num;k++){
            float f=re_rim_half(v+start+k*2);
            if(f<0||f>=256||floorf(f)!=f)return false;
            ids[k]=(unsigned)f;
        }
    }else if(stride==28){
        num=4;
        for(unsigned k=0;k<num;k++)ids[k]=v[16+k];
        w[0]=(int16_t)re_rim_ushort(v+6)*(1.f/32767.f);
        w[1]=re_rim_half(v+24);w[2]=re_rim_half(v+26);w[3]=1-w[0]-w[1]-w[2];
    }else if(stride==48){
        // 0xbb424027 (36 bytes) and 0xcbcf702a (48 bytes) share the same
        // weight stream. Four UNORM8s follow the normal. UV0 sits between
        // the eight palette indices and the two half-precision weights.
        num=8;
        for(unsigned k=0;k<num;k++)ids[k]=v[16+k];
        w[0]=(int16_t)re_rim_ushort(v+6)*(1.f/32767.f);
        for(unsigned k=1;k<=4;k++)w[k]=v[11+k]*(1.f/255.f);
        w[5]=re_rim_half(v+28);w[6]=re_rim_half(v+30);
        w[7]=1;
        for(unsigned k=0;k<7;k++)w[7]-=w[k];
        if(fabsf(w[7])<.0001f)w[7]=0.f;
    }
    *world=*normal=re_vec(0,0,0);
    float total=0;
    for(unsigned k=0;k<num;k++){
        if(w[k]<-.001f||w[k]>1.001f)return false;
        if(w[k]<=0)continue;
        if(ids[k]>=nb)return false;
        const ReRimTransform *m=pose+ids[k];
        *world=re_mad(*world,re_mad(re_rim_mul(m,p),m->axis[3],1),w[k]);
        *normal=re_mad(*normal,re_rim_mul(m,n),w[k]);
        total+=w[k];
    }
    if(!(total>.99f&&total<1.01f))return false;
    *world=re_mul(*world,1.f/total);
    // w14/073 uses a zero normal at a degenerate strip connector.
    // Omit its triangles without rejecting other faces on the same shield.
    if(!v[8]&&!v[9]&&!v[10])return true;
    return re_normalize(normal);
}

static inline void re_rim_oct(ReVec n,float uv[2]){
    float s=1.f/(fabsf(n.x)+fabsf(n.y)+fabsf(n.z));
    float x=re_clip(n.x*s,-1.f,1.f),y=re_clip(n.y*s,-1.f,1.f);
    uv[0]=n.z>=0?x:copysignf(1.f-fabsf(y),x);
    uv[1]=n.z>=0?y:copysignf(1.f-fabsf(x),y);
}
static inline bool re_rim_geometry(ReWeaponRim *s,const RmHostApi *api,const ReView *view,
                                   uint32_t model,uint32_t rgb,float power,float gain){
    uint32_t res=re_rim_word(api,model,0xf0);
    if(!res||res>UINT32_MAX-0x230)return false;
    uint32_t nb=re_rim_word(api,res,0x68),nm=re_rim_word(api,res,0x78);
    uint32_t parts=re_rim_word(api,res,0x74),ni=re_rim_word(api,res,0x90);
    uint32_t vb_bytes=re_rim_word(api,res,0x9c),ibuf=re_rim_word(api,res,0xa0),vbuf=re_rim_word(api,res,0xa4);
    uint32_t vb=re_rim_word(api,vbuf,0x18),ib=re_rim_word(api,ibuf,0x18);
    ReRimTransform pose[RE_RIM_NB];
    uint8_t mesh[RE_RIM_NM*48];
    if(!nm||nm>RE_RIM_NM||!ni||ni>RE_RIM_NI||!vb_bytes||vb_bytes>sizeof s->raw||
       vb_bytes>re_rim_word(api,vbuf,0x14)||ni*2>re_rim_word(api,ibuf,0x14)||
       !re_rim_pose(api,model,res,pose,nb)||!re_rim_read(api,parts,mesh,nm*48)||
       !re_rim_read(api,vb,s->raw,vb_bytes)||!re_rim_read(api,ib,s->strip,ni*2))return false;
    for(unsigned t=0;t<nm;t++){
        const uint8_t *m=mesh+48*t;
        uint32_t group=re_u(m+4)&4095u,fmt=re_u(m+20);
        // Same group switch as the native draw. Skip edge-only passes and proxies.
        if(!(m[8]&1)||group>=100||group==20||
           !(re_rim_word(api,model,0x110+4*(group>>5))&(1u<<(group&31))))continue;
        if(fmt==0xb0983013u||fmt==0xdb7da014u||fmt==0x0cb68015u||fmt==0xa320c016u)continue;
        unsigned stride=m[10],n=re_rim_ushort(m+2);
        // Independent layout and physical stride. For example, w07/033
        // has a 36-byte single-joint stream and w08 has a two-joint one.
        unsigned layout=0;
        if((fmt==0xd877801bu&&stride==32)||(fmt==0xa8fab018u&&stride==20)||
           (fmt==0xcbf6c01au&&stride==24)||(fmt==0x707fb01cu&&stride==36))layout=20;
        else if((fmt==0xc31f201du&&stride==24)||(fmt==0xa013501fu&&stride==28))layout=24;
        else if(fmt==0xb3921020u&&stride==36)layout=36;
        else if((fmt==0x14d40022u&&stride==28)||(fmt==0x64593025u&&stride==40))layout=28;
        else if((fmt==0xbb424027u&&stride==36)||(fmt==0xcbcf702au&&stride==48))layout=48;
        else return false;
        uint32_t start=re_u(m+12),rel=re_u(m+16),first=re_u(m+24),len=re_u(m+28);
        if(!n||n>RE_RIM_NV-s->n||rel>vb_bytes||start>65535||
            start+n>(vb_bytes-rel)/stride||first>ni||len>ni-first||re_u(m+32))return false;
        for(unsigned k=0;k<n;k++){
            ReVec p,normal;
            if(!re_rim_skin(s->raw+rel+(start+k)*stride,layout,pose,nb,&p,&normal))return false;
            s->null_normal[s->n+k]=re_dot(normal,normal)<1.e-8f;
            if(s->null_normal[s->n+k]){
                s->v[s->n+k]=(RmSceneVertexV1){0};
                s->alpha[s->n+k]=0;
                continue;
            }
            ReVec cam=re_vec(re_dot(normal,view->x),re_dot(normal,view->y),re_dot(normal,view->z));
            RmSceneVertexV1 v=re_vertex(view,p,&(const ReTile){0},0,0,rgb|255u);
            re_rim_oct(cam,v.uv);
            if(s->capability!=1){
                ReVec ray=re_mad(p,view->eye,-1);
                if(!re_normalize(&ray))return false;
                float cosine=re_dot(normal,ray);
                s->back[s->n+k]=cosine>.1f;
                float strength=re_unit(gain*powf(re_unit(1-fabsf(cosine)),power));
                // The alpha is used only by older hosts. Per-pixel rendering uses full alpha.
                s->alpha[s->n+k]=(uint8_t)(255.f*strength+.5f);
            }
            s->v[s->n+k]=v;
        }
        unsigned a=0,b=0,count=0;
        for(unsigned k=0;k<len;k++){
            unsigned idx=s->strip[first+k];
            if(idx==0xffff){count=0;continue;}
            if(idx<start||idx-start>=n)return false;
            unsigned c=s->n+(idx-start);
            if(count>=2&&a!=b&&a!=c&&b!=c&&!s->null_normal[a]&&!s->null_normal[b]&&!s->null_normal[c]){
                if(s->i+3>RE_RIM_NI*3)return false;
                s->tri[s->i++]=(uint16_t)(count&1?b:a);
                s->tri[s->i++]=(uint16_t)(count&1?a:b);
                s->tri[s->i++]=(uint16_t)c;
            }
            a=b;b=c;count++;
        }
        s->n+=n;
    }
    return s->n>0&&s->i>0;
}

// The optional Arm bit of EffectEventPlParts applies to the equipped gauntlet
// model. On GU the adjacent entries are torso, waist, legs, head, hair and
// face. Require the exact local part and resource class before using it.
static inline bool re_rim_arm_model(const RmHostApi *api,uint32_t actor,uint32_t model){
    if(model==actor||re_rim_word(api,actor,0x2388)!=model)return false;
    char path[28];
    uint32_t res=re_rim_word(api,model,0xf0);
    if(res<0x200000||res>UINT32_MAX-36||!re_rim_read(api,res+8,path,sizeof path))return false;
    for(unsigned i=0;i<sizeof path;i++)if(path[i]=='\\')path[i]='/';
    if(memcmp(path,"player/mod/",11)||(path[11]!='f'&&path[11]!='m')||
       memcmp(path+12,"/pl",3)||path[18]!='/'||path[19]!=path[11]||
       memcmp(path+20,"_arm",4)||memcmp(path+24,path+15,3)||path[27])return false;
    for(unsigned i=15;i<18;i++)if(path[i]<'0'||path[i]>'9')return false;
    return true;
}

static inline int re_rim_submit(ReWeaponRim *s,const RmHostApi *api,RmSceneSubmitFnV1 submit,
                                const ReView *view,uint32_t actor,uint32_t model,ReVec color,
                                float blur,float intensity,float blend,unsigned budget,bool arm){
    s->path=0;s->n=s->i=0;
    if(!api||!submit||!view||!actor||!model||budget<3||
       !(color.x>=0&&color.x<=255&&color.y>=0&&color.y<=255&&color.z>=0&&color.z<=255)||
       !(blur>0&&blur<=100&&intensity>0&&intensity<=1000&&blend>0&&blend<=1)||
       !(view->sx>0&&view->sy>0)||model>UINT32_MAX-0x500||
       re_rim_word(api,model,0x30)!=actor||
       (arm?!re_rim_arm_model(api,actor,model):
            (re_rim_word(api,actor,0x23a4)!=model&&re_rim_word(api,actor,0x23a0)!=model)))return 0;
    // The clip stores blur in percent and a linear HDR strength. GU's scene
    // target is SDR. Compress the peak once, before the angular term, on both
    // backends. This response is a port, not RE's proprietary material shader.
    float power=re_clip(100.f/blur,1.f,128.f);
    float radiance=intensity*blend,gain=radiance/(1.f+radiance);
    uint32_t rgb=((uint32_t)(color.x+.5f)<<24)|((uint32_t)(color.y+.5f)<<16)|((uint32_t)(color.z+.5f)<<8);
    if(!re_rim_geometry(s,api,view,model,rgb,power,gain)||s->n>budget||
       s->i>RM_SCENE_MAX_INDICES_V1)return 0;
    RmSceneRimV1 rim={
        .mesh={{sizeof rim,RM_SCENE_VERSION_V1,RM_SCENE_RIM_V1|RM_SCENE_INDEXED_V1|RM_SCENE_ADDITIVE_V1,
                s->n,s->v},0,s->i,s->tri},
        .power=power,.gain=gain,.inv_projection={1.f/view->sx,1.f/view->sy}
    };
    if(s->capability>=0){
        if(!submit(api,&rim.mesh.batch)){s->capability=1;s->path=1;return (int)s->n;}
        if(s->capability==1)return -1;
    }
    // Legacy ABI 17: the very same surface and curve sampled at vertices.
    // Drop fully dark triangles. Never revive a GU preset on rejection.
    for(unsigned k=0;k<s->n;k++){
        s->v[k].rgba=rgb|s->alpha[k];
        s->v[k].clip[2]-=1.e-6f*s->v[k].clip[3];
    }
    if(s->capability>=-1){
        rim.mesh.batch.size=sizeof rim.mesh;
        rim.mesh.batch.flags=RM_SCENE_INDEXED_V1|RM_SCENE_ADDITIVE_V1;
        if(!submit(api,&rim.mesh.batch)){s->capability=-1;s->path=2;return (int)s->n;}
        if(s->capability==-1)return -1;
    }
    unsigned n=0;
    if(budget>RM_SCENE_MAX_VERTICES_V1)budget=RM_SCENE_MAX_VERTICES_V1;
    for(unsigned k=0;k<s->i;k+=3){
        const uint16_t *idx=s->tri+k;
        if(!(s->alpha[idx[0]]|s->alpha[idx[1]]|s->alpha[idx[2]]))continue;
        if(s->back[idx[0]] && s->back[idx[1]] && s->back[idx[2]])continue;
        if(n+3>budget)return 0;
        for(unsigned j=0;j<3;j++)s->plain[n++]=s->v[idx[j]];
    }
    if(!n)return 0;
    RmSceneBatchV1 batch={sizeof batch,RM_SCENE_VERSION_V1,RM_SCENE_ADDITIVE_V1,n,s->plain};
    if(submit(api,&batch))return -1;
    s->capability=-2;s->path=2;return (int)n;
}

static inline int re_weapon_rim(ReWeaponRim *s,const RmHostApi *api,RmSceneSubmitFnV1 submit,
                                const ReView *view,uint32_t actor,uint32_t model,ReVec color,
                                float blur,float intensity,float blend,unsigned budget){
    return re_rim_submit(s,api,submit,view,actor,model,color,blur,intensity,blend,budget,false);
}
static inline int re_arm_rim(ReWeaponRim *s,const RmHostApi *api,RmSceneSubmitFnV1 submit,
                             const ReView *view,uint32_t actor,uint32_t model,ReVec color,
                             float blur,float intensity,float blend,unsigned budget){
    return re_rim_submit(s,api,submit,view,actor,model,color,blur,intensity,blend,budget,true);
}
