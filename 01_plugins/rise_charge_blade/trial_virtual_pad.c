
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdint.h>
typedef struct {
 uint32_t api; void (*log)(const char *, ...); bool (*setting)(const char *, char *, size_t);
 const char *module_dir, *port_version;
} MhguHost;
typedef struct {const char* name; void (*shutdown)(void);} MhguModule;
static SDL_Joystick *stick;
static SDL_JoystickID id;
static int last=-1;
static void SDLCALL update(void *u) {
 if (!stick) return;
 FILE *f=fopen("cbpad.txt","rb");
 if(!f)return;
 int n=0; int ok=fscanf(f,"%d",&n);fclose(f);
 if(ok!=1||n==last)return;
 last=n;
 SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, n&1);
 SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, (n&2)?32767:-32768);
 SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFTY, (n&4)?-32768:0);
 SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_NORTH, n&8);
 SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_EAST, n&16);
 SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_WEST, n&32);
 SDL_SetJoystickVirtualButton(stick, SDL_GAMEPAD_BUTTON_SOUTH, n&64);
}
__declspec(dllexport) const uint32_t mhgu_engine_module_api=1;
__declspec(dllexport) bool mhgu_engine_module_entry(const MhguHost *h,MhguModule *m){
 if(h->api!=1)return false;
 SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
 if(!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) return false;
 SDL_VirtualJoystickDesc d;SDL_INIT_INTERFACE(&d);
 d.type=SDL_JOYSTICK_TYPE_GAMEPAD;d.naxes=6;d.nbuttons=15;d.Update=update;d.name="CBisolated";
 id=SDL_AttachVirtualJoystick(&d);stick=SDL_OpenJoystick(id);
 if(!stick){h->log("[pad] %s",SDL_GetError());return false;}
 SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER,-32768);
 SDL_SetJoystickVirtualAxis(stick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,-32768);
 m->name="CBisolated";m->shutdown=0;return true;
}
