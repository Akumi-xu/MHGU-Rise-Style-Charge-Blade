/* Private screen-space adaptation of the EX materials. The projection is
   evaluated per particle at its actual world anchor, independently of
   FadeByDepth and the host's scene intersection / soft-edge test. */
static float cba_area(const ReView *v,ReVec pos,ReVec size){
    float depth=fmaxf(v->near_z,re_dot(re_mad(pos,v->eye,-1),v->z));
    return size.x*size.y*v->sx*v->sy/(4.f*depth*depth);
}
static float cba_soft_limit(float area,float knee,float floor_scale){
    /* A distant emitter has exactly the authored footprint. Soft knees
       only narrow a broad layer when it becomes camera-filling. */
    float extra=fmaxf(0.f,area/knee-.45f);
    return fmaxf(floor_scale,1.f/sqrtf(1.f+extra*extra/(1.f+extra)));
}
/* Under load, conserve the authored centre, angle, UV range and colour.
   The knee applies to the area of one card, not to its colour or clock.
   Only secondary lobes change size. Rings retain their world radius. */
static float cba_overlap(const CbaLayer *l,const CbaJob *job,float extent){
    if(!(extent>0) || (l->kind!=1&&l->kind!=3))return 1.f;
    float knee=0.f;
    switch(l->id){
    case 700:
        if(job->stock && !l->child && l->index<=11)knee=.013f;
        break;
    case 701:
        if(l->index==5||l->index==6)knee=l->index==5?.010f:.007f;
        else if(l->index==10||l->index==11)knee=.019f;
        else if(l->index==13||l->index==4)knee=.033f;
        break;
    case 505:
        if(l->child==0)knee=l->index==7?.071f:.035f;
        else if(l->child>=2)knee=l->cap>=5?.011f:.035f;
        break;
    case 710:
        if(l->index>=3&&l->index<=5)knee=.047f;
        else if(l->index==9)knee=.021f;
        else if(l->index!=7)knee=.069f;
        break;
    case 560:
        knee=l->cap>=9?.014f:.042f;
        break;
    case 561:
        knee=l->child==2?.032f:l->cap>1?.054f:.088f;
        break;
    case 562:
        if(l->index==7)knee=.111f;
        else knee=l->cap>1?.035f:.093f;
        break;
    }
    if(!(knee>0))return 1.f;
    float pressure=re_unit(fmaxf(job->density,cbx.projected*.31f));
    /* Keep isolated distant envelopes. A foreground plane may not spend
       a full viewport for each of its many individual births. */
    return cba_soft_limit(extent,knee*(2.4f-pressure*1.4f),.14f);
}
static void cba_envelope(CbaPoint *p,const CbaLayer *l,const CbaJob *job,float extent){
    float factor=1.f;
    if(l->id==562&&l->child==1){
        /* Same red plane sequence, independent births and full plume.
           Eight #6 streaks and two #7 smoke cards can cover the camera
           long after the wave. Leave the ground position and ring alone. */
        if(l->index==1||l->index==12||l->index==18)
            factor=cba_soft_limit(extent,.14f,.48f);
        if(l->index==6)factor=cba_soft_limit(extent,.099f,.24f);
        if(l->index==7)factor=cba_soft_limit(extent,.255f,.28f);
        if(l->index==2)factor=cba_soft_limit(extent,.16f,.44f);
    }else if(l->id==561&&l->child==2&&(l->index==0||l->index==3)){
        factor=cba_soft_limit(extent,.115f,.39f);
    }else if(l->id==561&&l->child==1&&l->kind==3){
        factor=cba_soft_limit(extent,.09f,.51f);
    }else if(l->id==561&&!l->child&&l->index==11){
        factor=cba_soft_limit(extent,.13f,.56f);
    }else if(l->id==710&&l->index>=3&&l->index<=5){
        factor=cba_soft_limit(extent,.104f,.51f);
    }else if(l->id==505&&(l->kind==1||l->kind==3)){
        factor=cba_soft_limit(extent,l->child?.052f:.078f,.51f);
    }else if(l->id==506&&(l->kind==1||l->kind==3)){
        factor=cba_soft_limit(extent,.039f,.52f);
    }else if(l->id==701&&(l->index==4||l->index==13)){
        factor=cba_soft_limit(extent,.039f,.56f);
    }
    factor=fminf(factor,cba_overlap(l,job,extent));
    p->dim.x*=factor;
    p->dim.y*=factor;
    if(l->kind==10 && l->mesh==5){
        /* The two SFC seams meet at radius .424. Keep the first chart,
           wave speed and world centre. Only tighten the transverse band
           on the superposed copies and the transparent wings. */
        float pressure=re_smoothstep((extent-.06f)*2.3f);
        if(l->id==562){
            if(l->index==10){
                /* Only narrow the two bands about the source radius.
                   All three wave fronts retain both strata and their
                   individual 6-tick spacing, tilts and texture phases. */
                float cluster=job->density*re_smoothstep((extent-.28f)*.84f);
                float wing=job->replica?(.65f+.161f*cluster):(.34f+.197f*cluster);
                p->band=1.f-pressure*wing;
                p->dim.z*=p->band;
                p->alpha*=1.f-pressure*(job->replica?.16f:.06f);
            }else{
                p->alpha*=1.f-pressure*(job->replica?.25f:.09f);
                p->band=1.f-(job->replica?.54f:.23f)*job->density*pressure;
                p->dim.z*=p->band*(job->replica?1.f-.32f*pressure:1.f);
            }
        }else if(l->id==710){
            p->alpha*=1.f-pressure*(job->replica?.29f:.12f);
            p->band=1.f-pressure*job->density*(job->replica?.55f:.22f);
            p->dim.z*=p->band*(job->replica?1.f-.23f*pressure:1.f);
        }
    }else if(l->kind==10 && l->id==561){
        float pressure=re_smoothstep(extent*1.6f);
        if(job->replica)p->alpha*=1.f-.18f*pressure;
        float width=job->replica&&l->child==1&&l->index==11?1.f-.28f*pressure:1.f;
        /* Velocity points along the vortex, so shorten neither its path
           nor its lifespan. Tighten its plume around the source spline. */
        float broad=cba_soft_limit(extent,job->replica?.22f:.43f,job->replica?.43f:.64f);
        width=fminf(width,re_lerp(1.f,broad,.42f+.58f*job->density));
        p->dim.x*=width;p->dim.y*=width;
        p->dim.z*=l->child==1&&l->index==11&&job->replica?1.f-.28f*pressure:1.f;
    }else if(l->id==701 && (l->index==5||l->index==6)){
        /* Two coincident white bracer masks, with 20 and 48 births.
           Keep the coloured sparks on their own response curve. */
        float stack=extent*l->cap;
        p->alpha*=1.f-.31f*re_smoothstep((stack-.009f)*3.f);
    }else if(l->id==505&&!l->child&&l->index==7){
        p->alpha*=1.f-.18f*re_smoothstep(extent*3.f);
    }
}
