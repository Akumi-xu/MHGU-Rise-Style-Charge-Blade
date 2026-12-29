/* Only the private phial and it09 draws enter here. Keep triangles
   crossing the near plane, screen or silhouette, even if all three
   corners are outside. Soft edges and depth remain host operations. */
static inline unsigned cbx_outcode(const RmSceneVertexV1 *v){
    float x=v->clip[0],y=v->clip[1],z=v->clip[2],w=v->clip[3];
    return (x < -w) | (x > w)<<1 | (y < -w)<<2 | (y > w)<<3 |
           (z < 0)<<4 | (z > w)<<5;
}
static inline uint32_t cbx_sdr59(uint32_t c){
    return ((unsigned)cbx.sdr[c>>24]<<24) |
           ((unsigned)cbx.sdr[(c>>16)&255]<<16) |
           ((unsigned)cbx.sdr[(c>>8)&255]<<8) | (c&255);
}
/* Normalised projection used for work selection, not for clipping.
   Count overlap. For a triangle touching a viewport edge use the smaller
   of its area and its clamped bounding box. Do not divide behind the eye. */
static inline float cbx_triangle_area(const RmSceneVertexV1 *t,unsigned outside){
    if(!(t[0].clip[3]>0&&t[1].clip[3]>0&&t[2].clip[3]>0))return 1.f;
    float a=1.f/t[0].clip[3],b=1.f/t[1].clip[3],c=1.f/t[2].clip[3];
    float x=t[0].clip[0]*a,y=t[0].clip[1]*a;
    float u=t[1].clip[0]*b,v=t[1].clip[1]*b;
    float r=t[2].clip[0]*c,s=t[2].clip[1]*c;
    float area=.125f*fabsf((u-x)*(s-y)-(v-y)*(r-x));
    if(!outside)return area;
    float w=fminf(1.f,fmaxf(x,fmaxf(u,r)))-fmaxf(-1.f,fminf(x,fminf(u,r)));
    float h=fminf(1.f,fmaxf(y,fmaxf(v,s)))-fmaxf(-1.f,fminf(y,fminf(v,s)));
    return fminf(area,.25f*w*h);
}
static float cbx_prepare_visible(ReDraw *d,const uint64_t *hidden){
    unsigned keep=0;
    float area=0;
    for(unsigned i=0;i<d->n;i+=3){
        RmSceneVertexV1 *t=d->vertices+i;
        if(!((t[0].rgba|t[1].rgba|t[2].rgba)&255))continue;
        unsigned a=cbx_outcode(t),b=cbx_outcode(t+1),c=cbx_outcode(t+2);
        if(a&b&c)continue;
        area+=cbx_triangle_area(t,a|b|c);
        /* Retain the original pressure for subsequent shader, plume and
           bracer decisions. Only compact sub-threshold EX replicas here. */
        if(hidden&&(hidden[i/192]&(UINT64_C(1)<<((i/3)&63))))continue;
        for(unsigned j=0;j<3;j++){
            RmSceneVertexV1 *out=d->vertices+keep++;
            if(out!=t+j)*out=t[j];
            out->rgba=cbx_sdr59(out->rgba);
        }
    }
    d->n=keep;
    return area;
}
/* One projected centre per accepted burst, never per retry, ground
   support layer or rejected host request. radius is one world metre
   at the event's actual scale. Compare in the view's isotropic space. */
static ReVec cbx_footprint(const ReView *v,ReInstance in){
    ReVec rel=re_mad(in.origin,v->eye,-1);
    float z=re_dot(rel,v->z);
    if(!(z>v->near_z&&z<v->far_z))return re_vec(0,0,0);
    float s=.5f*v->sy/z;
    return re_vec(re_dot(rel,v->x)*s,re_dot(rel,v->y)*s,in.scale*s);
}
static float cbx_density(ReVec at){
    if(!(at.z>0))return 0;
    float overlap=0.f;
    for(unsigned i=0;i<cbx.nflash;i++){
        ReVec b=cbx.flashes[i];
        float dx=b.x-at.x,dy=b.y-at.y,r=b.z+at.z;
        overlap+=re_unit(1.f-(dx*dx+dy*dy)/(r*r));
    }
    return re_unit(.57f*overlap+.64f*re_smoothstep((at.z-.12f)*5.5f));
}
/* The white ice cell is animated. The broad additive disk underneath
   impact and elemental bursts is independent. Only resize the latter.
   These single-plane quads have constant W, with opposing corners 0/2. */
static void cbx_phial_card(ReDraw *d,unsigned first,float density,bool ice){
    if(d->n==first||(d->n-first)%6)return;
    for(unsigned j=first;j<d->n;j+=6){
        RmSceneVertexV1 *q=d->vertices+j;
        float w=q[0].clip[3];
        /* Rotation and world translation introduce a few ulps in W.
           Exact equality makes a stationary disk jump between sizes. */
        float eps=w*.00001f;
        if(!(w>0)||fabsf(q[1].clip[3]-w)>eps||fabsf(q[2].clip[3]-w)>eps||
           fabsf(q[4].clip[3]-w)>eps)continue;
        float ax=q[1].clip[0]-q[0].clip[0],ay=q[1].clip[1]-q[0].clip[1];
        float bx=q[2].clip[0]-q[1].clip[0],by=q[2].clip[1]-q[1].clip[1];
        float area=fabsf(ax*by-ay*bx)/(4.f*w*w);
        float stress=re_unit(density+(ice?.64f:.72f)*re_smoothstep(area*(ice?32.f:6.f)));
        if(!(stress>0))continue;
        float x=.5f*(q[0].clip[0]+q[2].clip[0]),y=.5f*(q[0].clip[1]+q[2].clip[1]);
        float shrink=ice?0:.38f*stress;
        for(unsigned i=0;i<6;i++){
            if(shrink>0){
                q[i].clip[0]=re_lerp(q[i].clip[0],x,shrink);
                q[i].clip[1]=re_lerp(q[i].clip[1],y,shrink);
            }
            uint32_t c=q[i].rgba;
            unsigned a=(unsigned)((c&255)*(1.f-(ice?.40f:.19f)*stress)+.5f);
            q[i].rgba=(c&0xffffff00u)|a;
        }
    }
}
