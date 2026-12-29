// Bounded, read-only Sunbreak EFX reader. Pointers refer to the caller's
// immutable file. No C struct overlays: records are often unaligned.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>
#include <stdbool.h>

enum {
    RE_EFX_VERSION=2818730, RE_MAX_LAYERS=64, RE_MAX_ATTRS=32, RE_MAX_ACTIONS=8,
    RE_SHADER=2, RE_SPAWN=3, RE_TRANSFORM=10, RE_PARENT=15,
    RE_SPRITE=21, RE_MESH=26, RE_RIBBON=33, RE_HIDDEN=70,
    RE_VELOCITY=76, RE_ROTATE=79, RE_SCALE=82, RE_LIFE=86, RE_UV=88, RE_SCROLL=91,
    RE_SHAPE=97, RE_ALPHA=99, RE_GRADE=101, RE_BLINK=102, RE_TETHER=108,
    RE_BOLT=110, RE_MATERIAL=113, RE_LENS=115, RE_CAMERA_FADE=127,
    RE_NODES=134, RE_CHILD=141, RE_PROCEDURAL=199
};
typedef struct {
    const uint8_t *p;
    size_t left;
} ReCursor;
typedef struct {
    uint32_t type, length;
    const uint8_t *data;
} ReAttr;
typedef struct {
    int id;
    uint32_t n;
    ReAttr attr[RE_MAX_ATTRS];
} ReLayer;
typedef struct {
    uint32_t n, actions, groups;
    uint64_t group[16];
    ReLayer layer[RE_MAX_LAYERS], action[RE_MAX_ACTIONS];
} ReEfx;

static inline uint32_t re_u(const uint8_t *p) {
    return p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static inline float re_f(const uint8_t *p) {
    float f;
    uint32_t u=re_u(p);
    memcpy(&f,&u,4);
    return isfinite(f) && fabsf(f)<1.e6f ? f : 0;
}
static inline const uint8_t *re_get(ReCursor *r,size_t n) {
    if (n>r->left) return NULL;
    const uint8_t *p=r->p;
    r->p+=n;
    r->left-=n;
    return p;
}
static inline const ReAttr *re_record(const ReLayer *e,unsigned type) {
    for(unsigned i=0;i<e->n;i++) if (e->attr[i].type==type) return e->attr+i;
    return NULL;
}
static inline const uint8_t *re_field(const ReLayer *e,unsigned type) {
    const ReAttr *a=re_record(e,type);
    return a ? a->data : NULL;
}
static inline bool re_block(ReCursor *r,unsigned prefix,unsigned unit) {
    const uint8_t *b=re_get(r,prefix+4);
    if (!b) return false;
    uint32_t n=re_u(b+prefix);
    if (n>r->left/unit) return false;
    return re_get(r,n*unit)!=NULL;
}
static inline bool re_payload(ReCursor *r,unsigned id) {
    // Fixed payload sizes for 2818730. Unknown attributes do not carry a
    // common byte count. Reject them instead of guessing the next boundary.
    switch(id) {
    case 1:return re_get(r,40)!=NULL; // fixed random seed table
    case RE_SHADER:return re_block(r,12,1);
    case RE_SPAWN:return re_get(r,60)!=NULL;
    case RE_TRANSFORM:return re_get(r,40)!=NULL;
    case 12:return re_get(r,220)!=NULL;
    case RE_PARENT:return re_block(r,65,1);
    case RE_SPRITE:return re_get(r,76)!=NULL;
    case 22:return re_block(r,52,1);
    case RE_MESH:
        return re_block(r,132,1) && re_block(r,0,1) && re_block(r,0,1) &&
               re_block(r,0,1) && re_block(r,0,1);
    case 28:
        return r->left>=12 && !re_u(r->p) && !re_u(r->p+4) && !re_u(r->p+8) && re_block(r,108,1);
#ifdef RE_EFX_SAX_2818730
    // Additional Switch records. Restrict variable payloads to the
    // exact layouts used by the Switch Axe files in this revision.
    case 13:{ // 00_9150 wrist return. Three scale tracks, three keys each.
        const uint8_t *p=re_get(r,172);
        if(!p||re_u(p)!=448||re_u(p+4)||re_u(p+8)!=2||re_u(p+12)!=0x42700000u||
           re_u(p+16)!=3||re_u(p+20)!=9||re_u(p+24)||re_u(p+28)!=24||
           re_u(p+32)!=108||re_u(p+36))return false;
        for(unsigned i=0;i<3;i++){
            const uint8_t *v=p+64+36*i;
            if(re_u(p+40+8*i)!=3||re_u(p+44+8*i)!=5||
               re_u(v)||re_u(v+12)!=0x41e80000u||re_u(v+24)!=0x42700000u)return false;
        }
        return true;
    }
    case 29:return re_get(r,132)!=NULL; // RibbonFollow
    case 30:return re_get(r,156)!=NULL; // RibbonLength
    case 53:return re_get(r,72)!=NULL;
    case 59:return re_get(r,92)!=NULL;
    case 66:return re_get(r,84)!=NULL;  // PolygonTrail
    case 81:return re_get(r,8)!=NULL;
    case 92:return re_get(r,676)!=NULL;
    case 94:return re_get(r,12)!=NULL;
    case 103:return re_get(r,32)!=NULL;
    case 121:return r->left>=12 && re_u(r->p+4)==29 && re_u(r->p+8)==3 && re_get(r,226)!=NULL;
    case 124:return re_get(r,28)!=NULL;
    case 156:return re_get(r,110)!=NULL;
    case 160:return re_get(r,80)!=NULL;
    case 221:return re_get(r,76)!=NULL;
    case 222:return re_get(r,88)!=NULL;
#endif
    case RE_RIBBON:return re_get(r,60)!=NULL;
    case RE_HIDDEN:return re_get(r,64)!=NULL;
    case RE_VELOCITY:return re_get(r,104)!=NULL;
    case RE_ROTATE:return re_get(r,52)!=NULL;
    case RE_SCALE:return re_get(r,64)!=NULL;
    case RE_LIFE:return re_get(r,36)!=NULL;
    case RE_UV:return re_block(r,28,2);
    case RE_SCROLL:return re_get(r,52)!=NULL;
    case RE_SHAPE:return re_get(r,81)!=NULL;
    case RE_ALPHA:return re_get(r,16)!=NULL;
    case RE_GRADE:return re_get(r,24)!=NULL;
    case RE_BLINK:return re_get(r,40)!=NULL;
    case RE_TETHER:return re_block(r,253,1);
    case RE_BOLT:return re_block(r,308,1);
    case 111:return re_block(r,120,1);
    case RE_MATERIAL:return re_get(r,148)!=NULL;
    case RE_LENS:return re_get(r,20)!=NULL;
    case 120:return re_get(r,12)!=NULL;
    case RE_CAMERA_FADE:return re_get(r,16)!=NULL;
    case 133:return re_get(r,28)!=NULL;
    case RE_NODES:return re_get(r,248)!=NULL;
    case 135:return re_block(r,176,1); // node colour expressions
    case 136:return re_get(r,44)!=NULL;
    case RE_CHILD:return re_block(r,0,1);
    case 182:return true; // EmitterPriority has no payload in this revision
    case 188:return re_get(r,80)!=NULL;
    case RE_PROCEDURAL:return re_get(r,76)!=NULL;
    case 200:return re_get(r,104)!=NULL;
    default:return false;
    }
}
static inline bool re_entry(ReCursor *r,ReLayer *layer,bool action) {
    unsigned len=action?12:16;
    const uint8_t *hdr=re_get(r,len);
    if(!hdr || re_u(hdr+len-4)>RE_MAX_ATTRS) return false;
    layer->id=(int32_t)re_u(hdr);
    layer->n=re_u(hdr+len-4);
    for(unsigned i=0;i<layer->n;i++){
        const uint8_t *h=re_get(r,8);
        if(!h) return false;
        ReAttr *a=layer->attr+i;
        a->type=re_u(h);
        a->data=r->p;
        if (!re_payload(r,a->type)) return false;
        a->length=(uint32_t)(r->p-a->data);
    }
    return true;
}
static inline bool re_read(ReEfx *file,const void *bytes,size_t length,unsigned version) {
    if(!file || !bytes || version!=RE_EFX_VERSION || length>8u*1024*1024) return false;
    ReCursor r={(const uint8_t*)bytes,length};
    const uint8_t *h=re_get(&r,48);
    memset(file,0,sizeof *file);
    if(!h || memcmp(h,"efxr",4) || re_u(h+4)!=1 || re_u(h+44)) return false;
#ifdef RE_EFX_SAX_2818730
    if(re_u(h+20)>1)return false; // one 44-byte FieldParameter on the counter
#else
    if(re_u(h+20))return false;
#endif
    unsigned n=re_u(h+8), acts=re_u(h+16), groups=re_u(h+28);
    if (!n || n>RE_MAX_LAYERS || acts>RE_MAX_ACTIONS || groups>16 ||
        !re_get(&r,re_u(h+12)) || !re_get(&r,24ull*re_u(h+24)) ||
        !re_get(&r,8ull*re_u(h+36)) || !re_get(&r,2ull*re_u(h+40)) ||
        !re_get(&r,44ull*re_u(h+20))) return false;
    for(unsigned i=0;i<acts;i++) if (!re_entry(&r,file->action+i,true)) return false;
    for(unsigned i=0;i<n;i++) if (!re_entry(&r,file->layer+i,false)) return false;
    size_t begin=r.left;
    for(unsigned i=0;i<groups;i++) {
        const uint8_t *g=re_get(&r,12);
        if(!g || re_u(g+8)>n) return false;
        for(unsigned k=0;k<re_u(g+8);k++){
            const uint8_t *idx=re_get(&r,4);
            if (!idx || re_u(idx)>=n) return false;
            file->group[i]|=UINT64_C(1)<<re_u(idx);
        }
    }
    if (begin-r.left!=re_u(h+32) || r.left!=8 || re_u(r.p) || re_u(r.p+4)) return false;
    file->n=n;
    file->actions=acts;
    file->groups=groups;
    return true;
}
static inline bool re_child(ReEfx *child,const ReEfx *parent,unsigned index) {
    if (index>=parent->actions) return false;
    const ReAttr *a=re_record(parent->action+index,RE_CHILD);
    return a && re_read(child,a->data+4,a->length-4,RE_EFX_VERSION);
}
