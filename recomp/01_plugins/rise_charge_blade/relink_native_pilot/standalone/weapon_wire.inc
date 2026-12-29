/* pl-cm_64 160:13 and 160:22. Native scene submission has no GPU
   particle simulator. Re-evaluate bounded point sprites from the source
   rate, life and colour on the actual flight or released world segment. */
static void cbx_powder(ReDraw *d,ReInstance in,CbxBasis path,bool finish,unsigned limit){
    unsigned bank=finish?CBX_BREAK:CBX_POWDER;
    const ReLayer *l=cbx_node(bank,1);
    const uint8_t *born=re_field(l,RE_SPAWN),*life=re_field(l,RE_LIFE);
    const uint8_t *shape=re_field(l,RE_SHAPE),*vel=re_field(l,RE_VELOCITY);
    /* The flight and release stages share a UV, not opacity rules.
       Only flight uses the cutout. Release samples the ungraded sheet. */
    const ReTile *tile=cbx.powder[finish?1:0];
    const uint8_t *m=cbx_mat(bank,1);
    if(!tile||!born||!life||!shape)return;
    unsigned first=d->n;
    unsigned tick=(unsigned)in.age;
    unsigned loops=finish?re_u(born+36):0;
    unsigned slots=finish?64:128;
    if(finish&&!loops)return;
    unsigned last=finish&&tick>=loops?loops-1:tick;
    for(unsigned j=0;j<=last&&slots&&d->n+6<=limit;j++){
        unsigned frame=last-j;
        float age=in.age-frame;
        uint32_t state=re_noise(in.seed+frame*0x61957u);
        unsigned count=re_frames(&state,born+8);
        for(unsigned k=0;k<count&&slots&&d->n+6<=limit;k++,slots--){
            ReParticle ev=re_event(life,state,k,age);
            if(ev.fade<=0)continue;
            uint32_t seed=ev.seed;
            float radius=re_lerp(re_f(shape),re_f(shape+4),re_rand(&seed));
            ReVec pos;
            if(finish){
                float u=re_rand(&seed);
                pos=re_mix(in.attached,in.origin,u);
                if(vel)radius+=re_series(re_range(&seed,vel+28),re_f(vel+36),age)/60.f;
            }else{
                /* Powder inherits the point at birth; the live wrist is
                   not allowed to tow it around after the insect arrives. */
                pos=re_mix(path.x,path.y,re_unit(frame*.1f));
            }
            float az=6.2831853f*re_rand(&seed);
            pos=re_mad(pos,re_direction(az,2*re_rand(&seed)-1),radius*in.scale);
            float size=in.scale*re_lerp(.012f,finish?.034f:.028f,re_rand(&seed));
            ReVec tint=re_mix(re_rgb(re_u(m)),re_rgb(re_u(m+4)),re_rand(&seed));
            re_sprite(d,pos,size,size,az,tile,re_color(cbx_radiance(tint,re_f(m+8)),
                                                       ev.fade*(finish?.62f:.48f)));
        }
    }
    cbx_distance(d,first,l,1.f);
}

/* 160:20 uses the 10-tick size clip. At age > 10, 160:21 exchanges
   wire1 for wire3 after eight more ticks. These are successive pieces,
   never two competing tethers. The visible core is the narrow central
   strip of tex_0004_cm_10_2000 shared with 20_0060. */
static bool cbx_travel(ReDraw *d,ReInstance in,CbxBasis path,unsigned limit,bool finish){
    if(finish){
        cbx_layer(d,cbx.clip+CBX_RETURN,1,in,limit);
        cbx_layer(d,cbx.clip+CBX_RETURN,3,in,limit);
        cbx_powder(d,in,path,true,limit);
        return true;
    }
    const ReTile *thread=cbx_tex(CBX_STANCE,2);
    if(!thread||limit<48)return false;
    bool hold=in.age>10.001f;
    float t=hold?in.age-10.f:in.age;
    unsigned bank=hold?CBX_HOLD:CBX_FLY;
    unsigned idx=hold&&t>=re_u(re_field(cbx_node(CBX_HOLD,2),RE_SPAWN)+44)?2:1;
    const uint8_t *m=cbx_mat(bank,idx);
    float width=re_f(m+12)*in.scale;
    if(!hold)width*=re_lerp(re_f(m+16),re_f(m+20),re_unit(t*.1f));
    ReVec tint=re_rgb(re_u(m));
    ReTile strip=*thread;
    strip.u+=strip.w*.46875f;strip.w*=.0625f;
    ReVec points[17];
    float strength[17],outer[17];
    unsigned n=idx==1&&limit>=192?16:8;
    for(unsigned j=0;j<=n;j++){
        float u=(float)j/n;
        points[j]=re_mix(in.attached,in.origin,u);
        float fade=re_unit(16.f*fminf(u,1.f-u));
        strength[j]=fade*(.88f+.12f*sinf(6.2831853f*(u-t*re_f(m+8))));
        outer[j]=.32f*strength[j];
    }
    float h=fmaxf(2.35f,width*2.75f);
    unsigned first=d->n;
    if(limit>=12*n)re_tape(d,points,outer,n+1,h*3.15f,tint,&strip,.475f,.525f);
    re_tape(d,points,strength,n+1,h,re_mix(tint,re_vec(1,1,1),.12f),&strip,.475f,.525f);
    cbx_distance(d,first,cbx_node(bank,idx),1.f);
    cbx_powder(d,in,path,false,limit);
    return true;
}
