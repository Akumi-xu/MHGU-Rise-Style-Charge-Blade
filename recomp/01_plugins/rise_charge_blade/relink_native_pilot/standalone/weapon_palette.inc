/* CBE5.  Keep EPV Color bindings, program-wide Color and unbound EFX
 * colours distinct.  cb_submit_efx squares the SDR vertex before blending.
 * Encode linear ratios once here, never re-tint the entire scene request. */
static ReVec cbx_encode(ReVec rgb){
    return re_vec(sqrtf(re_unit(rgb.x)),sqrtf(re_unit(rgb.y)),sqrtf(re_unit(rgb.z)));
}
static ReVec cbx_radiance(ReVec rgb,float rate){
    float peak=fmaxf(rgb.x,fmaxf(rgb.y,rgb.z));
    /* Roll off radiance with one common factor, preserving the original
       red/green/blue ratios and black. The host still applies exposure. */
    float k=re_clip(rate,0.f,4096.f);
    return cbx_encode(re_mul(rgb,k/(1.f+peak*k)));
}
static ReVec cbx_light(uint32_t rgba,float rate){
    return cbx_radiance(re_rgb(rgba),rate);
}
/* ShaderSettings.ColorBrightness precedes the common SDR compression.
 * The RGBA tile contains coverage and any selected colour ramp, never
 * this independent material multiplier. */
static ReVec cbx_lit(const ReLayer *l,uint32_t rgba,float rate){
    const uint8_t *mat=re_field(l,RE_MATERIAL);
    return cbx_light(rgba,rate*(mat?re_f(mat+96):1.f));
}
/* Most selected emitters spawn one sprite at a time. The orange spark
 * emits pairs, three times. Seek the same source interval on every draw. */
static void cbx_particles(ReDraw *d,const ReClip *clip,unsigned i,const ReInstance *in,
                       const ReTile *alias,bool graded,unsigned limit){
    const ReLayer *l=clip->scene->layer+i;
    const uint8_t *wire=re_field(l,RE_BOLT),*uv=re_field(l,RE_UV);
    const uint8_t *b=wire?wire:re_field(l,RE_SPRITE);
    const uint8_t *sp=re_field(l,RE_SPAWN),*life=re_field(l,RE_LIFE);
    const uint8_t *tf=re_field(l,RE_TRANSFORM),*parent=re_field(l,RE_PARENT);
    if(!b||!uv||!sp||!life||!tf||!re_u(sp)||re_u(sp)>16||
       !re_u(sp+8)||re_u(sp+8)>2||re_u(sp+12)!=re_u(sp+8)||
       re_field(l,RE_HIDDEN)||re_field(l,RE_LENS)||d->n+6>limit)return;
    uint32_t base=re_noise(in->seed+(unsigned)l->id*4147u);
    const uint8_t *fixed=re_field(l,1);
    if(fixed&&re_u(fixed)>0&&re_u(fixed)<=8)
        base=re_noise(re_u(fixed+4+4*(in->seed%re_u(fixed))));
    uint32_t clock=base;
    float t=in->age-re_frames(&clock,sp+44);
    if(t<0)return;
    unsigned cap=re_u(sp),loops=re_u(sp+36),n=0;
    unsigned count=re_frames(&clock,sp+8);
    ReParticle live[16];
    while(t>=0&&(!loops||n<loops)&&n<4096){
        live[n%cap]=re_event(life,base,n,t);
        n++;
        unsigned step=re_frames(&clock,sp+16);
        if(!step)break;
        t-=step;
    }
    uint32_t rgba=re_u(b+4);
    ReVec color=cbx_lit(l,graded?0xffffffffu:rgba,re_f(b+12));
    const uint8_t *shape=re_field(l,RE_SHAPE),*vel=re_field(l,RE_VELOCITY);
    for(unsigned j=n>cap?n-cap:0;j<n&&d->n+6<=limit;j++){
        ReParticle p=live[j%cap];
        if(!(p.fade>0))continue;
        if(wire){
            /* 07_2000 is shared with the main bolts. Reuse the original
               path, scroll, branches and taper, then move only this
               filament to its corresponding elemental material. */
            const ReTile *src=re_lookup(clip->atlas,l,0);
            if(!alias||!src||!(src->w>0&&src->h>0))return;
            unsigned start=d->n;
            bool compact=d->compact;
            d->compact=true;
            re_bolt_palette(d,clip->atlas,l,in,p,false,color,color,(rgba>>24)/255.f);
            d->compact=compact;
            if(d->overflow||d->n>limit){
                d->n=start;d->overflow=false;cbx.reduced++;
                continue;
            }
            float sx=alias->w/src->w,sy=alias->h/src->h;
            for(unsigned v=start;v<d->n;v++){
                float *xy=d->vertices[v].uv;
                xy[0]=alias->u+(xy[0]-src->u)*sx;
                xy[1]=alias->v+(xy[1]-src->v)*sy;
            }
            continue;
        }
        for(unsigned k=0;k<count&&d->n+6<=limit;k++){
            uint32_t seed=re_noise(p.seed+(k+1)*2317u),pattern=seed;
            if(re_u(uv+12)>1&&(re_u(uv+24)&8)){
                float tick=floorf(p.age*re_clip(re_f(uv+16),0,64));
                pattern=(unsigned)fminf(tick,re_u(uv+12)-1.f);
            }
            const ReTile *tile=alias?alias:re_lookup(clip->atlas,l,pattern);
            if(!tile)continue;
            ReSpritePose pose=re_sprite_pose(b,re_field(l,RE_SCALE),p.age,seed);
            if(!(pose.size>0&&pose.x>0&&pose.y>0))continue;
            ReVec root=parent&&parent[36]?in->attached:in->origin,spot=root;
            if(shape){
                ReVec delta;
                delta.x=re_range(&seed,shape);
                delta.y=re_range(&seed,shape+8);
                delta.z=re_range(&seed,shape+16);
                spot=re_mad(root,delta,in->scale);
            }
            spot=re_billboard_motion(vel,spot,root,in->scale,p.age,seed);
            float w=in->scale*pose.size*pose.x*re_f(tf+24);
            float h=in->scale*pose.size*pose.y*re_f(tf+28);
            if(!(w>0&&h>0))continue;
            float alpha=p.fade*((rgba>>24)/255.f);
            re_sprite(d,spot,w,h,pose.angle,tile,re_color(color,alpha));
        }
    }
}
/* Select only the weapon sprites identified in the local 2818730 records.
 * CPP, pin lightning, optional refraction and 50:50 keep their own materials. */
static bool cbx_palette(ReDraw *d,const ReClip *clip,unsigned i,const ReInstance *in,unsigned limit){
    const ReEfx *scene=clip->scene;
    const ReTile *tile=NULL;
    bool grade=false;
    bool big=scene==cbx.fx+CBX_SAED||scene==cbx.fx+CBX_DASH;
    if(big||scene==cb_re.clip[RE_IMPACT].scene){
        if(scene==cbx.fx+CBX_DASH&&(i==23||i==24)){
            /* Neutral impact dust. Neither layer contains an expression. */
        }else{
            if(big&&i<=7)return false;
            unsigned id=big?i-7:i;
            if(id!=1){ /* Ice uses its own animated mask. */
                unsigned slot=0;
                while(slot<CBX_MATERIALS&&cbx_materials[slot].id!=id)slot++;
                if(slot==CBX_MATERIALS)return false;
                tile=cbx.ramp[slot];
                if(!tile)return true;
                grade=cbx_materials[slot].grade!=0;
            }
        }
    }else if((scene==cbx.fx+CBX_HEAT&&i==1)||(scene==cbx.fx+CBX_GUARD&&(i==2||i==3))){
        tile=cbx.gain[1]; /* 04_0001 without the sword slash's cutout */
        if(!tile)return true;
    }else if(scene==cbx.fx+CBX_RETURN&&(i==1||i==3)){
        /* 160:23. The source bag has 8 ticks at most. A .99 hard
           threshold on the decoded 250/255 maximum would erase it.
           Retain the native soft mask once, with no extra white halos. */
        tile=i==1?cbx.return_glow:cbx.return_dust;
        if(!tile)return true;
    }else if((scene==cbx.fx+CBX_FORTIFY&&i<2)||(scene==cbx.fx+CBX_START&&(i==2||i==3))){
        tile=cbx.flash[scene==cbx.fx+CBX_FORTIFY?i:3-i];
        if(!tile)return true;
    }else if(!((scene==cbx.fx+CBX_HEAT&&(i==2||i==3))||
               (scene==cbx.fx+CBX_AXLE&&i==1)||
               (scene==cbx.fx+CBX_SPARK&&(i==3||i==6))||
               (scene==cbx.fx+CBX_CHARGE&&(i==0||i==1||i==3))||
               (scene==cbx.fx+CBX_START&&i==1)||
               (scene==cbx.fx+CBX_STANCE&&i==11)))return false;
    cbx_particles(d,clip,i,in,tile,grade,limit);
    return true;
}
