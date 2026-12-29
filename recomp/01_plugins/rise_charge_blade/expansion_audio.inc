/* Expansion media are isolated from the regular blade, CPP and spinning axe. */
#ifdef CB_EXPANSION_MOUNTS
#include "expansion_sound.h"
static struct BladeSoundBank ex_bank = {
    .archive_path = "arc/forge/rise_cb_expansion_audio",
    .request_path = "sound/se/forge/rise_cb_exp/snd_exp",
};
static struct ExpansionVoice {
    Word actor, manager, bank;
    unsigned channel;
    float pos[4];
} ex_voices[2];

static void ex_sustain(Word actor, Word manager, Word bank, unsigned layer, bool on)
{
    struct ExpansionVoice *v = &ex_voices[layer];
    Word owner = (Word)(uintptr_t)v;
    if (v->actor && (!on || actor != v->actor || bank != v->bank || manager != v->manager)) {
        if (manager && manager == v->manager)
            queue_blade_sound_owned(manager,v->channel,v->actor,v->bank,
                EX_SOUND_CHARGE_STOP+layer,v->pos,owner);
        v->actor = 0;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1,"[rise-cb] expansion loop %u off",layer);
#endif
    }
    if (!on || !actor || !manager || !bank) return;
    for (unsigned i=0;i<3;++i) v->pos[i]=FIELD(float,actor,0x40+4*i);
    v->pos[1]+=80.f;
    if (v->actor) return;
    v->actor=actor;
    v->bank=bank;
    v->manager=manager;
    v->channel=FIELD(uint8_t,actor,0x111a) ? 13 : 12;
    queue_blade_sound_owned(manager,v->channel,actor,bank,EX_SOUND_CHARGE+layer,v->pos,owner);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] expansion loop %u on %u F%.1f",layer,ex.mot,(double)FIELD(float,actor,MAIN_FRAME));
#endif
}

static void ex_sound(Word actor, Word manager, Word bank, unsigned value)
{
    unsigned channel = FIELD(uint8_t,actor,0x111a) ? 13 : 12;
    play_positioned_blade_sound(manager,channel,actor,bank,value);
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1,"[rise-cb] expansion sound %u slot %u F%.1f",value,
        current_blade_slot(actor),(double)FIELD(float,actor,MAIN_FRAME));
#endif
}

static bool expansion_source_audio(Word actor,unsigned mot,float frame,float last)
{
    Word manager=FIELD(Word,base,0x1896f5c);
    Word bank=actor ? weapon_sound_request(&ex_bank) : 0;
    if (bank && FIELD(Word,bank,0x68)!=EX_SOUND_COUNT) bank=0;
    bool winding=(mot==641 && frame>=24.f) || mot==642;
    ex_sustain(actor,manager,bank,0,winding || (mot==643 && frame<70.f) ||
        (mot==644 && frame<50.f) || (mot==659 && frame>=9.f && frame<130.f));
    ex_sustain(actor,manager,bank,1,actor && (winding || mot==645) && expansion_red(actor));
    if (!actor || !manager || !bank) return false;
    if (clash_flash.actor==actor && clash_flash.cue) {
        clash_flash.cue=false;
        ex_sound(actor,manager,bank,EX_SOUND_CLASH);
        ex_sound(actor,manager,bank,EX_SOUND_CLASH+1);
    }
    if (!mot) return true;
    /* A debit may land on the exact tick of a loop boundary or release.
       Keep the cursor on the action instance, independent of the MOT clock. */
    while (ex.sounded<ex.spent)
        ex_sound(actor,manager,bank,EX_SOUND_BOTTLE+ex.sounded++);
    static const struct { uint16_t mot; uint8_t frame, first, variants; } keys[] = {
        {641,12,EX_SOUND_DRAW,1},{641,15,EX_SOUND_LOCK,1},{641,24,EX_SOUND_PRIME,3},
        {641,39,EX_SOUND_LATCH,1},{641,50,EX_SOUND_PULSE,1},
        {643,0,EX_SOUND_STRIKE,1},{643,0,EX_SOUND_STRIKE+1,1},{643,7,EX_SOUND_IMPACT,1},
        {643,11,EX_SOUND_RELEASE,1},{643,11,EX_SOUND_RELEASE+1,1},
        {644,0,EX_SOUND_QUICK,2},{644,0,EX_SOUND_QUICK_CORE,1},
        {644,10,EX_SOUND_RELEASE,1},{644,11,EX_SOUND_RELEASE+1,1},{644,19,EX_SOUND_IMPACT,1},
        {631,53,EX_SOUND_FOLLOW,1},{631,84,EX_SOUND_FOLLOW_END,1},{631,84,EX_SOUND_FOLLOW_END+1,1},
        {659,9,EX_SOUND_PRIME,3},
        {657,27,EX_SOUND_FULL_START,2},{657,27,EX_SOUND_FULL_EDGE,2},{657,28,EX_SOUND_FULL_CORE,1},
        {657,57,EX_SOUND_IMPACT,1},{657,58,EX_SOUND_FULL_LOAD,1},{657,63,EX_SOUND_DRAW,1},
        {657,68,EX_SOUND_LATCH,1},{657,68,EX_SOUND_FULL_CHARGE,1},{657,71,EX_SOUND_LOCK,1},
        {EX_FULL_MOVE,2,EX_SOUND_FULL_FALL,1},{EX_FULL_MOVE,22,EX_SOUND_FULL_CRACK,2},
        {EX_FULL_MOVE,28,EX_SOUND_FULL_SLAM,2},{EX_FULL_MOVE,33,EX_SOUND_IMPACT,1},{EX_FULL_MOVE,35,EX_SOUND_LOCK,1},
        {657,85,EX_SOUND_DRAW,1},{657,88,EX_SOUND_FULL_FALL,1},{657,93,EX_SOUND_FULL_CRACK,2},
        /* Both slam variants peak 5-6 frames after onset. Align with the F104 release. */
        {657,99,EX_SOUND_FULL_SLAM,2},{657,104,EX_SOUND_IMPACT,1},{657,106,EX_SOUND_LOCK,1},
    };
    static uint8_t history[EX_SOUND_COUNT];
    for (unsigned i=0;i<sizeof(keys)/sizeof(*keys);++i) {
        if (keys[i].mot!=(mot==658 ? 657 : mot) || last>=keys[i].frame || frame<keys[i].frame) continue;
        unsigned first=keys[i].first;
        unsigned id=keys[i].variants==1 ? first : choose_blade_request(first,keys[i].variants,&history[first]);
        ex_sound(actor,manager,bank,id);
    }
    return true;
}
#endif
