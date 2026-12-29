/* Charge Blade-only extension. New materials occupy unused columns next to
 * the unchanged P7 sheet. Never switch the atlas during a frame. */
enum { CBX_BUILD,CBX_SAED,CBX_DASH,CBX_SHIELD,CBX_OUTPUT,CBX_CASE,
       CBX_SPARK,CBX_WHEEL,CBX_STANCE,CBX_STEAM,
       CBX_GUARD,CBX_EDGE,CBX_AXLE,CBX_HEAT,CBX_RED,CBX_CHARGE,
       CBX_FLY,CBX_HOLD,CBX_POWDER,CBX_BREAK,CBX_RETURN,CBX_FORTIFY,CBX_GAIN,CBX_START,CBX_COUNT };
typedef struct {const uint8_t *tint; unsigned id;uint64_t mask;} CbxEvent;
/* 20_0020 index, CBE5 sequence, whether the source ramp supplies RGB.
 * 20_0030 and 20_0040 place these same entries seven slots later. */
static const struct {uint8_t id,sequence,grade;} cbx_materials[]={
    {10,51,1},{4,52,1},{13,53,1},  /* flame and main thunder/dragon */
    {6,55,1},{15,56,1},            /* single-frame highlights */
    {5,57,1},{14,58,1},            /* secondary lightning */
    {11,59,0},                     /* fire flecks, source cutout */
};
enum {CBX_MATERIALS=sizeof cbx_materials/sizeof *cbx_materials};
typedef struct { ReVec x,y,z; } CbxBasis;
/* Little-endian CBE5 material event. Original life, color, 4x
   (time, blur, intensity, blend). Record order is independent of EPV IDs. */

typedef struct { ReVec color; float blur,intensity,blend; } CbxRimSample;
static bool cbx_rim_sample(const uint8_t *row,float age,float release,CbxRimSample *sample){
    if (!row || !(age>=0 && age<1000000 && release>=0 && release<=255)) return false;
    const uint8_t *keys=row+32;
    float end=re_f(keys+48);
    if (!(end>0) || !row[15]) return false;
    float f=fmodf(age,end);
    for(unsigned k=0;k<3;k++){
        const uint8_t *a=keys+k*16,*b=a+16;
        if(f>re_f(b))continue;
        float t=re_unit((f-re_f(a))/(re_f(b)-re_f(a)));
        sample->color=re_v3(row+16);
        sample->blur=re_lerp(re_f(a+4),re_f(b+4),t);
        sample->intensity=re_lerp(re_f(a+8),re_f(b+8),t);
        sample->blend=re_lerp(re_f(a+12),re_f(b+12),t);
        /* The material track loops, the particle's onset does not. */
        if (row[12]) sample->blend*=re_unit(age/row[12]);
        if (release>0) sample->blend*=row[14]?re_unit(1.f-release/row[14]):0.f;
        return true;
    }
    return false;
}
static bool cbx_rim_valid(const uint8_t *row,unsigned ix){
    static const unsigned ids[]={60,500,501,50},parts[]={256,130,130,128};
    if(!row || re_u(row)!=(ix<3?150u:50u) || re_u(row+4)!=ids[ix] ||
       re_u(row+8)!=parts[ix] || row[15]!=1 || re_f(row+28)!=1.f) return false;
    for(unsigned k=0;k<3;k++){
        float c=re_f(row+16+4*k);
        if(!(c>=0 && c<=255))return false;
    }
    static const float t[]={0,3,15,70};
    for(unsigned k=0;k<4;k++){
        const uint8_t *p=row+32+16*k;
        if(re_f(p)!=t[k] || !(re_f(p+4)>=0 && re_f(p+4)<=100 &&
           re_f(p+8)>=0 && re_f(p+8)<=100 && re_f(p+12)>=0 && re_f(p+12)<=1))return false;
    }
    return true;
}
static struct {
    void *bytes;
    uint8_t *pixels;
    ReAtlas sheet;
    ReEfx fx[CBX_COUNT];
    ReClip clip[CBX_COUNT];
    const uint8_t *mat[CBX_COUNT];
    CbxEvent epv[CB_BANDS][6],cues[CB_CUES];
    const uint8_t *rim[CBX_RIMS];
    const ReTile *gain[6],*ramp[CBX_MATERIALS],*flash[2],*powder[2],*return_glow,*return_dust;
    unsigned spent,peak,rejected,reduced,frame,shown,culled,rim_frame[3],rim_seen;
    uint8_t sdr[256];
    ReVec flashes[16];
    unsigned nflash;
    float projected,filtered;
    unsigned splits;
    bool swing;
    unsigned source,expanded,expanded_peak,rim_indices,batches,batch_peak;
    int indexed;
    unsigned row,row_frame,paired[32];
    /* Stable guest seeds, even when a scene contains several shells. */
    unsigned accepted[48],count,duplicates;
#ifdef CB_TRACE_SCENE
    unsigned last[64],event[64];
#endif
    bool ready;
} cbx;
static void cbx_clear(void){
    if(cbx.bytes)host->asset_free(cbx.bytes);
    free(cbx.pixels);
    memset(&cbx,0,sizeof cbx);
}
static void cbx_budget(const RmHostApi *api,void *user,const char *name,double dt){
    if(!cbx.ready)return;
#ifdef CB_TRACE_SCENE
    if(cbx.spent && !(cbx.frame%60)){
        char msg[220];
        snprintf(msg,sizeof msg,"[rise-cb] CBX frame=%u used=%u peak=%u compact=%u omitted=%u rejected=%u repeats=%u expanded_peak=%u indexed=%d batches=%u",
            cbx.frame,cbx.spent,cbx.peak,cbx.reduced,cbx.culled,cbx.rejected,cbx.duplicates,cbx.expanded_peak,cbx.indexed,cbx.batch_peak);
        api->log(api,1,msg);
    }
#endif
    cbx.frame++;
    cbx.spent=cbx.expanded=cbx.batches=0;
    cbx.nflash=cbx.count=cbx.splits=0;
    cbx.projected=cbx.filtered=0.f;
    cbx.swing=false;
}
static unsigned cbx_space(void){
    unsigned raw=RM_SCENE_MAX_VERTICES_V1-cbx.spent,expanded=RM_SCENE_MAX_INDICES_V1-cbx.expanded;
    return raw<expanded?raw:expanded;
}
static void cbx_record(unsigned n,unsigned expanded,int rc){
    if(!cbx.ready)return;
    if(rc){cbx.rejected++;return;}
    if(++cbx.batches>cbx.batch_peak)cbx.batch_peak=cbx.batches;
    cbx.spent+=n;
    cbx.expanded+=expanded;
    if(cbx.spent>cbx.peak)cbx.peak=cbx.spent;
    if(cbx.expanded>cbx.expanded_peak)cbx.expanded_peak=cbx.expanded;
}
static void cbx_rect(ReTile *t,const ReAtlas *a,unsigned w,unsigned h,unsigned x){
    t->u=(t->u*a->w+x)/w;t->v*=a->h/(float)h;
    t->w*=a->w/(float)w;t->h*=a->h/(float)h;
}
static const ReTile *cbx_alias(const ReAtlas *a,const ReLayer *l,unsigned sequence){
    const uint8_t *uv=re_field(l,RE_UV);
    if(!uv||re_u(uv+12)!=1)return NULL;
    for(unsigned k=0;k<a->n;k++){
        const uint8_t *row=a->tiles[k].row;
        if(re_u(row+96)==sequence&&re_u(row+100)==re_u(uv+8)&&
           re_path(row,uv+32,re_u(uv+28)*2))return a->tiles+k;
    }
    return NULL;
}
static bool cbx_load(const RmHostApi *api){
    static const unsigned counts[]={4,23,25,10,3,6,7,6,12,10,9,3,2,5,2,4,2,3,2,2,4,4,6,4};
    static const unsigned ids[]={110,200,210,211,212,214,213,511,110,71,501,600,601,70,50,300};
    _Static_assert((sizeof ids/sizeof *ids)==CB_CUES&&(sizeof counts/sizeof *counts)==CBX_COUNT,"CBE5 records");
    static const unsigned base[]={200,210,220,230,600,10,20,30};
    static const unsigned gu[]={0,1,2,3,5,4};
    int length=0,handle;
    if(api->asset_read(api,"efx/weapon.cbe",&cbx.bytes,&length)||length<1144||length>8388608)return false;
    ReCursor cur={cbx.bytes,(size_t)length};
    const uint8_t *p=re_get(&cur,8);
    if(!p||memcmp(p,"CBE5",4)||re_u(p+4)!=CBX_COUNT)return false;
    for(unsigned i=0;i<CB_BANDS;i++)for(unsigned j=0;j<6;j++){
        p=re_get(&cur,12);
        if(!p||re_u(p)!=base[i]+(i?gu[j]:(j!=0))||!re_u(p+4))return false;
        cbx.epv[i][j]=(CbxEvent){p+8,re_u(p),re_u(p+4)};
    }
    for(unsigned i=0;i<CB_CUES;i++){
        p=re_get(&cur,8);
        if(!p||re_u(p)!=ids[i])return false;
        cbx.cues[i]=(CbxEvent){p+4,ids[i],0};
    }
    for(unsigned i=0;i<CBX_RIMS;i++){
        cbx.rim[i]=re_get(&cur,96);
        if(!cbx_rim_valid(cbx.rim[i],i))return false;
    }
    for(unsigned i=0;i<CBX_COUNT;i++){
        const uint8_t *h=re_get(&cur,8);
        if(!h||re_u(h+4)!=counts[i])return false;
        p=re_get(&cur,re_u(h));
        if(!p||!re_read(cbx.fx+i,p,re_u(h),RE_EFX_VERSION)||cbx.fx[i].n!=counts[i])return false;
        cbx.mat[i]=re_get(&cur,counts[i]*24);
        if(!cbx.mat[i])return false;
    }
    ReAtlas *extra=&cbx.sheet,*original=&cb_re.sheet;
    /* The original 150:70/300 masks and small phial materials occupy blank
       rows under the base bank. Never replace P7 or upload a second sheet. */
    ReAtlas strip;
    const uint8_t *size=re_get(&cur,4);
    if(!size||!re_atlas(&strip,re_get(&cur,re_u(size)),re_u(size))||
       strip.n!=10||strip.m||strip.w>original->w||original->h+strip.h>RM_SCENE_MAX_SIDE_V1||
       !re_atlas(extra,cur.p,cur.left)||extra->m!=7||!original->m||
       extra->n+original->n+strip.n>RE_ATLAS_TILE_LIMIT||original->w+extra->w>RM_SCENE_MAX_SIDE_V1)return false;
    unsigned w=original->w+extra->w,h=original->h+strip.h;
    if(h<extra->h)h=extra->h;
    /* Both P7 and the supplement use mesh 01_2004. Keep its actual vertex
       animation map and displacement settings. */
    const ReMesh *sphere=NULL;
    for(unsigned i=0;i<original->m;i++){
        if(!strcmp((const char*)original->mesh[i].name,"vfx/mtu/mesh_0004_cm_01_2004.mesh"))sphere=original->mesh+i;
    }
    if(!sphere)return false;
    extra->mesh[extra->m++]=*sphere;
    for(unsigned i=0;i<extra->n;i++)cbx_rect(extra->tiles+i,extra,w,h,original->w);
    for(unsigned i=0;i<strip.n;i++){
        ReTile t=strip.tiles[i];cbx_rect(&t,&strip,w,h,0);
        t.v+=original->h/(float)h;
        extra->tiles[extra->n++]=t;
    }
    for(unsigned i=0;i<original->n;i++){
        ReTile t=original->tiles[i];cbx_rect(&t,original,w,h,0);
        extra->tiles[extra->n++]=t;
    }
    for(unsigned i=0;i<CBX_COUNT;i++){
        /* 40_0003 is a pure Follow ribbon. Bind its UV, lifetime and
           shape locally. The generic player deliberately omits that type. */
        if(i==CBX_FLY||i==CBX_HOLD||i==CBX_POWDER||i==CBX_BREAK){
            for(unsigned j=1;j<counts[i];j++){
                const ReLayer *l=cbx.fx[i].layer+j;
                if(!re_field(l,RE_LIFE)||!re_field(l,RE_SPAWN))return false;
                if(i>=CBX_POWDER&&(!re_lookup(extra,l,0)||!re_field(l,RE_SHAPE)))return false;
            }
        }else if(i==CBX_RED){
            const ReLayer *l=cbx.fx[i].layer+1;
            if(!re_lookup(extra,l,0)||!re_field(l,RE_LIFE)||!re_field(l,RE_SPAWN)||
               !re_field(l,RE_SHAPE))return false;
            cbx.clip[i]=(ReClip){extra,cbx.fx+i,NULL,2};
        }else if(!re_bind(cbx.clip+i,cbx.fx+i,extra,i==CBX_GUARD?1:-1,NULL))return false;
    }
    /* Sequence 50 names a private, ungraded copy of each charge UV. A
       stale supplement without these masks must not borrow another pass. */
    for(unsigned j=0;j<6;j++)
        cbx.gain[j]=cbx_alias(extra,cbx.fx[CBX_GAIN].layer+j,50);
    for(unsigned j=0;j<2;j++){
        const ReTile *light=cbx_alias(extra,cbx.fx[CBX_FORTIFY].layer+j,54);
        if(light&&light==cbx_alias(extra,cbx.fx[CBX_START].layer+3-j,54))cbx.flash[j]=light;
    }
    /* The main bursts, short highlights, two secondary bolts and fire
       flecks have independent grading/coverage. Check all three families. */
    for(unsigned j=0;j<CBX_MATERIALS;j++){
        unsigned i=cbx_materials[j].id,sequence=cbx_materials[j].sequence;
        const ReTile *t=cbx_alias(extra,cbx.fx[CBX_SAED].layer+i+7,sequence);
        if(t&&cb_re.fx[RE_IMPACT].n>i&&
           t==cbx_alias(extra,cb_re.fx[RE_IMPACT].layer+i,sequence)&&
           t==cbx_alias(extra,cbx.fx[CBX_DASH].layer+i+7,sequence))
            cbx.ramp[j]=t;
    }
    cbx.powder[0]=cbx_alias(extra,cbx.fx[CBX_POWDER].layer+1,59);
    cbx.powder[1]=cbx_alias(extra,cbx.fx[CBX_BREAK].layer+1,60);
    cbx.return_glow=cbx_alias(extra,cbx.fx[CBX_RETURN].layer+1,50);
    cbx.return_dust=cbx_alias(extra,cbx.fx[CBX_RETURN].layer+3,61);
    const ReLayer *edge=cbx.fx[CBX_EDGE].layer;
    if(!re_field(edge+1,RE_BOLT)||!re_field(edge+1,RE_LIFE)||!re_field(edge+1,RE_SPAWN)||
       !re_field(edge+2,RE_SHAPE)||!re_field(edge+2,RE_TRANSFORM)||!re_field(edge+2,RE_MESH)||
       !re_field(edge+2,RE_LIFE)||!re_field(edge+2,RE_SPAWN)||
       !re_field(cbx.fx[CBX_GUARD].layer+7,188)||
       !re_field(cbx.fx[CBX_CASE].layer+1,RE_MESH)||!re_field(cbx.fx[CBX_CASE].layer+1,RE_VELOCITY)||
       !re_field(cbx.fx[CBX_CASE].layer+1,RE_SHAPE)||!re_field(cbx.fx[CBX_CASE].layer+1,RE_ROTATE)||
       !re_field(cbx.fx[CBX_STANCE].layer+2,RE_MESH))return false;
    cbx.pixels=calloc((size_t)w*h,4);
    if(!cbx.pixels||!api->event_add||api->event_add(api,"host.frame",0,cbx_budget,NULL,&handle))return false;
    for(unsigned y=0;y<h;y++){
        uint8_t *row=cbx.pixels+4*y*w;
        if(y<original->h)memcpy(row,original->pixels+4*y*original->w,4*original->w);
        else if(y-original->h<strip.h)memcpy(row,strip.pixels+4*(y-original->h)*strip.w,4*strip.w);
        if(y<extra->h)memcpy(row+4*original->w,extra->pixels+4*y*extra->w,4*extra->w);
    }
    for(unsigned i=0;i<original->n;i++)cbx_rect(original->tiles+i,original,w,h,0);
    original->w=extra->w=w;original->h=extra->h=h;
    original->pixels=extra->pixels=cbx.pixels;
    /* Same byte result as re_color(v*v*.59f,alpha) on a packed vertex. */
    for(unsigned i=0;i<256;i++){
        float x=i/255.f;
        cbx.sdr[i]=(uint8_t)(x*x*.59f*255.f+.5f);
    }
    cbx.ready=true;
    char status[136];
    snprintf(status,sizeof status,"[rise-cb] CBX weapon supplements: %u EFX, %u EPV variants, %u cues, %u meshes (%.4s)",
             (unsigned)CBX_COUNT,(unsigned)CB_BANDS*6u,(unsigned)CB_CUES,extra->m-1u,(const char*)cbx.bytes);
    api->log(api,1,status);
    return true;
}
