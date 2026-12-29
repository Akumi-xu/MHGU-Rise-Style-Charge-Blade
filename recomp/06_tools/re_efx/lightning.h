// TypeLightning3D. Shape and flicker are evaluated in emitter time. Only
// ribbon expansion depends on the current view. No state is kept per frame.
#pragma once

enum { RE_ARMS=2, RE_MAX_FORKS=2, RE_BOLT_STEPS=10 };
typedef struct {
    ReVec point[RE_BOLT_STEPS+1],rest[RE_BOLT_STEPS+1];
    float light[RE_BOLT_STEPS+1],taper[RE_BOLT_STEPS+1];
    float width,scroll,direct;
    unsigned steps,parent,joint;
} ReArcPath;
typedef struct {
    ReArcPath path[RE_ARMS+RE_MAX_FORKS];
    unsigned forks;
    float crest;
} ReDischarge;

static inline float re_ripple(const uint8_t *wave,float u,float t){
    if(!wave)return 0;
    // Approximate the local displacement of the noise mask on the ribbon.
    // There is no sampling of the scene colour or of the depth buffer here.
    float phase=6.2831853f*u*re_clip(re_f(wave+12),-8,8)+
                re_f(wave+24)+t*re_clip(re_f(wave+28),-8,8);
    float intensity=re_clip(re_f(wave+16),-4,4);
    return intensity*sinf(phase)*re_lerp(1,re_unit(re_f(wave+20)),u);
}
static inline ReVec re_perpendicular(ReVec axis,float angle){
    ReVec pole=fabsf(axis.y)<.95f?re_vec(0,1,0):re_vec(1,0,0);
    ReVec side=re_cross(axis,pole);
    re_normalize(&side);
    return re_mad(re_mul(side,cosf(angle)),re_cross(axis,side),sinf(angle));
}
// A leader, a bright stroke and a possible return share their timing across
// a pair of arms. Derive the times from the birth rather than frame counters.
// A twig has its own delay and remains constrained by the junction current.
typedef struct {
    float crest,fall,return_at,return_gain,width,recovery;
} ReStrokes;
static inline ReStrokes re_stroke_profile(uint32_t birth,uint32_t arm,bool branch,bool sustained){
    uint32_t seed=re_noise(birth^0xd756801bu);
    float first=2.38f+.81f*re_rand(&seed);
    float next=first+2.40f+1.51f*re_rand(&seed);
    float echo=.43f+.56f*re_rand(&seed);
    float delay=(re_rand(&arm)-.5f)*(branch?1.13f:1.42f);
    float fall=3.01f+1.41f*re_rand(&arm);
    float width=1.91f+1.38f*re_rand(&arm);
    // Charge loss varies by channel. Rapid recovery gives a sharp
    // return, while a sustained channel has a broader, connected pulse.
    float recovery=re_smoothstep((re_rand(&arm)-(sustained?0.665f:.75f))*16.f);
    first-=.885f*recovery;
    next-=.481f*recovery;
    // Give rapid channels a distinct return. Impact flashes keep
    // their original timing, spread and radiance.
    if(sustained)next+=0.033f*recovery;
    float decay=re_rand(&arm);
    float tail=re_lerp(fall,sustained?1.27f+.485f*decay:1.19f+.44f*decay,recovery);
    width=re_lerp(width,1.13f+.56f*re_rand(&arm),recovery);
    echo=re_lerp(echo,.964f,recovery);
    return (ReStrokes){first+delay,tail,next-delay,echo,width,recovery};
}
static inline ReStrokes re_strokes(uint32_t birth,uint32_t arm,bool branch){
    return re_stroke_profile(birth,arm,branch,true);
}
static inline float re_strike(const ReStrokes *pulse,float u,float age,float remaining,
                              float delay,bool branch,bool sustained){
    float travel=(branch?1.14f:.82f)*u;
    float fire=age-delay-travel;
    float rise=re_smoothstep(.38f+fire*1.72f);
    float fall=re_smoothstep((remaining-.34f*u)*(branch?.64f:.83f));
    float t=fire-pulse->crest;
    float echo=age-delay-pulse->return_at+(u-.5f)*1.42f;
    // Sample only the luminous envelope around the requested age. Keep
    // travel and lifetime outside so a branch cannot flash before birth.
    float flash=0;
    // Dampen spikes on sustained channels while keeping the short
    // recovery window narrow enough to resolve the return stroke.
    float shutter=sustained?re_lerp(1.54f,.785f,pulse->recovery):
                            1.288f-.719f*pulse->recovery;
    float ramp=3.12f-1.40f*pulse->recovery;
    for(int i=-1;i<=1;i++){
        float a=t+shutter*i,b=echo+shutter*i;
        float first=re_smoothstep(1.f-fabsf(a)/(a<0?ramp:pulse->fall));
        float second=re_smoothstep(1.f-fabsf(b)/pulse->width);
        flash+=(i?.25f:.5f)*fmaxf(first,pulse->return_gain*second);
    }
    float residual=branch?.007f:.013f;
    return rise*fall*re_lerp(residual,1.f,flash);
}

// A change in the field direction is concentrated at one knee on some
// paths. Other strokes roll into an arc or fork into a wider, open angle.
// Integrate the tangent over a unit length so the tip follows the bend.
typedef struct {
    float angle,knee,corner,roll,return_turn,turn_at;
} ReTurn;
static inline ReTurn re_turn(uint32_t state,bool branch){
    float bend=re_rand(&state);
    float theta=re_lerp(.55f,branch?1.84f:2.71f,bend);
    float knee=.44f+.30f*re_rand(&state);
    float corner=re_smoothstep(1.74f*re_rand(&state));
    float roll=(re_rand(&state)-.5f)*1.65f;
    // Some leaders open into a second, opposing channel. Its bend and
    // position are fixed at birth, independent of ribbon subdivision.
    float reverse=re_smoothstep((re_rand(&state)-.46f)*2.58f);
    float turn_at=.16f+.17f*re_rand(&state);
    return (ReTurn){theta,knee,corner,roll,reverse,turn_at};
}
static inline ReVec re_leader(ReTurn turn,float t){
    float tail=fmaxf(0,t-turn.knee),base=t-tail;
    float a=turn.angle;
    float along=re_lerp(sinf(t*a)/a,base+cosf(a)*tail,turn.corner);
    float side=re_lerp((1.f-cosf(t*a))/a,sinf(a)*tail,turn.corner);
    // Integrate two signed changes of direction on the unit tangent.
    // The distance is measured along the line, including the return leg.
    if(turn.return_turn>0){
        float mid=fmaxf(0,base-turn.turn_at);
        float v=turn.angle*.68f,back=-turn.angle*.49f;
        float run=base-mid+cosf(v)*mid+cosf(back)*tail;
        float cross=sinf(v)*mid+sinf(back)*tail;
        along=re_lerp(along,run,turn.return_turn);
        side=re_lerp(side,cross,turn.return_turn);
    }
    float roll=turn.roll*t;
    return re_vec(along,side*cosf(roll),side*sinf(roll));
}

static inline void re_arc_line(ReArcPath *p,ReVec start,ReVec axis,
                               float span,float width,float scatter,float scroll,
                               uint32_t state,ReParticle ev,const uint8_t *wave,float feed,bool sustained){
    const bool branch=p->parent!=UINT32_MAX;
    float theta=6.2831853f*re_rand(&state);
    ReVec cross=re_perpendicular(axis,theta),normal=re_cross(axis,cross);
    float bend=(re_rand(&state)-.5f)*(branch?.30f:.38f);
    float phase=6.2831853f*re_rand(&state);
    float freq=.847f+.645f*re_rand(&state);
    // Flash progresses along a stable line. Birth, extinction and the
    // individual branch pulse are independent of the low-frequency blink.
    float clock=ev.age*freq+phase;
    uint32_t envelope=re_noise(state^0x78b62901u);
    float delay=branch?feed+.16f+re_rand(&envelope)*1.19f:.15f*re_rand(&envelope);
    float zig=re_rand(&envelope)>.5f?-1.f:1.f;
    ReTurn turn=re_turn(re_noise(state^0xa7b28d31u),branch);
    // Small changes of tangent break up long chords between bends.
    if(sustained)scatter*=1.125f;
    // A straighter channel keeps its initial direction for longer.
    // Use the same birth shape for the whole pulse and its return.
    float direct=sustained && !branch?re_smoothstep((1.295f-turn.angle)*1.8f):0.f;
    p->direct=direct;
    if(direct>0){
        turn.angle*=1.f-0.32f*direct;
        bend*=1.f-.79f*direct;
        scatter*=1.f-.81f*direct;
    }
    ReStrokes pulse=sustained?re_strokes(ev.seed,state,branch):
                               re_stroke_profile(ev.seed,state,branch,false);
    float end=ev.life-ev.age;
    float decay=branch?.31f:.137f;
    p->width=width;
    p->scroll=scroll;
    for(unsigned j=0;j<=p->steps;j++){
        float u=(float)j/p->steps;
        float path=u;
        if(j && j<p->steps)path+=.54f*(re_rand(&state)-.5f)/p->steps;
        float ripple=re_ripple(wave,u,ev.age);
        if(re_rand(&envelope)<.68f)zig=-zig;
        ReVec line=re_leader(turn,path);
        // Project long leaders onto a curved envelope. Preserve the
        // tangent at the junction. A lateral bend keeps the tip from
        // merely shortening along its incoming line.
        if(!branch){
            float radius=sqrtf(re_dot(line,line));
            float outer=re_smoothstep((radius-.35f)*1.65f);
            float angle=outer*(.46f+.182f*turn.roll)*(1.f-.64f*direct);
            float cs=cosf(angle),sn=sinf(angle);
            line=re_mul(re_vec(line.x*cs-line.z*sn,line.y,line.z*cs+line.x*sn),
                        1.f-(sustained?.305f:.255f)*outer);
        }
        float displacement=zig*scatter*(.075f+.46f*re_rand(&state));
        float along=line.x;
        float lateral=line.y+displacement+bend*sinf(3.14159265f*path);
        float depth=line.z+(re_rand(&state)-.5f)*scatter*.88f;
        ReVec v=re_mad(re_mul(axis,along),cross,lateral);
        p->rest[j]=j?re_mad(start,re_mad(v,normal,depth),span):start;
        p->point[j]=j?re_mad(p->rest[j],cross,ripple*.013f*span):start;
        float surge=.91f+.09f*sinf(clock*1.18f-4.33f*u+re_rand(&state)*1.15f);
        float gate=re_strike(&pulse,u,ev.age,end,delay,branch,sustained);
        p->light[j]=ev.fade*gate*surge*(1.f-decay*u*u);
        float belly=.635f+.611f*sinf(u*3.14159265f);
        float tip=1.f-.338f*re_smoothstep((u-.73f)*3.85f);
        float taper=sustained?1.11f-.18f*u*u:1.12f-.388f*u*u;
        p->taper[j]=(taper+.052f*ripple)*(.89f+.164f*gate)*belly*tip;
    }
}
static inline float re_channel_width(const ReLayer *l,const ReInstance *inst){
    // A slow variation in the intensity of the arc is shared by its
    // two branches, but does not change their time of birth.
    uint32_t voltage=re_noise(inst->seed^0x7b901e5fu);
    float phase=6.2831853f*re_rand(&voltage);
    const uint8_t *birth=re_field(l,RE_SPAWN);
    float slow=birth?re_clip((float)re_u(birth+20),1,60):1;
    float fast=birth?re_clip((float)re_u(birth+16),1,slow):1;
    float rate=re_lerp(1.f/slow,1.f/fast,re_rand(&voltage));
    float current=sinf(phase+inst->age*rate*(6.2831853f/7.228f));
    return .94f+.439f*current;
}

// Soft radial boundary for a local discharge. Turn the leftover
// length along the seeded side instead of folding a segment backwards.
static inline void re_wrap_arc(ReArcPath *arm,ReVec origin,ReVec side,float field){
    ReVec pole={0};
    bool ready=false;
    for(unsigned j=1;j<=arm->steps;j++){
        ReVec v=re_mad(arm->rest[j],origin,-1);
        float r=sqrtf(re_dot(v,v));
        if(!(r>0 && field>0))continue;
        float u=r/field;
        if(u<=.77f)continue;
        float out=u-.77f;
        // The slope at the join is one, and the radius tends to field.
        float radius=field*(.77f+.23f*out/(.23f+out));
        float angle=2.24f*out*re_smoothstep(3.4f*out);
        angle*=(1.f-.826f*arm->direct)/sqrtf(1.f+.458f*angle*angle);
        ReVec n=re_mul(v,1.f/r);
        // A single bend axis avoids flipping the tangent at a pole.
        // The angle saturates before a long branch can loop back.
        if(!ready){
            pole=re_cross(n,side);
            ready=re_normalize(&pole);
        }
        if(ready){
            float c=cosf(angle);
            ReVec q=re_mad(re_mul(n,c),pole,(1.f-c)*re_dot(pole,n));
            n=re_mad(q,re_cross(pole,n),sinf(angle));
        }
        ReVec delta=re_mad(re_mul(n,radius),v,-1);
        arm->rest[j]=re_mad(arm->rest[j],delta,1);
        arm->point[j]=re_mad(arm->point[j],delta,1);
    }
}

// Limit overlap with the next segment. Outer forks can turn back inwards
// while the inner forks spread across the birth plane.
static inline ReVec re_fork_axis(const ReArcPath *parent,unsigned j,ReVec origin,
                                 ReVec dir,ReVec side){
    ReVec radial=re_mad(parent->rest[j],origin,-1);
    if(re_normalize(&radial)){
        ReVec onward=re_mad(parent->rest[j+1],parent->rest[j],-1);
        if(re_normalize(&onward)){
            float parallel=re_dot(dir,onward);
            float avoid=re_smoothstep((parallel-.09f)*1.21f);
            dir=re_mad(dir,onward,-.81f*avoid);
            if(!re_normalize(&dir))dir=side;
        }
        float out=re_dot(dir,radial);
        float fan=-0.046f-.753f*j/parent->steps;
        ReVec sideway=re_mad(dir,radial,-out);
        if(re_normalize(&sideway)){
            float slope=re_lerp(out,fan,.73f);
            dir=re_mad(re_mul(sideway,sqrtf(1.f-slope*slope)),radial,slope);
        }
    }
    return dir;
}

// Compare candidate directions on the radial cone against the existing
// rest paths. Birth randomness breaks ties and flicker cannot move a split.
static inline ReVec re_fork_space(const ReDischarge *plan,unsigned arms,ReVec anchor,
                                  ReVec center,ReVec candidate,float span,
                                  uint32_t key){
    ReVec aim=re_mad(anchor,center,-1.f);
    if(!re_normalize(&aim) || !(span>0))return candidate;
    ReVec n=re_cross(aim,candidate);
    if(!re_normalize(&n))return candidate;
    ReVec wing=re_cross(n,aim);
    float out=re_clip(re_dot(aim,candidate),-1.f,1.f);
    float sweep=sqrtf(fmaxf(0.f,1.f-out*out));
    float bias=6.2831853f*re_rand(&key);
    ReVec result=candidate;
    float best=-1;
    for(unsigned i=0;i<4;i++){
        float phase=i?bias+2.0943951f*(i-1):0;
        ReVec tangent=re_mad(re_mul(wing,cosf(phase)),n,sinf(phase));
        ReVec dir=re_mad(re_mul(aim,out),tangent,sweep);
        // Compare the main sweep of the candidate with whole segments,
        // including long gaps between their knots.
        ReVec tip=re_mad(anchor,dir,.56f*span);
        float clear=span*span;
        for(unsigned a=0;a<arms;a++){
            const ReArcPath *path=plan->path+a;
            for(unsigned j=1;j<=path->steps;j++){
                ReVec edge=re_mad(path->rest[j-1],path->rest[j],-1.f);
                ReVec d=re_mad(tip,path->rest[j],-1.f);
                float along=re_dot(d,edge);
                float sq=re_dot(edge,edge);
                if(along>0 && sq>1.e-8f)d=re_mad(d,edge,-fminf(along/sq,1.f));
                clear=fminf(clear,re_dot(d,d));
            }
        }
        float score=clear*(.68f+.32f*re_rand(&key));
        if(score>best){result=dir;best=score;}
    }
    return result;
}

static inline void re_discharge(ReDischarge *plan,const ReLayer *l,const ReInstance *inst,
                                ReParticle ev,bool child){
    const uint8_t *b=re_field(l,RE_BOLT),*wave=re_field(l,RE_PROCEDURAL);
    const uint8_t *scroll=re_field(l,RE_SCROLL);
    // Some Switch shape fields have no documented meaning. Limit their
    // interpretation to bounded detail, scatter and angle ranges. Keep the
    // same primary path when only the child or material settings change.
    uint32_t seed=ev.seed,schedule=re_noise(seed^0x8dc919afu);
    float az=6.2831853f*re_rand(&seed),h=1.9f*re_rand(&seed)-.95f;
    ReVec axis=re_direction(az,h);
    ReVec sweep=re_perpendicular(axis,6.2831853f*re_rand(&seed));
    unsigned k=(unsigned)re_clip((float)re_frames(&seed,b+60),3,RE_BOLT_STEPS);
    unsigned steps=(unsigned)re_clip((float)re_u(b+56),k,RE_BOLT_STEPS);
    float jitter=re_clip(fabsf(re_f(b+32)),.04f,.52f);
    float spread=re_clip(fabsf(re_f(b+36)),0,.12f);
    float scatter=(.071f+jitter*.321f)*sqrtf(6.f/steps);
    float width=inst->scale*(.10f+spread*.28f)*(child?.74f:1.f);
    plan->crest=0;
    if(!inst->impulse){
        float drive=re_channel_width(l,inst);
        plan->crest=re_smoothstep((drive-.586f)*1.3175f);
        width*=0.794f*re_lerp(drive,1.f,.092f)*(1.f-0.009f*(drive-1.10f));
    }
    float draw_span=re_rand(&seed);
    float reach=inst->scale*(child?.71f:1.f);
    if(inst->impulse)reach*=1.48f*(.33f+.217f*draw_span);
    else reach*=(child?1.29f:2.23f)*(.4175f+.099f*draw_span);
    float ratio=re_rand(&seed);
    float span_ratio=inst->impulse?.763f+.321f*ratio:.9f+.228f*ratio;
    // Bias the opening towards separated arms without forcing a line
    // through the origin. The two arms still bend independently in 3-D.
    float opening=re_rand(&seed);
    float turn=inst->impulse?1.26f+1.834f*powf(opening,.47f):2.0664f+1.0436f*powf(opening,.39f);
    ReVec other=re_mad(re_mul(axis,cosf(turn)),sweep,sinf(turn));
    float offset=0;
    if(scroll){
        uint32_t uv=re_noise(seed^0x114157u);
        offset=re_range(&uv,scroll+44)+re_series(re_f(scroll+12),re_f(scroll+28),ev.age);
    }
    // Rest positions are limited in 3-D, before the camera, UVs or
    // the time-varying filament are evaluated.
    float field=inst->scale*(child?.259f:0.523f);
    for(unsigned i=0;i<RE_ARMS;i++){
        ReArcPath *ray=plan->path+i;
        ray->parent=UINT32_MAX;
        ray->joint=0;
        ray->steps=i?k:steps;
        re_arc_line(ray,inst->origin,i?other:axis,reach*(i?span_ratio:1.f),
                    width*(i?(inst->impulse?.84f:.911f):1.f),scatter,offset+i*.37f,
                    re_noise(seed+i),ev,wave,0,!inst->impulse);
        if(!inst->impulse)re_wrap_arc(ray,inst->origin,i?sweep:other,field);
    }
    float draw=re_rand(&schedule);
    if(inst->impulse)plan->forks=child?(draw<.36f):(draw<.24f?0u:draw<.79f?1u:2u);
    else plan->forks=child?(draw<.49f):(draw<.15f?0u:draw<.352f?1u:2u);
    unsigned first=re_rand(&schedule)<.67f?0u:1u;
    for(unsigned i=0;i<plan->forks;i++){
        ReArcPath *twig=plan->path+RE_ARMS+i;
        twig->parent=first^i;
        const ReArcPath *parent=plan->path+twig->parent;
        // Prefer inner bends without excluding the outermost joint.
        float joint=re_rand(&schedule);
        if(!inst->impulse)joint*=1.f-.755f*(1.f-joint);
        twig->joint=1+(unsigned)(joint*(parent->steps-1));
        unsigned j=twig->joint;
        // Select the basis from the unmodulated geometry. A moving
        // tangent crossing the pole cutoff could flip a branch in one tick.
        ReVec tangent=re_mad(parent->rest[j+1],parent->rest[j-1],-1);
        if(!re_normalize(&tangent))tangent=twig->parent?other:axis;
        ReVec side=re_perpendicular(tangent,6.2831853f*re_rand(&schedule));
        float angle=.486f+1.794f*re_rand(&schedule);
        ReVec dir=re_mad(re_mul(tangent,cosf(angle)),side,sinf(angle));
        if(!inst->impulse)dir=re_fork_axis(parent,j,inst->origin,dir,side);
        twig->steps=(inst->impulse?2:3)+(unsigned)(re_rand(&schedule)*3);
        float span=reach*(.275f+.345f*re_rand(&schedule));
        if(!inst->impulse){
            span*=1.56f;
            dir=re_fork_space(plan,RE_ARMS+i,parent->rest[j],inst->origin,dir,span,
                              re_noise(seed+193u*(1+i)));
        }
        // Deform the unmodulated path once, then move the whole twig with
        // its junction. The modulation never changes the bend or envelope.
        ReVec start=inst->impulse?parent->point[j]:parent->rest[j];
        re_arc_line(twig,start,dir,span,width*(inst->impulse?.736f:1.265f),scatter*1.23f,
                    offset+.19f+.41f*i,re_noise(seed+234u+i),ev,wave,.82f*j/parent->steps,!inst->impulse);
        if(!inst->impulse)re_wrap_arc(twig,inst->origin,side,field*.846f);
        float source=parent->light[j];
        ReVec shift=re_mad(parent->point[j],start,-1.f);
        for(unsigned q=0;q<=twig->steps;q++){
            // Interpolate displacements. Adding both waves at full
            // strength makes long forks jump when their phases align.
            if(!q)twig->point[q]=parent->point[j];
            else if(!inst->impulse){
                ReVec own=re_mad(twig->point[q],twig->rest[q],-1.f);
                ReVec ripple=re_mix(shift,own,(float)q/twig->steps);
                twig->point[q]=re_mad(twig->rest[q],ripple,1.f);
            }
            twig->light[q]=fminf(source*1.17f,twig->light[q]);
        }
    }
}

// Add one subordinate bend per original edge, with a continuous envelope.
// Birth-space axes are stable across ticks, camera changes and re-sampling.
typedef struct {
    ReVec point[2*RE_BOLT_STEPS+1];
    float light[2*RE_BOLT_STEPS+1],taper[2*RE_BOLT_STEPS+1];
    unsigned n;
} ReFilament;
static inline void re_filament(ReFilament *a,const ReArcPath *p,uint32_t seed,float age,bool detail){
    a->n=0;
    for(unsigned k=0;k<=p->steps;k++){
        if(k && detail){
            ReVec edge=re_mad(p->rest[k],p->rest[k-1],-1);
            // A bend can close during a pulse. Limit detail by the
            // shorter chord but keep its orientation in the rest frame.
            ReVec live=re_mad(p->point[k],p->point[k-1],-1);
            float length=sqrtf(fminf(re_dot(edge,edge),re_dot(live,live)));
            float theta=6.2831853f*re_rand(&seed);
            float pos=.34f+.32f*re_rand(&seed);
            float width=.69f+.32f*re_rand(&seed);
            float gain=.68f+.32f*re_rand(&seed);
            ReVec mid=re_mix(p->point[k-1],p->point[k],pos);
            float amp=fminf(.254f*length,.782f*p->width);
            if(re_normalize(&edge))
                mid=re_mad(mid,re_perpendicular(edge,theta),amp*(.78f+.22f*sinf(theta+age*.93f)));
            unsigned j=a->n++;
            a->point[j]=mid;
            a->taper[j]=width*re_lerp(p->taper[k-1],p->taper[k],pos);
            a->light[j]=gain*re_lerp(p->light[k-1],p->light[k],pos);
        }
        unsigned j=a->n++;
        a->point[j]=p->point[k];
        a->taper[j]=p->taper[k];
        a->light[j]=p->light[k];
    }
}

// Accumulate a round, filtered aperture for each segment. A wide strip
// at a hairpin would fold over itself and leave sharp triangular fins.
// Projected length determines energy and the long axis of the footprint.
static inline void re_corona_opacity(ReDraw *d,const ReFilament *line,float width,
                                     const float *light,ReVec color,const ReTile *tile,float opacity){
    for(unsigned j=1;j<line->n;j++){
        ReVec edge=re_mad(line->point[j],line->point[j-1],-1);
        float x=re_dot(edge,d->view.x),y=re_dot(edge,d->view.y);
        float reach=sqrtf(x*x+y*y);
        float w=width*re_lerp(line->taper[j-1],line->taper[j],.5f);
        if(!(w>0 && reach>0))continue;
        float span=sqrtf(w*w+5.3f*reach*reach);
        float run=sqrtf(re_dot(edge,edge));
        float power=4.189f*re_lerp(reach,run,.28f)/span*re_lerp(light[j-1],light[j],.5f);
        ReVec center=re_mix(line->point[j-1],line->point[j],.5f);
        re_sprite(d,center,span,w,atan2f(y,x),tile,re_color(color,re_unit(power)*opacity));
    }
}
static inline void re_corona(ReDraw *d,const ReFilament *line,float width,
                             const float *light,ReVec color,const ReTile *tile){
    re_corona_opacity(d,line,width,light,color,tile,1.f);
}

// Material response applies only to a sustained arc, after propagation.
// The rest points, moving contacts and impulse flashes keep their own energy.
static inline void re_arc_exposure(ReFilament *line,const ReInstance *inst,float crest){
    // Keep the charge near the middle of the filament. Narrow the
    // outer reach on a strong pulse, preserving isolated tips.
    if(line->n<2)return;
    float scale2=fmaxf(inst->scale*inst->scale,1.e-12f);
    for(unsigned j=0;j<line->n;j++){
        float power=line->light[j];
        ReVec radius=re_mad(line->point[j],inst->origin,-1);
        float r2=re_dot(radius,radius)/scale2;
        float tip=re_smoothstep((r2-.066f)/.049f);
        float middle=re_smoothstep((r2-.024f)*28.f)*(1.f-tip);
        float end=re_smoothstep(((float)j/(line->n-1)-.52f)*2.27f);
        line->taper[j]*=.671f+1.475f*middle+tip*(.254f*end-.296f);
        power*=1.07f+.419f*middle+tip*(.22f*end-.5f)+tip*.22f*(1.f-crest);
        line->taper[j]*=1.f+.25f*(.425f-crest)*tip;
        power*=1.f+.46f*tip*(1.f-re_smoothstep((power-.022f)*5.f));
        // Show more of the bend on a dim stroke and keep the
        // brightest overlaps from blowing out its outline.
        float shoulder=4.f*tip*(1.f-tip);
        line->taper[j]*=1.f+shoulder*(.139f-.083f*crest);
        line->light[j]=power*(1.f+.347f*(.290f-power)/(power+.149f));
    }
}

// For a weapon with its own authored tint, resolve the body and core before
// drawing. These are final SDR colours, not inputs to the warm CB response.
static inline void re_bolt_palette(ReDraw *d,const ReAtlas *atlas,const ReLayer *l,const ReInstance *inst,
                                   ReParticle ev,bool child,ReVec color,ReVec hot,float opacity){
    if(!(opacity>0.f && opacity<=1.f) || !ev.fade || !re_field(l,RE_BOLT))return;
    const ReTile *tile=re_lookup(atlas,l,0);
    if(!tile)return;
    const ReTile *corona=d->compact?NULL:re_companion(atlas,tile,0x40000000u);
    ReDischarge plan;
    re_discharge(&plan,l,inst,ev,child);
    for(unsigned i=0;i<RE_ARMS+plan.forks;i++){
        const ReArcPath *p=plan.path+i;
        // Reflect the scrolling window inside its tile to avoid bleeding
        // into a neighbour or jumping at a wrap near the end of a flash.
        float v=.49f*fabsf(2.f*(p->scroll-floorf(p->scroll))-1.f);
        ReFilament fine;
        re_filament(&fine,p,re_noise(ev.seed^(0x71154201u+i)),ev.age,!d->compact && !inst->impulse);
        float alpha[2*RE_BOLT_STEPS+1];
        if(!inst->impulse)re_arc_exposure(&fine,inst,plan.crest);
        if(!d->compact){
            for(unsigned j=0;j<fine.n;j++)alpha[j]=.572f*sqrtf(fine.light[j])*(.223f+.777f*fine.light[j])*(corona?1.f:opacity);
            if(corona)re_corona_opacity(d,&fine,p->width*(inst->impulse?5.92f:5.42f),alpha,color,corona,opacity);
            else re_strip(d,fine.point,alpha,fine.n,p->width*4.62f,fine.taper,color,tile,v,v+.49f);
            for(unsigned j=0;j<fine.n;j++)alpha[j]=(1.f-expf(-3.27f*fine.light[j]))*opacity;
            re_strip(d,fine.point,alpha,fine.n,p->width*(inst->impulse?1.19f:1.206f),fine.taper,color,tile,v,v+.49f);
        }
        for(unsigned j=0;j<fine.n;j++)alpha[j]=(1.f-expf(-(child?4.36f:5.71f)*fine.light[j]))*opacity;
        re_strip(d,fine.point,alpha,fine.n,p->width*(d->compact?1.f:inst->impulse?.739f:.973f),fine.taper,hot,tile,v,v+.49f);
    }
}

static inline void re_bolt(ReDraw *d,const ReAtlas *atlas,const ReLayer *l,const ReInstance *inst,
                           ReParticle ev,bool child){
    const uint8_t *b=re_field(l,RE_BOLT);
    if(!b || !ev.fade)return;
    ReVec color=re_sdr(re_rgb(re_tint(l,&inst->params,111,re_u(b+4))),.10f);
    if(color.x>color.y && color.y>color.z){
        color.y=re_lerp(color.y,color.x,.832f);
        color.z=re_lerp(color.z,color.y,inst->impulse?.488f:.426f);
    }
    ReVec hot=re_mix(color,re_vec(1,1,1),inst->impulse?.881f:.934f);
    re_bolt_palette(d,atlas,l,inst,ev,child,color,hot,1.f);
}
