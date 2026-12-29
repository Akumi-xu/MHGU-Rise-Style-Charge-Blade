/* Read the hunter's logical buttons after GU maps the physical pad. A second
 * consumer can see a hold but cannot replay the same leading edge. */
static struct {
    Word actor, physical, new_physical, idle_weapon;
    unsigned serial;
    uint16_t held, pressed;
    uint8_t area;
    bool used, blocked;
} cb_sample;

static void cb_sample_ground(Word actor, Word buttons, Word presses)
{
    ++cb_sample.serial;
    cb_sample.actor = actor;
    cb_sample.area = FIELD(uint8_t, actor, ROLL_AREA);
    cb_sample.physical = buttons;
    cb_sample.new_physical = presses;
    cb_sample.held = FIELD(uint16_t, actor, HUNTER_HELD);
    cb_sample.pressed = FIELD(uint16_t, actor, HUNTER_PRESSED);
    cb_sample.used = cb_sample.blocked = false;
}

static bool cb_ground_sample_valid(Word actor)
{
    return actor == cb_sample.actor && cb_sample.area == FIELD(uint8_t,actor,ROLL_AREA);
}

static unsigned cb_ground_press(Word actor)
{
    if (!cb_ground_sample_valid(actor) || cb_sample.used) return 0;
    cb_sample.used = true;
    return cb_sample.pressed & FIELD(uint16_t, actor, HUNTER_PRESSED);
}

/* Cmd 31 passes its direction through GU's real 32:0 guard setup. Only
 * the immediately accepted raise can consume it. Recoil, a new area,
 * another move or a delayed guard must not turn from the old input. */
static struct {
    Word actor;
    unsigned serial;
    uint8_t area;
    struct BladeEntryTurn turn;
} cb_guard_entry;

static void cb_keep_guard_turn(Word actor,struct BladeEntryTurn turn)
{
    cb_guard_entry.actor = 0;
    if (turn.delta && is_action(actor,32,0) && cb_ground_sample_valid(actor))
        cb_guard_entry = (__typeof__(cb_guard_entry)){actor,cb_sample.serial,cb_sample.area,turn};
}

static void cb_enter_guard(Word actor,const struct CbFsmEdge *edge)
{
    struct BladeEntryTurn turn = cb_route_turn(actor,edge);
    request_action(actor,32,0);
    cb_keep_guard_turn(actor,turn);
}

static struct BladeEntryTurn cb_take_guard_turn(Word actor,bool raise)
{
    bool take = raise && cb_guard_entry.actor == actor && cb_ground_sample_valid(actor) &&
        cb_sample.area == cb_guard_entry.area && cb_sample.serial - cb_guard_entry.serial <= 1;
    cb_guard_entry.actor = 0;
    return take ? cb_guard_entry.turn : (struct BladeEntryTurn){0};
}

/* The command is committed before GU binds 16:85 or 16:102 and asks
 * for 32:0. Carry that one direction across the action change. It must
 * not be consumed by an ordinary raise or a later silkbind. */
static struct {
    Word actor;
    unsigned serial, skill;
    uint8_t area;
    struct BladeEntryTurn turn;
} cb_silk_entry;

static void cb_keep_silk_turn(Word actor, unsigned skill, struct BladeEntryTurn turn)
{
    cb_silk_entry.actor = 0;
    if (turn.delta && cb_ground_sample_valid(actor))
        cb_silk_entry = (__typeof__(cb_silk_entry)){actor,cb_sample.serial,skill,cb_sample.area,turn};
}

static struct BladeEntryTurn cb_take_silk_turn(Word actor, unsigned skill)
{
    bool take = actor == cb_silk_entry.actor && skill == cb_silk_entry.skill &&
        cb_ground_sample_valid(actor) && cb_sample.area == cb_silk_entry.area &&
        cb_sample.serial - cb_silk_entry.serial <= 1;
    cb_silk_entry.actor = 0;
    return take ? cb_silk_entry.turn : (struct BladeEntryTurn){0};
}

/* Swap Evade has its own directional selector. A second B from sword
 * Swap Evade or deflection first visits an empty bridge to 246. Ready
 * Stance uses 4618 to select 246 or 3993 by the current weapon form.
 * Retain a short flick on neutral, but a later held direction wins. */
static uint16_t cb_evade_heading(Word actor,const struct CbFsmEdge *e,uint16_t reserved)
{
    if (!e || e->cmd != 24 || FIELD(uint16_t,actor,STICK_MAGNITUDE) < 50) return reserved;
    unsigned dest = e->to;
    if (dest == 245 || dest == 246 || dest == 3993 || dest == 3994 ||
        ((dest == 459 || dest == 2948) && cb_route(dest,CB_FSM_AUTO,-1,246)) ||
        (dest == 4618 && cb_route(dest,CB_FSM_AUTO,-1,3993)) ||
        ((dest == 2934 || dest == 4658) && cb_edge(dest,CB_FSM_STICK,12)))
        return action_input_heading(actor);
    return reserved;
}

static void cb_evade(Word actor,const struct CbFsmEdge *e,uint16_t reserved)
{
    /* Bare terrain landings go straight to a facing forward roll. */
    bool front = e && e->cmd == 24 && (e->to == 245 || e->to == 3994);
    reserved = cb_evade_heading(actor,e,reserved);
    if (front && can_rise_roll(actor)) {
        prepare_rise_roll(actor,e->turn ? reserved : FIELD(uint16_t,actor,HEADING),false);
        request_action(actor,1,6);
    } else request_rise_roll(actor,reserved);
}

static uint16_t cb_sword_node;
static struct BladeEntryTurn cb_slide_turn;
static unsigned cb_slide_cut;

static uint16_t cb_sword_origin(enum SwordMove move)
{
    static const uint16_t source[SWORD_MOVE_COUNT] = {
        [SWORD_VERTICAL]=4048, [SWORD_UP]=4184, [SWORD_UP_FROM_LOAD]=4188,
        [SWORD_ROUND]=4206, [SWORD_RUSH]=4068, [SWORD_SHIELD]=4159,
        [SWORD_SLIDE_FORWARD]=4166, [SWORD_SLIDE_BACK]=4170,
        [SWORD_SLIDE_LEFT]=4178, [SWORD_SLIDE_RIGHT]=4182,
        [SWORD_CHARGE_CUE]=282, [SWORD_CHARGE_START]=4052, [SWORD_CHARGE_HOLD]=4053,
        [SWORD_DOUBLE]=4054, [SWORD_SHORT]=4055,
        [SWORD_ELEMENT_ROUND]=4210, [SWORD_PRESSURE]=4196,
        [SWORD_TO_SHIELD]=4050, [SWORD_TO_CHARGE]=4160, [SWORD_TO_ROUND]=4056,
        [SWORD_TO_VERTICAL]=4336,
    };
    return source[move];
}

/* 101/102/103, 104/106/107, 108/109 and the approach clips
 * first present F1. The charge hold (105) really starts at F0. */
static bool cb_sword_first_pose(enum SwordMove move)
{
    return move <= SWORD_SHIELD || move == SWORD_CHARGE_CUE || move == SWORD_CHARGE_START ||
        move == SWORD_DOUBLE || move == SWORD_SHORT || move == SWORD_UP_FROM_LOAD ||
        move >= SWORD_TO_SHIELD;
}

static int cb_slide_cmd(enum SwordMove move)
{
    static const int cmd[] = {80,81,79,78};
    return move >= SWORD_SLIDE_FORWARD && move <= SWORD_SLIDE_RIGHT ?
        cmd[move - SWORD_SLIDE_FORWARD] : -1;
}

/* These are the only sword targets whose carriers we own here. Guard, axe,
 * loading, release and silkbinds keep their own resource/condition checks. */
static enum SwordMove cb_sword_target(unsigned to)
{
    switch (to) {
    case 279: return SWORD_VERTICAL;
    case 280: return SWORD_CHARGE_START;
    case 282: return SWORD_CHARGE_CUE;
    case 283: return SWORD_RUSH;
    case 288: return SWORD_SHIELD;
    case 289: return SWORD_SLIDE_FORWARD;
    case 290: return SWORD_SLIDE_BACK;
    case 291: return SWORD_SLIDE_LEFT;
    case 292: return SWORD_SLIDE_RIGHT;
    case 293: return SWORD_UP;
    case 295: return SWORD_ROUND;
    case 4052: return SWORD_CHARGE_START;
    case 4053: return SWORD_CHARGE_HOLD;
    case 4054: return SWORD_DOUBLE;
    case 4055: return SWORD_SHORT;
    case 4050: case 4070: return SWORD_TO_SHIELD;
    case 4056: return SWORD_TO_ROUND;
    case 4336: return SWORD_TO_VERTICAL;
    case 4160: case 4185: return SWORD_TO_CHARGE;
    default: return SWORD_MOVE_COUNT;
    }
}

/* A true zero on an authored bridge is a continuous splice. Distinguish it
 * from a caller asking the legacy pose adapter to choose its default. */
enum { CB_SPLICE = 0xffff };
static unsigned cb_blend(const struct CbFsmEdge *edge)
{
    return edge->blend ? edge->blend : CB_SPLICE;
}

static bool cb_field_roll_exit(Word actor, float frame);
