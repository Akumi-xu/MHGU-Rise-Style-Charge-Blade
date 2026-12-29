// A single local W11 MeshMaterialEffectEvent can address nine surfaces.
// The source mesh, palette, visibility groups and remaining draw budgets
// belong to this frame only. Keep this scratch store off the hook stack.
#pragma once
#include "weapon_rim.h"

enum { RE_PLAYER_PARTS=9, RE_PLAYER_VERTS=RE_PLAYER_PARTS*RE_RIM_NV,
       RE_PLAYER_FACES=RE_PLAYER_PARTS*RE_RIM_NI };
_Static_assert(RE_PLAYER_VERTS<65535&&RE_PLAYER_FACES<65535,"16 bit player rim scratch");

typedef struct {
    uint16_t v[3],next;
    uint8_t slot,score,back,kept;
} RePlayerFace;
typedef struct {
    int path,capability;
    unsigned mask,expanded,available,candidates,kept;
    ReWeaponRim temp;
    // Only ordinary host data. Do not retain guest pointers, even per model.
    RmSceneVertexV1 vertices[RE_PLAYER_VERTS];
    RePlayerFace faces[RE_PLAYER_FACES];
    uint16_t map[RE_PLAYER_VERTS],head[256],tail[256];
    unsigned count;
} RePlayerRim;

static inline bool re_player_digits(const char *s){
    for(unsigned i=0;i<3;i++)if(s[i]<'0'||s[i]>'9')return false;
    return true;
}
static inline bool re_player_path(const char *p,unsigned slot){
    if(slot>=RE_PLAYER_PARTS)return false;
    if(slot>=7){
        return !memcmp(p,"weapon/w11/sou",14)&&re_player_digits(p+14)&&
               !memcmp(p+17,"/sou_",5)&&p[22]==(slot==7?'l':'r')&&
               !memcmp(p+14,p+23,3)&&!p[26];
    }
    static const char *const category[]={"body","arm","wst","leg","helm","hair","face"};
    if(memcmp(p,"player/mod/",11)||(p[11]!='m'&&p[11]!='f')||p[12]!='/')return false;
    const char *type=category[slot],*folder=slot<5?"pl":type;
    unsigned len=slot==0||slot>=4?4:3,lead=slot<5?2:4;
    const char *id=p+13+lead,*model=id+4;
    return !memcmp(p+13,folder,lead)&&re_player_digits(id)&&id[3]=='/'&&
           model[0]==p[11]&&model[1]=='_'&&!memcmp(model+2,type,len)&&
           !memcmp(model+2+len,id,3)&&!model[5+len];
}
static inline bool re_player_match(const RmHostApi *api,uint32_t actor,uint32_t model,unsigned slot){
    // The hunter itself owns the torso. Each other slot is a separate uModel.
    if(!model||model>UINT32_MAX-0x500||slot>=RE_PLAYER_PARTS||
       re_rim_word(api,actor,0x2384+4*slot)!=model||
       (slot?model==actor||re_rim_word(api,model,0x30)!=actor:model!=actor))return false;
    char path[32];
    uint32_t res=re_rim_word(api,model,0xf0);
    if(res<0x200000||res>UINT32_MAX-40||!re_rim_read(api,res+8,path,sizeof path))return false;
    for(unsigned i=0;i<sizeof path;i++)if(path[i]=='\\')path[i]='/';
    return re_player_path(path,slot);
}

static inline void re_player_collect(RePlayerRim *s,unsigned slot){
    ReWeaponRim *m=&s->temp;
    if(s->count>RE_PLAYER_VERTS-m->n||m->i/3>RE_PLAYER_FACES-s->candidates)return;
    for(unsigned i=0;i<m->n;i++){
        RmSceneVertexV1 v=m->v[i];
        v.rgba=(v.rgba&0xffffff00u)|m->alpha[i];
        s->vertices[s->count+i]=v;
    }
    for(unsigned i=0;i<m->i;i+=3){
        const uint16_t *v=m->tri+i;
        unsigned score=0,sum=0,back=0;
        for(unsigned j=0;j<3;j++){
            unsigned a=m->alpha[v[j]];
            if(a>score)score=a;
            sum+=a;
            back+=m->back[v[j]];
        }
        // Opposite normals can enclose a silhouette in the interior even
        // if all three endpoints are dark. Keep it on the per-pixel path.
        bool crossing=back==1||back==2;
        if(!score&&!crossing)continue;
        RePlayerFace *f=s->faces+s->candidates;
        for(unsigned j=0;j<3;j++)f->v[j]=(uint16_t)(s->count+v[j]);
        f->slot=(uint8_t)slot;
        f->back=(uint8_t)back;
        f->score=(uint8_t)((score*2+sum+4)/5);
        s->candidates++;
    }
    s->available|=1u<<slot;
    s->count+=m->n;
}

// Reserve a share of the strongest triangles for each part before spending
// the rest globally. Otherwise many tied normals on the sleeves can starve
// the final parts (notably hair and face on a flat, non-indexed host).
static inline unsigned re_player_pack(RePlayerRim *s,int mode,unsigned space,unsigned limit){
    unsigned n=0;
    s->mask=s->expanded=s->kept=0;
    if(mode!=-2)memset(s->map,0xff,s->count*sizeof(*s->map));
    else if(limit>space)limit=space;
    unsigned parts=0,used[RE_PLAYER_PARTS]={0};
    memset(s->head,0,sizeof s->head);
    for(unsigned k=0;k<s->candidates;k++){
        RePlayerFace *f=s->faces+k;
        unsigned rank=f->score;
        if(mode==1){
            if(f->back==1||f->back==2)rank=128+rank/2;
            else if(f->back==3)rank=(rank+3)/4;
        }else if(f->back==3)continue;
        if(!rank)continue;
        if(!used[f->slot]++)parts++;
        f->kept=0;f->next=0;
        uint16_t id=(uint16_t)(k+1);
        if(!s->head[rank])s->head[rank]=id;
        else s->faces[s->tail[rank]-1].next=id;
        s->tail[rank]=id;
    }
    if(!parts)return 0;
    memset(used,0,sizeof used);
    unsigned floor=(limit<space?limit:space)/(9*parts);
    if(!floor)floor=1;
    for(unsigned pass=0;pass<2;pass++)for(unsigned rank=255;rank&&s->expanded+3<=limit;rank--){
        for(unsigned id=s->head[rank];id&&s->expanded+3<=limit;){
            RePlayerFace *f=s->faces+id-1;
            id=f->next;
            if(f->kept||(!pass&&used[f->slot]>=floor))continue;
            if(mode!=-2){
                unsigned extra=0;
                for(unsigned j=0;j<3;j++)extra+=s->map[f->v[j]]==UINT16_MAX;
                if(n+extra>space)continue;
            }
            for(unsigned j=0;j<3;j++){
                unsigned k=f->v[j];
                if(mode==-2||s->map[k]==UINT16_MAX){
                    RmSceneVertexV1 v=s->vertices[k];
                    if(mode==1)v.rgba|=255u;
                    else v.clip[2]-=1.e-6f*v.clip[3];
                    s->temp.plain[n]=v;
                    if(mode!=-2)s->map[k]=(uint16_t)n;
                    n++;
                }
                if(mode!=-2)s->temp.tri[s->expanded+j]=s->map[k];
            }
            f->kept=1;
            used[f->slot]++;
            s->mask|=1u<<f->slot;
            s->expanded+=3;
            s->kept++;
        }
    }
    return n;
}

static inline int re_player_rim(RePlayerRim *s,const RmHostApi *api,RmSceneSubmitFnV1 submit,
                                const ReView *view,uint32_t actor,unsigned parts,ReVec color,
                                float blur,float intensity,float blend,unsigned space,unsigned limit){
    s->path=0;
    s->mask=s->expanded=s->count=s->available=s->candidates=s->kept=0;
    if(!api||!submit||!view||!actor||actor>UINT32_MAX-0x23a4||!parts||(parts&~511u)||
       !(color.x>=0&&color.x<=255&&color.y>=0&&color.y<=255&&color.z>=0&&color.z<=255)||
       !(blur>0&&blur<=100&&intensity>0&&intensity<=1000&&blend>0&&blend<=1)||
       !(view->sx>0&&view->sy>0)||space<3||limit<3)return 0;
    if(space>RM_SCENE_MAX_VERTICES_V1)space=RM_SCENE_MAX_VERTICES_V1;
    if(limit>RM_SCENE_MAX_INDICES_V1)limit=RM_SCENE_MAX_INDICES_V1;
    uint32_t mgr=re_rim_word(api,0x1a85b58,0);
    if(!mgr||re_rim_word(api,mgr,0x1c)!=actor||re_rim_word(api,actor,0)!=0x194f2b4)return 0;
    const float power=re_clip(100.f/blur,1,128),gain=intensity*blend/(1.f+intensity*blend);
    const uint32_t rgb=((uint32_t)(color.x+.5f)<<24)|((uint32_t)(color.y+.5f)<<16)|((uint32_t)(color.z+.5f)<<8);
    static const uint8_t order[]={7,8,1,0,2,3,4,5,6};
    for(unsigned i=0;i<RE_PLAYER_PARTS;i++){
        unsigned part=order[i];
        if(!(parts&(1u<<part)))continue;
        uint32_t model=re_rim_word(api,actor,0x2384+4*part);
        if(!re_player_match(api,actor,model,part))continue;
        s->temp.n=s->temp.i=0;
        s->temp.capability=0; // sample the angular envelope for the budget
        if(!re_rim_geometry(&s->temp,api,view,model,rgb,power,gain))continue;
        re_player_collect(s,part);
    }
    if(!s->candidates||re_rim_word(api,mgr,0x1c)!=actor)return 0;
    int mode=s->capability?s->capability:1;
    for(;;){
        unsigned n=re_player_pack(s,mode,space,limit);
        if(!n)return 0;
        RmSceneRimV1 batch={
            .mesh={{sizeof batch,RM_SCENE_VERSION_V1,RM_SCENE_RIM_V1|RM_SCENE_INDEXED_V1|RM_SCENE_ADDITIVE_V1,
                    n,s->temp.plain},0,s->expanded,s->temp.tri},
            .power=power,.gain=gain,.inv_projection={1.f/view->sx,1.f/view->sy}
        };
        if(mode<0){
            batch.mesh.batch.flags=RM_SCENE_ADDITIVE_V1|(mode==-1?RM_SCENE_INDEXED_V1:0u);
            batch.mesh.batch.size=mode==-1?sizeof(RmSceneIndexedV1):sizeof(RmSceneBatchV1);
        }
        if(!submit(api,&batch.mesh.batch)){
            s->capability=mode;s->path=mode==1?1:2;
            return (int)n;
        }
        s->expanded=s->mask=s->kept=0;
        // Once the host is identified a rejection is not a version change.
        if(s->capability||mode==-2)return -1;
        mode=mode==1?-1:-2;
    }
}
