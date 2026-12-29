#pragma once
#define CB_LINK_TAG 0x43420104u
#define CB_UNHANDLED 0xffffffffu
enum { CB_GAIN=1, CB_TIER, CB_LOAD, CB_OVER, CB_AXE, CB_AUTO, CB_TICK, CB_RAY, CB_TRACK };
enum { CB_SCENE_DRAW = 0x53465831u, CB_SCENE_CHARGE = 1, CB_SCENE_PIN, CB_SCENE_WIRE, CB_SCENE_TETHER, CB_SCENE_BURST,
       CB_SCENE_PHIAL, CB_SCENE_SHELL, CB_SCENE_SPARK, CB_SCENE_WHEEL, CB_SCENE_STANCE,
       CB_SCENE_STEAM, CB_SCENE_POWER, CB_SCENE_PROGRAM, CB_SCENE_TRAVEL, CB_SCENE_DETACH, CB_SCENE_AUGMENT, CB_SCENE_CONNECT, CB_SCENE_ASCEND };
/* A valid phial with a busy birth frame keeps its original clock. */
#define CB_SCENE_DEFERRED 2u
enum { CB_CUE_GUARD, CB_CUE_EDGE, CB_CUE_AXLE=CB_CUE_EDGE+6, CB_CUE_HEAT, CB_CUE_SHIELD,
       CB_CUE_CHARGE, CB_CUE_CONNECT, CB_CUE_SUPPORT, CB_CUE_SHIELD_FLASH, CB_CUE_BLADE_CHARGE, CB_CUE_SAW_START, CB_CUES };
enum { CB_BAND_BUILD, CB_BAND_AXE, CB_BAND_AED, CB_BAND_SAED, CB_BAND_DASH,
       CB_BAND_SHIELD, CB_BAND_BLADE, CB_BAND_OUTPUT, CB_BANDS };
typedef struct {
    uint32_t kind, seed, variant;
    float age, scale, center[3], attach[3];
} CbSceneRequest;
/* Private payload after the original scene message. The base player and
   the host API never need to interpret the weapon pose. */
typedef struct {
    CbSceneRequest scene;
    float axis[3][3]; /* equipment X, Y and Z in GU world space */
} CbWeaponRequest;
/* Private pair for two additive layers at one bracer socket. With
 * CB_ASC_PAIRED set on 701, attach[] is {glow seed low16, high16, age}. */
/* The 468 bit applies to 561/562 only, outside the 17..20 stock field. */
enum { CB_ASC_PAIRED=0x10000u, CB_ASC_MOBILE=0x200000u };
enum { CB_RIM_DRAW=0x53465832u };
enum { CBX_RED_SHIELD,CBX_CHARGE_RED,CBX_CHARGE_ORANGE,CBX_PRESSURE_RED,CBX_RIMS };
typedef struct { uint32_t model; float age,release; uint32_t track; } CbRimRequest;
#ifdef CB_TRACE_SCENE
enum { CB_AUDIT_DRAW=0x53465833u, CB_AUDIT_SHELL, CB_AUDIT_RIM };
typedef struct {
    uint32_t skipped,accepted,blocked,water,lens,masked,glints,deferred;
} CbEffectAudit;
#endif
