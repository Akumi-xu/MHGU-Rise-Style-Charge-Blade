// Seekable world-space playback. The seed belongs to an instance and is
// never drawn from the game's combat RNG. Times are in emitter ticks.
#pragma once
#include "scene.h"

typedef struct {
    uint32_t key[2],color[2];
} ReParams;
typedef struct {
    ReVec origin,attached;
    float age,scale;
    uint32_t seed;
    ReParams params;
    bool impulse; // short world burst with optional element layers
} ReInstance;
typedef struct {
    float age,life,fade;
    uint32_t ordinal,seed;
} ReParticle;
typedef struct {
    const ReAtlas *atlas;
    const ReEfx *scene;
    const ReEfx *child;
    uint64_t layers;
} ReClip;

static inline uint32_t re_noise(uint32_t x) {
    x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu;
    return x^(x>>16);
}
static inline float re_rand(uint32_t *s) {
    *s=re_noise(*s+0x9e3779b9u);
    return (*s>>8)*(1.f/16777216.f);
}
static inline float re_range(uint32_t *s,const uint8_t *p) {
    return re_f(p)+(2*re_rand(s)-1)*re_f(p+4);
}
static inline uint32_t re_frames(uint32_t *s,const uint8_t *p) {
    unsigned lo=re_u(p),hi=re_u(p+4);
    if (hi<=lo || hi>60000) return lo;
    return lo+(uint32_t)(re_rand(s)*(hi-lo+1.f));
}
static inline float re_series(float initial,float factor,float t) {
    if(initial==0 || t<=0) return 0;
    factor=re_clip(factor,0,1.05f);
    float n=floorf(t);
    if(fabsf(1.f-factor)<1.e-6f)return initial*t;
    float q=powf(factor,n);
    return initial*((1-q)/(1-factor)+(t-n)*q);
}
static inline ReVec re_direction(float az,float y) {
    float v=sqrtf(fmaxf(0,1-y*y));
    return re_vec(cosf(az)*v,y,sinf(az)*v);
}
static inline float re_fade(float t,float ramp,float keep,float end) {
    if(t<0 || t>=ramp+keep+end)return 0;
    if(t<ramp)return t/ramp;
    return t<ramp+keep ? 1.f : (ramp+keep+end-t)/end;
}
static inline ReParticle re_event(const uint8_t *life,uint32_t seed,unsigned index,float age) {
    uint32_t state=re_noise(seed+index*0x632be5abu);
    unsigned rise=re_frames(&state,life),keep=re_frames(&state,life+8),end=re_frames(&state,life+16);
    return (ReParticle){age,(float)(rise+keep+end),re_fade(age,rise,keep,end),index,state};
}
#include "surface.h"

static inline bool re_bind(ReClip *out,const ReEfx *fx,const ReAtlas *atlas,int group,const ReEfx *child) {
    if(!fx || !atlas || !fx->n || group>=(int)fx->groups || group< -1) return false;
    if(child){
        ReClip nested;
        if(!re_bind(&nested,child,atlas,-1,NULL))return false;
    }
    uint64_t mask=group<0 ? UINT64_MAX : fx->group[group];
    bool drawable=false;
    for(unsigned i=0;i<fx->n;i++)if(mask&(UINT64_C(1)<<i)){
        const ReLayer *l=fx->layer+i;
        const uint8_t *spawn=re_field(l,RE_SPAWN),*life=re_field(l,RE_LIFE);
        if(!spawn || re_field(l,RE_HIDDEN) || re_field(l,RE_LENS))continue;
        if(!life || re_u(spawn)>1024 || re_u(spawn+8)>512 || re_u(spawn+12)>512 || re_u(spawn+36)>256)return false;
        for(unsigned j=0;j<6;j++)if(re_u(life+4*j)>60000)return false;
        for(unsigned j=0;j<2;j++)if(re_u(spawn+16+4*j)>60000 || re_u(spawn+44+4*j)>60000)return false;
        const uint8_t *u=re_field(l,RE_UV);
        if(re_field(l,RE_NODES) || re_field(l,RE_BOLT) || re_field(l,RE_SPRITE) ||
           re_field(l,RE_RIBBON) || re_field(l,RE_TETHER)){
            if(!u)return false;
            drawable=true;
        }
        if(re_field(l,RE_MESH))drawable=true;
        if(u){
            unsigned count=re_u(u+12);
            if(!count || count>64 || re_u(u+8)>65535)return false;
            for(unsigned k=0;k<count;k++)if(!re_lookup(atlas,l,k))return false;
        }
        if(re_field(l,RE_MESH)){
            const ReTile *base=re_lookup(atlas,l,0);
            if(!re_geometry(atlas,l) || !base)return false;
            const ReTile *anim=re_vertex_map(atlas,base);
            ReSurface sample;
            if(anim && !re_surface(&sample,l,anim,1,0))return false;
        }
    }
    if(!drawable)return false;
    *out=(ReClip){atlas,fx,child,mask};
    return true;
}
// The supported expression is a direct scalar binding to an exposed colour.
// Other graphs keep their authored default instead of executing bytecode.
static inline uint32_t re_tint(const ReLayer *l,const ReParams *p,unsigned type,uint32_t def) {
    const ReAttr *attr=re_record(l,type);
    unsigned start=type==22?52:type==28?108:120;
    if(!attr || attr->length!=start+32)return def;
    const uint8_t *e=attr->data+start;
    if(re_u(e)!=28 || re_u(e+4)!=1 || re_u(e+8)!=1 || re_u(e+24)!=4 || re_u(e+12)!=re_u(e+28))return def;
    for(int k=0;k<2;k++)if(re_u(e+12)==p->key[k])return p->color[k];
    return def;
}
static inline uint32_t re_node_color(const ReLayer *l,const ReParams *p,unsigned key,uint32_t def) {
    const ReAttr *attr=re_record(l,135);
    if(!attr || key>3 || attr->length!=292 || re_u(attr->data+176)!=112 ||
       !(re_u(attr->data)&(64u<<(key*8))))return def;
    const uint8_t *e=attr->data+180+key*28;
    if(re_u(e)!=1 || re_u(e+4)!=1 || re_u(e+20)!=4 || re_u(e+8)!=re_u(e+24))return def;
    for(int i=0;i<2;i++)if(re_u(e+8)==p->key[i])
        return (def&0xff000000u)|(p->color[i]&0xffffffu);
    return def;
}
// The ungrouped nodes are the shared base. A caller can add one named
// material group while leaving all unrelated groups off.
static inline bool re_variant(ReClip *dst,const ReClip *clip,int group) {
    const ReEfx *fx=clip->scene;
    if(group< -1 || group>=(int)fx->groups)return false;
    uint64_t used=0;
    for(unsigned k=0;k<fx->groups;k++)used|=fx->group[k];
    *dst=*clip;
    dst->layers&=~used|(group<0?0:fx->group[group]);
    for(unsigned i=0;i<fx->n;i++)if((dst->layers&(UINT64_C(1)<<i)) &&
        re_field(fx->layer+i,RE_SPAWN) && !re_field(fx->layer+i,RE_LENS))return true;
    return false;
}
static inline ReVec re_visible_plane(const ReView *v,ReVec p,float depth,float *scale) {
    ReVec ray=re_mad(v->eye,p,-1);
    float len=sqrtf(re_dot(ray,ray));
    float bias=len>1 ? fminf(.26f,depth/len) : 0;
    *scale*=1-bias;
    return re_mad(p,ray,bias);
}
// A directional emitter has a shared axis. For a radial emitter derive
// travel from the birth point relative to its local offset. A central
// cutout sheet expands by scale, without acquiring a default +Y launch.
static inline ReVec re_billboard_motion(const uint8_t *v,ReVec birth,ReVec origin,
                                        float scale,float t,uint32_t seed) {
    if(!v)return birth;
    ReVec dir;
    if(re_u(v+68)==2){
        ReVec delta=re_mad(birth,origin,-1.f);
        delta=re_mad(delta,re_v3(v+44),-scale);
        dir=re_normalize(&delta)?delta:re_vec(0,0,0);
    }else{
        dir.x=re_range(&seed,v+4);
        dir.y=re_range(&seed,v+12);
        dir.z=re_range(&seed,v+20);
    }
    float speed=re_range(&seed,v+28);
    float factor=re_range(&seed,v+36);
    ReVec p=re_mad(birth,dir,scale*re_series(speed,factor,t)/60.f);
    p.y-=.5f*scale*9.8f*re_range(&seed,v+72)*t*t/3600.f;
    return p;
}
// The source lens is an asymmetric chromatic cutout. Tint, emissive
// scale and opacity have distinct roles. Fit the shoulder of an SDR
// response, avoiding a linear fade of the peak across the entire lifetime.
static inline float re_lens_response(float fade,float rate,float brightness,float opacity) {
    if(!(fade>0 && opacity>0 && rate>0 && brightness>0))return 0;
    float energy=re_clip(rate*brightness,0.f,64.f)*re_unit(fade);
    return re_unit((1.f-expf(-energy*2.64f))*sqrtf(re_unit(opacity)));
}

// Switch 2818730 stores four consecutive (base, variation) pairs at
// 24/32/40/48. Some editors label these values one float late. The
// 10 x .4 horizontal flash, .06 embers, 2.5 lens rotated by pi and
// 3.0 expanding dust distinguish the fields. No time-dependent RNG.
typedef struct { float angle,size,x,y; } ReSpritePose;
static inline ReSpritePose re_sprite_pose(const uint8_t *b,const uint8_t *anim,float age,uint32_t seed){
    ReSpritePose p;
    p.angle=re_range(&seed,b+24);
    p.size=re_range(&seed,b+32);
    p.x=re_range(&seed,b+40);
    p.y=re_range(&seed,b+48);
    if(anim){
        p.size+=re_series(re_f(anim),re_f(anim+8),age);
        p.x+=re_series(re_f(anim+16),re_f(anim+24),age);
        p.y+=re_series(re_f(anim+32),re_f(anim+40),age);
    }
    return p;
}

static inline void re_billboard(ReDraw *d,const ReAtlas *a,const ReLayer *l,const ReInstance *inst,
                                ReParticle ev,unsigned count){
    const uint8_t *b=re_field(l,RE_SPRITE),*uv=re_field(l,RE_UV);
    if(!b || !uv || ev.fade<=0)return;
    const uint8_t *anim=re_field(l,RE_SCALE),*parent=re_field(l,RE_PARENT);
    const uint8_t *vel=re_field(l,RE_VELOCITY),*shape=re_field(l,RE_SHAPE);
    uint32_t rgba=re_tint(l,&inst->params,22,re_u(b+4));
    ReVec tint=re_rgb(rgba);
    const bool grade=re_field(l,RE_GRADE)!=NULL;
    for(unsigned j=0;j<count;j++){
        uint32_t seed=re_noise(ev.seed+(j+1)*2317u);
        unsigned pattern=seed;
        if(re_u(uv+12)>1 && (re_u(uv+24)&8)){
            float tick=floorf(ev.age*re_clip(re_f(uv+16),0,64));
            pattern=(unsigned)fminf(tick,re_u(uv+12)-1.f);
        }
        const ReTile *tile=re_lookup(a,l,pattern);
        if(!tile)continue;
        ReSpritePose pose=re_sprite_pose(b,anim,ev.age,seed);
        float angle=pose.angle,size=pose.size*inst->scale;
        float sx=pose.x,sy=pose.y;
        if(!(size>0 && sx>0 && sy>0))continue;
        ReVec pivot=parent && parent[36]?inst->attached:inst->origin;
        ReVec p=pivot;
        if(shape){
            ReVec delta=re_vec(0,0,0);
            delta.x=re_range(&seed,shape);
            delta.y=re_range(&seed,shape+8);
            delta.z=re_range(&seed,shape+16);
            p=re_mad(p,delta,inst->scale);
        }
        p=re_billboard_motion(vel,p,pivot,inst->scale,ev.age,seed);
        if(inst->impulse){
            float rate=re_f(b+12);
            float w=size*sx;
            const uint8_t *cut=re_field(l,RE_ALPHA);
            bool dust=cut && vel && re_u(vel+68)==2 && re_f(cut+4)>re_f(cut+8);
            if(dust)w*=.608f;
            ReVec c=re_sdr(tint,rate>30?.26f:.12f);
            if(dust && c.x>c.y && c.y>c.z){
                c=re_sdr(tint,.51f);
                c.y=re_lerp(c.y,c.x,.14f);
            }
            float alpha=ev.fade*(rgba>>24)/255.f;
            if(grade && rate<=2.f)alpha*=.53f;
            if(dust)alpha*=re_unit(.24f+ev.age*.17f)*(.535f+.211f*ev.fade);
            re_sprite(d,p,w,w*sy/sx,angle,tile,re_color(c,alpha));
            if(rate>20 && count==1 && !re_field(l,RE_ALPHA)){
                re_sprite(d,p,w*.76f,w*.76f*sy/sx,angle,tile,re_color(re_sdr(tint,.68f),alpha*.8f));
            }
        }else if(grade){
            // Cutout / colour grading. Two short-lived layers overlap at
            // their own spawn times, with a stable UV choice per birth.
            ReVec c=re_sdr(tint,.28f);
            float s=size*sx*.72f;
            float gain=ev.fade;
            if(shape){
                // A stationary emissive knot already has a sampled 3-D
                // position. Expanding that offset again lights the rim.
                if(vel)p=re_mad(p,re_mad(p,pivot,-1),.41f);
                else s*=.88f;
                float on=re_smoothstep((ev.age+.32f)*.354f);
                gain*=.148f+.852f*on;
                s*=.539f+.66f*re_smoothstep(gain);
            }
            re_sprite(d,p,s*1.53f,s*1.53f,angle,tile,re_color(c,.36f*gain));
            re_sprite(d,p,s,s,angle,tile,re_color(c,.98f*gain));
            re_sprite(d,p,s,s,angle,tile,re_color(re_mix(c,re_vec(1,1,1),.62f),.73f*gain));
        } else if(re_u(b)&4){
            // Chromatic rim. Preserve hue from the actual image; use a
            // forward projection only for this luminous lens layer.
            const uint8_t *mat=re_field(l,RE_MATERIAL);
            float brightness=mat?re_f(mat+96):1.f;
            float alpha=re_lens_response(ev.fade,re_f(b+12),brightness,(rgba>>24)/255.f);
            float w=.84f*size*sx;
            // Centre the actual UV aperture in camera axes. Applying a
            // second rotation to the pivot would swing the rainbow off axis.
            p=re_mad(p,d->view.x,w*re_f(b+68));
            p=re_mad(p,d->view.y,-w*sy/sx*re_f(b+72));
            p=re_visible_plane(&d->view,p,76.f,&w);
            ReVec lens=re_mul(re_mix(tint,re_vec(1,1,1),.46f),.81f);
            re_sprite(d,p,w,w*sy/sx,angle,tile,re_color(lens,alpha));
        } else if(count>1 && vel){
            float s=.54f*size*sx;
            float pulse=re_unit(1.f-ev.age/(ev.life*.55f));
            s*=1.f+.081f*pulse;
            p.y+=.254f*inst->scale;
            p=re_visible_plane(&d->view,p,55.f,&s);
            float gain=re_clip(log1pf(fmaxf(0,re_f(b+12)))*.102f,0,.95f);
            // The dense footprint should break up as its lifetime runs
            // out. A power curve alone leaves a visible sheet until expiry.
            float disperse=re_smoothstep((.46f-ev.fade)*5.1f);
            float alpha=gain*powf(ev.fade,.335f)*(1.f+.121f*disperse)*re_smoothstep((ev.fade-.04f)*4.83f);
            re_sprite(d,p,s,s*sy/sx,angle,tile,re_color(re_sdr(tint,.52f),alpha));
        } else {
            float rate=re_f(b+12);
            bool streak=tile->w*a->w>tile->h*a->h*3;
            float w=size*sx*(streak?.30f:.66f);
            p=re_visible_plane(&d->view,p,64.f,&w);
            float h=w*sy/sx*(streak?.63f:1.f);
            ReVec cold=re_sdr(tint,.39f);
            if(rate>1 && !streak) {
                // Contract the scattered light as the emitter loses
                // energy. The sharp centre and the thin horizontal cut
                // retain their authored duration and projected dimensions.
                float glow=re_smoothstep((ev.fade-.15f)*5.75f);
                float haze=w*(2.38f-.23f*ev.fade)*(.358f+.642f*glow);
                re_sprite(d,p,haze,haze,angle,tile,re_color(re_sdr(tint,.47f),sqrtf(ev.fade)*.42f));
            }
            re_sprite(d,p,w,h,angle,tile,re_color(cold,ev.fade*(rate<=1?.42f:1.f)));
            if(rate>1) {
                float m=streak?.94f:.54f;
                re_sprite(d,p,w*m,h*m,angle,tile,re_color(re_sdr(tint,.86f),ev.fade));
            }
        }
    }
}

static inline ReVec re_rotate(ReVec p,ReVec s,ReVec c) {
    float x=c.z*p.x-s.z*p.y,y=s.z*p.x+c.z*p.y;
    float z=s.x*y+c.x*p.z;
    return re_vec(c.y*x+s.y*z,c.x*y-s.x*p.z,c.y*z-s.y*x);
}
// Transform3D position and scale apply to authored node coordinates, not
// the on-screen pen width. Animate the basis once per emission. Rotational
// noise has a separate stream so that it cannot change the particle list.
typedef struct {
    ReVec offset,scale,sine,cosine;
    bool rotate;
} ReNodeFrame;
static inline ReNodeFrame re_node_frame(const ReLayer *l,float t,uint32_t seed){
    const uint8_t *pose=re_field(l,RE_TRANSFORM),*rot=re_field(l,RE_ROTATE);
    ReNodeFrame frame={.scale={1,1,1}};
    ReVec angle=re_vec(0,0,0);
    if(pose){
        frame.offset=re_v3(pose);
        angle=re_v3(pose+12);
        frame.scale=re_v3(pose+24);
    }
    if(rot){
        uint32_t state=re_noise(seed^0x3fee19c1u);
        float add[3];
        for(unsigned k=0;k<3;k++){
            float speed=re_range(&state,rot+4+8*k);
            float factor=re_range(&state,rot+28+8*k);
            add[k]=re_series(speed,factor,t);
        }
        angle=re_mad(angle,re_vec(add[0],add[1],add[2]),1);
    }
    frame.rotate=angle.x!=0 || angle.y!=0 || angle.z!=0;
    if(frame.rotate){
        // The tested rotated nodes have X animation and neutral local
        // Euler angles. Other rotation orders remain an approximation.
        frame.sine=re_vec(sinf(angle.x),sinf(angle.y),sinf(angle.z));
        frame.cosine=re_vec(cosf(angle.x),cosf(angle.y),cosf(angle.z));
    }
    return frame;
}
static inline ReVec re_node_vector(const ReNodeFrame *frame,ReVec v){
    ReVec q=re_vec(v.x*frame->scale.x,v.y*frame->scale.y,v.z*frame->scale.z);
    return frame->rotate?re_rotate(q,frame->sine,frame->cosine):q;
}

// Derivative of a moving node in local coordinates. Blend the two
// neighbouring segment velocities at the keys to avoid a sudden kink.
static inline ReVec re_node_velocity(const uint8_t *b,unsigned k,ReVec dir,float r){
    const uint8_t *from=b+16+44*k,*to=from+44;
    ReVec delta=re_mad(re_v3(to+12),re_v3(from+12),-1);
    ReVec flow=re_vec(dir.x*delta.x,dir.y*delta.y,dir.z*delta.z);
    return re_mad(re_mad(re_v3(to),re_v3(from),-1),flow,r);
}

// Interpolate the four XYZ regions with an independent direction, size,
// UV selection, travel speed and time of death per emitted point.
// Integrate light over spatial groups of bright moving streaks in a
// standard-range scene. Accumulate local moments around the emitter so
// large world coordinates do not turn a tiny clump into a wide flash.
// Classify by birth direction: the same nodes stay together as they move.
typedef struct { ReVec centre,rgb; float mass,second,footprint; } ReRadiance;
static inline void re_scatter_add(ReRadiance *g,ReVec delta,ReVec c,float size,float span,
                                  float alpha,float gain){
    float mass=size*span*alpha*gain;
    if(!(mass>0))return;
    g->mass+=mass;
    g->centre=re_mad(g->centre,delta,mass);
    g->second+=mass*re_dot(delta,delta);
    g->footprint+=mass*span*span;
    g->rgb=re_mad(g->rgb,c,mass);
}
static inline void re_scatter_draw(ReDraw *d,const ReTile *tile,ReVec origin,const ReRadiance *g){
    if(!(g->mass>.0001f))return;
    float inv=1.f/g->mass;
    ReVec mean=re_mul(g->centre,inv),tint=re_mul(g->rgb,inv);
    float spread=fmaxf(0,g->second*inv-re_dot(mean,mean));
    float area=12.8f*spread+3.2f*g->footprint*inv;
    if(!(area>.0001f))return;
    float width=sqrtf(area);
    float density=6.07f*g->mass/area;
    float alpha=.735f*(1.f-expf(-density));
    // Resolve the diffuse layer closer to the viewer by a fraction of
    // its own radius. A hard surface can still occlude the entire flash.
    // Use the near surface of each luminous spray, including how its
    // projected radius changes as its centroid crosses the contact.
    float distance=re_clip(.348f-.31f*re_dot(d->view.z,mean)/width,.162f,.456f);
    ReVec centre=re_visible_plane(&d->view,re_mad(origin,mean,1.f),distance*width,&width);
    re_sprite(d,centre,width,width,0,tile,re_color(re_sdr(tint,.13f),alpha));
}

// After the fast nodes have left, the remaining cloud has a rolling
// front and a slower, higher wake. Work entirely in the seeded emission
// basis. Neither the camera nor the moving attachment steers a particle.
typedef struct {
    ReVec offset;
    float hold,release,edge;
} ReAfterglow;
static inline ReAfterglow re_afterglow(ReVec dir,ReVec wind,float elapsed,float phase,
                                       float speed,float variation,float radius) {
    if(elapsed<=1.15f)return (ReAfterglow){0};
    float along=re_dot(wind,dir);
    float front=re_smoothstep((along-.13f)*1.52f);
    float roll=re_smoothstep((elapsed-1.15f)*2.51f);
    float drop=re_smoothstep((elapsed-1.316f)*1.726f);
    float loft=(1-front)*re_smoothstep((dir.y-.18f)*2.92f);
    ReVec side=re_vec(-wind.z,0,wind.x);
    float curl=drop*loft*(.19f+.182f*phase);
    float fan=(.268f*phase-.094f)*front-.146f*(1.f-loft)*(1.f-front);
    // The outer wake turns back into the rolling front. Retain a
    // separation between the two sides even as they travel together.
    float lee=re_smoothstep((-re_dot(side,dir)+.028f)*3.5f);
    float wake=(.34f+.202f*front)*lee*re_smoothstep((elapsed-1.28f)*2.69f);
    float sweep=.339f*front*drop;
    float eddy=front*(1.f-lee)*re_smoothstep((elapsed-1.686f)*4.05f);
    float sideways=curl+wake+sweep+.238f*eddy;
    float drift=(.064f*front+fan-.032f)*roll-.842f*curl;
    drift-=(.586f+.265f*front)*wake+.682f*sweep+.22f*eddy;
    // The outer, cooler part of a rising cloud loses momentum first.
    // Advect it in the birth frame, together with the hotter, denser core.
    float slip=loft*re_smoothstep((elapsed-1.195f)*3.31f);
    drift-=slip*(.026f*(1.f-re_smoothstep(3.2f*(elapsed-1.66f)))+.17f*re_smoothstep((.89f-phase)*1.67f));
    ReVec p=re_mad(re_mul(wind,drift),side,sideways);
    float fall=(.075f+.042f*variation)*drop;
    p.y=.036f*slip*(1.f-drop)+(.175f*front-.34f*fan)*roll+.659f*curl+.38f*sweep
        +(.71f-.157f*front)*wake+.128f*eddy-fall;
    // Mid-height points settle sooner than the crest of the wake.
    p.y-=.022f*front*(1.f-phase)*roll;
    p.y-=.178f*loft*(1.f-loft)*roll;
    // The residual light belongs to the existing slow particles. Nothing
    // is spawned on expiration. Give cool points and hot centres different
    // shoulders even when Speed hits the same upper duration limit.
    float hold=re_smoothstep((phase-.54f)*2.23f)*re_smoothstep((radius-.60f)*3.54f);
    float release=re_smoothstep((elapsed-1.457f-.074f*phase)*2.93f);
    release*=re_smoothstep((.86f-speed)*5.5f);
    float edge=front*re_smoothstep((elapsed-1.336f)*4.17f);
    // The rising edge and the faster, free-moving tail separate after
    // the main cloud has passed. All offsets are in the birth frame.
    float lift=re_smoothstep((elapsed-1.187f)*4.8f);
    float spray=front*re_smoothstep((dir.y-.085f)*6.72f);
    float crosswind=re_smoothstep((speed-.692f)*17.8f)*lift;
    p.y+=.138f*lift*spray;
    p=re_mad(p,wind,.083f*crosswind*(1.f-front));
    p.y+=.025f*crosswind*(1.f-front)-.021f*loft*roll*(1.f-phase);
    float settle=.0185f*re_smoothstep((elapsed-1.57f)*7.4f)
                 -.014f*re_smoothstep((elapsed-1.775f)*16.f);
    p.y-=edge*((1.f-hold)*settle);
    p=re_mad(p,wind,-.011f*edge*drop*(1.f-hold));
    return (ReAfterglow){p,hold*(1.f-.086f*front)*roll,release,edge};
}

// Below the crest, the forward-moving inner points fill the low-energy
// part of the trail. Their offset settles independently of light intensity:
// fading the point must not pull it back along its trajectory.
typedef struct {
    float drift,light,absorb;
} ReCloudWake;
static inline ReCloudWake re_cloud_wake(float elapsed,float along,float elevation,
                                        float speed,float rim){
    if(elapsed<=1.15f)return (ReCloudWake){0};
    float wake=re_smoothstep((elapsed-1.164f)*5.78f)*(1.f-re_smoothstep((elapsed-1.428f)*7.78f));
    float rising=re_smoothstep((elevation+.225f)*9.f);
    float filling=re_smoothstep((along+.02f)*6.4f)*rising;
    float flow=re_smoothstep((elapsed-1.273f)*8.62f)*(1.f-re_smoothstep((elapsed-1.49f)*13.82f));
    float inner=flow*filling*(1.f-rim);
    float drift=filling*(1.f-rim)*re_smoothstep((elapsed-1.15f)*3.76f);
    drift*=1.f-re_smoothstep((elevation+.04f)*6.67f);
    float front=re_smoothstep((along-.32f)*3.16f)*rim;
    float upper=re_smoothstep((elevation-.16f)*4.4f)*(1.f-rim);
    float mist=re_smoothstep((speed-.693f)*22.f)*re_smoothstep((elevation-.23f)*5.53f);
    float absorb=wake*fmaxf(front,fmaxf(1.215f*upper,.48f*mist))+.295f*inner;
    return (ReCloudWake){drift,inner,fminf(absorb,1.48f)};
}

// The broad, middle and white sprites add into the same pixels. Tighten
// the inner two on lingering bright nodes, leaving their emitter space,
// lifetime and the faint end of the intensity curve alone.
typedef struct { float focus,loss; } ReGlintExposure;
static inline ReGlintExposure re_glint_exposure(ReAfterglow glow,float elapsed,
                                                  float u,float fade,float chill){
    if(elapsed<=1.21f)return (ReGlintExposure){0};
    float warm=re_smoothstep((elapsed-1.21f)*5.45f);
    float held=re_smoothstep(glow.hold*2.12f)*(1.f-glow.edge);
    float focus=warm*held*re_smoothstep((fade-.36f)*2.6f);

    // Let faint points keep their coverage. Fast grains lose the last
    // part of the shoulder independently as their own lifetime ends.
    float passing=chill*re_smoothstep((elapsed-1.36f)*7.f);
    float dispersed=glow.edge*re_smoothstep((elapsed-1.48f)*4.55f);
    float roll=4.f*glow.release*(1.f-glow.release);
    float loss=.14f*passing+dispersed*roll*.042f*(1.f-glow.hold);
    loss*=re_smoothstep((fade-.493f)*3.60f);
    float late=glow.edge*re_smoothstep((elapsed-1.783f)*18.f);
    loss+=.029f*late*re_smoothstep((fade-.426f)*5.65f);
    loss+=.012f*warm*(1.f-glow.release)*re_smoothstep((fade-.65f)*6.f);
    loss+=.052f*passing*re_smoothstep((u-.81f)*6.9f);
    return (ReGlintExposure){focus,loss};
}

static inline void re_nodes(ReDraw *d,const ReAtlas *atlas,const ReLayer *l,const ReInstance *inst) {
    const uint8_t *b=re_field(l,RE_NODES),*spawn=re_field(l,RE_SPAWN),*life=re_field(l,RE_LIFE);
    uint32_t base=re_noise(inst->seed+(unsigned)l->id*2789u);
    bool outer=(re_u(b)&2)==0,stretch=re_u(b+208)!=0;
    unsigned count=re_frames(&base,spawn+8);
    float t=inst->age-re_frames(&base,spawn+44);
    if(t<0 || t>128)return;
    // An instant outer burst can fill a whole node buffer. Do not
    // truncate an explicit multi-buffer emission to a single buffer.
    if(outer && count && !re_u(b+228) && count<re_u(b+12))count=re_u(b+12);
    if(count>512)return;
    const ReTile *patterns[64]={0};
    unsigned tiles=re_u(re_field(l,RE_UV)+12);
    for(unsigned i=0;i<tiles;i++) patterns[i]=re_lookup(atlas,l,i);
    bool cloud=!inst->impulse && !stretch && !outer;
    bool jet=inst->impulse && stretch && outer;
    if(jet)for(unsigned i=0;i<tiles;i++)patterns[i]=re_streak_tile(atlas,patterns[i]);
    bool scatter=jet && !d->compact && count>=32 && tiles==1;
    ReRadiance groups[8]={0};
    ReNodeFrame frame=re_node_frame(l,t,base);
    ReVec origin=re_mad(inst->origin,frame.offset,inst->scale);
    uint32_t start=base;
    float azimuth=6.2831853f*re_rand(&start);
    ReVec drift_axis=re_direction(azimuth,0);
    float speed_origin=re_rand(&start);
    uint32_t keys[4];
    for(unsigned k=0;k<4;k++)keys[k]=re_node_color(l,&inst->params,k,re_u(b+40+44*k));
    for(unsigned i=0;i<count;i++){
        uint32_t s=re_noise(base+i*9781u);
        ReParticle ev=re_event(life,base,i,t);
        float az=re_rand(&s)*6.2831853f,vertical=2*re_rand(&s)-1;
        // Stratify a dense point cloud on the sphere before adding the
        // per-point jitter. Keep bursts random but avoid large empty sectors.
        if(cloud && count>=32){
            az=azimuth+i*2.39996323f+.22f*(az-3.14159265f);
            vertical=2.f*(i+.5f+.49f*vertical)/count-1.f;
        }
        ReVec dir=re_direction(az,vertical);
        float radial=re_rand(&s);
        float radius=stretch?.82f+.18f*radial:cbrtf(.02f+.98f*radial);
        // Explosive streaks fill the inside as well as the outer shell.
        if(jet)radius=.105f+.895f*powf(radial,.69f);
        float sample=re_rand(&s);
        if(cloud && count>=32){
            // Decorrelate the velocity strata from elevation and longitude.
            float index=speed_origin+i*.41421356f+(sample-.5f)/count;
            sample=index-floorf(index);
        }
        float speed=re_clip(re_f(b+220)+(2*sample-1)*re_f(b+224),.15f,8.f);
        float phase=re_rand(&s),variation=re_rand(&s);
        float duration=ev.life;
        if(inst->impulse){
            if(ev.life<=1.f)duration=7.f+phase*7.f;
        }else if(outer)duration*=1.44f+.32f*phase;
        else if(cloud){
            float slow=re_unit((1.07f-speed)*2.3f);
            // Keep the tail inside the emitter window, including the
            // slowest samples. Use the same clock for colour and opacity.
            if(!(ev.life>0))continue;
            // Decelerate only near the end of the last colour interval.
            // The duration cap also bounds the lifetime of very slow nodes.
            float coast=re_smoothstep((phase-.54f)*2.38f)*re_smoothstep((radius-.69f)*4.8f);
            float drift=(1.f+slow*(.21f+.22f*variation))/speed;
            float brake=re_smoothstep((t/(ev.life*drift)-.76f)*4.25f);
            brake*=re_smoothstep((t/ev.life-1.20f)*5.f);
            duration*=fminf(2.26f,drift*(1.f+.028f*coast*brake));
        }
        else duration*=.975f+.238f*phase;
        if(!(duration>0 && t<duration))continue;
        float u=t/duration;
        float rate=outer?.71f+.12f*speed:.80f+.14f*speed;
        if(inst->impulse)rate=.69f+.085f*speed;
        else if(cloud)rate=1;
        float progress=re_unit(u*rate);
        // Each node crosses the four authoring keys at its own sampled
        // speed. The slow end of that same distribution supplies the tail.
        float travel_time=progress;
        // The quick lower particles are quenched as the suspended
        // fringe rises. Use one continuous envelope for the entire cloud.
        // 'u' measures a particle's own lifetime. 'elapsed' measures
        // the shared emitter envelope and can exceed one for slow nodes.
        float elapsed=cloud?t/ev.life:0;
        float lift=cloud?re_smoothstep((elapsed-.271f)*1.88f):0;
        float settle=cloud?re_smoothstep((elapsed-.698f)*1.53f):0;
        if(cloud)travel_time+=.16f*progress*(1.f-progress)*(1.f-progress);
        float idx=3*travel_time;
        unsigned k=(unsigned)fminf(2,idx);
        const uint8_t *from=b+16+44*k,*to=from+44;
        ReVec offset=re_mix(re_v3(from),re_v3(to),idx-k);
        ReVec area=re_mix(re_v3(from+12),re_v3(to+12),idx-k);
        float reach=outer?.92f:stretch?.85f:1.02f-.13f*progress;
        // Spanning streak nodes use the local box's half extent. The
        // world extent also includes the actual Transform3D scale.
        if(inst->impulse)reach=jet?1.068f:1.f;
        else if(outer && stretch){
            // Slow the elongated debris only as it leaves the luminous
            // shell. Smoothly approach the last key without a position jump.
            reach*=1.f-.069f*progress*progress;
        }
        else if(cloud){
            float release=re_smoothstep((speed-.651f)*4.16f);
            float rise=re_unit((elapsed-.15f)*1.35f);
            dir.y=dir.y*(.975f-.142f*rise-(.461f-.061f*release)*lift)+.188f*lift;
            reach=(.526f+.385f*release)*(1.f+.041f*progress);
            reach*=.921f+.079f*re_smoothstep(elapsed/.735f);
            // The last slow sparks travel together as the cloud lifts.
            // Dampen horizontal dispersion in emitter space, independently
            // of the camera. Keep a little depth between adjacent particles.
            float release_pulse=re_smoothstep((.474f-elapsed)*3.48f);
            dir.x*=1.f+.225f*release_pulse-.125f*settle;
            dir.z*=1.f+.15f*release_pulse-.114f*settle;
            dir.y*=1.f-.134f*release_pulse;
            radius=sqrtf(radius*(.34f+.66f*radius));
        }
        ReVec travel=re_vec(dir.x*area.x,dir.y*area.y,dir.z*area.z);
        float local_scale=inst->scale*(jet?.5f:1.f);
        ReVec step=re_node_vector(&frame,travel);
        ReVec p=re_mad(origin,step,radius*reach*local_scale);
        p=re_mad(p,re_node_vector(&frame,offset),local_scale);
        if(!outer && !inst->impulse)p.y+=(.28f+.18f*progress)*inst->scale;
        ReAfterglow glow={0};
        float chill=0, cooling_front=0;
        if(cloud){
            glow=re_afterglow(dir,drift_axis,elapsed,phase,speed,variation,radius);
            p=re_mad(p,glow.offset,inst->scale);
            float tail_drift=re_unit((elapsed-1.18f)*2.63f);
            float fall=re_smoothstep((elapsed-1.292f)*2.55f);
            p.y+=(.039f+.069f*lift-.017f*settle-.102f*fall)*inst->scale;
            p=re_mad(p,drift_axis,(.211f*lift+(.176f-.253f*tail_drift)*settle)*inst->scale);
        }
        idx=3*progress;
        k=(unsigned)fminf(2,idx);
        uint32_t c0=keys[k],c1=keys[k+1];
        ReVec c=re_mix(re_rgb(c0),re_rgb(c1),idx-k);
        float fade=re_lerp((float)(c0>>24),(float)(c1>>24),idx-k)/255.f;
        // Do not extinguish a zero-alpha fourth key twice.
        if(!cloud || (keys[3]>>24))fade*=re_unit((1-u)*4.5f);
        if(fade<=.01f)continue;
        float size=fabsf(re_range(&s,b+200))*inst->scale;
        float length=fabsf(re_range(&s,b+212))*inst->scale;
        float rot=re_range(&s,b+192);
        if(stretch)rot=atan2f(re_dot(dir,d->view.y),re_dot(dir,d->view.x));
        float w=stretch?fmaxf(1.7f,size*1.05f):size*(outer?1.13f:.72f);
        if(cloud) {
            float rim=re_unit((radius-.54f)*3.f);
            float tail=re_unit((elapsed-1.f)*1.39f);
            w*=.89f+lift*(.023f+.126f*rim)+tail*.042f;
            if(k==2)fade=powf(fade,1.f-re_unit(re_f(b+244))*.79f);
            // The inner cloud dims first. Retain an irregular fringe
            // without prolonging the lifetime of the last nodes.
            fade*=1.f-.64f*lift*(1.f-rim);
            fade*=1.f-.823f*lift*re_unit(-3.f*dir.y);
            float contrast=.33f+.67f*phase;
            float early=re_unit((.41f-elapsed)*4.4f);
            float isolation=re_unit((phase-.37f)*3.1f);
            float energy=1.f-.798f*early*(1.f-isolation)*rim;
            // Retain distinct slow points, avoiding a uniform curtain
            // of bright cores once the fast particles have expired.
            float along=re_dot(dir,drift_axis);
            float trailing=re_unit(.38f-1.72f*along-1.68f*dir.y);
            energy*=1.f-.682f*settle*trailing;
            // Clear the inner points first while the independent long-lived
            // fringe is still spreading. Never extend a node's lifetime.
            float clearing=re_unit((elapsed-.327f)*10.f);
            float release=re_unit((elapsed-.47f)*5.f);
            energy*=1.f-.148f*clearing*(1.f-release)*(1.f-.32f*rim);
            energy*=1.f-.079f*lift*(1.f-settle)*(1.f-.67f*rim);
            energy*=1.f-.213f*re_unit((lift-.48f)*2.08f)*re_unit((.352f-phase)*4.2f);
            fade=re_unit(energy*fade*re_lerp(contrast,1.17f,tail));
            if(elapsed>1.15f){
                ReCloudWake wake=re_cloud_wake(elapsed,along,dir.y,speed,rim);
                float drift=wake.drift,inner=wake.light;
                cooling_front=wake.absorb;
                p=re_mad(p,drift_axis,.154f*drift*inst->scale);
                p.y-=.126f*drift*inst->scale;
                fade+=inner*fade*(1.f-fade);
                fade+=.68f*inner*fade*(1.f-fade);
                fade*=1.f-.81f*drift*re_smoothstep((elapsed-1.538f)*9.5f);
                w*=1.f+.144f*inner;
                // Redistribute midtone opacity to keep faint, fast points
                // readable. Both terms vanish at zero and full coverage.
                float band=re_smoothstep((speed-.684f)*18.9f)*rim*re_smoothstep((along+.02f)*3.5f);
                band*=re_smoothstep((elapsed-1.213f)*5.1f);
                float passing=band*re_smoothstep((u-.65f)*4.5f);
                chill=re_smoothstep((speed-.698f)*33.f)*re_smoothstep((elapsed-1.18f)*3.67f)*rim;
                float spray=re_smoothstep((speed-.64f)*21.f)*re_smoothstep((dir.y-.19f)*4.8f);
                spray*=rim*re_smoothstep((elapsed-1.28f)*4.f)*re_smoothstep((fade-.175f)*6.21f);
                fade+=fmaxf(passing,.561f*spray)*fade*(1.f-fade);
            }
            if(glow.release>0 || glow.hold>0){
                float aperture=re_unit((size/inst->scale-.039f)*24.f);
                float retention=glow.hold*aperture;
                float leading=re_smoothstep(1.625f*along);
                float quiet=1.01f-.27f*aperture-.18f*rim-.493f*leading;
                quiet+=1.31f*(1.f-glow.hold)*(1.f-leading);
                fade*=1.f-glow.release*re_unit(quiet+.22f*(1-phase));
                // Intermediate-energy particles clear the wake while the
                // brightest points on its outer edge are still visible.
                float cooling=re_smoothstep((elapsed-1.54f)*5.67f);
                fade*=1.f-(.51f-.32f*leading)*cooling*(1.f-glow.hold);
                float hot=re_unit((1.f-u)*(18.f-5.f*leading));
                fade=re_lerp(fade,fmaxf(fade,hot),retention*re_unit((elapsed-1.34f)*2.4f));
                // Fade before the slowest authored transit ends. A short
                // shoulder lets a hot point cool without leaving a stray
                // quad when the owning request expires.
                float minimum=re_clip(re_f(b+220)-fabsf(re_f(b+224)),.15f,.6667f);
                float end=1.022f-.024f*leading*(1.f-glow.hold);
                fade*=re_smoothstep((end-elapsed*minimum)*18.f);
                // Reduce the cooler side of the front to a faint shoulder.
                // Its point of light remains on the original trajectory.
                float spread=glow.edge*(1.f-retention);
                float diffusion=re_smoothstep((elapsed-1.741f)*7.12f);
                fade*=1.f-spread*(.129f*diffusion+.054f*cooling);
                fade*=1.f-.57f*cooling*(1.f-rim);
                // A dispersed, wider shoulder on the fading outer front.
                float veil=spread*rim*re_smoothstep((elapsed-1.50f)*4.28f);
                fade+=veil*fade*(1.f-fade);
                w*=1.f-.047f*glow.edge+.094f*veil;
            }
            if(fade<=.001f)continue;
            w*=1.f+.064f*early+.179f*lift-.245f*tail;
            // Tiny late particles need a sampling footprint of their own
            // to survive fractional-pixel movement without inflating the
            // large ones. Size is relative to emitter scale, never pixels.
            w*=1.f+.234f*tail*re_unit((.054f-size/inst->scale)*74.f);
        }
        const ReTile *tile=patterns[i%tiles];
        if(jet && length>0){
            // Preserve the authored 3-D extent, with velocity-dependent
            // stretch and separate head/halo response. One pass under load.
            // Follow the moving centre as well as the expanding volume.
            // A ray through the origin is only correct for concentric keys.
            float velocity_key=re_clip(3.f*travel_time-.5f,0,2);
            unsigned a=(unsigned)fminf(velocity_key,1.f);
            ReVec a0=re_node_velocity(b,a,dir,radius*reach);
            ReVec a1=re_node_velocity(b,a+1,dir,radius*reach);
            ReVec flow=re_mix(a0,a1,velocity_key-a);
            ReVec flight=re_node_vector(&frame,flow);
            if(!re_normalize(&flight))flight=dir;
            float span=length*(.99f+.126f*speed)*(1.f-.64f*u)*(.60f+.80f*variation);
            float width=w*(.403f+.221f*phase);
            if(scatter){
                unsigned group=(dir.x<0) | ((dir.y<0)<<1) | ((dir.z<0)<<2);
                float intensity=re_lerp(re_f(b+48+44*k),re_f(b+92+44*k),idx-k);
                // The first leg of the spray emits a shared flash.
                // Resolve it into individual jets through the next leg.
                float overlap=1.f-re_smoothstep(2.16f*(u-.206f));
                float gain=re_clip(intensity*.01f,0,1)*overlap;
                re_scatter_add(groups+group,re_mad(p,origin,-1),c,size,span,fade,gain);
            }
            ReVec hot=re_sdr(c,.71f);
            if(hot.x>hot.y && hot.y>hot.z)hot.y=re_lerp(hot.y,hot.x,.37f);
            if(!d->compact)
                re_spark(d,tile,p,flight,width,span,re_sdr(c,.33f),.401f*fade,true);
            re_spark(d,tile,p,flight,width,span,hot,1.39f*fade,false);
            continue;
        }
        float h=stretch?w+length*(outer?.75f:.95f)*(1-.7f*u):w;
        ReVec light=re_sdr(c,outer?.69f:stretch?.78f:.66f);
        if(outer && !inst->impulse && c.z>c.y && c.y>c.x)light.y=re_lerp(light.y,light.z,.37f);
        if(inst->impulse){
            if(!d->compact)re_sprite(d,p,h*1.45f,w*2.f,rot,tile,
                                      re_color(re_sdr(c,.18f),fade*.48f));
            re_sprite(d,p,h,w,rot,tile,re_color(re_sdr(c,.54f),fade));
            continue;
        }
        if(cloud){
            // Preserve hue at low coverage and leave headroom for the
            // core. Derive the SDR response from all three channels, even
            // when two channels have the same maximum (e.g. pure cyan).
            float shoulder=.536f-.176f*re_unit((t-6.f)/5.f);
            float residual=glow.release*glow.release*.341f*(1.f-.57f*glow.hold);
            float tint=1.f-(.133f+.025f*(1.f-glow.hold))*glow.edge*(1.f-residual);
            float burn=re_unit(1.f-(elapsed-.155f)*7.f);
            ReVec rim=re_mul(re_sdr(c,.273f),.88f);
            ReVec body=re_mul(re_sdr(c,.563f),(.848f-.073f*burn)*tint);
            ReVec core=re_mul(re_sdr(c,.831f),(.826f-.100f*burn)*tint);
            float cool=1.f-.046f*glow.edge;
            if(glow.edge>0 || chill>0){
                // Preserve blue in the thin fringe without adding a white
                // highlight to the hottest nodes. Use the existing three quads.
                float vapour=glow.edge*glow.release*(1.f-glow.hold);
                float absorb=.108f*vapour+.024f*glow.edge*glow.hold;
                rim=re_mul(rim,1.f-.268f*glow.edge+.068f*glow.edge*glow.hold);
                body=re_mul(body,1.f-absorb-.068f*glow.edge*glow.hold);
                core=re_mul(core,1.f-absorb+.04f*glow.edge);
                body.z+=vapour*.032f;
                core.z+=vapour*.027f;
                cool*=1.f-.155f*vapour;
                rim=re_mul(rim,1.f-.19f*chill);
                core=re_mul(core,1.f-.12f*chill);
                body=re_mul(body,1.f-.111f*chill);
                body.z+=.082f*chill;
                core.z+=.073f*chill;
                cool*=1.f-.297f*chill;
                rim.x*=1.f-.172f*chill;
            }
            // Cool the exposed front without whitening the faint fill.
            if(cooling_front>0){
                rim=re_mul(rim,1.f-.242f*cooling_front);
                body=re_mul(body,1.f-.156f*cooling_front);
                core=re_mul(core,1.f-.141f*cooling_front);
                cool*=1.f-.158f*cooling_front;
            }
            body.x*=cool;
            core.x*=cool;
            ReGlintExposure bias=re_glint_exposure(glow,elapsed,u,fade,chill);
            float focus=bias.focus;
            float edge=glow.edge*glow.release;
            if(focus>0 || bias.loss>0 || edge>0){
                body=re_mul(body,1.f-.117f*focus-bias.loss);
                core=re_mul(core,1.f+.27f*focus-bias.loss);
                rim=re_mul(rim,1.f-.056f*focus-.57f*bias.loss);
                // The far edge can cross a pale surface after the hot
                // center has faded. Keep cyan without boosting its energy.
                core.x*=1.f-.214f*focus-.091f*edge;
                body.x*=1.f-.074f*focus-.063f*edge;
            }
            re_sprite(d,p,w*3.11f,w*3.11f,rot,tile,re_color(rim,fade*shoulder));
            float middle=w*(1.f-.143f*focus)*(1.045f+.056f*burn+.078f*re_unit((elapsed-1.f)*1.4f));
            re_sprite(d,p,middle,middle,rot,tile,re_color(body,fade));
            float white=w*(1.f-.355f*focus)*(.65f+.18f*(1.f-lift)+.082f*glow.edge);
            re_sprite(d,p,white,white,rot,tile,re_color(core,fade));
            continue;
        }
        // The short stretched flecks leave a diffuse tail before their
        // sharp centre disappears. Do not dim the longer point cloud.
        if(stretch && !outer){
            float tail=re_smoothstep(1.82f*(u-.318f));
            float softness=.651f*tail;
            re_sprite(d,p,h*1.56f,w*(2.3f+tail),rot,tile,
                      re_color(re_sdr(c,.29f),fade*(.35f+.153f*tail)));
            re_sprite(d,p,h,w,rot,tile,re_color(light,fade*(1.f-softness)));
            continue;
        }
        float shoulder=.35f;
        float spread=outer?1.f+.122f*re_unit(1.61f-2.23f*u):1.f;
        re_sprite(d,p,spread*(stretch?h*1.65f:w*2.82f),spread*w*2.77f,rot,tile,re_color(re_sdr(c,outer?.43f:.34f),fade*shoulder));
        re_sprite(d,p,h,w,rot,tile,re_color(light,fade));
        if(!stretch)re_sprite(d,p,h*.56f,w*.58f,rot,tile,re_color(re_sdr(c,outer?.84f:.75f),fade*.93f));
    }
    if(scatter && d->n<=RM_SCENE_MAX_VERTICES_V1-48)
        for(unsigned i=0;i<8;i++)re_scatter_draw(d,patterns[0],origin,groups+i);
}

static inline float re_wave(const uint8_t *blink,float t,uint32_t seed) {
    if(!blink)return 1;
    float low=re_range(&seed,blink+8),lw=re_range(&seed,blink+16);
    float high=re_range(&seed,blink+24),hw=re_range(&seed,blink+32);
    float a=sinf((low*t/60+re_rand(&seed))*6.2831853f)*lw;
    float b=sinf((high*t/60+re_rand(&seed))*6.2831853f)*hw;
    float lo=re_unit(re_f(blink)),hi=re_unit(re_f(blink+4));
    return re_lerp(lo,hi,re_unit(.54f+.38f*a+.97f*b));
}
static inline void re_sphere(ReDraw *d,const ReAtlas *atlas,const ReLayer *l,const ReInstance *inst,ReParticle ev) {
    const ReMesh *mesh=re_geometry(atlas,l);
    const ReTile *tile=re_lookup(atlas,l,0);
    const uint8_t *b=re_field(l,RE_MESH);
    if((d->compact && !inst->impulse) || !mesh || !tile || !b || !ev.fade)return;
    uint32_t seed=ev.seed;
    float x=re_range(&seed,b+64),y=re_range(&seed,b+72),z=re_range(&seed,b+80);
    const uint8_t *rot=re_field(l,RE_ROTATE);
    if(rot){
        x+=re_series(re_f(rot+4),re_f(rot+28),ev.age);
        y+=re_series(re_f(rot+12),re_f(rot+36),ev.age);
        z+=re_series(re_f(rot+20),re_f(rot+44),ev.age);
    }
    ReVec sine=re_vec(sinf(x),sinf(y),sinf(z)),cosine=re_vec(cosf(x),cosf(y),cosf(z));
    ReSurface surf={0};
    bool mapped=re_surface(&surf,l,re_vertex_map(atlas,tile),ev.seed,ev.age);
    float radius=re_range(&seed,b+112)*inst->scale*(inst->impulse?(mapped?.562f:.89f):.82f);
    float sx=re_range(&seed,b+88)*radius,sy=re_range(&seed,b+96)*radius,sz=re_range(&seed,b+104)*radius;
    ReVec rgb=re_sdr(re_rgb(re_tint(l,&inst->params,28,re_u(b+4))),.15f);
    float gate=re_wave(re_field(l,RE_BLINK),inst->age,inst->seed);
    if(inst->impulse){
        rgb=re_mix(rgb,re_vec(1,1,1),.24f);
        gate=.64f;
    }
    if(mapped){
        gate=(inst->impulse?1.f:gate)*re_emission(&surf);
        if(rgb.x>rgb.y && rgb.y>rgb.z){
            rgb.y=re_lerp(rgb.y,rgb.x,.33f);
            rgb.z=re_lerp(rgb.z,rgb.x,.33f);
        }
    }
    // SDR emissive shoulder on the same triangles. The compact retry
    // preserves the original material, UVs and topology in a single pass.
    bool bright=mapped && inst->impulse && !d->compact && surf.emission>100;
    if(gate<=.015f || !re_room(d,mesh->count*(bright?2u:1u)))return;
    const ReTile *broad=bright?re_surface_slot(atlas,tile,2):NULL;
    RmSceneVertexV1 points[512],aura[512];
    for(unsigned j=0;j<mesh->n;j++){
        const uint8_t *src=mesh->vertices+24*j;
        ReVec p=re_v3(src);
        float u=re_f(src+12),v=re_f(src+16),weight=src[23]/255.f;
        if(mapped){
            p=re_mul(p,re_vertex_displacement(atlas,&surf,u,v));
            u=(u*surf.scale_u+surf.u)/5.f;
            v=(v*surf.scale_v+surf.v)/3.f;
            weight=surf.vertex_alpha?re_lerp(surf.minimum,surf.maximum,powf(weight,surf.alpha)):1;
        }
        p=re_rotate(re_vec(p.x*sx,p.y*sy,p.z*sz),sine,cosine);
        // A highly emissive surface remains readable as the streaks
        // disperse. Preserve the emitter's final expiry on either path.
        float opacity=(mapped && inst->impulse?sqrtf(ev.fade):ev.fade)*gate*weight;
        float facing=1;
        if(mapped && inst->impulse && surf.emission>100){
            // The source sphere has a coarse silhouette. Fade both sides
            // as they turn away so a grazing triangle cannot make a sharp
            // polygonal outline when front and back overlap additively.
            ReVec n=p,eye=re_mad(d->view.eye,re_mad(inst->origin,p,1),-1);
            if(re_normalize(&n) && re_normalize(&eye))facing=fabsf(re_dot(n,eye));
            opacity*=.234f+.766f*re_smoothstep(facing*1.81f);
        }
        if(bright){
            // Both passes follow the same animated UV and vertex alpha.
            // Older atlases reuse the original mask at its original radius.
            float shell=broad?1.058f:1.f;
            float glow=broad?.023f+.87f*re_smoothstep(facing*1.24f):.91f;
            // Move oblique scatter farther behind the shell on the
            // same camera ray. The core keeps its original depth and UV.
            ReVec shell_point=re_mad(inst->origin,p,shell);
            if(broad){
                ReVec ray=re_mad(shell_point,d->view.eye,-1);
                float z=re_dot(ray,d->view.z);
                float spread=inst->scale*(.02f+.18f*(1.f-facing));
                if(z>d->view.near_z)shell_point=re_mad(shell_point,ray,fminf(.12f,spread/z));
            }
            aura[j]=re_vertex(&d->view,shell_point,broad?broad:tile,
                              u,v,re_color(rgb,opacity*glow));
        }
        points[j]=re_vertex(&d->view,re_mad(inst->origin,p,1),tile,u,v,re_color(rgb,opacity));
    }
    for(unsigned j=0;j<mesh->count;j++){
        unsigned k=mesh->indices[j*2]+256u*mesh->indices[j*2+1];
        if(bright)d->vertices[d->n+mesh->count]=aura[k];
        d->vertices[d->n++]=points[k];
    }
    if(bright)d->n+=mesh->count;
}

#include "lightning.h"

static inline void re_streaks(ReDraw *d,const ReAtlas *atlas,const ReLayer *l,
                              const ReInstance *inst,uint32_t seed,float age,unsigned n) {
    const uint8_t *life=re_field(l,RE_LIFE),*vel=re_field(l,RE_VELOCITY);
    const uint8_t *shape=re_field(l,RE_SHAPE),*ribbon=re_field(l,RE_RIBBON);
    const ReTile *tile=re_lookup(atlas,l,0);
    if(!vel || !shape || !tile || !n || n>64)return;
    float start=re_rand(&seed)*6.2831853f;
    for(unsigned i=0;i<n;i++){
        ReParticle ev=re_event(life,seed,i,age);
        if(ev.fade<=0)continue;
        uint32_t s=ev.seed;
        float az=start+i*6.2831853f/n;
        float ang=re_f(shape+73)+re_rand(&s)*re_f(shape+77);
        ReVec dir=re_direction(az,sinf(ang));
        float radius=re_lerp(re_f(shape),re_f(shape+4),re_rand(&s))*inst->scale;
        float speed=re_range(&s,vel+28)*inst->scale/60.f;
        float gravity=re_range(&s,vel+72)*inst->scale*9.8f/3600.f;
        ReVec path[4];float alpha[4];
        for(unsigned k=0;k<4;k++){
            float t=fmaxf(0,age-(3-k)*ev.fade*.55f);
            path[k]=re_mad(inst->origin,dir,radius+re_series(speed,re_f(vel+36),t));
            path[k].y-=.5f*gravity*t*t;
            alpha[k]=ev.fade*(k==0?.05f:k==3?.46f:1.f);
        }
        ReVec tint=re_rgb(re_u(ribbon+4));
        re_tape(d,path,alpha,4,inst->scale*.018f,re_sdr(tint,.65f),tile,0,1);
    }
}

static inline void re_play_layers(ReDraw *d,const ReClip *clip,const ReInstance *inst,bool child) {
    const ReEfx *fx=child?clip->child:clip->scene;
    if(!fx || !(inst->age>=0 && inst->age<=4096 && inst->scale>0 && inst->scale<=1000))return;
    for(unsigned i=0;i<fx->n && !d->overflow;i++){
        if(!child && !(clip->layers&(UINT64_C(1)<<i)))continue;
        const ReLayer *l=fx->layer+i;
        const uint8_t *sp=re_field(l,RE_SPAWN),*life=re_field(l,RE_LIFE);
        if(!sp || !life || re_field(l,RE_HIDDEN) || re_field(l,RE_LENS)) continue;
        if(re_field(l,RE_NODES)){re_nodes(d,clip->atlas,l,inst);continue;}
        uint32_t base=re_noise(inst->seed+(unsigned)l->id*4147u+(child?2841u:0));
        const uint8_t *fixed=re_field(l,1);
        if(fixed && re_u(fixed)>0 && re_u(fixed)<=8)
            base=re_noise(re_u(fixed+4+4*(inst->seed%re_u(fixed))));
        uint32_t clock=base;
        float age=inst->age-re_frames(&clock,sp+44);
        if(age<0)continue;
        unsigned loops=re_u(sp+36),cap=re_u(sp);
        unsigned count=re_frames(&clock,sp+8);
        if(re_field(l,RE_RIBBON)){
            re_streaks(d,clip->atlas,l,inst,base,age,count);continue;
        }
        // Only retain the last MaxParticles simultaneous instances. The
        // timeline is deterministic when sampled out of order or after a pause.
        if(!cap || cap>16 || count>64)continue;
        ReParticle recent[16];
        unsigned n=0;
        while(age>=0 && (!loops || n<loops) && n<4096){
            recent[n%cap]=re_event(life,base,n,age);
            n++;
            unsigned step=re_frames(&clock,sp+16);
            if(!step)break;
            age-=step;
        }
        for(unsigned j=n>cap?n-cap:0;j<n;j++){
            ReParticle p=recent[j%cap];
            if(p.fade<=0)continue;
            if(re_field(l,RE_BOLT))re_bolt(d,clip->atlas,l,inst,p,child);
            else if(re_field(l,RE_MESH))re_sphere(d,clip->atlas,l,inst,p);
            else if(re_field(l,RE_SPRITE))re_billboard(d,clip->atlas,l,inst,p,count);
        }
    }
}
