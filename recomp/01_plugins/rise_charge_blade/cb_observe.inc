/* Diagnostic only. Upper case is the post-update sample, except E at
 * landing input. Lower case g (ground), b (native buffer), a (art),
 * f (field), w (wirefall), h (recovery), k (silkbind entry or stance follow-up) put the selected command in
 * the buttons column. t records fresh presses before the recovery test,
 * r records restored edges, d a test-only discarded edge. j records
 * eligible physical pad bits at GU's first idle or Raise after a hit.
 * q records GU's rejected old Raise request, with action in the node column. */
static void obs_line(Word actor, char kind, unsigned node, unsigned buttons, float frame)
{
    if (!actor || FIELD(float,actor,0x1c) <= 0.f) return;
    static const char hex[]="0123456789abcdef";
    char text[64]="CB27 ";
    unsigned pos=5;
    text[pos++]=kind;
    unsigned values[]={FIELD(uint16_t,actor,ACTION_GROUP),FIELD(uint16_t,actor,ACTION_NO),
        FIELD(uint16_t,actor,MAIN_MOTION), (unsigned)(frame*10.f+.5f), node,
        buttons,FIELD(uint8_t,actor,LOADED_PHIALS),FIELD(uint16_t,actor,STICK_MAGNITUDE),
        (unsigned)(FIELD(float,actor,0x1c)*100.f+.5f)};
    for(unsigned i=0;i<sizeof(values)/sizeof(values[0]);++i) {
        text[pos++]=' ';
        for(int j=12;j>=0;j-=4) text[pos++]=hex[(values[i]>>j)&15u];
    }
    text[pos]=0;
    forge_log(1,text);
}
static void obs_tick(Word a)
{
    unsigned group=FIELD(uint16_t,a,ACTION_GROUP), n=0;
    char tag='?';
    if (group==64) { tag='F'; n=cb_tail.actor==a ? cb_tail.node : 0; }
    else if (cb_kan_bound(a)) { tag='K'; n=cb_kan.node; }
    else if (ledge_bound(a)) { tag='V'; n=ledge_node; }
    else if (airdash_bound(a)) {
        tag=airdash_phase>=AIRDASH_LAND ? 'D' : 'A';
        n=airdash_phase>=AIRDASH_LAND ? airdash_land_node : (unsigned)airdash_phase;
    } else if (dash_bound(a)) {
        tag=wiredash.phase==DASH_LAND?'J':'W';
        n=cb_wire_source();
    } else if (air_follow_bound(a)) {
        tag='T'; n=air_phase;
    } else if (expansion_bound(a)) {
        tag='L'; n=ex.mot;
    } else if (roll_draw_bound(a)) {
        tag='P'; n=roll_draw==ROLL_DRAW_AXE?4074:roll_draw==ROLL_DRAW_SWORD?4073:2;
    } else if (load_bound(a)) {
        tag='B'; n=cb_load_origin(load_phase,load_action);
    } else if (sword_active(a)) {
        tag='S'; n=cb_sword_node;
    } else if (axe_active(a)) {
        tag='X'; n=cb_axe_node;
    } else if (rise_roll_bound(a)) {
        const struct RollFollowWindows *win=roll_follow_windows(a);
        tag='R'; n=win ? win->node : 0;
    } else if (has_drawn_walk(a)) {
        tag='M'; n=drawn_walk.node;
    } else if (field_gait_bound(a)) {
        tag='G'; n=cb_roll_run_node(field_gait.source);
        if (!n) n=cb_idle_node(a);
    } else if (ordinary_guard_bound(a)) tag='H';
    else if (morph_active(a)) tag='C';
    else if (hopper_actor==a && is_action(a,16,LIMIT_BREAK_ACTION)) tag='U';
    else if (group==1 && FIELD(uint16_t,a,ACTION_NO)==0) { tag='I'; n=cb_idle_node(a); }
    obs_line(a,tag,n,FIELD(uint16_t,a,HUNTER_PRESSED),FIELD(float,a,MAIN_FRAME));
}
