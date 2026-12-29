#include "platform.h"
#include "logic.h"
#include "memory.inc"
static uint32_t base_arm;
static RmGuestCallbackAddFn bind_fn;
static RmCallArmFn arm;
static uint32_t bind_guest(RmGuestCallbackFn fn,void *user,uint32_t original) {
    RmGuestCallback cb={sizeof cb,1,original,fn,user};
    uint32_t entry=0;
    return bind_fn(host,&cb,&entry)?0:entry;
}
static int combat_cb(const RmHostApi *api,void *user,Cpu *c) {
    dispatch_cb(c);return RM_GUEST_RETURN;
}
/* The original call already holds the incoming arguments. For reviewed
 * shared hooks, passing r0-r3 back would publish ARM scratch registers
 * (including private stack addresses) to the next weapon. Keep the old
 * forwarding contract for all other callbacks and stacked parameters. */
enum { KEEP_CALL_ARGS=-1, FORWARD_REGISTERS=-2 };
static int edited_register(uint32_t offset) {
    switch(offset){
    case 0x021a90: /* camera update: restore only our previous view contributions */
    case 0x022350: /* camera finish */
    case 0x0e79c8: /* art id */
    case 0x141b70: /* equipment box reset */
    case 0x146560: /* apply / record / clear / swap equipment sets */
    case 0x146cb8:
    case 0x147250:
    case 0x1480b4:
    case 0x169548: /* attack scale */
    case 0x16bb38: /* upswing collision query */
    case 0x175ff4: /* observe both hit packets, including the incoming stack */
    case 0x178b00:
    case 0x17cf40: /* monster body push */
    case 0x28015c: /* run distance: s0, no integer edits */
    case 0x2831e0: /* suppress a small drop or pass the original action through */
    case 0x2a5ce4: /* (hunter, float delta): only s0 changes, r1-r3 are scratch */
    case 0x2a641c: /* native escape check */
    case 0x2a645c: /* hold a local Step or leave the native reduction alone */
    case 0x2a6844: /* roll timer event */
    case 0x2a79cc: /* weapon-specific input state lives on the hunter */
    case 0x2cf8a4: /* dive update */
    case 0x2e846c: /* floor query */
    case 0x2e9720: /* scale root motion on the actor */
    case 0x2ee508: /* hunter damage */
    case 0x2f4ee0: /* flinch resistance */
    case 0x3078b8: /* placement and equipment motion */
    case 0x308b3c:
    case 0x4a3164: /* phial timing fallback, result in s0 */
    case 0x548b7c: /* equipment UI and previews, except description row below */
    case 0x5490fc:
    case 0x58a44c:
    case 0x62fb78:
    case 0x633450:
    case 0x72d3d8:
    case 0x954a68: /* field root */
    case 0x955c84: /* primary and secondary skeleton evaluation */
    case 0x956aa0:
    case 0xa956d8: /* wirebug and silk draw */
    case 0xab1bec:
    case 0xbe260c: /* voice mix */
        return KEEP_CALL_ARGS;
    case 0x2a2720: return 1; /* art points */
    case 0x2f0c9c: return 1; /* signed HP delta, including armor reductions */
    case 0x6394b8: return 2; /* temporary equipment menu row */
    default: return FORWARD_REGISTERS;
    }
}
typedef struct {uint32_t target,entry,next; int handle,edit;} Binding;
static Binding hooks[256];
static unsigned used;
typedef struct Chain {Binding *b; RmCallHandle *call; int called; struct Chain *parent;} Chain;
static _Thread_local Chain *active;
static void around_arm(RmCallHandle *call,const RmHostApi *api,void *user) {
    Chain frame={user,call,0,active};
    active=&frame;
    RmArmEntry spec={sizeof spec,1,frame.b->entry};
    if(arm(api,call,&spec)&&!frame.called) api->call_next(api,call);
    active=frame.parent;
}
static int next_arm(const RmHostApi *api,void *user,Cpu *c) {
    Chain *f=active;
    if(!f || f->b!=user || f->called)return RM_GUEST_ORIGINAL;
    f->called=1;
    int edit=f->b->edit;
    if(edit==FORWARD_REGISTERS){
        for(int j=0;j<4;j++)
            if(api->call_set_arg(api,f->call,j,c->r[j]))return RM_GUEST_ORIGINAL;
    }else if(edit>=0){
        uint32_t value;
        if(api->call_arg(api,f->call,edit,&value))return RM_GUEST_ORIGINAL;
        if(value!=c->r[edit]&&api->call_set_arg(api,f->call,edit,c->r[edit]))return RM_GUEST_ORIGINAL;
    }
    if(api->call_next(api,f->call))return RM_GUEST_ORIGINAL;
    api->call_result(api,f->call,&c->r[0]);
    return RM_GUEST_RETURN;
}
static uint32_t bind_arm(uint32_t target,uint32_t entry) {
    if(used>=256) return 0;
    Binding *b=hooks+used;
    b->target=target;b->entry=entry;
    b->edit=edited_register(target-host->game_base(host));
    char msg[192];
    if(host->hook_add_addr(host,target,RM_HOOK_AROUND,0,around_arm,b,0,&b->handle)){
        snprintf(msg,sizeof msg,"hook %x failed: %.130s",target,host->last_error(host));
        host->log(host,3,msg);return 0;
    }
    b->next=bind_guest(next_arm,b,target);
    if(!b->next){host->hook_remove(host,b->handle);return 0;}
    used++;return b->next;
}
static char path[96];
static void *filedata;
static int filelen;
static int writing;
static int open_cfg(const char *name,const char *mode) {
    if(strncmp(name,"savedata:/",10))return 0;
    const char *file=name+10;
    if(strcmp(file,"rise_cb_skills.bin") && strcmp(file,"rise_cb_books.bin") &&
       strcmp(file,"rise_cb_wheel_a.bin") && strcmp(file,"rise_cb_wheel_b.bin"))return 0;
    snprintf(path,sizeof path,"save_0/%s",name+10);
    writing=mode[0]=='w';
    if(writing)return 1;
    return host->save_exists(host,path) && host->save_read(host,path,&filedata,&filelen,1048576)==0;
}
static int menu_open;
static uint32_t ui_service(unsigned op,Cpu *c);
static int service(const RmHostApi *api,void *user,Cpu *c){
    uint32_t a=c->r[0],b=c->r[1],d=c->r[2],e=c->r[3],ret=0;
    unsigned op=(unsigned)(uintptr_t)user;
    char str[512],mode[512];
    switch(op){
    case svc_cb_mem_getMainTextAddr: ret=0x200000;break;
    case svc_cb_log: host->log(host,a,guest_str(b,str));break;
    case svc_cb_fs_mountSaveData: ret=1;break;
    case svc_cb_fs_unmountSaveData:break;
    case svc_cb_graphics_isMenuOpen:ret=menu_open;break;
    case svc_memcpy: copy_mem(a,b,d,0);ret=a;break;
    case svc_memset: copy_mem(a,b,d,1);ret=a;break;
    case svc_fopen:ret=open_cfg(guest_str(a,str),guest_str(b,mode));break;
    case svc_fread:
        // RCB2 and early RCB3 settings are valid short reads of today's record.
        if(filedata && b==1 && filelen>0){
            unsigned n=d<(unsigned)filelen?d:(unsigned)filelen;
            if(!transfer(a,filedata,n,1))ret=n;
        }
        break;
    case svc_fwrite:if(writing && b==1 && d<=1048576){
        void *buf=malloc(d);
        if(buf&&!transfer(a,buf,d,0)&&!host->save_write(host,path,buf,d))ret=d;
        free(buf);
    }break;
    case svc_fclose:if(filedata)host->asset_free(filedata);filedata=NULL;writing=0;break;
    case svc_cb_hook_create:
        copy_mem(a,0,24,1); ST32(e,bind_arm(b,d)); ret=a;break;
    case svc_cb_patch_create:
        copy_mem(a,0,20,1);
        if(e==4){ST32(a,b);ST32(a+4,4);ST32(a+8,LD32(d));}
        ret=a;break;
    case svc_cb_patch_enable:{
        int h;uint32_t ptr=LD32(a+8);
        if(!host->patch_add(host,LD32(a),&ptr,4,"CB vtable",&h)){
            ST32(a+12,h);ST32(a+16,1);
        }else host->log(host,3,host->last_error(host));
        break;
    }
    case svc_cb_patch_disable:if(LD32(a+16)){host->patch_remove(host,LD32(a+12));ST32(a+16,0);}break;
    case svc_cb_patch_destroy:copy_mem(a,0,20,1);break;
    default:ret=ui_service(op,c);break;
    }
    c->r[0]=ret;return RM_GUEST_RETURN;
}
static void frame_arm(const RmHostApi *api,void *user,const char *name,double dt){
    static int started;
    uint32_t arg;float delta=(float)dt;
    memcpy(&arg,&delta,4);
    if(!started){
        if(api->guest_exec(api,base_arm+ENTRY_cb_onInit,NULL,0,NULL))return;
        started=1;
    }
    if(api->guest_exec(api,base_arm+ENTRY_cb_onUpdate,&arg,1,NULL))api->log(api,3,api->last_error(api));
    static unsigned last;
    if(last!=used){char info[64];snprintf(info,sizeof info,"standalone hooks=%u",last=used);api->log(api,1,info);}
}
#include "hud.inc"
RM_NATIVE_EXPORT int rmod_init(const RmHostApi *api) {
    if(!api||api->version!=17||api->size!=992)return -1;
    bind_fn=(RmGuestCallbackAddFn)cb_export(api,"rm_native_guest_callback_add");
    arm=(RmCallArmFn)cb_export(api,"rm_native_call_arm");
    origin=(RmCallOriginFn)cb_export(api,"rm_native_call_origin");
    invoke=(RmGuestCallExFn)cb_export(api,"rm_native_guest_call_ex");
    invoke_fp=(RmGuestCallFpExFn)cb_export(api,"rm_native_guest_call_fp_ex");
    set_f32=(RmF32SetFn)cb_export(api,"rm_native_call_f32_set");
    RmHudAddFn add=(RmHudAddFn)cb_export(api,"rm_native_hud_add");
    if(!arm||!bind_fn||!origin||!invoke||!invoke_fp||!set_f32||!add)return -1;
    uint32_t signature;
    if(api->guest_read_u32(api,0x1950d20+0x2f8,&signature)||signature!=0x4ab670)return -1;
    host=api;
    base_arm=api->guest_alloc(api,sizeof image);
    if(!base_arm)return -1;
    for(unsigned i=0;i<sizeof reloc/sizeof reloc[0];i++){
        uint32_t word;
        memcpy(&word,image+reloc[i],4);
        word+=base_arm;
        memcpy(image+reloc[i],&word,4);
    }
    for(unsigned i=0;i<svc_count;i++){
        uint32_t ptr=bind_guest(service,(void *)(uintptr_t)i,0);
        if(!ptr)return -1;
        memcpy(image+imports[i],&ptr,4);
    }
    for(unsigned i=0;i<sizeof image;i+=4096){
        unsigned n=sizeof image-i;
        if(api->guest_write_bytes(api,base_arm+i,image+i,n>4096?4096:n))return -1;
    }
    slot=base_arm+ENTRY_cb_relink_v1;
    stub=bind_guest(combat_cb,NULL,0);
    if(!stub)return -1;
    if(api->guest_write_u32(api,slot+4,stub))return -1;
    int h;
    uint32_t target;
    if(api->hook_add_addr(api,0x6a3164,RM_HOOK_AROUND,0,phial_time,NULL,0,&h))return -1;
    if(!api->guest_read_u32(api,0x1950d20+0x474,&target)&&target==0x4a309c &&
       !api->hook_add_addr(api,target,RM_HOOK_AROUND,0,pressure,NULL,0,&h)&&
       !api->guest_write_u32(api,slot+8,1))pressure_bound=1;
    api->log(api,1,"standalone ARM combat loaded");
    if(setup_hud(api,add))return -1;
    if(api->event_add(api,"host.frame",0,frame_arm,NULL,&h))return -1;
    if(cb_init_efx(api) && api->guest_write_u32(api,slot+32,1)){
        cb_free_efx(api);
        api->log(api,2,"[rise-cb] EFX capability write failed, GU fallback");
    }
    return 0;
}
RM_NATIVE_EXPORT void rmod_shutdown(void){
    if(!host)return;
    cb_free_efx(host);
    if(filedata)host->asset_free(filedata);
    for(unsigned i=1;i<=nt;i++)if(tex[i].handle)host->ui_texture_destroy(tex[i].handle);
    if(viewport)host->guest_free(host,viewport);
    // The host removes its managed vtable patches and releases guest storage
    // at shutdown. Never recycle executable memory under a live detour.
    host=NULL;
}
