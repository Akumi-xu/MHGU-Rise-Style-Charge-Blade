/* Keep the protocol, depth span, edge filtering and original triangle order.
   This scratch space is per CB renderer and is never retained by the host. */
static struct {
    RmSceneVertexV1 vertices[RM_SCENE_MAX_VERTICES_V1];
    uint16_t indices[RM_SCENE_MAX_VERTICES_V1],slot[16384];
} cbx_pack;
_Static_assert(2u*RM_SCENE_MAX_VERTICES_V1<=16384,"CB scene dictionary");

static unsigned cbx_unique(const RmSceneBatchV1 *b){
    unsigned capacity=8,n=0;
    while(capacity<2*b->count)capacity*=2;
    memset(cbx_pack.slot,0,capacity*sizeof *cbx_pack.slot);
    for(unsigned i=0;i<b->count;i++){
        const RmSceneVertexV1 *v=b->vertices+i;
        uint32_t bits[7];
        memcpy(bits,v,sizeof bits);
        /* Include UV seams, clip depth and colour. The slot only locates
           candidates. Reuse requires a bit-exact vertex, including alpha. */
        unsigned k=re_noise((bits[0]^bits[3]^bits[4])+
                    37u*(bits[1]^bits[2]^bits[5])+bits[6])&(capacity-1);
        while(cbx_pack.slot[k]&&memcmp(cbx_pack.vertices+cbx_pack.slot[k]-1,v,sizeof *v))
            k=(k+1)&(capacity-1);
        if(!cbx_pack.slot[k]){
            cbx_pack.vertices[n++]=*v;
            cbx_pack.slot[k]=(uint16_t)n;
        }
        cbx_pack.indices[i]=(uint16_t)(cbx_pack.slot[k]-1);
    }
    return n;
}

/* A mixed scene is filtered as a whole. A zero-span texture may arrive
   before a phial, so it also opts into the center depth test. Decide on
   the final packet: rejection must not look like an index/edge failure. */
#ifndef RM_SCENE_CENTER_DEPTH_V1
#define RM_SCENE_CENTER_DEPTH_V1 128u
#endif
static int cbx_submit_packet(const RmHostApi *api,const RmSceneBatchV1 *b,bool broad){
    const unsigned add=RM_SCENE_TEXTURED_V1|RM_SCENE_ADDITIVE_V1;
    unsigned flags=b->flags&~RM_SCENE_INDEXED_V1;
    unsigned type;
    if(flags==RM_SCENE_TEXTURED_V1)type=0;
    else if(flags==add)type=1;
    else if(broad&&flags==(add|RM_SCENE_DEPTH_FADE_V1))type=2;
    else return cb_re.submit(api,b); /* Includes soft edges, radial and rim. */
    bool indexed=(b->flags&RM_SCENE_INDEXED_V1)!=0;
    int *mode=&cb_re.center[type][indexed];
    if(*mode<0)return cb_re.submit(api,b);
    int rc;
    if(indexed){
        RmSceneIndexedV1 probe=*(const RmSceneIndexedV1 *)b;
        probe.batch.flags|=RM_SCENE_CENTER_DEPTH_V1;
        rc=cb_re.submit(api,&probe.batch);
    }else if(type==2){
        RmSceneDepthFadeV1 probe=*(const RmSceneDepthFadeV1 *)b;
        probe.batch.flags|=RM_SCENE_CENTER_DEPTH_V1;
        rc=cb_re.submit(api,&probe.batch);
    }else{
        RmSceneBatchV1 probe=*b;
        probe.flags|=RM_SCENE_CENTER_DEPTH_V1;
        rc=cb_re.submit(api,&probe);
    }
    /* Learn from the identical control, never from rejection alone.
       A transient failure cannot disable a known working path. */
    bool accepted=rc==0;
    if(!accepted)rc=cb_re.submit(api,b);
    if(!rc&&!*mode){
        *mode=accepted?1:-1;
        char log[112];
        snprintf(log,sizeof log,"[rise-cb] CBX center depth %s %s %s",
            type==0?"alpha":type==1?"add":"fade",indexed?"indexed":"plain",
            accepted?"accepted":"legacy retained");
        api->log(api,1,log);
    }
    return rc;
}

/* Called by re_submit_scene for each supported flag combination. The host
   copies synchronously and never accepts a partial batch. Learn a legacy
   path only when the same unindexed batch succeeds. Never retry success. */
static int cbx_send_mode(const RmHostApi *api,const RmSceneBatchV1 *b,bool broad){
    if(!cbx.ready)return cbx_submit_packet(api,b,broad);
    unsigned room=cbx_space();
    if(!b->count||cbx.batches>=16||b->count>RM_SCENE_MAX_VERTICES_V1||
       b->count>RM_SCENE_MAX_INDICES_V1-cbx.expanded||
       ((cbx.indexed<=0||b->count<6)&&b->count>room))return -2;
    cbx.source=b->count;
    if(cbx.indexed<0||b->count<6)return cbx_submit_packet(api,b,broad);
    unsigned n=cbx_unique(b);
    if(n>room)return -2;
    if(n==b->count)return cbx_submit_packet(api,b,broad);
    RmSceneIndexedV1 packet={*b,0,b->count,cbx_pack.indices};
    packet.batch.size=sizeof packet;
    packet.batch.flags|=RM_SCENE_INDEXED_V1;
    packet.batch.count=n;
    packet.batch.vertices=cbx_pack.vertices;
    if(b->flags&RM_SCENE_DEPTH_FADE_V1)
        packet.depth_span=((const RmSceneDepthFadeV1 *)b)->depth_span;
    int rc=cbx_submit_packet(api,&packet.batch,broad);
    if(!rc){
        cbx.source=n;
        if(!cbx.indexed)api->log(api,1,"[rise-cb] CBX indexed scene accepted");
        cbx.indexed=1;
        return 0;
    }
    if(cbx.indexed>0)return rc;
    rc=cbx_submit_packet(api,b,broad);
    if(!rc){
        cbx.indexed=-1;
        api->log(api,1,"[rise-cb] CBX standard scene accepted");
    }
    return rc;
}

static int cbx_send(const RmHostApi *api,const RmSceneBatchV1 *b){
    return cbx_send_mode(api,b,false);
}
static int cbx_send_broad(const RmHostApi *api,const RmSceneBatchV1 *b){
    return cbx_send_mode(api,b,true);
}

/* The rim helper already supplies its own index list. Keep its capability
   negotiation independent of textured EFX, sharing only the frame limits. */
static int cbx_rim_send(const RmHostApi *api,const RmSceneBatchV1 *b){
    unsigned expanded=b->flags&RM_SCENE_INDEXED_V1?
                       ((const RmSceneIndexedV1 *)b)->index_count:b->count;
    if(expanded>RM_SCENE_MAX_INDICES_V1-cbx.expanded)return -2;
    int rc=cb_re.submit(api,b);
    if(!rc)cbx.rim_indices=expanded;
    return rc;
}
