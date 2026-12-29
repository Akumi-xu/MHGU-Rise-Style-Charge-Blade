/* The it09 clips use different EFX records than 2818730. Evaluate only
   the selected EX emitters, using the same camera, scene and frame budget. */
typedef struct {
    const RmHostApi *api;
    ReDraw *d;
    CbaTrack *track;
    CbaPose now;
    ReInstance in;
    unsigned event,bins,passes,omitted,submitted,before,lod,small,saved,stock;
    float density,overlap;
    bool late,mobile,masked;
    uint64_t hidden[(RM_SCENE_MAX_VERTICES_V1+191)/192];
    bool alpha,replica;
    int failed;
} CbaJob;
typedef struct { ReVec start,dir; float speed,decay,g; } CbaMotion;
typedef struct {
    CbaMotion motion;
    ReVec center,dir,angles,dim,color;
    CbxBasis axes;
    uint32_t seed;
    const ReTile *tile;
    float alpha,t,band;
} CbaPoint;
#include "ascendance_optics.inc"

static float cba_range(uint32_t *s,const float *p){
    return p[0]+(2*re_rand(s)-1)*p[1];
}
static float cba_minmax(uint32_t *s,const float *p){
    return p[1]>p[0]?floorf(re_lerp(p[0],p[1]+1.f,re_rand(s))):p[0];
}
static ReVec cba_vec(const float *q){return re_vec(q[0],q[1],q[2]);}
static ReVec cba_rot(ReVec v,ReVec a){
    if(a.x==0&&a.y==0&&a.z==0)return v;
    return re_rotate(v,re_vec(sinf(a.x),sinf(a.y),sinf(a.z)),re_vec(cosf(a.x),cosf(a.y),cosf(a.z)));
}
static ReVec cba_product(ReVec a,ReVec b){return re_vec(a.x*b.x,a.y*b.y,a.z*b.z);}
static ReVec cba_world(CbaPose p,ReVec v,float scale){
    return re_mad(p.center,cbx_local(p.axis,v),scale);
}
static CbaTrack *cba_remember(const CbaPose pose,uint32_t seed){
    CbaTrack *s=cba.track;
    for(unsigned i=0;i<sizeof cba.track/sizeof *cba.track;i++){
        CbaTrack *candidate=cba.track+i;
        if(candidate->seed==seed){s=candidate;break;}
        if(!candidate->n||candidate->frame<s->frame)s=candidate;
    }
    if(s->seed!=seed || !s->n || s->history[s->head].age>pose.age+.01f ||
       cbx.frame-s->frame>8){
        s->n=1;s->head=0;s->seed=seed;
    }else if(pose.age>s->history[s->head].age+.01f){
        if(s->n<32)s->n++;
        s->head=(s->head+1)&31u;
    }
    s->history[s->head]=pose;
    s->frame=cbx.frame;
    return s;
}
static CbaPose cba_pose(const CbaTrack *s,float age){
    for(unsigned j=0;j+1<s->n;j++){
        CbaPose b=s->history[(s->head-j)&31],a=s->history[(s->head-j-1)&31];
        if(age<a.age)continue;
        float u=re_unit((age-a.age)/fmaxf(.001f,b.age-a.age));
        return (CbaPose){age,re_mix(a.center,b.center,u),
                 {re_mix(a.axis.x,b.axis.x,u),re_mix(a.axis.y,b.axis.y,u),re_mix(a.axis.z,b.axis.z,u)}};
    }
    return s->history[(s->head+1-s->n)&31];
}
static const float cba_front_limit=1.10f,cba_late_limit=.055f;
static bool cba_flush(CbaJob *job){
    ReDraw *d=job->d;
    if(job->failed)return false;
    if(!d->n)return true;
    /* Smoke and the dielectric shell use ordinary alpha. Do not overwrite
       geometry already accepted, even when a later submit is rejected. */
    unsigned flags=RM_SCENE_TEXTURED_V1|(job->alpha?0:RM_SCENE_ADDITIVE_V1);
    float span=re_depth_span(&d->view,job->in.origin,job->alpha?0:job->in.scale*.21f);
    unsigned id=cba_events[job->event].id;
    float limit=job->late?cba_late_limit:id==562?cba_front_limit:id==561?.52f:id==710?.48f:
                id==505?.38f:id==560?.34f:id==701?.28f:id==506?.22f:-1.f;
    /* A paid EX swing overlaps the airborne vortex, charge ribbon and
       arm. Only use the tighter budget once this host has actually
       accepted center depth. Other attacks and isolated small sparks
       retain the previous soft-edge thresholds. */
    bool swing=id==561&&job->stock&&!job->alpha;
    if(cb_re.center[2][1]>0&&!job->alpha){
        if(swing)limit=.095f;
        else if(cbx.swing&&cbx.projected>.42f){
            if(id==560)limit=.038f;
            if(id==701||id==710)limit=fminf(limit,.058f);
        }
    }
    float before=cbx.projected;
    job->failed=cb_submit_scoped(job->api,d,flags,CB_SCENE_ASCEND,span,limit,
                                 job->masked?job->hidden:NULL);
    if(job->masked){memset(job->hidden,0,sizeof job->hidden);job->masked=false;}
    if(swing&&!job->failed&&cbx.projected>before)cbx.swing=true;
    if(!job->failed)job->submitted+=d->n;
    d->n=0;d->overflow=false;job->saved=0;job->passes++;
    return !job->failed;
}
/* The first 562 pass contains both the contact flash and the raised
   annulus. Leave a 0.25-scale margin (fade width 0.21) above the
   launch plane. Move higher triangles to the next additive pass. The
   radial and upright charts use the actual pose, not their nominal
   height. Keep intersecting triangles and near-camera crossings. */
static unsigned cba_lifted(const CbaJob *job){
    const ReView *v=&job->d->view;
    RmSceneVertexV1 *verts=job->d->vertices;
    unsigned n=job->d->n;
    if(n>1536 || job->in.age<5.f || job->in.age>=30.f)return 0;
    uint8_t above[1536/3];
    float x=v->x.y/v->sx,y=v->y.y/v->sy,z=v->z.y;
    float plane=job->in.origin.y+.25f*job->in.scale-v->eye.y;
    float total=0.f,high=0.f;
    for(unsigned i=0;i<n;i+=3){
        const RmSceneVertexV1 *t=verts+i;
        above[i/3]=0;
        if(!((t[0].rgba|t[1].rgba|t[2].rgba)&255u))continue;
        unsigned a=cbx_outcode(t),b=cbx_outcode(t+1),c=cbx_outcode(t+2);
        if(a&b&c)continue;
        float area=cbx_triangle_area(t,a|b|c);
        total+=area;
        /* If the entire batch would already opt in, avoid the work. */
        if(cbx_broad(total,cba_front_limit))return 0;
        bool lifted=true;
        for(unsigned k=0;k<3;k++){
            const float *p=t[k].clip;
            if(!(p[3]>v->near_z&&p[0]*x+p[1]*y+p[3]*z>plane)){lifted=false;break;}
        }
        if(lifted){above[i/3]=1;high+=area;}
    }
    if(high<=cba_late_limit || high>=total)return 0;
    /* Reuse the per-renderer index scratch before packing. Preserve
       order within both additive groups. Never touch ordinary smoke. */
    unsigned keep=0,defer=0;
    for(unsigned i=0;i<n;i+=3){
        if(above[i/3]){
            memcpy(cbx_pack.vertices+defer,verts+i,3*sizeof *verts);
            defer+=3;
        }else{
            if(keep!=i)memcpy(verts+keep,verts+i,3*sizeof *verts);
            keep+=3;
        }
    }
    memcpy(verts+keep,cbx_pack.vertices,defer*sizeof *verts);
    return defer;
}
static void cba_split_front(CbaJob *job,unsigned id){
    ReDraw *d=job->d;
    unsigned bound=d->n-job->saved;
    unsigned later=id==562 && cb_re.center[2][1]>0 ? cba_lifted(job):0;
    unsigned first=d->n-later;
    d->n=first;
    if(!cba_flush(job))return;
    cbx.splits++;job->late=true;
    if(later){
        /* The first submission may compact its own prefix. No surviving
           triangle beyond first has been converted or submitted yet. */
        memmove(d->vertices,d->vertices+first,later*sizeof d->vertices[0]);
        d->n=later;
        job->saved=later>bound?later-bound:0;
    }
}
static unsigned cba_space(const CbaJob *job){
    /* Relink also caps a mod at 16 successful scene batches per frame,
       independently of the vertex/expanded limits. */
    if(cbx.batches>=16)return 0;
    unsigned room=cbx_space();
    /* On a flat-only host leave one complete vortex chart and a few
       primary glow quads for the simultaneous late swing and charge. */
    unsigned id=cba_events[job->event].id;
    if(id==710 && !job->alpha && job->in.age>=5 && job->in.age<65)
        return room>36?room-36:0; /* Six overlapping late smoke quads. */
    if(cbx.indexed>=0)return room;
    unsigned reserve=id==562&&job->in.age<27.f?246:id==561?48:0;
    return room>reserve?room-reserve:0;
}
/* Before indexed support is proven, allow a full flat retry. Once known,
   account separately for the local scratch, expanded indices and uploaded
   vertices. The mesh bound counts every seam, never speculative sharing
   between particles. cbx_send still checks the actual submitted count. */
static bool cba_fits(const CbaJob *job,unsigned n,unsigned raw){
    unsigned flat=job->d->n+n,room=cba_space(job);
    if(flat>RM_SCENE_MAX_VERTICES_V1||!room)return false;
    if(cbx.indexed<=0)return flat<=room;
    unsigned reserve=cbx_space()-room;
    return flat+reserve<=RM_SCENE_MAX_INDICES_V1-cbx.expanded &&
           job->d->n-job->saved+raw<=room;
}
static bool cba_bound(CbaJob *job,unsigned n,unsigned raw){
    if(job->failed)return false;
    if(cba_fits(job,n,raw))return true;
    if(job->d->n){
        if(!cba_flush(job))return false;
        if(cba_fits(job,n,raw))return true;
    }
    job->omitted++;
    return false;
}
static bool cba_room(CbaJob *job,unsigned n){return cba_bound(job,n,n);}
static const ReTile *cba_tile(const CbaLayer *l,float age,uint32_t seed){
    float start=l->seq[0],speed=l->seq[2];
    if(l->kind==10){
        start=l->mesh==5?floorf(re_rand(&seed)*l->count):l->texture[0];
        speed=l->texture[1];
    }else{
        if(l->seq[1]>start)start=floorf(re_lerp(start,l->seq[1],re_rand(&seed)));
        speed=re_lerp(speed,l->seq[3],re_rand(&seed));
    }
    float f=fmaxf(0,start+speed*age);
    unsigned index=(unsigned)f;
    if(l->kind==10||(l->flags&4))index%=l->count;
    else if(index>=l->count)index=l->count-1;
    return cba.tile+l->first+index;
}
static ReVec cba_origin(const CbaLayer *l,uint32_t *s,float *az){
    float r[3];
    for(unsigned k=0;k<3;k++)r[k]=re_lerp(l->range[2*k],l->range[2*k+1],re_rand(s));
    *az=re_rand(s)*6.28318531f;
    if(l->shape==2){
        r[0]*=cosf(*az);r[2]*=sinf(*az);
    }else if(l->shape==1){
        ReVec d=re_direction(*az,2*re_rand(s)-1);
        r[0]*=d.x;r[1]*=d.y;r[2]*=d.z;
    }
    const CbaMaterial *mat=cba.material+(l-cba.layer);
    return re_rotate(re_vec(r[0],r[1],r[2]),mat->shape_sine,mat->shape_cosine);
}
static float cba_camera(const ReView *v,const CbaLayer *l,ReVec p){
    float z=re_dot(re_mad(p,v->eye,-1),v->z);
    if(!(z>v->near_z&&z<v->far_z))return 0;
    return re_camera_fade(z,l->depth[0],l->depth[1],l->depth[2],l->depth[3]);
}
/* Emit once per particle. Every trailing knot evaluates the same local
   displacement and velocity against its own sampled pose and age. */
static CbaMotion cba_launch(const CbaLayer *l,uint32_t seed){
    const CbaMaterial *mat=cba.material+(l-cba.layer);
    float az;
    ReVec offset=cba_origin(l,&seed,&az);
    const float *v=l->velocity;
    float x=cba_range(&seed,v),y=cba_range(&seed,v+2),z=cba_range(&seed,v+4);
    ReVec dir=re_vec(x,y,z);
    if(l->mode==1)dir=cba_rot(dir,re_vec(0,az,0));
    if(l->mode==2){dir=offset;dir.y-=.2f;re_normalize(&dir);}
    float speed=cba_range(&seed,v+6),decay=cba_range(&seed,v+8),g=cba_range(&seed,v+10);
    ReVec start=re_mad(cba_vec(l->offset),re_rotate(offset,mat->sine,mat->cosine),1);
    return (CbaMotion){start,re_rotate(dir,mat->sine,mat->cosine),speed,decay,g};
}
static ReVec cba_move(const CbaJob *job,CbaMotion m,CbaPose pose,float t,ReVec *tangent){
    float k=job->in.scale;
    ReVec pos=cba_world(pose,m.start,k);
    ReVec dir=cbx_local(pose.axis,m.dir);
    pos=re_mad(pos,dir,k*re_series(m.speed,m.decay,t)/60.f);
    pos.y-=4.9f*m.g*k*t*t/3600.f;
    if(tangent){
        *tangent=re_mul(dir,m.speed<0?-1.f:1.f);
        tangent->y-=9.8f*m.g*t/60.f;
        if(!re_normalize(tangent))*tangent=pose.axis.y;
    }
    return pos;
}
static uint32_t cba_particle_key(const CbaJob *j,unsigned at,unsigned loop,unsigned number){
    return re_noise(j->in.seed+0x6dc461u*(at+1)+13001u*loop+953u*number);
}
static bool cba_particle(CbaJob *job,const CbaLayer *l,float t,uint32_t seed,CbaPoint *p){
    if(t<0)return false;
    uint32_t s=seed;
    float start=cba_minmax(&s,l->life),hold=cba_minmax(&s,l->life+2),end=cba_minmax(&s,l->life+4);
    float fade=re_fade(t,start,hold,end);
    if(!(fade>0))return false;
    CbaPose mount=(l->flags&1)?job->now:cba_pose(job->track,job->in.age-t);
    if(!(l->flags&2))mount.axis=(CbxBasis){{1,0,0},{0,1,0},{0,0,1}};
    p->t=t;p->seed=seed;p->axes=mount.axis;
    p->motion=cba_launch(l,seed);
    p->center=cba_move(job,p->motion,mount,t,&p->dir);
    if(l->flags&16){
        /* 506 child 2 emits from the physical cartridge at the smoke's
           birth time. The +1 m mount already belongs to the cartridge. */
        unsigned at=cba_events[job->event].first+4;
        CbaMotion shell=cba_launch(cba.layer+at,cba_particle_key(job,at,0,0));
        ReVec origin=cba_move(job,shell,job->now,job->in.age-t,NULL);
        if(origin.y<job->in.attached.y)return false;
        p->center=re_mad(origin,re_mad(p->center,cba_world(mount,cba_vec(l->offset),job->in.scale),-1),1);
    }
    if((l->flags&32)&&p->center.y<job->in.attached.y-5.f)return false;
    fade*=cba_camera(&job->d->view,l,p->center);
    if(!(fade>0))return false;
    p->tile=cba_tile(l,t,seed^13753u);
    float a[3],size[4];
    for(unsigned k=0;k<3;k++){
        a[k]=cba_range(&s,l->angle+2*k);
        float spin=cba_range(&s,l->spin+2*k),brake=cba_range(&s,l->spin+6+2*k);
        a[k]+=re_series(spin,brake,t);
    }
    p->angles=cba_vec(a);
    for(unsigned k=0;k<4;k++){
        float q=cba_range(&s,l->dims+2*k);
        const float *anim=l->anim+((k+1)&3u)*4;
        float speed=cba_range(&s,anim),brake=cba_range(&s,anim+2);
        size[k]=fmaxf(0,q+re_series(speed,brake,t));
    }
    p->dim=re_mul(cba_product(cba_vec(size),cba_vec(l->scale)),job->in.scale*size[3]);
    const CbaMaterial *mat=cba.material+(l-cba.layer);
    p->color=mat->color;
    float extent=0;
    p->band=1.f;
    p->alpha=(l->tint>>24)/255.f*fade;
    if(!job->alpha){
        /* Measure the unmodified cell before any optional wing compression.
           A tighter submission must never brighten a near-camera mask. */
        const ReView *view=&job->d->view;
        float depth=re_dot(re_mad(p->center,view->eye,-1),view->z);
        float coverage=cba.coverage[p->tile-cba.tile];
        extent=p->dim.x*p->dim.y*view->sx*view->sy/(4*depth*depth);
        float mask=1.f+sqrtf((l->kind==10?62.f:1700.f)*coverage*extent);
        p->alpha*=mat->level/(mask*mat->crowd);
    }else if(!(l->flags&32)){
        /* Simultaneous smoke copies accumulate coverage even though their
           material is ordinary alpha. Preserve the group's transmission.
           Do not change the opaque casing or time-separated emissions. */
        if(l->id==562||l->id==710||l->id==505||l->id==560||l->id==561)
            extent=cba_area(&job->d->view,p->center,p->dim);
        p->alpha*=.34f;
        if(l->loops>1 && l->interval[0]==0 && l->interval[1]==0)
            p->alpha=1.f-powf(1.f-re_unit(p->alpha),1.f/l->loops);
    }
    if(extent>0)cba_envelope(p,l,job,extent);
    return p->alpha>0 && size[3]>0;
}

/* A 562 #10 ring has two authored, independent charts. In the upright
 * chart two sides of the cylinder can project onto the same side of
 * their shared edge. Alpha was added twice right up to this edge. A
 * flat UV fade doesn't see this interior fold. Evaluate each column
 * in the ring's unscaled coordinates, including the two copies of the
 * seam, and fade the silhouette column without cutting the annulus. */
static float cba_ring_coverage(ReVec point,float eye_x,float eye_y,float half_step,float blend){
    if(fabsf(point.z)<1.e-5f)return 1.f;
    float x=point.x,y=point.y;
    /* Signs of (dot +/- tangent) tell whether the two adjacent faces
       turn away on opposite sides. half_step = tan(pi / sectors). */
    float dot=eye_x*x+eye_y*y-(x*x+y*y);
    float tangent=fabsf(eye_x*y-eye_y*x)*half_step;
    float gap=fabsf(dot)-tangent;
    if(gap<=0.f)return 0.f;
    if(gap>=blend||!(blend>0.f))return 1.f;
    float f=gap/blend;
    return f*f*(3.f-2.f*f);
}
/* Only the linked EX51 sweep may simplify dim, overlapping details.
   A one-metre anchor must cover more than 1/6 of the viewport height
   (1/8 for the larger detached front). The sweep must also overlap
   already submitted light. Neither distance nor stock alone qualifies. */
static float cba_mobile_overlap(const CbaJob *j,unsigned id){
    if(!j->mobile||j->stock<=1)return 0.f;
    float projected=cbx_footprint(&j->d->view,j->in).z*(id==561?6.f:8.f);
    float pressure=re_smoothstep((projected-1.f)*7.f);
    if(!(pressure>0.f))return 0.f;
    if(id==561){
        pressure*=re_smoothstep((cbx.projected-.38f)*1.42f)
                 *re_smoothstep((j->in.age-12.f)*.35f)
                 *re_smoothstep((34.f-j->in.age)*.25f);
    }else pressure*=re_smoothstep(j->in.age*.38f);
    return pressure*re_smoothstep((j->stock-1.f)/7.f);
}
static void cba_mesh(CbaJob *j,const CbaLayer *l,const CbaPoint *p){
    bool shell=l->mesh==0;
    /* A complete lower-LOD chart outranks part of a high-detail ring.
       Preserve both first sparks and the 562 centre on saturated frames. */
    unsigned bank=shell?0:l->mesh==2?1:3;
    bool low=!shell&&(cbx_space()<4300||j->in.age>=5.f||j->d->n>0||cbx.indexed<0);
    /* Only repeated SFC rings use the sparse chart at the overlap of
       the paid burst and the late axe swing. Keep the first instance of
       each active ring, all ten phials and the two UV seams intact. */
    bool small=l->mesh==5 && j->replica &&
        ((l->id==562 && j->in.age>=12 && j->in.age<28) ||
         (l->id==710 && j->in.age>=48 && j->before>4000) ||
         (j->in.age>=5 && (p->alpha<.085f || l->index==9 || l->index==12)) ||
         cbx.indexed<0);
    const CbaMesh *m=cba.mesh+(small?5:bank+low);
    if(small)j->small++;
    else if(low)j->lod++;
    if(!cba_bound(j,m->ni,m->n))return;
    unsigned start=j->d->n;
    ReVec sinA=re_vec(sinf(p->angles.x),sinf(p->angles.y),sinf(p->angles.z));
    ReVec cosA=re_vec(cosf(p->angles.x),cosf(p->angles.y),cosf(p->angles.z));
    const CbaMaterial *mat=cba.material+(l-cba.layer);
    ReVec sinR=mat->sine,cosR=mat->cosine;
    RmSceneVertexV1 verts[325];
    ReVec pts[325];
    const ReView *v=&j->d->view;
    ReVec eye=re_mad(v->eye,p->center,-1.f);
    bool wave=l->id==562 && l->index==10 && l->mesh==5 &&
              p->dim.x>.001f && p->dim.y>.001f;
    float eye_x=0,eye_y=0;
    float half_step=small?.414213562f:low?.198912367f:.098491403f;
    if(wave){
        ReVec x=re_rotate(re_vec(1,0,0),sinA,cosA),y=re_rotate(re_vec(0,1,0),sinA,cosA);
        eye_x=re_dot(eye,cbx_local(p->axes,re_rotate(x,sinR,cosR)))/p->dim.x;
        eye_y=re_dot(eye,cbx_local(p->axes,re_rotate(y,sinR,cosR)))/p->dim.y;
    }
    re_normalize(&eye);
    for(unsigned i=0;i<m->n;i++){
        const uint8_t *src=m->vertices+i*36;
        ReVec local=re_v3(src);
        if(l->mesh==5&&p->band<1.f){
            float mid=cba.midline[m-cba.mesh-3][i];
            float radial=re_lerp(mid,1.f,p->band);
            local.x*=radial;local.y*=radial;
        }
        local=re_rotate(cba_product(local,p->dim),sinA,cosA);
        ReVec offset=cbx_local(p->axes,re_rotate(local,sinR,cosR));
        ReVec pos=re_mad(p->center,offset,1.f);
        ReVec tint=p->color;
        float alpha=p->alpha*src[35]/255.f;
        if(shell){
            ReVec normal=cbx_local(p->axes,re_rotate(re_v3(src+20),sinA,cosA));
            re_normalize(&normal);
            float shade=.46f+.31f*fmaxf(normal.y,0)+.23f*fabsf(re_dot(normal,eye));
            tint=re_mul(tint,shade);
        }else{
            /* The SFC charts carry per-vertex coverage in addition to the
               material mask. DepthBias is local, never disable testing. */
            pos=re_mad(pos,v->z,l->texture[4]);
            tint=cba_product(tint,re_rgb(re_u(src+32)));
            if(src[35]&&src[35]!=255&&l->texture[3]!=1.f)
                alpha=p->alpha*powf(src[35]/255.f,fmaxf(.01f,l->texture[3]));
            if(wave)alpha*=cba_ring_coverage(re_v3(src),eye_x,eye_y,half_step,l->texture[5]);
        }
        pts[i]=pos;
        verts[i]=re_vertex(v,pos,p->tile,re_unit(re_f(src+12)),re_unit(re_f(src+16)),re_color(tint,alpha));
    }
    ReDraw *d=j->d;
    unsigned tile=(unsigned)(p->tile-cba.tile);
    uint64_t textured=cba.support[tile].cells;
    const CbaFaceLight *light=NULL;
    /* Keep the leading vortex and each leading ring. On the separate
       child swirls, only faint edges of #1.11 and #2.6 may also recede. */
    bool side=l->id==561&&((l->child==1&&l->index==11)||(l->child==2&&l->index==6));
    if(j->mobile&&j->stock&&(j->replica||(side&&j->overlap>0.f))){
        if(l->id==561&&m==cba.mesh+2&&tile>=1315&&tile<1347)
            light=cba.vortex_light+56*(tile-1315);
        if(l->id==562&&tile>=1816&&tile<1880){
            if(m==cba.mesh+4)light=cba.ring_light+192*(tile-1816);
            if(m==cba.mesh+5)light=cba.small_light+96*(tile-1816);
        }
    }
    float limit=16581375.f*re_lerp(.25f,j->replica?3.2f:2.25f,j->overlap);
    float average=255.f*765.f*j->overlap*(j->replica?.5f:.28f);
    float plane=j->in.origin.y+.25f*j->in.scale;
    for(unsigned i=0;i<m->ni;i+=3){
        if(!(m->footprint[i/3]&textured))continue;
        unsigned a=cba_u16(m->indices+2*i),b=cba_u16(m->indices+2*i+2),c=cba_u16(m->indices+2*i+4);
        if(light&&(l->id==561||(pts[a].y>plane&&pts[b].y>plane&&pts[c].y>plane))){
            const CbaFaceLight *face=light+i/3;
            unsigned x=verts[a].rgba&255u,y=verts[b].rgba&255u,z=verts[c].rgba&255u;
            unsigned alpha=x>y?x:y;
            if(z>alpha)alpha=z;
            /* Peak in units of 255^3 and mean in units of 255*765.
               Keep the rev7 quarter-code test for repeats at any range.
               The extra near-camera path requires BOTH limits. */
            unsigned bound=face->peak*alpha*cbx.sdr[255];
            bool dim=j->replica&&bound<=255u*255u*255u/4u;
            if(!dim&&j->overlap>0.f&&bound<=limit){
                unsigned energy=x*face->weight[0]+y*face->weight[1]+z*face->weight[2];
                dim=energy*cbx.sdr[255]<=average;
            }
            if(dim){
                j->hidden[d->n/192]|=UINT64_C(1)<<((d->n/3)&63);
                j->masked=true;
            }
        }
        if(shell){
            ReVec n=re_cross(re_mad(pts[b],pts[a],-1),re_mad(pts[c],pts[a],-1));
            if(re_dot(n,eye)<=0)continue;
        }
        d->vertices[d->n++]=verts[a];d->vertices[d->n++]=verts[b];d->vertices[d->n++]=verts[c];
    }
    if(cbx.indexed>0&&d->n-start>m->n)j->saved+=d->n-start-m->n;
#ifdef CB_TRACE_SCENE
    if(shell&&(p->t<1.f || (unsigned)p->t==10 || (unsigned)p->t==24)){
        char msg[160];
        snprintf(msg,sizeof msg,"[rise-cb] EX case seed=%u t=%.2f point=%.1f,%.1f,%.1f floor=%.1f",
            j->in.seed,p->t,p->center.x,p->center.y,p->center.z,j->in.attached.y);
        j->api->log(j->api,1,msg);
    }
#endif
}
static void cba_streak(CbaJob *j,const CbaLayer *l,const CbaPoint *p){
    if(!cba_room(j,6))return;
    const ReView *v=&j->d->view;
    ReVec axis=p->dir,side=re_cross(v->z,axis);
    if(!re_normalize(&side))side=v->x;
    if(l->kind==8){
        ReVec a=cba_vec(l->rotation);
        side=cbx_local(p->axes,cba_rot(re_vec(1,0,0),a));
        axis=cbx_local(p->axes,cba_rot(re_vec(0,1,0),a));
    }
    float half=.5f*p->dim.x,span=p->dim.y;
    if(!(span>0&&half>0))return;
    float bias=l->kind==3?re_unit(l->texture[4]):.5f;
    uint32_t color=re_color(p->color,p->alpha);
    const CbaSupport *s=cba.support+(p->tile-cba.tile);
    RmSceneVertexV1 quad[4];
    for(unsigned k=0;k<4;k++){
        float x=k==1||k==2?s->right:s->left,y=k<2?s->top:s->bottom;
        ReVec pt=re_mad(p->center,axis,(bias-y)*span);
        pt=re_mad(pt,side,(2.f*x-1.f)*half);
        quad[k]=re_vertex(v,pt,p->tile,x,y,color);
    }
    re_quad(j->d,quad);
}
/* Trail geometry is built from previous sampled weapon poses. The world
   gravity on a moving smoke particle is independent of the blade tangent. */
static void cba_trail(CbaJob *j,const CbaLayer *l,const CbaPoint *p){
    unsigned steps=l->kind==7?(unsigned)re_clip(l->texture[4],1,16):6;
    float span=fminf(p->t,(float)steps);
    if(!(span>.01f)||!cba_room(j,steps*6))return;
    ReVec pts[17];float alpha[17];
    RmSceneVertexV1 last[2];
    bool fixed=l->kind!=7&&!(l->flags&1)&&l->id!=507;
    CbaPose launch=fixed?cba_pose(j->track,j->in.age-p->t):j->now;
    for(unsigned k=0;k<=steps;k++){
        float u=k/(float)steps,t=span*u;
        CbaPose h=fixed?launch:cba_pose(j->track,j->in.age-t);
        if(l->kind==7){
            ReVec pivot=cba_world(h,cba_vec(l->offset),j->in.scale);
            ReVec tip=re_mad(pivot,h.axis.z,p->dim.x);
            uint32_t color=re_color(p->color,p->alpha*(1-u));
            RmSceneVertexV1 root=re_vertex(&j->d->view,pivot,p->tile,0,u,color);
            RmSceneVertexV1 edge=re_vertex(&j->d->view,tip,p->tile,1,u,color);
            if(k)re_quad(j->d,(RmSceneVertexV1[]){last[0],last[1],edge,root});
            last[0]=root;last[1]=edge;
        }else{
            pts[k]=cba_move(j,p->motion,h,p->t-t,NULL);
            alpha[k]=p->alpha*(1-u);
        }
    }
    if(l->kind==7)return;
    if(l->kind==9 && steps==6){
        /* Short GPU sparks have linear UV / opacity. Reuse every second
           knot only where all three omitted midpoints deviate by at most
           0.18 pixel at 900p. Blade strips and bent trails stay untouched. */
        const ReView *v=&j->d->view;
        bool straight=true;
        for(unsigned k=1;k<6;k+=2){
            ReVec a=re_mad(pts[k],v->eye,-1);
            ReVec b=re_mad(re_mix(pts[k-1],pts[k+1],.5f),v->eye,-1);
            float za=re_dot(a,v->z),zb=re_dot(b,v->z);
            if(za<=v->near_z||zb<=v->near_z){straight=false;break;}
            ReVec delta=re_mad(re_mul(a,zb),b,-za);
            float x=re_dot(delta,v->x),y=re_dot(delta,v->y),tolerance=.0004f*za*zb/v->sy;
            if(x*x+y*y>tolerance*tolerance){straight=false;break;}
        }
        if(straight){
            steps=3;
            for(unsigned k=1;k<=steps;k++){pts[k]=pts[k*2];alpha[k]=alpha[k*2];}
        }
    }
    re_tape(j->d,pts,alpha,steps+1,p->dim.x,p->color,p->tile,0,1);
}
static void cba_bolt(CbaJob *j,const CbaLayer *l,const CbaPoint *p){
    unsigned n=(unsigned)re_clip(l->texture[4],2,12);
    if(!cba_room(j,6*n))return;
    ReVec pts[13];float alpha[13],width[13];
    uint32_t state=re_noise(p->seed+(unsigned)(p->t*.5f));
    ReVec normal=re_cross(p->dir,j->d->view.z);
    if(!re_normalize(&normal))normal=j->d->view.x;
    ReVec up=re_cross(normal,p->dir);
    for(unsigned i=0;i<=n;i++){
        float u=(float)i/n,amp=(i&&i<n)?p->dim.z:0;
        ReVec q=re_mad(p->center,p->dir,u*p->dim.y);
        q=re_mad(q,normal,(2*re_rand(&state)-1)*amp);
        pts[i]=re_mad(q,up,(2*re_rand(&state)-1)*amp);
        alpha[i]=p->alpha;width[i]=re_lerp(1,.25f,u);
    }
    re_strip(j->d,pts,alpha,n+1,p->dim.x,width,p->color,p->tile,0,1);
}
static void cba_draw_point(CbaJob *job,const CbaLayer *l,const CbaPoint *p){
    /* Keep this particle in the emission sequence/cap. No downstream
       vertex colour can raise its alpha once it rounds to byte zero. */
    if(!(p->alpha*255.f>=.5f))return;
    const CbaSupport *s=cba.support+(p->tile-cba.tile);
    if(!s->cells)return;
    switch(l->kind){
    case 1:case 2:{
        if(!(p->dim.x>0&&p->dim.y>0)||!cba_room(job,6))break;
        /* Keep the same UV-to-world transform when trimming empty bands.
           Rotation is around the original centre even for asymmetry. */
        const ReView *view=&job->d->view;
        float sn=sinf(p->angles.z),cs=cosf(p->angles.z);
        ReVec r=re_mul(re_mad(re_mul(view->x,cs),view->y,sn),.5f*p->dim.x);
        ReVec up=re_mul(re_mad(re_mul(view->y,cs),view->x,-sn),.5f*p->dim.y);
        uint32_t color=re_color(p->color,p->alpha);
        RmSceneVertexV1 q[4];
        for(unsigned i=0;i<4;i++){
            float x=i==1||i==2?s->right:s->left,y=i<2?s->top:s->bottom;
            ReVec pos=re_mad(re_mad(p->center,r,x*2-1),up,1-y*2);
            q[i]=re_vertex(view,pos,p->tile,x,y,color);
        }
        re_quad(job->d,q);
        break;
    }
    case 3:case 4:case 8:cba_streak(job,l,p);break;
    case 5:case 7:case 9:cba_trail(job,l,p);break;
    case 6:cba_bolt(job,l,p);break;
    case 10:cba_mesh(job,l,p);break;
    }
}

static void cba_layer(CbaJob *j,unsigned at,bool repeats){
    const CbaLayer *l=cba.layer+at;
    /* The same private variant field carries bracer switches, never a
       charge level, for the three pl_gauntlet resources. */
    if(l->id==700 && ((l->child!=0)!=(j->bins==1)))return;
    if(l->id==701){
        if((j->bins&1) && (l->index==5||l->index==6||l->index==12))return;
        if((j->bins&2) && (l->index>=13&&l->index<=15))return;
    }
    unsigned gate=j->bins==5?4:j->bins>=3?2:1;
    if(!(l->gate&gate))return;
    float base=l->id==505&&l->gate!=7?j->in.attached.z:0;
    uint32_t source=cba_particle_key(j,at,0,0);
    float first=base+cba_minmax(&source,l->delay);
    float period=cba_minmax(&source,l->interval);
    float life=l->life[1]+l->life[3]+l->life[5];
    if(period<=0&&!l->loops)period=fmaxf(1,life);
    /* The high-bin burst is invoked by a separate 12..20 frame parent
       emitter. Do not restart the common charge tracks at the threshold. */
    if(l->id==505&&l->child==3){
        float pulse=12.f+floorf(re_rand(&source)*9);
        if(j->in.age>=base)first+=pulse*floorf((j->in.age-base)/pulse);
    }
    /* Emitter2 is a sixteen-frame PtLife action. Its looping sparks do
       not share the cartridge's 85-frame lifetime. */
    float stop=l->id==506&&l->child==1?16.f:j->in.attached.x;
    if(first>j->in.age||first>=stop||life<=0)return;
    unsigned times=l->loops?l->loops:1;
    if(period>0){
        float last=fminf(j->in.age,stop-.001f);
        unsigned emitted=(unsigned)floorf(fmaxf(0,last-first)/period)+1;
        if(!l->loops||emitted<times)times=emitted;
    }
    /* GPU types store the number of GPU emitters, not the capacity
       of each spawned particle list. Keep their individual SpawnNum. */
    unsigned cap=l->kind==2||l->kind==4||l->kind==9?256:l->cap;
    unsigned alive=0;
    for(unsigned r=times;r>0&&alive<cap&&!j->failed;r--){
        unsigned loop=r-1;
        float elapsed=j->in.age-first-loop*period;
        if(elapsed>=life)break;
        uint32_t group=cba_particle_key(j,at,loop,0);
        unsigned count=(unsigned)cba_minmax(&group,l->amount);
        for(unsigned k=0;k<count&&alive<cap&&!j->failed;k++){
            CbaPoint p;
            if(!cba_particle(j,l,elapsed,cba_particle_key(j,at,loop,k),&p))continue;
            if(l->kind!=10||l->flags&32||(alive!=0)==repeats)cba_draw_point(j,l,&p);
            alive++;
            if(l->kind==10 && !(l->flags&32)&&!repeats)return;
        }
    }
}
static int cba_play(const RmHostApi *api,ReDraw *d,ReInstance in,CbxBasis basis,unsigned key){
    unsigned id=key&1023u,bins=(key>>10)&63u,stock=(key&~CB_ASC_MOBILE)>>17,paired=0;
    bool mobile=(key&CB_ASC_MOBILE)!=0;
    if(mobile&&id!=561&&id!=562)return 0;
    if(stock>10 || (stock && id!=560 && id!=561 && id!=562 && id!=701 && id!=710))return 0;
    float glow_age=0;
    if(key&CB_ASC_PAIRED){
        float lo=in.attached.x,hi=in.attached.y;
        if(id!=701 || !(lo>=0&&lo<=65535&&hi>=0&&hi<=65535) ||
           lo!=(unsigned)lo || hi!=(unsigned)hi || !(in.attached.z>=0&&in.attached.z<3900))return 0;
        paired=(unsigned)lo|((unsigned)hi<<16);
        if(!paired||paired==in.seed)return 0;
        glow_age=in.attached.z;
        in.attached=re_vec(3900,0,0);
    }
    if(!cba.ready||!in.seed||bins>5||!(in.attached.x>0&&in.attached.x<4000)||
       !(in.attached.z>=0&&in.attached.z<=in.age+.01f)||
       !isfinite(in.attached.y)||!isfinite(re_dot(in.origin,in.origin))||
       !re_normalize(&basis.x)||!re_normalize(&basis.y)||!re_normalize(&basis.z))return 0;
    unsigned event=0;
    while(event<CBA_EVENTS&&cba_events[event].id!=id)event++;
    if(event==CBA_EVENTS)return 0;
    if(id==504 ? bins!=5 : id==700 ? bins>1 : id==701 ? bins>3 : id!=505 && bins!=0)return 0;
    CbaJob j={.api=api,.d=d,.now={in.age,in.origin,basis},.in=in,
              .event=event,.bins=bins,.before=cbx.spent,.stock=stock,.mobile=mobile};
    /* 505 exposes the committed reservation directly. 560/561 receive
       current stock and 562 carries the committed discharge count. */
    j.density=re_unit(fmaxf(id==505?bins*.20f:stock*.10f,
                              fmaxf(cbx.nflash*.20f,cbx.projected*.28f)));
    j.overlap=cba_mobile_overlap(&j,id);
    j.track=cba_remember(j.now,in.seed);
    /* Core light/bolts before mesh repetitions, then minor sparks. Splits
       are only allowed between complete primitives and material passes. */
#ifdef CB_TRACE_SCENE
    uint64_t seen=0,glow_seen=0;
#endif
    if(paired){
        /* The previous event in this versioned table is 700. Its
           non-vanish layers are all additive, like the 701 wrist track.
           Both use this exact pose, scale, depth and scene target. */
        if(!event || cba_events[event-1].id!=700)return 0;
        CbaJob g=j;
        g.event--;g.bins=0;g.in.seed=paired;g.in.age=g.now.age=glow_age;
        g.track=cba_remember(g.now,paired);
        for(unsigned k=0;k<cba_events[g.event].n&&!g.failed;k++){
            unsigned at=cba_events[g.event].first+k;
            if(cba.layer[at].child || (cba.layer[at].flags&8))continue;
#ifdef CB_TRACE_SCENE
            unsigned before=d->n+g.submitted;
#endif
            cba_layer(&g,at,false);
#ifdef CB_TRACE_SCENE
            if(d->n+g.submitted>before)glow_seen|=UINT64_C(1)<<k;
#endif
        }
        j.failed=g.failed;j.submitted=g.submitted;j.omitted=g.omitted;j.passes=g.passes;j.saved=g.saved;
    }
    for(unsigned pass=0;pass<5&&!j.failed;pass++){
        j.alpha=pass==4;j.replica=pass==2;
        const CbaPlan *plan=cba.plan+event;
        for(unsigned i=0;i<plan->n[pass]&&!j.failed;i++){
            unsigned at=plan->layers[pass][i];
#ifdef CB_TRACE_SCENE
            unsigned k=at-cba_events[event].first;
            unsigned before=d->n+j.submitted;
#endif
            cba_layer(&j,at,pass==2);
#ifdef CB_TRACE_SCENE
            if(d->n+j.submitted>before)seen|=UINT64_C(1)<<k;
#endif
        }
        /* Keep the primary charts in the high-quality pass where
           capacity allows, without adding a pass to each emitter. */
        if(pass==1&&(id==562||id==710)&&j.stock&&in.age<40.f&&d->n&&
           !cbx.splits&&cbx.indexed>0&&cb_re.support.edge>0&&cbx.batches<6&&
           cbx.spent<3100){
            cba_split_front(&j,id);
        }
        if(pass==3||pass==4)cba_flush(&j);
    }
#ifdef CB_TRACE_SCENE
    cba.lod[event]+=j.lod;cba.misses[event]+=j.omitted;
    cba.hits[event]+=j.submitted!=0;
    char msg[336];
    snprintf(msg,sizeof msg,"[rise-cb] it09 frame=%u id=%u bins=%u seed=%u age=%.2f pos=%.1f,%.1f,%.1f z=%.2f,%.2f,%.2f depth=%.1f layers=%llx start=%u spent=%u flat=%u lod=%u drop=%u rc=%d glow=%llx batches=%u small=%u",
        cbx.frame,id,bins,in.seed,in.age,in.origin.x,in.origin.y,in.origin.z,
        basis.z.x,basis.z.y,basis.z.z,re_dot(re_mad(in.origin,d->view.eye,-1),d->view.z),(unsigned long long)seen,j.before,cbx.spent,j.submitted,j.lod,j.omitted,j.failed,(unsigned long long)glow_seen,cbx.batches,j.small);
    api->log(api,j.failed?2:1,msg);
#endif
    if(j.failed&&!j.submitted)return 0;
    if(cbx.count<sizeof cbx.accepted/sizeof *cbx.accepted)cbx.accepted[cbx.count++]=in.seed;
    return 1;
}
