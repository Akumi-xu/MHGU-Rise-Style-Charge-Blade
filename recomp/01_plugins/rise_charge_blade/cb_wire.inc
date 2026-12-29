/* Bound once per actual landing. Source slots are resolved before GU
 * allocates a private motion ID. The shared travel module has no CB table. */
static struct WireLandMotion cb_wire_land;

/* An input block can occur between two GU weapon updates. Discard
 * uncommitted choices only, preserving the motion and its contact clock. */
static void cb_drop_wire_inputs(Word actor)
{
    if (wiredash.actor == actor) {
        wiredash.attack = wiredash.follow = wiredash.pending_wire = 0;
        wiredash.evade = wiredash.pending_swap = false;
    }
    if (field_gait.actor == actor) {
        field_gait.join_wire = 0;
        field_gait.join_draw = 0;
        field_gait.join_repeat = false;
    }
    if (cb_field_pending.actor == actor) cb_field_pending.actor = 0;
    if (scroll_pair_actor == actor) {
        scroll_pair_actor = 0;
        scroll_idle_art = NO_ART_SLOT;
    }
    if (scroll_actor == actor) {
        scroll_commands = 0;
        scroll_link = (struct InputLink){0};
        scroll_art_slot = NO_ART_SLOT;
        scroll_wiredash = SCROLL_NO_DASH;
    }
    cb_wire_request.remaining = 0.f;
}

static const struct CbFsmEdge *cb_wire_reverse;

static unsigned cb_wire_land_node(enum WireLanding landing, unsigned slot)
{
    static const uint16_t nodes[] = {
        1890,1892,1894,1895,1921,1919,1918,1898,1916,1915,1914
    };
    static const uint16_t continuations[] = {
        1917,1913,1912,1907,1908,1909,1906,1905,1904,1899,1900,1901
    };
    if (landing < WIRE_SLIDE_RUN) return nodes[landing];
    return slot >= 331 && slot <= 342 ? continuations[slot-331] : 0;
}

static void cb_bind_wire_land(enum WireLanding landing, unsigned slot)
{
    unsigned node = cb_wire_land_node(landing,slot);
    cb_wire_land = wire_land_motions[landing];
    cb_wire_reverse = cb_edge(node,CB_FSM_STICK,25);
    const struct CbFsmEdge *draw = cb_command(node,21);
    const struct CbFsmEdge *wire = cb_command(node,37);
    const struct CbFsmEdge *swap = cb_command(node,196);
    const struct CbFsmEdge *roll = cb_command(node,24);
    const struct CbFsmEdge *move = cb_edge(node,CB_FSM_STICK,cb_wire_land.run ? 1 : 2);
    /* All installed land nodes share the X and weapon draw window. */
    if (draw) {
        cb_wire_land.draw = draw->begin;
        cb_wire_land.draw_pre = draw->pre;
    }
    if (wire) {
        cb_wire_land.wire = wire->begin;
        cb_wire_land.wire_pre = wire->pre;
    }
    if (swap) cb_wire_land.swap_pre = swap->pre;
    cb_wire_land.roll = roll ? roll->begin : 0;
    cb_wire_land.roll_pre = roll ? roll->pre : 0;
    if (move) {
        if (move->begin && move->begin == move->end) cb_wire_land.pivot = move->begin;
        else cb_wire_land.move = move->begin;
    }
    /* Keep Radiant's immediate re-push after medium touchdown. */
    if (landing == WIRE_MIDDLE_WAIT) cb_wire_land.move = cb_edge(1895,CB_FSM_STICK,1)->begin;
}

/* 1127/1128/1125 use Cmd 2 for X during an airborne forward cast. */
static unsigned cb_wire_air_node(const struct WirePullMotion *pull)
{
    static const uint16_t cast[2][3][3] = {
        {{1163,1164,1161},{1165,1166,1168},{1120,1119,1122}},
        {{1064,1065,1067},{1127,1128,1125},{1114,1115,1117}},
    };
    unsigned slot = extended_source[wiredash.slot];
    if (wiredash.phase == DASH_HANG) return slot == WIRE_HANG_START ? 669 : 670;
    if (wiredash.phase == DASH_EVADE) return 452;
    if (wiredash.phase == DASH_DROP) return slot == WIRE_HANG_RELEASE ? 672 : 673;
    unsigned phase = wiredash.phase == DASH_FALL ? 2 : slot == pull->start ? 0 : 1;
    return cast[wiredash.airborne][wiredash.kind][phase];
}

/* The two MOT55 loops do not have the same X/axe order or opening
 * frames. The fall after an ordinary release has a similar priority swap.
 * Test priority on the live node after all eligible keys have been sampled. */
static unsigned cb_wire_pick(unsigned node,float frame,unsigned buffered)
{
    unsigned n;
    const struct CbFsmEdge *e = cb_fsm_find(node,&n);
    for (unsigned i=0;i<n;++i,++e) {
        if (e->kind != CB_FSM_CMD || !cb_due(e,frame)) continue;
        if (e->cmd == 22 && (buffered & WIRE_FOLLOW_AXE)) return AIR_SHEATHED_AXE_ACTION;
        if ((e->cmd == 21 || e->cmd == 2) && (buffered & WIRE_FOLLOW_SWORD)) return AIR_SWORD_SLASH;
    }
    return 0;
}

static unsigned cb_wirefall_node(bool ground, bool loop)
{
    return ground ? (loop ? 1079 : 1077) : (loop ? 1073 : 1069);
}

/* This edge is only asked for after GU reports real contact. The shared
 * travel clock supplies the grade, and the current stick chooses the foot. */
static const struct CbFsmEdge *cb_wirefall_land(unsigned node,bool heavy,bool moving)
{
    const struct CbFsmEdge *contact = cb_route(node,CB_FSM_OTHER,-1,475);
    if (!contact) return 0;
    const struct CbFsmEdge *size = cb_route(contact->to,CB_FSM_OTHER,-1,heavy ? 1920 : 1893);
    if (!size) return 0;
    return moving ? cb_edge(size->to,CB_FSM_STICK,2) : cb_edge(size->to,CB_FSM_AUTO,-1);
}

static unsigned cb_wire_source(void)
{
    if (wiredash.phase == DASH_WIREFALL_FLIGHT || wiredash.phase == DASH_WIREFALL_LOOP)
        return cb_wirefall_node(wiredash.ground_wirefall,wiredash.phase == DASH_WIREFALL_LOOP);
    if (wiredash.phase == DASH_WIREFALL_CAST) return wiredash.ground_wirefall ? 1078 : 1072;
    if (wiredash.phase == DASH_CAST) return 0;
    if (wiredash.phase == DASH_LAND)
        return cb_wire_land_node(wiredash.landing,extended_source[wiredash.slot]);
    return cb_wire_air_node(&wire_pull_motions[wiredash.airborne][wiredash.kind]);
}

static bool cb_wire_route(Word actor,unsigned kind,bool early)
{
    if (kind > DASH_AIM) return false;
    unsigned node;
    if (dash_bound(actor)) node = cb_wire_source();
    else if (scroll_sheathed(actor)) node = cb_scroll_node;
    else if (FIELD(uint8_t,actor,PHYSICS_MODE) == 2) {
        /* Native ledges keep their own wall/step physics and transfer to
         * the common airborne wire actions after clearing the lip. */
        node = cb_jump_node(FIELD(uint16_t,actor,ACTION_NO));
    } else if (scroll_idle(actor)) {
        node = cb_roll_run_bound(actor) ? cb_roll_run_node(field_gait.source) : 0;
        if (node != 33 && node != 34) node = cb_idle_node(actor);
    } else return false;
    const struct CbFsmEdge *e = cb_command(node,37+kind);
    float frame = FIELD(float,actor,MAIN_FRAME);
    return early ? cb_open(e,frame) : cb_due(e,frame);
}

/* Remember the stick separately for weapon and X. A physical shared-R
 * chord is one axe request, even at a node that checks plain X first. */
static unsigned cb_wire_draw(Word actor,unsigned node,float frame,unsigned pressed,unsigned *buffer)
{
    const struct CbFsmEdge *x = cb_command(node,21);
    if (!x) x = cb_command(node,2);
    bool axe = sheathed_axe_pressed(pressed);
    if (axe && cb_open(cb_command(node,22),frame)) {
        *buffer |= WIRE_FOLLOW_AXE;
        wiredash.wirefall_weapon_yaw = input_heading(actor);
    }
    if ((pressed & PAD_X) && (!axe || !shared_weapon_r) && cb_open(x,frame)) {
        *buffer |= WIRE_FOLLOW_SWORD;
        wiredash.wirefall_sword_yaw = input_heading(actor);
    }
    return cb_wire_pick(node,frame,*buffer);
}

static bool cb_launch_wire_attack(Word actor,unsigned action,bool recovery)
{
    uint16_t yaw = action == AIR_SWORD_SLASH ? wiredash.wirefall_sword_yaw : wiredash.wirefall_weapon_yaw;
    if (FIELD(uint16_t,actor,STICK_MAGNITUDE) >= 50) yaw = input_heading(actor);
    uint16_t from = FIELD(uint16_t,actor,HEADING), target = FIELD(uint16_t,actor,ADVANCE_TARGET_HEADING);
    float gravity = FIELD(float,actor,GRAVITY);
    if (!recovery) FIELD(float,actor,GRAVITY) = -1.5f;
    face_heading(actor,yaw);
    if (start_air_follow_from(actor,action,false,true)) {
        wiredash.actor = 0;
        return true;
    }
    face_heading(actor,from);
    FIELD(uint16_t,actor,ADVANCE_TARGET_HEADING) = target;
    FIELD(float,actor,GRAVITY) = gravity;
    return false;
}
