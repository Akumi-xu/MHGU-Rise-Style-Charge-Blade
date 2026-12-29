/* Private bank made from it09 EX clips. The file uses local selector IDs,
   not Sunbreak EPV numbers. One atlas upload, including both older banks. */
enum { CBA_LAYERS=168,CBA_TILES=2930,CBA_MESHES=6,CBA_EVENTS=12 };
static const struct { unsigned id,first,n; } cba_events[CBA_EVENTS]={
    {500,0,14},{504,14,1},{505,15,43},{506,58,12},{507,70,3},
    {540,73,6},{560,79,14},{561,93,20},{562,113,17},
    {700,130,14},{701,144,10},{710,154,14}
};
typedef struct {
    uint32_t id,child,index,kind,first,count,flags,gate,tint,mesh,shape,cap,loops,priority,mode,reserved;
    float delay[2],interval[2],amount[2],life[6],depth[4],seq[4];
    float offset[3],rotation[3],scale[3],angle[6],dims[8],texture[6],range[6],rotshape[3];
    float velocity[12],anim[16],spin[12],gain;
} CbaLayer;
_Static_assert(sizeof(CbaLayer)==460,"it09 layer layout");
/* Compute support from source alpha. The 8x8 bits cover bilinear
   interpolation cells, including shared edges. A missed test can keep a
   transparent triangle, never reject one that touches an opaque texel. */
typedef struct {
    float left,right,top,bottom;
    uint64_t cells;
} CbaSupport;
static uint64_t cba_rect_bits(unsigned x0,unsigned y0,unsigned x1,unsigned y1){
    unsigned row=((2u<<x1)-(1u<<x0));
    uint64_t mask=0;
    for(unsigned y=y0;y<=y1;y++)mask|=(uint64_t)row<<(y*8u);
    return mask;
}
static unsigned cba_unit_cell(float u){
    return u<=0.f?0u:u>=1.f?7u:(unsigned)(8.f*u);
}
static CbaSupport cba_support(const uint8_t *rgba,unsigned w,unsigned h){
    CbaSupport z={.left=0,.top=0,.right=1,.bottom=1};
    unsigned l=w,r=0,t=h,b=0;
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        if(!rgba[4*(y*w+x)+3])continue;
        if(x<l)l=x;
        if(x>r)r=x;
        if(y<t)t=y;
        if(y>b)b=y;
    }
    if(l==w)return z;
    /* Keep the entire one-texel falloff to zero. A 1-D cell still
       spans the full axis, as in re_vertex. */
    if(l>1)z.left=(float)(l-1)/(w-1);
    if(t>1)z.top=(float)(t-1)/(h-1);
    if(r+2<w)z.right=(float)(r+1)/(w-1);
    if(b+2<h)z.bottom=(float)(b+1)/(h-1);
    /* All current SFC mesh cells are <= 9x11. Larger sprites only
       need the rectangle. */
    z.cells=UINT64_MAX;
    if(w>9||h>11)return z;
    z.cells=0;
    for(unsigned y=0;y<8;y++)for(unsigned x=0;x<8;x++){
        unsigned x0=x*(w-1)/8,x1=((x+1)*(w-1)+7)/8;
        unsigned y0=y*(h-1)/8,y1=((y+1)*(h-1)+7)/8;
        unsigned hit=0;
        for(unsigned j=y0;j<=y1&&!hit;j++)for(unsigned i=x0;i<=x1;i++)
            hit|=rgba[(j*w+i)*4+3];
        if(hit)z.cells|=UINT64_C(1)<<(8*y+x);
    }
    return z;
}
typedef struct {
    unsigned n,ni;
    const uint8_t *vertices,*indices;
    uint64_t footprint[448];
} CbaMesh;
/* The largest original emitter (505) has 43 layers. Keep the stable
   pass order, including original layer indices used as random seeds. */
typedef struct { uint8_t layers[5][43],n[5]; } CbaPlan;
typedef struct {
    ReVec color,sine,cosine,shape_sine,shape_cosine;
    float level,crowd;
} CbaMaterial;
typedef struct {
    uint16_t peak;
    uint8_t weight[3];
} CbaFaceLight;
_Static_assert(CBA_LAYERS<=256,"EX schedule slots");
typedef struct { float age; ReVec center; CbxBasis axis; } CbaPose;
typedef struct {
    uint32_t seed,frame;
    CbaPose history[32];
    unsigned n,head;
} CbaTrack;
static struct {
    void *bytes;
    CbaLayer layer[CBA_LAYERS];
    CbaPlan plan[CBA_EVENTS];
    CbaMaterial material[CBA_LAYERS];
    float midline[3][264];
    CbaFaceLight vortex_light[32*56],ring_light[64*192],small_light[64*96];
    CbaMesh mesh[CBA_MESHES];
    ReTile tile[CBA_TILES];
    float coverage[CBA_TILES];
    CbaSupport support[CBA_TILES];
    CbaTrack track[16];
    bool ready;
#ifdef CB_TRACE_SCENE
    unsigned misses[CBA_EVENTS],hits[CBA_EVENTS],lod[CBA_EVENTS];
#endif
} cba;
static unsigned cba_u16(const uint8_t *p){return p[0]+((unsigned)p[1]<<8);}
static void cba_free(const RmHostApi *api){
    if(cba.bytes)api->asset_free(cba.bytes);
    memset(&cba,0,sizeof cba);
}
static bool cba_mark(uint8_t *busy,unsigned x,unsigned y,unsigned w,unsigned h,bool existing){
    unsigned width=cbx.sheet.w,height=cbx.sheet.h;
    if(x>=width || y>=height || !w || !h || w>width-x || h>height-y)return false;
    for(unsigned j=0;j<h;j++){
        unsigned p=(y+j)*width+x;
        for(unsigned i=0;i<w;i++,p++){
            uint8_t mask=(uint8_t)(1u<<(p&7));
            if(!existing && (busy[p>>3]&mask))return false;
            busy[p>>3]|=mask;
        }
    }
    return true;
}
static bool cba_atlas(ReCursor *cur,uint8_t *busy){
    /* Include the strip, P7 and the existing UV alias. Reject an obsolete
       packing before copying a single texel to the live sheet. */
    unsigned w=cbx.sheet.w,h=cbx.sheet.h;
    for(unsigned i=0;i<cbx.sheet.n;i++){
        const ReTile *t=cbx.sheet.tiles+i;
        if(!cba_mark(busy,(unsigned)(t->u*w),(unsigned)(t->v*h),
                     (unsigned)(t->w*w+1.5f),(unsigned)(t->h*h+1.5f),true))return false;
    }
    for(unsigned i=0;i<CBA_TILES;i++){
        const uint8_t *p=re_get(cur,8);
        if(!p)return false;
        unsigned x=cba_u16(p),y=cba_u16(p+2),a=cba_u16(p+4),b=cba_u16(p+6);
        if(!cba_mark(busy,x,y,a,b,false)||!re_get(cur,4*a*b))return false;
        cba.tile[i]=(ReTile){(x+.5f)/w,(y+.5f)/h,(a-1.f)/w,(b-1.f)/h,p,0,1};
    }
    if(cur->left)return false;
    for(unsigned i=0;i<CBA_TILES;i++){
        const uint8_t *p=cba.tile[i].row;
        unsigned x=cba_u16(p),y=cba_u16(p+2),a=cba_u16(p+4),b=cba_u16(p+6);
        for(unsigned j=0;j<b;j++)memcpy(cbx.pixels+4*((y+j)*w+x),p+8+4*j*a,4*a);
        /* Relink premultiplies texture RGB by its alpha before adding.
           Measure the actual emissive footprint of this animation cell. */
        double weight=0;
        for(unsigned n=0;n<a*b;n++){
            const uint8_t *tex=p+8+4*n;
            unsigned ch=tex[0]>tex[1]?tex[0]:tex[1];
            weight+=(ch>tex[2]?ch:tex[2])*tex[3];
        }
        cba.coverage[i]=(float)(weight/(65025.*a*b));
        cba.support[i]=cba_support(p+8,a,b);
    }
    return true;
}
/* Only the compact EX vortex / repeated annulus charts are candidates.
   Texture coordinates interpolate inside each triangle's UV rectangle.
   Each bilinear channel attains its extrema on the clipped cell corners.
   Bound RGB and alpha separately before the host's premultiplication. */
static uint16_t cba_texture_peak(const uint8_t *p,unsigned w,unsigned h,
                                 float u0,float v0,float u1,float v1){
    float l=fmaxf(0,u0*(w-1)-.01f),r=fminf(w-1,u1*(w-1)+.01f);
    float t=fmaxf(0,v0*(h-1)-.01f),b=fminf(h-1,v1*(h-1)+.01f);
    float peak=0,opacity=0;
    for(unsigned y=(unsigned)t;y<=(unsigned)ceilf(b);y++){
        float v=re_clip(y,t,b);
        unsigned j=(unsigned)v;
        if(j==h-1)j--;
        for(unsigned x=(unsigned)l;x<=(unsigned)ceilf(r);x++){
            float u=re_clip(x,l,r);
            unsigned i=(unsigned)u;
            if(i==w-1)i--;
            const uint8_t *a=p+4*(j*w+i);
            for(unsigned k=0;k<4;k++){
                float value=re_lerp(re_lerp(a[k],a[k+4],u-i),
                          re_lerp(a[k+4*w],a[k+4*w+4],u-i),v-j);
                if(k==3)opacity=fmaxf(opacity,value);
                else peak=fmaxf(peak,value);
            }
        }
    }
    return (uint16_t)ceilf(fminf(255,peak+.5f)*fminf(255,opacity+.5f));
}
/* Seven-point degree-five estimate for a local additive chart.
   Returns the expected contribution of each vertex alpha over the
   textured face. This is a mean estimate. Retain the independent peak
   guard for small bright features. Built once, never per emission. */
static void cba_face_weights(const CbaMesh *m,unsigned i,const uint8_t *p,uint8_t weight[3]){
    static const float rule[7][4]={
        {.333333333f,.333333333f,.333333333f,.225f},
        {.059715872f,.470142064f,.470142064f,.132394153f},
        {.470142064f,.059715872f,.470142064f,.132394153f},
        {.470142064f,.470142064f,.059715872f,.132394153f},
        {.797426985f,.101286507f,.101286507f,.125939181f},
        {.101286507f,.797426985f,.101286507f,.125939181f},
        {.101286507f,.101286507f,.797426985f,.125939181f}};
    unsigned w=cba_u16(p+4),h=cba_u16(p+6);
    float u[3],v[3],co[3]={0};
    for(unsigned k=0;k<3;k++){
        const uint8_t *t=m->vertices+cba_u16(m->indices+2*(i+k))*36+12;
        u[k]=re_unit(re_f(t))*(w-1);v[k]=re_unit(re_f(t+4))*(h-1);
    }
    for(unsigned b=0;b<7;b++){
        const float *f=rule[b];float x=0,y=0;
        for(unsigned k=0;k<3;k++){x+=u[k]*f[k];y+=v[k]*f[k];}
        unsigned col=(unsigned)x,row=(unsigned)y;
        if(col>=w-1)col=w-2;
        if(row>=h-1)row=h-2;
        const uint8_t *t=p+8+4*(row*w+col);
        float ch=0,alpha=0;
        for(unsigned k=0;k<4;k++){
            float val=re_lerp(re_lerp(t[k],t[k+4],x-col),
                              re_lerp(t[k+w*4],t[k+w*4+4],x-col),y-row);
            if(k==3)alpha=val;else ch=fmaxf(ch,val);
        }
        for(unsigned j=0;j<3;j++)co[j]+=f[j]*f[3]*alpha*ch/65025.f;
    }
    /* Each integrated barycentric weight is in [0,1/3], so a byte is
       sufficient. Round upward to avoid losing marginal detail. */
    for(unsigned j=0;j<3;j++)
        weight[j]=(uint8_t)fminf(255.f,ceilf(765.f*co[j]));
}
static void cba_light_build(unsigned index,unsigned base,unsigned frames,CbaFaceLight *dst){
    const CbaMesh *m=cba.mesh+index;
    for(unsigned i=0;i<m->ni;i+=3){
        float l=1,t=1,r=0,b=0;
        for(unsigned k=0;k<3;k++){
            const uint8_t *uv=m->vertices+cba_u16(m->indices+2*(i+k))*36+12;
            float u=re_unit(re_f(uv)),v=re_unit(re_f(uv+4));
            l=fminf(l,u);t=fminf(t,v);r=fmaxf(r,u);b=fmaxf(b,v);
        }
        for(unsigned f=0;f<frames;f++){
            const uint8_t *p=cba.tile[base+f].row;
            unsigned w=cba_u16(p+4),h=cba_u16(p+6);
            CbaFaceLight *face=dst+f*(m->ni/3)+i/3;
            if(w>1&&h>1&&w<=9&&h<=11){
                face->peak=cba_texture_peak(p+8,w,h,l,t,r,b);
                cba_face_weights(m,i,p,face->weight);
            }else{
                face->peak=65025u;
                memset(face->weight,255,sizeof face->weight);
            }
        }
    }
}
static void cba_build_mobile(void){
    cba_light_build(2,1315,32,cba.vortex_light);
    cba_light_build(4,1816,64,cba.ring_light);
    cba_light_build(5,1816,64,cba.small_light);
}
static bool cba_read(const uint8_t *bytes,size_t n){
    if(!cbx.ready||!cbx.pixels||!bytes||n<32||n>8388608)return false;
    ReCursor cur={bytes,n};
    const uint8_t *p=re_get(&cur,32);
    if(memcmp(p,"CBL1",4)||re_u(p+4)!=cbx.sheet.w||re_u(p+8)!=cbx.sheet.h||
       re_u(p+12)!=CBA_LAYERS||re_u(p+16)!=sizeof(CbaLayer)||re_u(p+20)!=CBA_MESHES||
       re_u(p+24)!=CBA_TILES||re_u(p+28)>100)return false;
    p=re_get(&cur,sizeof cba.layer);
    if(!p)return false;
    memcpy(cba.layer,p,sizeof cba.layer);
    memset(cba.plan,0,sizeof cba.plan);
    for(unsigned e=0;e<CBA_EVENTS;e++)for(unsigned j=0;j<cba_events[e].n;j++){
        unsigned k=cba_events[e].first+j;
        const CbaLayer *l=cba.layer+k;
        if(l->id!=cba_events[e].id || l->child>6 || l->index>=32 || !l->kind || l->kind>10 ||
           l->first>=CBA_TILES || !l->count || l->count>CBA_TILES-l->first ||
           l->flags>63 || !l->gate || l->gate>7 || l->shape>2 || !l->cap || l->cap>192 ||
           l->loops>20 || l->priority>2 || l->mode>2 || l->reserved)return false;
        if(l->kind==10 && !((l->mesh==0 && l->id==506 && l->flags&32) ||
           (l->mesh==2 && l->id==561) || (l->mesh==5 && (l->id==562 || l->id==710))))return false;
        for(unsigned r=0;r<99;r++){
            float f=re_f(p+k*sizeof(CbaLayer)+64+r*4);
            if(!isfinite(f)||fabsf(f)>((r==98)?4096.f:256.f))return false;
        }
        for(unsigned r=0;r<2;r++)
            if(l->delay[r]<0||l->amount[r]<0||l->interval[r]<0)return false;
        for(unsigned r=0;r<6;r++)if(l->life[r]<0)return false;
        /* pl_gauntlet_010 #7 is black alpha, ColorBrightness is zero. */
        bool dark=l->id==710&&l->index==7&&(l->flags&8)&&!(l->tint&0xffffffu);
        if((!(l->gain>0)&&!(dark&&l->gain==0))||
            fabsf(l->velocity[8])+fabsf(l->velocity[9])>1.1f)return false;
        unsigned pass=l->flags&(8|32)?4:l->kind==10?1:l->priority?3:0;
        /* Immutable against age, pose, random seed and charge level. */
        CbaMaterial *mat=cba.material+k;
        ReVec rgb=re_rgb(l->tint);
        float peak=fmaxf(.001f,fmaxf(rgb.x,fmaxf(rgb.y,rgb.z)));
        float gain=l->gain*(l->kind==10?l->texture[2]:1.f);
        float instances=(l->amount[0]+l->amount[1])*.5f;
        if(l->kind!=2&&l->kind!=4&&l->kind!=9)instances=fminf(instances,l->cap);
        mat->crowd=sqrtf(fmaxf(1.f,instances*.45f));
        mat->color=re_sdr(rgb,0);
        mat->level=re_unit(log1pf(peak*gain)*(l->kind==10?.41f:.18f));
        const float *a=l->rotation;
        mat->sine=re_vec(sinf(a[0]),sinf(a[1]),sinf(a[2]));
        mat->cosine=re_vec(cosf(a[0]),cosf(a[1]),cosf(a[2]));
        a=l->rotshape;
        mat->shape_sine=re_vec(sinf(a[0]),sinf(a[1]),sinf(a[2]));
        mat->shape_cosine=re_vec(cosf(a[0]),cosf(a[1]),cosf(a[2]));
        CbaPlan *plan=cba.plan+e;
        if(cba_events[e].n>sizeof plan->layers[0])return false;
        plan->layers[pass][plan->n[pass]++]=(uint8_t)k;
        if(pass==1 && (l->loops!=1||l->amount[0]>1||l->amount[1]>1))
            plan->layers[2][plan->n[2]++]=(uint8_t)k;
    }
    static const unsigned shapes[CBA_MESHES][4]={
        {0,0,325,1068},{2,0,261,1344},{2,1,40,168},{5,0,264,1152},{5,1,136,576},{5,2,72,288}
    };
    for(unsigned i=0;i<CBA_MESHES;i++){
        p=re_get(&cur,16);
        if(!p)return false;
        for(unsigned k=0;k<4;k++)if(re_u(p+4*k)!=shapes[i][k])return false;
        CbaMesh *m=cba.mesh+i;
        m->n=shapes[i][2];m->ni=shapes[i][3];
        m->vertices=re_get(&cur,m->n*36);m->indices=re_get(&cur,m->ni*2);
        if(!m->vertices||!m->indices)return false;
        for(unsigned j=0;j<m->n;j++)for(unsigned k=0;k<8;k++){
            float f=re_f(m->vertices+j*36+4*k);
            if(!isfinite(f)||fabsf(f)>1024.f)return false;
        }
        if(i>=3)for(unsigned j=0;j<m->n;j++){
            ReVec v=re_v3(m->vertices+j*36);
            float r=sqrtf(v.x*v.x+v.y*v.y);
            /* Radial chart runs from .349 to .500, centred on the
               upright .4245 chart. Both halves share the two UV seams. */
            cba.midline[i-3][j]=fabsf(v.z)<1.e-5f&&r>.001f?.4245f/r:1.f;
        }
        if(m->ni>3u*(sizeof m->footprint/sizeof *m->footprint))return false;
        for(unsigned j=0;j<m->ni;j+=3){
            unsigned l=7,r=0,t=7,b=0;
            for(unsigned k=0;k<3;k++){
                unsigned ix=cba_u16(m->indices+2*(j+k));
                if(ix>=m->n)return false;
                const uint8_t *uv=m->vertices+ix*36+12;
                unsigned x=cba_unit_cell(re_f(uv)),y=cba_unit_cell(re_f(uv+4));
                if(x<l)l=x;
                if(x>r)r=x;
                if(y<t)t=y;
                if(y>b)b=y;
            }
            m->footprint[j/3]=cba_rect_bits(l,t,r,b);
        }
    }
    uint8_t *busy=calloc((cbx.sheet.w*cbx.sheet.h+7)/8,1);
    if(!busy)return false;
    bool ok=cba_atlas(&cur,busy);
    free(busy);
    if(ok)cba_build_mobile();
    return ok;
}
static void cba_load(const RmHostApi *api){
    int len=0;
    if(api->asset_read(api,"efx/ascendance.cbl",&cba.bytes,&len)||len<1||
       !cba_read(cba.bytes,(size_t)len)){
        cba_free(api);
        api->log(api,1,"[rise-cb] optional it09 bank unavailable, EX layers skipped");
        return;
    }
    cba.ready=true;
    api->log(api,1,"[rise-cb] CBL1 it09 EX: 12 events, 168 layers, 2930 UV frames, 3 meshes + 3 LOD");
}
