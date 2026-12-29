// Electric mesh surface for the MDF2.23 layout checked by assets.py.
// The atlas stores the original BaseAlphaMap and VertexAnimMap separately.
#pragma once
typedef struct {
    const ReTile *animation;
    float scale_u,scale_v,u,v;
    float displace,du,dv,dx,dy;
    float power,emission,alpha,minimum,maximum;
    bool vertex_alpha;
} ReSurface;

static inline const ReTile *re_surface_slot(const ReAtlas *atlas,const ReTile *base,unsigned slot) {
    if(!base)return NULL;
    for(unsigned i=0;i<atlas->n;i++){
        const uint8_t *row=atlas->tiles[i].row;
        if(re_u(row+96)==0 && re_u(row+100)==slot && !memcmp(row,base->row,96))
            return atlas->tiles+i;
    }
    return NULL;
}
static inline const ReTile *re_vertex_map(const ReAtlas *atlas,const ReTile *base) {
    return re_surface_slot(atlas,base,1);
}
static inline float re_wrap(float u){return u-floorf(u);}
static inline bool re_surface(ReSurface *out,const ReLayer *l,const ReTile *anim,
                              uint32_t seed,float age){
    const ReAttr *a=re_record(l,RE_MESH);
    if(!a || !anim || a->length<136 || re_u(a->data+124)!=176 || re_u(a->data+128)!=2)
        return false;
    ReCursor r={a->data,a->length};
    if(!re_block(&r,132,1) || !re_block(&r,0,1) || !re_block(&r,0,1))return false;
    const uint8_t *bytes=re_get(&r,4);
    if(!bytes)return false;
    unsigned length=re_u(bytes);
    const uint8_t *props=re_get(&r,length);
    if(!props || length%32 || length>32*64)return false;
    // Switch stores a constant vector in the first floats, or two endpoints
    // for a random scalar in the last floats. Texture references have no
    // property index. Each scalar uses a stream independent of record order.
    float v[24][4]={[1]={0,0,1,1},[4]={0,0,1,1},[11]={1},[12]={1},[14]={1},[17]={1}};
    for(unsigned i=0;i<length;i+=32){
        const uint8_t *p=props+i;
        unsigned slot=re_u(p+4),n=p[8]+256u*p[9],mode=p[10]+256u*p[11];
        if(slot==UINT32_MAX && mode==3)continue;
        if(slot>=24 || !(n==1 || n==4))return false;
        if(mode==1){
            for(unsigned k=0;k<n;k++)v[slot][k]=re_f(p+16+4*k);
        }else if(mode==2 && n==1){
            uint32_t state=re_noise(seed+slot*211u);
            v[slot][0]=re_lerp(re_f(p+24),re_f(p+28),re_rand(&state));
        }else return false;
        for(unsigned k=0;k<n;k++)
            if(!isfinite(v[slot][k]) || fabsf(v[slot][k])>10000.f)return false;
    }
    if(v[4][2]<=0 || v[4][2]>4 || v[4][3]<=0 || v[4][3]>2)return false;
    float sec=age/60.f;
    *out=(ReSurface){
        .animation=anim,
        .scale_u=v[4][2],.scale_v=v[4][3],
        .u=re_wrap(v[20][0]+sec*v[4][0]),.v=re_wrap(v[21][0]+sec*v[4][1]),
        .du=re_wrap(v[7][0]+sec*v[1][0]),.dv=re_wrap(v[8][0]+sec*v[1][1]),
        .dx=v[1][2],.dy=v[1][3],.displace=v[9][0]>0 ? re_clip(v[6][0],-2.f,2.f):0,
        .power=re_clip(v[11][0],.125f,8),.emission=re_clip(v[12][0],0,10000),
        .alpha=re_clip(v[14][0],.125f,8),.vertex_alpha=v[15][0]>0,
        .minimum=re_unit(v[16][0]),.maximum=re_unit(v[17][0])
    };
    return true;
}
static inline float re_vertex_displacement(const ReAtlas *atlas,const ReSurface *s,float u,float v){
    // Bilinear wrap on the original deformation texture. Its values never
    // enter the colour pass. Position is scaled about the local mesh origin.
    if(!s->displace)return 1;
    const uint8_t *row=s->animation->row;
    unsigned x=re_u(row+104),y=re_u(row+108),w=re_u(row+112),h=re_u(row+116);
    float a=re_wrap(u*s->dx+s->du)*w,b=re_wrap(v*s->dy+s->dv)*h;
    unsigned ix=(unsigned)a,iy=(unsigned)b;
    float value=0;
    for(unsigned j=0;j<2;j++)for(unsigned i=0;i<2;i++){
        unsigned id=(y+(iy+j)%h)*atlas->w+x+(ix+i)%w;
        float weight=(i?a-ix:1-(a-ix))*(j?b-iy:1-(b-iy));
        value+=atlas->pixels[4*id+3]*weight/255.f;
    }
    return 1.f+.52f*s->displace*(value-.5f);
}
static inline float re_emission(const ReSurface *s){
    // Map the authored energy to a normalised additive SDR envelope. The
    // exponent is evaluated at a midtone since the host shader is fixed.
    float energy=s->emission*powf(.35f,s->power);
    return re_unit(log1pf(energy)/4.27f);
}
