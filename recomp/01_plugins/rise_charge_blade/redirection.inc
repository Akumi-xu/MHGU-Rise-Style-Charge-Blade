#include "redirection_recovery.h"
/* Sunbreak EquipSkill_210 Lv2: F0 through F16 and a 50% wire gauge refund. */
enum { REDIRECTION_LAST_FRAME = 16 };
typedef Word (*HunterHitPacket)(Word, Word, Word, Word, Word, Word);
static HunterHitPacket original_redirection_hit, original_redirection_special_hit;
static Word (*original_hunter_capsule)(Word,Word,Word);

static bool monster_attack_owner(Word attack)
{
    return FIELD(uint8_t,attack,0x10)==1 || FIELD(uint8_t,attack,0x6e)==1;
}

/* CAXE 126: the native per-attack test copies the local hunter's capsule to
   its stack. Only widen that copy for a counterable enemy attack. The queue,
   invulnerability, repeat-hit list and contact test remain owned by GU. */
static Word upswing_capsule(Word manager, Word attack, Word actor)
{
    if (!actor || actor!=axe_actor || axe_move!=AXE_UP || !attack || !manager ||
        !expansion_counter(actor,FIELD(float,actor,MAIN_FRAME)) || !monster_attack_owner(attack) ||
        FIELD(uint8_t,actor,0x31e0) || FIELD(int16_t,attack,0x38)<0 ||
        FIELD(uint8_t,attack,0x3a)==65 || !hunter_evade_type(FIELD(uint8_t,attack,0x3a)))
        return original_hunter_capsule(manager,attack,actor);
    Word index=FIELD(Word,actor,0x3260);
    if (index>255 || FIELD(uint8_t,manager,0x1c+index*32)!=2)
        return original_hunter_capsule(manager,attack,actor);
    Word shape=manager+0x1c+index*32;
    float radius=FIELD(float,shape,4);
    if (!(radius>0.f && radius<=150.f)) return original_hunter_capsule(manager,attack,actor);
    FIELD(float,shape,4)=radius*5.f;
    Word result=original_hunter_capsule(manager,attack,actor);
    FIELD(float,shape,4)=radius;
#ifdef RISE_CB_TRACE_FEEDBACK
    if (clash.actor==actor)
        forge_log(1,"[rise-cb] upswing capsule %u radius %.1f -> %.1f restored %.1f",
            index,(double)radius,(double)(radius*5.f),(double)FIELD(float,shape,4));
#endif
    return result;
}

static void redirection_recover_bug(Word actor)
{
    if (book_session.actor != actor) return;
    unsigned selected=refund_redirection_bug(book_session.remaining,book_session.duration,WIREBUG_COUNT);
    if(selected==WIREBUG_COUNT)return;
    forge_log(1, "[rise-cb] Redirection wirebug %u recast remaining %.1f",
        selected, (double)book_session.remaining[selected]);
}

static void redirection_on_contact(Word actor, bool monster)
{
    if (!hunter_contact_can_evade(actor, FIELD(uint8_t, actor, 0x3216)) || !combat_active(actor)) return;

    if (scroll_auto_evade) {
        if (scroll_evade_invulnerable(actor)) FIELD(uint8_t, actor, 0x31e0) = 0;
        return;
    }
    if (!monster) return;

    float frame = FIELD(float, actor, MAIN_FRAME);
    if (!(frame >= 0.f && frame < REDIRECTION_LAST_FRAME + 1.f)) {
        forge_log(1, "[rise-cb] Redirection contact at %.3f outside window", (double)frame);
        return;
    }
    if (!begin_scroll_evade(actor, true)) return;
    FIELD(uint8_t, actor, 0x31e0) = 0;
    redirection_recover_bug(actor);
    forge_log(1, "[rise-cb] Redirection Lv2 contact at %.3f, automatic evade slot %u",
        (double)frame, scroll_slot);
}

static Word redirection_hit_packet(HunterHitPacket native, Word manager, Word attack,
    Word actor, Word d, Word e, Word f)
{
    bool clash = attack && actor && expansion_counter(actor, FIELD(float, actor, MAIN_FRAME));
    if (!clash && (!attack || !scroll_bound(actor) || (scroll_pose >= SCROLL_EVADE_SWORD && !scroll_auto_evade) ||
        scroll_redirection_area != FIELD(uint8_t, actor, ROLL_AREA)))
        return native(manager, attack, actor, d, e, f);
    unsigned before = FIELD(uint8_t, actor, 0x31e8);
    bool monster = monster_attack_owner(attack);
    Word result = native(manager, attack, actor, d, e, f);
    /* These native helpers enqueue a hunter collision before damage is processed.
       The changed ring cursor ties the packet to this attack. */
    if (before != FIELD(uint8_t, actor, 0x31e8)) {
        if (clash && monster) expansion_contact(actor,attack);
        else if (scroll_bound(actor)) redirection_on_contact(actor, monster);
    }
    return result;
}

static Word redirection_hit(Word manager, Word attack, Word actor, Word d, Word e, Word f)
{
    return redirection_hit_packet(original_redirection_hit, manager, attack, actor, d, e, f);
}

static Word redirection_special_hit(Word manager, Word attack, Word actor, Word d, Word e, Word f)
{
    return redirection_hit_packet(original_redirection_special_hit, manager, attack, actor, d, e, f);
}

static void install_scroll_redirection(void)
{
    if (morph_weapon_entry(0x178b00, 0xe92d4ff0, 0xe24dd004))
        forge_hook_create((void *)(uintptr_t)(base + 0x178b00), (void *)redirection_hit,
            (void **)&original_redirection_hit);
    if (morph_weapon_entry(0x175ff4, 0xe92d4ff0, 0xe24dd004))
        forge_hook_create((void *)(uintptr_t)(base + 0x175ff4), (void *)redirection_special_hit,
            (void **)&original_redirection_special_hit);
    if (original_redirection_hit && original_redirection_special_hit &&
        morph_weapon_entry(0x16bb38,0xe92d4ff0,0xe28db01c))
        forge_hook_create((void *)(uintptr_t)(base+0x16bb38),(void *)upswing_capsule,
            (void **)&original_hunter_capsule);
}
