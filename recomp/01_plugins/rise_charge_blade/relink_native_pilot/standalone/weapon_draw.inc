/* Native Sunbreak emitters for the weapon-specific scene request. No
 * gameplay state or clocks are updated here. All source ages are seekable. */
static ReVec cbx_local(CbxBasis b,ReVec p){
    return re_mad(re_mad(re_mul(b.x,p.x),b.y,p.y),b.z,p.z);
}
static const uint8_t *cbx_mat(unsigned bank,unsigned index){return cbx.mat[bank]+24*index;}
static const ReLayer *cbx_node(unsigned bank,unsigned index){return cbx.fx[bank].layer+index;}
static const ReTile *cbx_tex(unsigned bank,unsigned index){return re_lookup(&cbx.sheet,cbx_node(bank,index),0);}
static ReVec cbx_rgb(unsigned bank,unsigned i){
    return re_sdr(re_rgb(re_u(cbx_mat(bank,i))),.09f);
}
static float cbx_life(const ReLayer *l,float age){
    const uint8_t *life=re_field(l,RE_LIFE),*sp=re_field(l,RE_SPAWN);
    if(!life||!sp)return 0;
    return re_fade(age-re_u(sp+44),re_u(life),re_u(life+8),re_u(life+16));
}
#include "weapon_palette.inc"

/* FadeByDepth belongs to the authored emitter, independently of the
 * host's depth test against GU geometry. Clip W is forward distance.
 * Undo the pin player's projection-preserving bias on the phial arc:
 * the EFX curve describes the contact, not that temporary draw plane. */
static void cbx_distance(ReDraw *d,unsigned begin,const ReLayer *layer,float unbias){
    if(d->n<=begin)return;
    const ReAttr *attr=re_record(layer,RE_CAMERA_FADE);
    if(!attr||attr->length!=16)return;
    const uint8_t *p=attr->data;
    float ns=re_f(p),ne=re_f(p+4),fs=re_f(p+8),fe=re_f(p+12);
    unsigned visible=0;
    for(unsigned k=begin;k<d->n;k++){
        RmSceneVertexV1 *v=d->vertices+k;
        float fade=re_camera_fade(v->clip[3]*unbias,ns,ne,fs,fe);
        unsigned a=(unsigned)((v->rgba&255)*fade+.5f);
        v->rgba=(v->rgba&0xffffff00u)|a;
        visible|=a;
    }
    if(!visible)d->n=begin;
}
/* Keep whole primitives. A point buffer may lose the last quads under load,
   but never emit half a mesh, or replay an already accepted batch. */
static void cbx_emit_layer(ReDraw *d,const ReClip *clip,unsigned i,ReInstance in,unsigned limit){
    if(!(clip->layers&(UINT64_C(1)<<i))||d->n+6>limit)return;
    if(cbx_palette(d,clip,i,&in,limit))return;
    ReClip one=*clip;
    one.layers=UINT64_C(1)<<i;
    const ReLayer *l=one.scene->layer+i;
    unsigned begin=d->n;
    bool cloud=re_field(l,RE_NODES)!=NULL;
    bool mesh=re_field(l,RE_MESH)!=NULL;
    d->compact=cloud||((!mesh||in.impulse)&&limit-begin<960);
    re_play_layers(d,&one,&in,false);
    if((d->overflow||d->n>limit)&&!d->compact&&(!mesh||in.impulse)){
        /* Discard only the unsent layer, then retry it with one halo. */
        d->n=begin;d->overflow=false;d->compact=true;
        re_play_layers(d,&one,&in,false);
        cbx.reduced++;
    }
    if(d->overflow||d->n>limit){
        d->n=cloud?begin+6*(((d->n<limit?d->n:limit)-begin)/6):begin;
        d->overflow=false;cbx.reduced++;
    }
    d->compact=false;
}
static void cbx_layer(ReDraw *d,const ReClip *clip,unsigned i,ReInstance in,unsigned limit){
    if(!clip->scene||i>=clip->scene->n)return;
    unsigned first=d->n;
    cbx_emit_layer(d,clip,i,in,limit);
    bool phial=clip->scene==cb_re.clip[RE_IMPACT].scene||clip->scene==cbx.fx+CBX_SAED||
               clip->scene==cbx.fx+CBX_DASH;
    cbx_distance(d,first,clip->scene->layer+i,phial&&in.scale>0?100.f/in.scale:1.f);
}

static unsigned cbx_index(const ReMesh *m,unsigned i){
    return m->indices[i*2]+256u*m->indices[i*2+1];
}
/* Render the actual acc031 item mesh in the non-additive pass. The authored
 * ParentOptions say ParticleUseLocal=0: origin, axes and seed are immutable
 * after ejection, including during a roll, morph or stagger. */
static bool cbx_casing(const RmHostApi *api,ReDraw *d,const ReInstance *in,CbxBasis basis){
    const ReLayer *l=cbx_node(CBX_CASE,1);
    const ReMesh *mesh=re_geometry(&cbx.sheet,l);
    const ReTile *tile=cbx_tex(CBX_CASE,1);
    const uint8_t *b=re_field(l,RE_MESH),*rot=re_field(l,RE_ROTATE);
    const uint8_t *shape=re_field(l,RE_SHAPE),*v=re_field(l,RE_VELOCITY);
    if(!mesh||!tile||!b||!v||!rot||!shape)return false;
    float t=in->age;
    if(!cbx_life(l,t))return true;
    uint32_t seed=re_noise(in->seed);
    float q[3],spin[3],size[3];
    for(unsigned i=0;i<3;i++){
        q[i]=re_range(&seed,shape+8*i);
        spin[i]=re_range(&seed,b+64+8*i)+re_series(re_range(&seed,rot+4+8*i),re_f(rot+28+8*i),t);
        size[i]=re_range(&seed,b+88+8*i)*re_f(b+112)*in->scale;
    }
    ReVec delta=re_vec(q[0],q[1],q[2]);
    ReVec shot=re_mad(delta,re_v3(v+44),-1);
    if(!re_normalize(&shot))shot=re_vec(0,1,0);
    float speed=re_range(&seed,v+28),decay=re_range(&seed,v+36),gravity=re_range(&seed,v+72);
    ReVec travel=cbx_local(basis,shot);
    /* GU's mirrored plate can face into the floor. Resolve that ambiguity
       at birth; never rotate the world gravity or re-sample the plate. */
    travel.y=fabsf(travel.y);
    ReVec p=re_mad(in->origin,cbx_local(basis,delta),in->scale);
    p=re_mad(p,travel,in->scale*re_series(speed,decay,t)/60.f);
    p.y-=.5f*in->scale*9.8f*gravity*t*t/3600.f;
    if(p.y<in->attached.y-8.f&&t>8)return true;
    ReVec s=re_vec(sinf(spin[0]),sinf(spin[1]),sinf(spin[2]));
    ReVec c=re_vec(cosf(spin[0]),cosf(spin[1]),cosf(spin[2]));
    ReVec eye=re_mad(d->view.eye,p,-1);re_normalize(&eye);
    ReVec pts[512];RmSceneVertexV1 vs[512];
    for(unsigned j=0;j<mesh->n;j++){
        const uint8_t *vtx=mesh->vertices+24*j;
        ReVec norm=re_vec(vtx[20]-128.f,vtx[21]-128.f,vtx[22]-128.f);
        norm=cbx_local(basis,re_rotate(norm,s,c));re_normalize(&norm);
        ReVec a=re_v3(vtx);
        a=re_rotate(re_vec(a.x*size[0],a.y*size[1],a.z*size[2]),s,c);
        pts[j]=re_mad(p,cbx_local(basis,a),1);
        float f=.46f+.31f*fmaxf(norm.y,0)+.23f*fabsf(re_dot(norm,eye));
        vs[j]=re_vertex(&d->view,pts[j],tile,re_f(vtx+12),re_f(vtx+16),re_color(re_vec(f,f,f),1));
    }
    d->n=0;
    for(unsigned j=0;j<mesh->count;j+=3){
        unsigned a=cbx_index(mesh,j),b1=cbx_index(mesh,j+1),c1=cbx_index(mesh,j+2);
        ReVec n=re_cross(re_mad(pts[b1],pts[a],-1),re_mad(pts[c1],pts[a],-1));
        if(re_dot(n,eye)<=0)continue;
        d->vertices[d->n++]=vs[a];d->vertices[d->n++]=vs[b1];d->vertices[d->n++]=vs[c1];
    }
    int rc=-1;
    if(d->n&&d->n<=cbx_space()){
        RmSceneBatchV1 batch={sizeof batch,RM_SCENE_VERSION_V1,RM_SCENE_TEXTURED_V1,d->n,d->vertices};
        rc=cbx_send(api,&batch);
        cbx_record(cbx.source,d->n,rc);
    }
#ifdef CB_TRACE_SCENE
    if(t<.1f||(t>=12&&t<13)||(t>=27&&t<28)||(t>=47&&t<48)){
        char msg[185];
        snprintf(msg,sizeof msg,"[rise-cb] casing seed=%u f=%.2f socket=%.1f,%.1f,%.1f pos=%.1f,%.1f,%.1f vertices=%u rc=%d",
                 in->seed,t,in->origin.x,in->origin.y,in->origin.z,p.x,p.y,p.z,d->n,rc);
        api->log(api,1,msg);
    }
#endif
    d->n=0;
    return rc==0;
}
static void cbx_mesh(ReDraw *d,unsigned asset,unsigned i,const ReInstance *in,CbxBasis basis,
                     float t,float opacity,ReVec color,unsigned limit){
    const ReLayer *l=cbx_node(asset,i);
    const uint8_t *b=re_field(l,RE_MESH),*tf=re_field(l,RE_TRANSFORM);
    const ReMesh *mesh=re_geometry(&cbx.sheet,l);
    const ReTile *tile=cbx_tex(asset,i);
    float gate=cbx_life(l,t)*opacity;
    if(!mesh||!tile||!b||!tf||gate<=0||d->n+mesh->count>limit)return;
    const ReTile *noise=re_surface_slot(&cbx.sheet,tile,3);
    ReVec off=re_v3(tf),r=re_v3(tf+12);
    ReVec s=re_vec(sinf(r.x),sinf(r.y),sinf(r.z)),c=re_vec(cosf(r.x),cosf(r.y),cosf(r.z));
    ReVec anchor=re_mad(in->origin,cbx_local(basis,off),in->scale);
    ReVec eye=re_mad(d->view.eye,anchor,-1);re_normalize(&eye);
    const uint8_t *anim=re_field(l,RE_SCALE),*spawn=re_field(l,RE_SPAWN);
    float local=t-re_u(spawn+44);
    float k=re_f(b+112),size[3];
    if(anim)k+=re_series(re_f(anim),re_f(anim+8),local);
    k*=in->scale;
    for(unsigned j=0;j<3;j++){
        size[j]=re_f(b+88+8*j);
        if(anim)size[j]+=re_series(re_f(anim+16+16*j),re_f(anim+24+16*j),local);
    }
    RmSceneVertexV1 vs[512];
    for(unsigned j=0;j<mesh->n;j++){
        const uint8_t *v=mesh->vertices+24*j;
        ReVec pt=re_v3(v);
        pt=cbx_local(basis,re_rotate(re_vec(pt.x*size[0],pt.y*size[1],pt.z*size[2]),s,c));
        float u=re_f(v+12),y=re_f(v+16);
        float strength=v[23]/255.f;
        if(noise){
            ReVec normal=pt;
            re_normalize(&normal);
            float facing=fabsf(re_dot(normal,eye));
            unsigned tx=(unsigned)((noise->u+re_unit(u)*noise->w)*cbx.sheet.w);
            unsigned ty=(unsigned)((noise->v+re_unit(y)*noise->h)*cbx.sheet.h);
            if(tx<cbx.sheet.w&&ty<cbx.sheet.h)
                strength*=cbx.sheet.pixels[(ty*cbx.sheet.w+tx)*4+3]/255.f;
            strength*=.42f+1.20f*(1-facing*facing);
        }else{
            u=re_wrap(u+t/60.f);y=re_wrap(y);
        }
        vs[j]=re_vertex(&d->view,re_mad(anchor,pt,k),tile,u,y,re_color(color,strength*gate));
    }
    unsigned first=d->n;
    for(unsigned j=0;j<mesh->count;j++)d->vertices[d->n++]=vs[cbx_index(mesh,j)];
    bool projected=asset==CBX_SAED||asset==CBX_DASH;
    cbx_distance(d,first,l,projected&&in->scale>0?100.f/in->scale:1.f);
}

static void cbx_streaks(ReDraw *d,ReInstance a,unsigned bank,unsigned id,unsigned limit){
    const ReLayer *l=cbx_node(bank,id);
    const uint8_t *sp=re_field(l,RE_SPAWN),*vel=re_field(l,RE_VELOCITY);
    if(!sp)return;
    unsigned first=d->n;
    uint32_t noise=re_noise(a.seed+id*2347u);
    unsigned n=re_frames(&noise,sp+8);
    float t=a.age,fade=cbx_life(l,t);
    const ReTile *tile=re_lookup(&cbx.sheet,l,0);
    if(!tile||fade<=0)return;
    ReVec tint=cbx_rgb(bank,id);
    for(unsigned j=0;j<n&&j<24&&d->n+6<=limit;j++){
        float az=re_rand(&noise)*6.28318531f;
        ReVec dir=re_direction(az,2*re_rand(&noise)-1);
        float speed=vel?re_range(&noise,vel+28):4.5f;
        float rate=vel?re_range(&noise,vel+36):.9f;
        float gravity=vel?re_range(&noise,vel+72):.3f;
        ReVec q[2];
        for(unsigned k=0;k<2;k++){
            float time=fmaxf(0,t-(k?0:2.3f));
            q[k]=re_mad(a.origin,dir,a.scale*re_series(speed,rate,time)/60);
            q[k].y-=gravity*a.scale*4.9f*time*time/3600.f;
        }
        float alpha[2]={.08f*fade,fade};
        re_tape(d,q,alpha,2,1.65f,tint,tile,0,1);
    }
    cbx_distance(d,first,l,1.f);
}
/* Weapon-local ribbon samples use the real housing axis. kan0/kan1
   detach on birth. A later turn must never rotate their old trajectories. */
typedef struct {
    ReVec root,point;
    uint32_t seed;
    float birth,life,reach;
} CbxTooth;

static void cbx_teeth(ReDraw *d,const ReInstance *in,CbxBasis b,unsigned id,CbxTooth sparks[4],
                      bool advance,unsigned limit){
    const ReLayer *l=cbx_node(CBX_WHEEL,id);
    const uint8_t *tf=re_field(l,RE_TRANSFORM),*shape=re_field(l,RE_SHAPE),*vel=re_field(l,RE_VELOCITY);
    const uint8_t *life=re_field(l,RE_LIFE),*sp=re_field(l,RE_SPAWN),*m=cbx_mat(CBX_WHEEL,id);
    const ReTile *tile=cbx_tex(CBX_WHEEL,id);
    if(!tf||!life||!sp||!tile||!vel||!shape||re_u(sp)>4)return;
    bool start=advance&&in->age>=re_u(sp+44);
    for(unsigned j=0;j<re_u(sp);j++){
        CbxTooth *p=sparks+j;
        if(in->age-p->birth>=p->life){
            if(!start)continue;
            start=false;
            unsigned seed=re_noise(in->seed^(id*7517u)^(j*31u)^(unsigned)in->age);
            p->birth=in->age;
            p->life=(float)re_frames(&seed,life+8);
            p->reach=in->scale*re_range(&seed,m+16);
            p->root=re_mad(in->origin,cbx_local(b,re_v3(tf)),in->scale);
            float az=re_rand(&seed)*6.2831853f,y=re_rand(&seed)*2.f-1.f;
            ReVec v=re_direction(az,y);
            v.x*=re_lerp(re_f(shape),re_f(shape+4),re_rand(&seed));
            v.y*=re_lerp(re_f(shape+8),re_f(shape+12),re_rand(&seed));
            v.z*=re_lerp(re_f(shape+16),re_f(shape+20),re_rand(&seed));
            p->point=re_mad(p->root,cbx_local(b,v),in->scale);
            p->seed=seed;
        }
        float t=in->age-p->birth;
        if(t<=0||p->life<=0||d->n+6>limit)continue;
        ReVec pts[2];
        pts[0]=re_billboard_motion(vel,p->point,p->root,in->scale,t,p->seed);
        pts[1]=re_billboard_motion(vel,p->point,p->root,in->scale,fmaxf(t-3.f,0),p->seed);
        ReVec back=re_mad(pts[1],pts[0],-1);
        if(re_dot(back,back)>p->reach*p->reach&&re_normalize(&back))
            pts[1]=re_mad(pts[0],back,p->reach);
        float alpha[2]={re_unit(1-t/p->life),0};
        re_tape(d,pts,alpha,2,re_f(m+12)*in->scale,re_sdr(re_rgb(re_u(m+4)),.09f),tile,0,1);
    }
}

static void cbx_wheel(ReDraw *d,ReInstance in,CbxBasis b,unsigned limit){
    enum { SAMPLES=21 };
    static struct {uint32_t seed;float age;ReVec point[2][SAMPLES];unsigned n;CbxTooth sparks[2][4];} wheel;
    if(wheel.seed!=in.seed||in.age<wheel.age||in.age>wheel.age+4){
        wheel.seed=in.seed;wheel.n=0;memset(wheel.sparks,0,sizeof wheel.sparks);
    }
    bool advance=!wheel.n||floorf(in.age)>floorf(wheel.age);
    wheel.age=in.age;
    if(advance&&wheel.n<SAMPLES)wheel.n++;
    for(unsigned k=0;k<2;k++){
        const uint8_t *m=cbx_mat(CBX_WHEEL,k+1);
        const ReLayer *l=cbx_node(CBX_WHEEL,k+1);
        const uint8_t *tf=re_field(l,RE_TRANSFORM),*shape=re_field(l,RE_SHAPE);
        const ReTile *tile=cbx_tex(CBX_WHEEL,k+1);
        if(!tf||!shape||!tile)continue;
        ReVec *p=wheel.point[k];
        if(advance)memmove(p+1,p,(wheel.n-1)*sizeof(*p));
        float x=re_f(tf);
        float radius=fminf(.5f*fabsf(re_f(shape)),fabsf(x));
        p[0]=re_mad(in.origin,b.x,copysignf(radius,x)*in.scale);
        float gate=cbx_life(l,in.age)*re_f(m+20)*((re_u(m)>>24)/255.f);
        if(wheel.n<2||gate<=0)continue;
        float distance=0,reach=in.scale*re_f(m+16);
        if(!(reach>0))continue;
        unsigned n=1;
        float fade[SAMPLES]={gate};
        ReVec points[SAMPLES]={p[0]};
        while(n<wheel.n&&distance<reach&&d->n+6*n<=limit){
            ReVec delta=re_mad(p[n],p[n-1],-1);
            float length=sqrtf(re_dot(delta,delta));
            float clipped=fminf(length,reach-distance);
            points[n]=length>.0001f?re_mad(p[n-1],delta,clipped/length):p[n];
            distance+=clipped;
            fade[n]=gate*re_unit(1-distance/reach);
            n++;
        }
        if(n>1&&distance>.01f)
            re_strip(d,points,fade,n,re_f(m+12)*in.scale,NULL,cbx_lit(l,re_u(m),re_f(m+8)),tile,0,1);
    }
    cbx_mesh(d,CBX_WHEEL,3,&in,b,in.age,.50f,cbx_rgb(CBX_WHEEL,3),limit);
    for(unsigned i=0;i<2;i++)cbx_teeth(d,&in,b,4+i,wheel.sparks[i],advance,limit);
}
/* 40_0001 #4/5 and 20_0060 #3/4/9 use a local plane, its own
   pivot and opacity. Only the former pair binds external Color. */
static void cbx_plane(ReDraw *d,ReInstance in,CbxBasis axes,unsigned bank,unsigned i,unsigned limit){
    const ReLayer *l=cbx_node(bank,i);
    const uint8_t *tf=re_field(l,RE_TRANSFORM),*anim=re_field(l,RE_SCALE);
    const uint8_t *m=cbx_mat(bank,i),*sp=re_field(l,RE_SPAWN);
    const ReTile *t=cbx_tex(bank,i);
    float opacity=cbx_life(l,in.age)*(re_u(m)>>24)*(re_f(m+20)/255.f);
    bool blade=bank==CBX_SHIELD;
    unsigned rows=(blade?i==4:i==9)?2:1;
    if(!tf||!t||!sp||opacity<=0||d->n+rows*6>limit)return;
    float age=in.age-re_u(sp+44),w=re_f(m+12),h=re_f(m+16),pivot=re_f(m+4);
    if(!blade&&anim&&i==3){
        float delta=re_series(re_f(anim),re_f(anim+8),age);
        w+=delta;h+=delta;
    }
    if(anim){
        w+=re_series(re_f(anim+16),re_f(anim+24),age);
        h+=re_series(re_f(anim+32),re_f(anim+40),age);
    }
    if(!(w>0&&w<=8&&h>0&&h<=8&&pivot>=0&&pivot<=1))return;
    ReVec r=re_v3(tf+12);
    ReVec s=re_vec(sinf(r.x),sinf(r.y),sinf(r.z)),c=re_vec(cosf(r.x),cosf(r.y),cosf(r.z));
    ReVec origin=re_mad(in.origin,cbx_local(axes,re_v3(tf)),in.scale);
    ReVec right=cbx_local(axes,re_rotate(re_vec(w*in.scale,0,0),s,c));
    ReVec up=cbx_local(axes,re_rotate(re_vec(0,h*in.scale,0),s,c));
    unsigned first=d->n;
    ReVec tint=blade?cbx_encode(re_rgb(in.params.color[0])):cbx_light(re_u(m),re_f(m+8));
    uint32_t color=re_color(tint,re_unit(opacity));
    for(unsigned j=0;j<rows;j++){
        RmSceneVertexV1 q[4];
        for(unsigned k=0;k<4;k++){
            float u=k==1||k==2,v=(j+(k>=2))/(float)rows;
            ReVec p=re_mad(re_mad(origin,right,u-.5f),up,pivot-v);
            q[k]=re_vertex(&d->view,p,t,u,v,color);
        }
        re_quad(d,q);
    }
    cbx_distance(d,first,l,1.f);
}
static void cbx_blade_planes(ReDraw *d,ReInstance in,CbxBasis axes,unsigned limit){
    for(unsigned i=4;i<=5;i++)cbx_plane(d,in,axes,CBX_SHIELD,i,limit);
}

static void cbx_afterglow(ReDraw *d,ReInstance in,CbxBasis b,unsigned limit){
    const ReLayer *layer=cbx_node(CBX_STANCE,7);
    const uint8_t *sp=re_field(layer,RE_SPAWN),*vel=re_field(layer,RE_VELOCITY);
    const uint8_t *life=re_field(layer,RE_LIFE),*shape=re_field(layer,RE_SHAPE);
    const uint8_t *mat=cbx_mat(CBX_STANCE,7);
    const ReTile *tile=cbx.gain[1];
    if(!sp||!vel||!life||!shape||!tile)return;
    float age=in.age-re_u(sp+44);
    if(age<0||age>=re_u(life+4)+re_u(life+12)+re_u(life+20))return;
    unsigned n=re_u(sp+8);
    if(n>64)return;
    ReVec color=cbx_light(re_u(mat),re_f(mat+8));
    float w=in.scale*re_f(mat+12);
    if(!(w>0&&w<=in.scale))return;
    unsigned first=d->n;
    /* 60 GPU particles with independent onset, hold and death. The
       vector field is unavailable. Integrate the authored radial speed
       and drag in the shield's basis until the support event releases. */
    for(unsigned i=0;i<n&&d->n+6<=limit;i++){
        ReParticle p=re_event(life,in.seed,i,age);
        if(p.fade<=0)continue;
        uint32_t s=p.seed;
        ReVec q;
        q.x=re_range(&s,shape);q.y=re_range(&s,shape+8);q.z=re_range(&s,shape+16);
        ReVec travel=re_billboard_motion(vel,re_mul(q,in.scale),re_vec(0,0,0),in.scale,age,s);
        ReVec spot=re_mad(in.attached,cbx_local(b,travel),1.f);
        re_sprite(d,spot,w,w,0,tile,re_color(color,p.fade*((re_u(mat)>>24)/255.f)));
    }
    cbx_distance(d,first,layer,1.f);
}

/* EPV 150:600,601 and 250:600 are unrelated. Use the two original
 * sword-to-shield paths for 150:600 only, sampled on both sides. */
static bool cbx_connect(const RmHostApi *api,ReDraw *d,ReInstance in,uint32_t address,CbxBasis b,unsigned limit,bool threads){
    const ReTile *thread=cbx_tex(CBX_STANCE,2);
    if(address){
        ReVec paths[2][9];
        if(!thread||api->guest_read_bytes(api,address,paths,sizeof paths))return false;
        /* The active filament spans U 125..130 / 256 and V 7..8 / 16.
           Sampling the full tile makes it narrower than a screen pixel. */
        ReTile strip=*thread;
        strip.u+=strip.w*.46875f;
        strip.w*=.0625f;
        float t=threads?in.age:in.age-20.f;
        float alpha[9],outer[9];
        for(unsigned i=0;i<9;i++){
            float head=t<8?re_unit(1.f+t/8.f-i/8.f):1.f;
            float end=re_unit(.5f*(i>4?8-i:i));
            alpha[i]=head*in.scale*end;outer[i]=.34f*alpha[i];
        }
        unsigned first=d->n;
        for(unsigned i=0;i<2&&d->n+96<=limit;i++){
            ReVec tint=re_sdr(re_rgb(re_u(cbx.cues[CB_CUE_CONNECT].tint)),.075f);
            re_tape(d,paths[i],outer,9,17.f,tint,&strip,.475f,.525f);
            re_tape(d,paths[i],alpha,9,5.4f,re_mix(tint,re_vec(1,1,1),.52f),&strip,.475f,.525f);
        }
        cbx_distance(d,first,cbx_node(CBX_STANCE,2),1.f);
    }
    if(threads||in.scale<.999f||in.age<10)return true;
    in.scale=100.f;
    /* ready_wire_line supplies +0.80 and +0.50 as separate sockets.
       Reconstruct the root once for the polygon and strip transforms. */
    ReInstance planes=in;
    planes.origin=re_mad(in.origin,b.z,-.8f*in.scale);
    cbx_plane(d,planes,b,CBX_STANCE,9,limit);
    cbx_plane(d,planes,b,CBX_STANCE,3,limit);
    cbx_plane(d,planes,b,CBX_STANCE,4,limit);
    in.origin=in.attached;
    cbx_layer(d,cbx.clip+CBX_STANCE,11,in,limit);
    cbx_layer(d,cbx.clip+CBX_STANCE,10,in,limit);
    cbx_layer(d,cbx.clip+CBX_STANCE,5,in,limit);
    cbx_layer(d,cbx.clip+CBX_STANCE,6,in,limit);
    cbx_afterglow(d,in,b,limit);
    return true;
}
static void cbx_grade(ReDraw *d,unsigned start,ReVec rgb);
static void cbx_power(ReDraw *d,ReInstance in,CbxBasis axes,unsigned band,unsigned limit){
    unsigned bank=band==CB_BAND_OUTPUT?CBX_OUTPUT:CBX_SHIELD;
    ReClip *clip=cbx.clip+bank;
    ReVec color=cbx_encode(re_rgb(in.params.color[0]));
    unsigned from=d->n;
    ReInstance pulse=in;
    pulse.params.color[0]=UINT32_MAX;
    /* 50:10..15 is enlarged at the provider. The sword and output
       variants have the same exposure but a unit parent scale. */
    if(band==CB_BAND_SHIELD)pulse.scale*=1.1f;
    /* Infinite emits with a zero interval use the authored lifetime as
       the repeat period. Clamp the crop at each actual weapon window. */
    if(bank==CBX_SHIELD) {
        pulse.age=fmodf(in.age,8.f);
        pulse.seed+=((unsigned)in.age/8)*1021;
    }
    if(bank==CBX_OUTPUT){
        /* 50_0001 uses repeating mesh UVs, unlike 40_0001's displaced
           sphere. Wrap in the tile so U > 5 cannot sample another map. */
        const ReLayer *l=cbx_node(bank,2);
        const uint8_t *spawn=re_field(l,RE_SPAWN);
        float dt=spawn?(float)re_u(spawn+16):0;
        ReInstance mesh=in;
        /* EPV 50:30..35 offset -0.30 precedes the mesh's +0.80.
           The guest already folds both into the lightning anchor. */
        mesh.origin=re_mad(in.attached,axes.z,-.30f*in.scale);
        if(dt>0)mesh.age=fmodf(in.age,dt);
        cbx_mesh(d,bank,2,&mesh,axes,mesh.age,.73f,re_vec(1,1,1),limit);
    }else cbx_layer(d,clip,2,pulse,limit);
    cbx_layer(d,clip,1,pulse,limit);
    cbx_grade(d,from,color);
    if(band!=CB_BAND_BLADE)return;
    ReInstance blade=in;
    blade.params.color[0]=UINT32_MAX;
    from=d->n;
    blade.origin=blade.attached;
    cbx_layer(d,clip,9,blade,limit);
    cbx_layer(d,clip,8,blade,limit);
    cbx_grade(d,from,color);
    cbx_blade_planes(d,in,axes,limit);
    for(unsigned i=6;i<=7;i++)cbx_layer(d,clip,i,in,limit);
}

/* Dual rows share a birth frame. Only tag those seeds, never a normal
   single row, and leave the first sample intact. In 20_0030 the 336
   mesh vertices live for 8 ticks and layer 4 for 16. Keep both ahead of
   trailing particles and leave room for the sword edge on return. */
static unsigned cbx_sae_limit(unsigned seed,float age){
    if(cbx.indexed>0||!seed)return 2520;
    unsigned slot=seed%32;
    if(age<=0){
        cbx.paired[slot]=0;
        if(cbx.row&&cbx.row_frame==cbx.frame&&cbx.row!=seed){
            cbx.paired[cbx.row%32]=cbx.row;
            cbx.paired[slot]=seed;
        }
        cbx.row=seed;cbx.row_frame=cbx.frame;
        return 2520;
    }
    if(cbx.paired[slot]!=seed)return 2520;
    /* Two overlapping pairs plus one departing pair and four afterglows
       cost at most 2*(1464+960+144)+4*6. Reserve the rest for the weapon. */
    return age<8?1464:age<16?960:144;
}
static void cbx_phial(ReDraw *d,ReInstance in,CbxBasis b,unsigned band,uint64_t mask,unsigned limit){
    ReClip clip;
    if(band==CB_BAND_AXE||band==CB_BAND_AED)clip=cb_re.clip[RE_IMPACT];
    else clip=cbx.clip[band==CB_BAND_BUILD?CBX_BUILD:band==CB_BAND_DASH?CBX_DASH:CBX_SAED];
    clip.layers=mask;
    /* 250:2xx/60x have a WHITE program tint. Only the layers with
       an external Color expression take the current phial colour.
       Keep P7's geometry/opacity, but evaluate those expressions with
       a white source and apply their RGB once after the SDR shoulders. */
    ReVec epv=re_rgb(in.params.color[0]),tone=cbx_encode(epv);
    ReInstance neutral=in;
    neutral.params.color[0]=UINT32_MAX;
    if(band==CB_BAND_BUILD){
        unsigned first=d->n;
        cbx_layer(d,&clip,1,neutral,limit);cbx_layer(d,&clip,2,neutral,limit);
        cbx_grade(d,first,tone);
        return;
    }
    const bool big=band==CB_BAND_SAED||band==CB_BAND_DASH;
    float density=cbx_density(cbx_footprint(&d->view,in));
    in.impulse=true;
    ReInstance dust=in;
    in.origin=re_visible_plane(&d->view,in.origin,(big?1.1f:.86f)*in.scale,&in.scale);
    in.attached=in.origin;
    neutral=in;
    neutral.params.color[0]=UINT32_MAX;
    if(big){
        unsigned bank=band==CB_BAND_SAED?CBX_SAED:CBX_DASH;
        /* The material (unlike the adjoining arc) binds Color * 2
           against a neutral 129/255 mesh. Keep the existing ten-phial
           exposure headroom separate from the authored expression. */
        const uint8_t *rim=re_field(cbx_node(bank,7),RE_MESH);
        if(rim&&(mask&(UINT64_C(1)<<7))){
            ReVec albedo=re_rgb(re_u(rim+4));
            ReVec light=re_vec(epv.x*albedo.x,epv.y*albedo.y,epv.z*albedo.z);
            cbx_mesh(d,bank,7,&in,b,in.age,1.06f,re_mul(cbx_encode(re_mul(light,2.f)),.61f),limit);
        }
        if(bank==CBX_DASH){
            /* Independent 02_0108 and 02_0102 smoke at the actual
               contact. No forward projection or global phial tint. */
            cbx_layer(d,&clip,23,dust,limit);cbx_layer(d,&clip,24,dust,limit);
        }
        unsigned core=d->n;
        cbx_layer(d,&clip,4,neutral,limit);
        cbx_grade(d,core,re_mul(tone,.61f*(1.f-.13f*density)));
        unsigned ice=d->n;
        cbx_layer(d,&clip,8,in,limit);
        cbx_phial_card(d,ice,density,true);
        for(unsigned i=9;i<=22;i++)cbx_layer(d,&clip,i,in,limit);
        unsigned arc=d->n;
        cbx_layer(d,&clip,5,neutral,limit);cbx_layer(d,&clip,6,neutral,limit);
        unsigned disk=d->n;
        cbx_layer(d,&clip,2,neutral,limit);
        cbx_phial_card(d,disk,density,false);
        cbx_layer(d,&clip,3,neutral,limit);
        cbx_grade(d,arc,re_mul(tone,.80f));
    }else{
        unsigned core=d->n;
        cbx_layer(d,&clip,16,neutral,limit);
        cbx_grade(d,core,re_mul(tone,.79f*(1.f-.16f*density)));
        unsigned ice=d->n;
        cbx_layer(d,&clip,1,in,limit);
        cbx_phial_card(d,ice,density,true);
        for(unsigned i=2;i<=15;i++)cbx_layer(d,&clip,i,in,limit);
        unsigned powder=d->n;
        cbx_layer(d,&clip,17,neutral,limit);
        unsigned disk=d->n;
        cbx_layer(d,&clip,18,neutral,limit);
        cbx_phial_card(d,disk,density,false);
        cbx_grade(d,powder,tone);
    }
}
/* Program EPV has its own event namespace. In particular 100:110
 * (Offensive Guard) and 150:110 (overheating) do not share any layers. */
static void cbx_grade(ReDraw *d,unsigned start,ReVec rgb){
    for(unsigned j=start;j<d->n;j++){
        uint32_t c=d->vertices[j].rgba;
        d->vertices[j].rgba=re_color(re_vec((c>>24)*rgb.x/255.f,((c>>16)&255)*rgb.y/255.f,
            ((c>>8)&255)*rgb.z/255.f),(c&255)/255.f);
    }
}
static void cbx_orbit(ReDraw *d,const ReInstance *in,unsigned asset,unsigned i,unsigned limit){
    const ReLayer *l=cbx_node(asset,i);
    const ReTile *tex=cbx_tex(asset,i);
    const uint8_t *sp=re_field(l,RE_SPAWN),*ang=re_field(l,188);
    float alpha=cbx_life(l,in->age);
    if(!tex||!sp||alpha<=0)return;
    unsigned first=d->n;
    uint32_t seed=re_noise(in->seed+i);
    unsigned count=re_frames(&seed,sp+8);
    bool guard=asset==CBX_GUARD,charge=asset==CBX_CHARGE;
    for(unsigned k=0;k<count&&k<4&&d->n+72<=limit;k++){
        float radius=ang?re_range(&seed,ang+8):.3f;
        float expand=ang?re_range(&seed,ang+16):0;
        float angle=ang?re_range(&seed,ang+36):6.28318531f*k/count;
        float spin=ang?re_range(&seed,ang+60):.13962634f;
        float pitch=ang?re_range(&seed,ang+28):.17453293f*(k-1.f);
        float bank=ang?re_range(&seed,ang+44):-.17453293f*(k-1.f);
        ReVec sn=re_vec(sinf(pitch),0,sinf(bank)),cs=re_vec(cosf(pitch),1,cosf(bank));
        ReVec points[13];
        float fade[13],width[13];
        for(unsigned j=0;j<=12;j++){
            float u=j/12.f,t=fmaxf(0,in->age-(guard?6.f:charge?3.f:9.f)*u);
            float r=radius,a=angle;
            if(ang){
                a+=re_series(spin,re_f(ang+76),t);
                if(charge)r+=re_series(expand,re_f(ang+24),t)/20.f;
            }else{
                /* 40_0003 pulls the three strips back to Cog over the
                   last 21 frames of its 40-frame AttractorClip. */
                a+=spin*t;
                r+=.55f*re_smoothstep(t/19.f);
                r*=1.f-re_smoothstep((t-19.f)/21.f);
            }
            ReVec radial=re_rotate(re_vec(cosf(a)*r,0,sinf(a)*r),sn,cs);
            points[j]=re_mad(in->origin,radial,in->scale);
            fade[j]=alpha*(1.f-u*u);
            width[j]=guard?.2f+.3f*re_unit(1.f-2.f*u):1.f-u*.8f;
        }
        float w=re_f(cbx_mat(asset,i)+12)*in->scale;
        re_strip(d,points,fade,13,w*(guard?1.f:charge?.20f:.16f),width,
                 cbx_rgb(asset,i),tex,0,1);
    }
    cbx_distance(d,first,l,1.f);
}
/* 50_0020 is attached to the sword. Its short, local 8-tick arc uses
   the blade as the main axis. The other emitter has two overlapping
   4-tick mesh sparks at distinct positions. Keep its spawn samples
   stable across frames and turn them with the equipment matrix. */
static void cbx_edge(ReDraw *d,ReInstance in,CbxBasis b,unsigned limit){
    const ReLayer *wire=cbx_node(CBX_EDGE,1),*spark=cbx_node(CBX_EDGE,2);
    const uint8_t *shape=re_field(spark,RE_SHAPE),*place=re_field(spark,RE_TRANSFORM);
    const uint8_t *bolt=re_field(wire,RE_BOLT),*sp=re_field(wire,RE_SPAWN);
    const ReTile *tile=cbx_tex(CBX_EDGE,1);
    float cycle=(float)re_u(sp+16);
    if(!cycle||!tile)return;
    float t=fmodf(in.age,cycle);
    unsigned pulse=(unsigned)(in.age/cycle);
    int count=(int)re_u(bolt+56);
    if(count<3||count>16)count=9;
    unsigned first=d->n;
    ReParticle e=re_event(re_field(wire,RE_LIFE),in.seed,pulse,t);
    float reach=re_f(shape+12),width=re_f(shape);
    ReVec axis=re_mad(in.origin,b.z,re_f(place+8)*in.scale);
    if(e.fade>0&&d->n+6*count<=limit){
        const uint8_t *scroll=re_field(wire,RE_SCROLL);
        uint32_t state=e.seed;
        float v=re_rand(&state)+(scroll?re_series(re_f(scroll+12),re_f(scroll+28),t):0);
        v=.49f*fabsf(2.f*re_wrap(v)-1.f);
        ReVec pts[17];float taper[17],alpha[17];
        for(int j=0;j<=count;j++){
            float q=(float)j/count;
            float az=re_rand(&state)*6.2831853f+.24f*t;
            float radius=width*in.scale*(.4f+.8f*re_rand(&state));
            pts[j]=re_mad(re_mad(re_mad(axis,b.z,reach*q*in.scale),b.x,cosf(az)*radius),b.y,sinf(az)*radius);
            taper[j]=j==0||j==count?.08f:.68f+.32f*re_rand(&state);
            alpha[j]=e.fade;
        }
        ReVec c=re_rgb(re_u(bolt+4));
        if(d->n+12*count<=limit){
            for(int j=0;j<=count;j++)alpha[j]*=.32f;
            re_strip(d,pts,alpha,count+1,in.scale*.078f,taper,c,tile,v,v+.49f);
            for(int j=0;j<=count;j++)alpha[j]=e.fade;
        }
        re_strip(d,pts,alpha,count+1,in.scale*.031f,taper,c,tile,v,v+.49f);
    }
    cbx_distance(d,first,wire,1.f);
    const uint8_t *emit=re_field(spark,RE_SPAWN);
    float interval=(float)re_u(emit+16);
    if(!interval)return;
    unsigned head=(unsigned)(in.age/interval);
    for(unsigned i=0;i<2&&i<=head;i++){
        unsigned index=head-i;
        ReParticle shot=re_event(re_field(spark,RE_LIFE),in.seed^0xc2391u,index,in.age-index*interval);
        if(!shot.fade)continue;
        uint32_t state=shot.seed;
        float az=6.2831853f*re_rand(&state);
        float z=re_lerp(re_f(shape+8),reach,re_rand(&state));
        ReInstance a=in;
        a.origin=re_mad(re_mad(re_mad(axis,b.z,z*in.scale),b.x,cosf(az)*width*in.scale),b.y,sinf(az)*width*in.scale);
        a.attached=a.origin;
        unsigned start=d->n;
        re_sphere(d,&cbx.sheet,spark,&a,shot);
        cbx_distance(d,start,spark,1.f);
        if(d->n>limit||d->overflow){d->n=start;d->overflow=false;cbx.reduced++;break;}
    }
}
static void cbx_program(ReDraw *d,ReInstance in,CbxBasis b,unsigned cue,unsigned limit){
    ReVec color=cbx_encode(re_rgb(re_u(cbx.cues[cue].tint)));
    if(cue==CB_CUE_GUARD){
        /* Reserve the 3x12-segment ring before the discharge cloud.
           Group 1 is the ordinary red buff, not the rainbow skill. */
        if(limit>1596)limit=1596;
        cbx_orbit(d,&in,CBX_GUARD,7,limit);
        static const unsigned ids[]={2,3,6,1,5,4};
        for(unsigned j=0;j<sizeof ids/sizeof *ids;j++)
            cbx_layer(d,cbx.clip+CBX_GUARD,ids[j],in,limit);
        cbx_grade(d,0,color);
    }else if(cue==CB_CUE_SHIELD){
        cbx_orbit(d,&in,CBX_RED,1,limit);
    }else if(cue==CB_CUE_CHARGE){
        cbx_orbit(d,&in,CBX_CHARGE,2,limit);
        cbx_layer(d,cbx.clip+CBX_CHARGE,0,in,limit);
        cbx_layer(d,cbx.clip+CBX_CHARGE,1,in,limit);
        cbx_layer(d,cbx.clip+CBX_CHARGE,3,in,limit);
    }else if(cue==CB_CUE_AXLE){
        in.origin=re_mad(in.origin,b.x,20.f);
        in.attached=in.origin;
        cbx_layer(d,cbx.clip+CBX_AXLE,1,in,limit);
    }else if(cue==CB_CUE_HEAT){
        for(unsigned j=1;j<=4;j++){
            const uint8_t *tf=re_field(cbx_node(CBX_HEAT,j),RE_TRANSFORM);
            ReInstance heat=in;
            if(tf)heat.origin=re_mad(in.origin,cbx_local(b,re_v3(tf)),in.scale);
            heat.attached=heat.origin;
            unsigned first=d->n;
            cbx_layer(d,cbx.clip+CBX_HEAT,j,heat,limit);
            if(j==4){
                const uint8_t *bolt=re_field(cbx_node(CBX_HEAT,j),RE_BOLT);
                /* 50_0010 has no colour override. Keep the red wire core
                   from whitening over the low-alpha energy glow. */
                if(bolt)cbx_grade(d,first,cbx_encode(re_rgb(re_u(bolt+4))));
            }
        }
    }else{
        /* The sword enhancement has no color expression. EPV multiplies
           the finished mesh and lightning by the equipped phial's color. */
        if(limit>1134)limit=1134;
        cbx_edge(d,in,b,limit);
        cbx_grade(d,0,color);
    }
}
/* 50:50 is six individual, locally mounted billboards. The two slash
   layers are long and thin even though their source UVs are square. The
   charge masks bypass the different cutout curves used by P7. */
static void cbx_gain_sprite(ReDraw *d,const ReInstance *in,unsigned j,unsigned limit){
    const ReTile *tile=cbx.gain[j];
    if(!tile||d->n+6>limit)return;
    const ReLayer *layer=cbx_node(CBX_GAIN,j);
    const uint8_t *sp=re_field(layer,RE_SPAWN),*b=re_field(layer,RE_SPRITE);
    const uint8_t *life=re_field(layer,RE_LIFE),*tf=re_field(layer,RE_TRANSFORM);
    if(!sp||!b||!life||!tf)return;
    uint32_t base=re_noise(in->seed+(unsigned)layer->id*4147u),clock=base;
    float age=in->age-re_frames(&clock,sp+44);
    if(age<0)return;
    ReParticle particle=re_event(life,base,0,age);
    if(particle.fade<=0)return;
    ReSpritePose pose=re_sprite_pose(b,re_field(layer,RE_SCALE),age,re_noise(particle.seed+2317u));
    if(!(pose.size>0&&pose.x>0&&pose.y>0))return;
    float scale=pose.size*in->scale;
    float w=scale*pose.x*re_f(tf+24),h=scale*pose.y*re_f(tf+28);
    uint32_t rgba=re_u(b+4);
    float rate=fmaxf(0,re_f(b+12));
    float alpha=particle.fade*((rgba>>24)/255.f)*rate/(1.f+rate);
    re_sprite(d,in->attached,w,h,pose.angle,tile,re_color(re_rgb(rgba),alpha));
}
#include "weapon_wire.inc"
#include "ascendance_draw.inc"

static int cbx_play(const RmHostApi *api,uint32_t address,const CbSceneRequest *request,ReDraw *d,ReInstance in){
    if(!cbx.ready||request->kind>CB_SCENE_ASCEND||address>UINT32_MAX-sizeof(CbWeaponRequest))return 0;
    /* A newly emitted action can also be visited by the regular tick in
       this frame. The seed uniquely identifies this guest effect, not its
       type. Keep simultaneous phials independent. */
    for(unsigned i=0;i<cbx.count;i++)if(cbx.accepted[i]==request->seed){
        cbx.duplicates++;
        return 1;
    }
    unsigned kind=request->kind,key=request->variant,mode=key>>3,element=key&7u;
    CbxBasis basis;
    if(api->guest_read_bytes(api,address+sizeof(CbSceneRequest),&basis,sizeof basis))return 0;
    if(kind==CB_SCENE_ASCEND)return cba_play(api,d,in,basis,key);
    unsigned limit=cbx_space();
    unsigned flags=RM_SCENE_TEXTURED_V1|RM_SCENE_ADDITIVE_V1;
    float depth=0;
    bool opaque=false;
    unsigned eid=0;
    if(kind==CB_SCENE_PHIAL||kind==CB_SCENE_POWER){
        if(element>5||mode>=CB_BANDS||(mode>=CB_BAND_SHIELD)!=(kind==CB_SCENE_POWER))return 0;
        CbxEvent event=cbx.epv[mode][element];
        eid=event.id;
        in.params.key[0]=cb_re.pin_colors[0].key[0];in.params.color[0]=re_u(event.tint);
        depth=re_depth_span(&d->view,in.origin,in.scale*.8f);
        if(kind==CB_SCENE_PHIAL){
            unsigned cap=mode==CB_BAND_BUILD?840:mode>=CB_BAND_SAED?2520:1680;
            if(mode==CB_BAND_SAED)cap=cbx_sae_limit(request->seed,request->age);
            cbx_phial(d,in,basis,mode,event.mask,limit>cap?cap:limit);
        }else cbx_power(d,in,basis,mode,limit>1584?1584:limit);
    }else if(kind==CB_SCENE_SHELL){
        if(!cbx_casing(api,d,&in,basis))return 0;
        opaque=true;
        limit=cbx_space();if(limit>990)limit=990;
        in.impulse=true;
        cbx_streaks(d,in,CBX_CASE,2,limit);
        cbx_layer(d,cbx.clip+CBX_CASE,4,in,limit);
        cbx_layer(d,cbx.clip+CBX_CASE,5,in,limit);
    }else if(kind==CB_SCENE_SPARK){
        unsigned j=key>=2?4:1;
        eid=500+key;
        if(key>=2){
            in.seed+=((unsigned)in.age/4)*157u;
            in.age=fmodf(in.age,4);
        }
        in.impulse=true;
        cbx_layer(d,cbx.clip+CBX_SPARK,j+2,in,limit);
        cbx_layer(d,cbx.clip+CBX_SPARK,j,in,limit);
        cbx_streaks(d,in,CBX_SPARK,j+1,limit);
    }else if(kind==CB_SCENE_WHEEL){
        eid=key==100?100:510;
        cbx_wheel(d,in,basis,limit);
    }else if(kind==CB_SCENE_STANCE||kind==CB_SCENE_CONNECT){
        if(kind==CB_SCENE_CONNECT&&!key)return 0;
        eid=key?600:601;
        if(!cbx_connect(api,d,in,key,basis,limit,kind==CB_SCENE_CONNECT))return 0;
    }else if(kind==CB_SCENE_TRAVEL||kind==CB_SCENE_DETACH){
        if(!key||key>3)return 0;
        eid=kind==CB_SCENE_DETACH?22:in.age>10.001f?21:20;
        if(!cbx_travel(d,in,basis,limit,kind==CB_SCENE_DETACH))return 0;
    }else if(kind==CB_SCENE_STEAM){
        eid=100;
        if(limit>2502)limit=2502;
        cbx_layer(d,cbx.clip+CBX_STEAM,1,in,limit);
        cbx_layer(d,cbx.clip+CBX_STEAM,3,in,limit);
        for(unsigned i=5;i<=9;i++)
            cbx_mesh(d,CBX_STEAM,i,&in,basis,in.age,.31f,cbx_rgb(CBX_STEAM,i),limit);
        cbx_mesh(d,CBX_STEAM,4,&in,basis,in.age,.24f,cbx_rgb(CBX_STEAM,4),limit);
    }else if(kind==CB_SCENE_AUGMENT){
        if (key<CB_CUE_SHIELD_FLASH || key>=CB_CUES) return 0;
        unsigned bank=key==CB_CUE_SHIELD_FLASH?CBX_FORTIFY:key==CB_CUE_BLADE_CHARGE?CBX_GAIN:CBX_START;
        CbxEvent cue=cbx.cues[key];
        eid=cue.id;
        in.params.key[0]=cb_re.pin_colors[0].key[0];in.params.color[0]=re_u(cue.tint);
        if(limit>1452)limit=1452;
        if(bank==CBX_START){
            /* 150:300 is relative to the shield root, before the three
               local Z offsets (-0.50/-0.55/-0.55) in 30_0001. */
            in.origin=re_mad(in.origin,basis.z,.80f*in.scale);
            in.attached=re_mad(in.attached,basis.z,.80f*in.scale);
        }
        for(unsigned j=bank==CBX_START;j<cbx.fx[bank].n;j++){
            ReInstance e=in;
            const uint8_t *tf=re_field(cbx_node(bank,j),RE_TRANSFORM);
            if(tf){
                ReVec delta=cbx_local(basis,re_v3(tf));
                e.origin=re_mad(in.origin,delta,in.scale);
                e.attached=re_mad(in.attached,delta,in.scale);
            }
            if(bank==CBX_GAIN)cbx_gain_sprite(d,&e,j,limit);
            else cbx_layer(d,cbx.clip+bank,j,e,limit);
        }
    }else if(kind==CB_SCENE_PROGRAM){
        if(key>=CB_CUE_CONNECT)return 0;
        eid=cbx.cues[key].id;
        cbx_program(d,in,basis,key,limit);
    }else return 0;
    int rc=d->n?cb_submit_efx(api,d,flags,kind,depth):0;
    if(d->overflow&&!d->n)rc=-2;
    if(!rc&&d->n&&kind==CB_SCENE_PHIAL&&mode!=CB_BAND_BUILD&&cbx.nflash<16){
        ReVec at=cbx_footprint(&d->view,in);
        if(at.z>0)cbx.flashes[cbx.nflash++]=at;
    }
    if(!d->n&&!limit)cbx.culled++;
#ifdef CB_TRACE_BUDGET
    /* Compare with the same sample, without earlier emitters. Never submit
       the diagnostic replay or increment production budget counters. */
    if(!limit||kind==CB_SCENE_PHIAL||kind==CB_SCENE_PROGRAM){
        unsigned drawn=d->n, reduced=cbx.reduced;
        bool overflow=d->overflow;
        if(kind==CB_SCENE_PHIAL||kind==CB_SCENE_PROGRAM){
            d->n=0;d->overflow=false;
            if(kind==CB_SCENE_PHIAL){
                unsigned cap=mode==CB_BAND_BUILD?840:mode>=CB_BAND_SAED?2520:1680;
                cbx_phial(d,in,basis,mode,cbx.epv[mode][element].mask,cap);
            }else cbx_program(d,in,basis,key,RM_SCENE_MAX_VERTICES_V1);
        }
        char budget[256];
        snprintf(budget,sizeof budget,"[rise-cb] CBX budget frame=%u kind=%u epv=%u seed=%u age=%.2f limit=%u flat=%u full=%u used=%u rc=%d",
                 cbx.frame,kind,eid,request->seed,request->age,limit,drawn,d->n,cbx.spent,rc);
        api->log(api,1,budget);
        cbx.reduced=reduced;d->n=drawn;d->overflow=overflow;
    }
#endif
    bool trace=!(cbx.shown&(1u<<kind))&&(d->n||opaque);
#ifdef CB_TRACE_SCENE
    unsigned index=request->seed%64;
    trace|=((d->n||opaque)&&(cbx.last[index]!=request->seed||cbx.event[index]!=eid))||
            rc||(!limit&&!request->age);
#endif
    if(trace){
        char msg[220];
        snprintf(msg,sizeof msg,"[rise-cb] CBX kind=%u epv=%u cue=%u seed=%u age=%.2f origin=%.1f,%.1f,%.1f vertices=%u rc=%d",
            kind,eid,kind>=CB_SCENE_PROGRAM&&kind!=CB_SCENE_CONNECT?key:0u,request->seed,request->age,request->center[0],request->center[1],request->center[2],d->n,rc);
        api->log(api,rc?2:1,msg);
#ifdef CB_TRACE_SCENE
        if(!rc){cbx.last[index]=request->seed;cbx.event[index]=eid;}
#endif
        if(!rc)cbx.shown|=1u<<kind;
    }
    /* A shell can activate after the shield consumed the current scene
       budget. Preserve the event for later ages only. A missing bank or
       malformed request already returned 0 and must never be queued. */
    bool missed=!opaque&&(rc||(!limit&&!request->age));
    bool defer=missed&&kind==CB_SCENE_PHIAL&&!request->age;
    if(missed&&!defer)return 0;
    if(cbx.count<sizeof cbx.accepted/sizeof *cbx.accepted)cbx.accepted[cbx.count++]=request->seed;
    return defer?CB_SCENE_DEFERRED:1;
}
