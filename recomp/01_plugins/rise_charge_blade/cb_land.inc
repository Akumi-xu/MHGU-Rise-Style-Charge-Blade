/* Landing is an observed GU contact. These selectors may only choose
 * the transition and pose AFTER it. No duration predicts a floor. */
static const struct CbFsmEdge *cb_terrain_land(bool sword, bool drop, bool large, bool moving)
{
    unsigned check = sword ? (drop ? 528 : 552) : (drop ? 4110 : 4090);
    unsigned big = sword ? (drop ? 527 : 563) : (drop ? 4109 : 4093);
    const struct CbFsmEdge *height = large ? cb_route(check,CB_FSM_OTHER,-1,big) :
        cb_edge(check,CB_FSM_AUTO,-1);
    if (!height) return 0;
    return moving ? cb_edge(height->to,CB_FSM_STICK,sword ? 2 : 3) :
                    cb_edge(height->to,CB_FSM_AUTO,-1);
}

/* Field 166/169 start CountJumpTimer at 60/120. Main 165 continues
 * that clock. The drawn ledge states above instead use 60/60. */
static const struct CbFsmEdge *cb_fall_land(float frames, bool moving)
{
    const struct CbFsmEdge *size = frames >= 119.999f ? cb_route(168,CB_FSM_OTHER,-1,1920) :
        frames >= 59.999f ? cb_route(168,CB_FSM_OTHER,-1,1893) : cb_edge(168,CB_FSM_AUTO,-1);
    if (!size) return 0;
    return moving ? cb_edge(size->to,CB_FSM_STICK,2) : cb_edge(size->to,CB_FSM_AUTO,-1);
}

/* End tests have authored precedence. In particular 54 must win over 38,
 * and an empty SAED at the end of its attack has already entered the loop. */
static const struct CbFsmEdge *cb_air_release_land(bool super, bool stocked, bool loop,
    bool early, float frame)
{
    if (loop) {
        if (super) return stocked ? cb_route(4350,CB_FSM_OTHER,-1,4351) :
                                    cb_route(4353,CB_FSM_OTHER,-1,4367);
        return stocked ? cb_route(4600,CB_FSM_OTHER,-1,4601) :
                         cb_route(4342,CB_FSM_OTHER,-1,4343);
    }
    unsigned check = super ? (stocked ? 4357 : 4354) : (stocked ? 4602 : 4344);
    unsigned count;
    const struct CbFsmEdge *e = cb_fsm_find(check,&count);
    for (unsigned i=0; i<count; ++i) {
        const struct CbFsmEdge *cut = e+i;
        if (cut->kind == CB_FSM_END) {
            if (frame < cut->cut) continue;
        } else if (cut->kind != CB_FSM_AUTO) continue;
        if (!super && stocked && early)
            return cb_route(cut->to,CB_FSM_OTHER,-1,4340);
        return cut->to == 4343 || cut->to == 4363 || cut->to == 4366 ?
            cut : cb_edge(cut->to,CB_FSM_AUTO,-1);
    }
    return 0;
}

/* Preserve per-source order (notably 4106 vs 4102, and 535 vs 559).
 * The caller supplies a mask of actual commands accepted at their own
 * pre-input windows. Cmd 78..81 are kept distinct until dispatch. */
enum AirLanding { AIR_SWORD_LAND, AIR_AXE_LAND, AIR_RELEASE_LAND, LEDGE_SWORD_LAND, LEDGE_AXE_LAND, DASH_AXE_LAND };
enum AirFollow { AIR_EVADE, AIR_MORPH, AIR_LOAD, AIR_COMBO, AIR_X, AIR_A,
    AIR_RUSH, AIR_GUARD, AIR_ADVANCING_ED, AIR_ART, AIR_NONE };

static int cb_land_cmd(enum AirFollow move, bool sword, int slide, unsigned art)
{
    switch (move) {
    case AIR_EVADE: return 24;
    case AIR_MORPH: return sword ? 6 : 8;
    case AIR_LOAD: return 5;
    case AIR_COMBO: return 4;
    case AIR_X: return 2;
    case AIR_A: return slide >= 0 ? slide : 1;
    case AIR_RUSH: return 61;
    case AIR_GUARD: return 31;
    case AIR_ADVANCING_ED: return 80;
    case AIR_ART: return art == SCROLL_ART_SLOT ? 196 : art < 2 ? (int)(37+art) : -1;
    default: return -1;
    }
}

static const struct CbFsmEdge *cb_land_pick(unsigned node, unsigned candidates, float frame,
    bool sword, int slide, unsigned art, enum AirFollow *chosen)
{
    unsigned n;
    const struct CbFsmEdge *edges = cb_fsm_find(node,&n);
    *chosen = AIR_NONE;
    if (!candidates) return 0;
    for (unsigned i=0; i<n; ++i) {
        const struct CbFsmEdge *e = edges+i;
        if (e->kind != CB_FSM_CMD || !cb_due(e,frame)) continue;
        for (unsigned j=0; j<AIR_NONE; ++j) {
            if (!(candidates & (1u<<j)) || e->cmd != cb_land_cmd(j,sword,slide,art)) continue;
            *chosen = j;
            return e;
        }
    }
    return 0;
}
