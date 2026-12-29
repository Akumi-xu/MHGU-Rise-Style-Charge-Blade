/* Anchor the Ascendance strip to the native hud14 shield draw request. */
#define RISE_CB_METER 1
enum {
    CB_HUD_IMAGE_ID = 0x100, CB_HUD_ACTIVE = 1u << 24,
    CB_HUD_STEADY = 32, CB_HUD_WARNING = 33, CB_HUD_LOW_TICKS = 300,
    STOCK_HUD_IMAGE = 1, STOCK_HUD_ALTERNATE_IMAGE = 4,
};

static Word cb_bottle_hud;
static Word cb_hud_state, cb_hud_requested, cb_hud_ready, cb_hud_phials;

/* The HUD follows the same reservation and committed debit as the attack.
   Bits 0..2 = phial count, bit 3 = actual payment, high byte = flash. */
static Word phial_selection(Word actor)
{
    if (!expansion_bound(actor) || !ex.spent || ex.spent>5) return 0;
    if (ex.mot==641 || ex.mot==642) {
        if (!expansion_red(actor)) return 0;
        unsigned count=expansion_count(actor);
        if (count>ex.spent) count=ex.spent;
        unsigned flash=ex.jet_left>0.f ? (unsigned)(ex.jet_left*20.f) : 0;
        return count ? (count | (flash<<24)) : 0;
    }
    if (ex.mot==643) {
        float frame=FIELD(float,actor,MAIN_FRAME);
        if (frame>=0.f && frame<14.f)
            return ex.spent | 8u | ((unsigned)(255.f*(14.f-frame)/14.f)<<24);
    }
    return 0;
}
static void (*native_cb_hud_matrix)(Word, const float *);
static Word (*native_cb_hud_sprite)(Word, Word, Word);

static void update_cb_hud(Word actor)
{
    static Word previous_actor;
    static float age[3];
    static bool was_on[3];
    Word state = 0;
    if (actor && native_cb_hud_sprite && native_cb_hud_matrix) {
        state = CB_HUD_ACTIVE;
        float shield = FIELD(float, actor, SHIELD_TIME);
        bool on[] = {sword_buff_active(actor),
            FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && shield > 0.f, saw_buff_active(actor)};
        float remaining[] = {sword_buff_left, shield, 0.f};
        for (unsigned i = 0; i < 3; ++i) {
            if (on[i]) {
                if (!was_on[i] || previous_actor != actor) age[i] = 0.f;
                /* FOCUS runs for 15 source frames. TIMEUP cycles every 30.
                   The saw has no countdown and ends on morph or sheathe. */
                unsigned cell = CB_HUD_STEADY;
                if (age[i] < 30.f) cell = 1 + (unsigned)(age[i] * .5f);
                else if (i != 2 && remaining[i] <= CB_HUD_LOW_TICKS)
                    cell = CB_HUD_WARNING + (unsigned)((CB_HUD_LOW_TICKS - remaining[i]) * .5f) % 30;
                state |= cell << (8 * i);
                if (age[i] < 30.f) age[i] += cb_passive_step(actor);
            }
            was_on[i] = on[i];
        }
    }
    previous_actor = state ? actor : 0;
    /* Publish stock, charge and capacity together. Never read the hunter
       from the ImGui callback, including on the ten-phial expiry frame. */
    Word bottles=0;
    if (state) {
        unsigned cap=expansion_capacity(actor), stock=expansion_count(actor);
        if (cap<5 || cap>10) cap=5;
        if (stock>cap) stock=cap;
        unsigned over=over_count(actor), energy=FIELD(Word,actor,SWORD_GAUGE);
        unsigned pulse=over && recovery.over_flash>0.f ? (unsigned)recovery.over_flash : 0;
        bottles=cap | (stock<<4) | ((over>stock ? stock : over)<<8) |
            (pulse<<12) | ((energy>100 ? 100 : energy)<<16);
    }
    __atomic_store_n(&cb_bottle_hud,bottles,__ATOMIC_RELEASE);
    __atomic_store_n(&cb_hud_phials, state ? phial_selection(actor) : 0, __ATOMIC_RELEASE);
    __atomic_store_n(&cb_hud_state, state, __ATOMIC_RELEASE);
    if (!state) __atomic_store_n(&cb_hud_requested, 0, __ATOMIC_RELEASE);
}

static bool is_cb_gauge_node(Word node)
{
    Word owner = FIELD(Word, node, 0x78);
    /* rGUI paths start with a three-letter language directory. */
    return owner && FIELD(Word, owner, 0x64) && FIELD(uint8_t, owner, 12) == 'G' &&
        wire_path_matches(owner + 3, "/GUI/01_quest/hud/hud14_chargeAx");
}

static bool is_legacy_cb_shield(Word node)
{
    float x = FIELD(float, node, 0x10c), y = FIELD(float, node, 0x110);
    float width = FIELD(float, node, 0x114) - x;
    float height = FIELD(float, node, 0x118) - y;
    return width == height && (width == 32.f || width == 16.f) &&
        (y == 240.f || y == 120.f || y == 368.f || y == 184.f);
}

static bool is_stock_cb_image(unsigned id)
{
    /* GU resolves the ported HUD's frame substitutions to image 1. */
    return id == STOCK_HUD_IMAGE || id == STOCK_HUD_ALTERNATE_IMAGE;
}

static Word draw_cb_hud_sprite(Word node, Word context, Word blend)
{
    unsigned id = FIELD(Word, node, CB_HUD_IMAGE_ID);
    Word state = __atomic_load_n(&cb_hud_state, __ATOMIC_ACQUIRE);
    if (state && __atomic_load_n(&cb_hud_ready, __ATOMIC_ACQUIRE) &&
        is_stock_cb_image(id) && is_cb_gauge_node(node)) {
        /* The replacement strip also owns the bottle and charge outlines. */
        if (!is_legacy_cb_shield(node)) return 0;
        /* Record the stock shield origin in 1280x720 design units. */
        int x = (int)FIELD(float, node, 0x40), y = (int)FIELD(float, node, 0x44);
        Word origin = ((Word)(uint16_t)y << 16) | (uint16_t)x;
        __atomic_store_n(&cb_hud_requested, origin, __ATOMIC_RELEASE);
        return 0;
    }
    return native_cb_hud_sprite(node, context, blend);
}

/* The GU bottle scene also submits quads directly via the matrix path,
   bypassing the shield sprite call. Cull just those stock quads using a
   temporary transform. Leave the native layout untouched for fallback. */
static void draw_cb_hud_matrix(Word context, const float *matrix)
{
    Word caller=(Word)(uintptr_t)__builtin_return_address(0);
    Word node=(Word)(uintptr_t)matrix-0x10;
    if (caller==base+0xa4fd14 && __atomic_load_n(&cb_hud_state,__ATOMIC_ACQUIRE) &&
        __atomic_load_n(&cb_hud_ready,__ATOMIC_ACQUIRE) &&
        is_stock_cb_image(FIELD(Word,node,CB_HUD_IMAGE_ID)) &&
        !is_legacy_cb_shield(node) && is_cb_gauge_node(node)) {
        _Alignas(16) float hidden[16];
        for (unsigned i=0;i<16;++i) hidden[i]=matrix[i];
        for (unsigned i=0;i<3;++i) hidden[12+i]-=matrix[i]*2048.f;
        native_cb_hud_matrix(context,hidden);
        return;
    }
    native_cb_hud_matrix(context,matrix);
}

static void install_cb_hud(void)
{
    /* Leave the outer uGUITexture draw hook available for the native sharpness mod. */
    if (!morph_weapon_entry(0xa4feb4, 0xe92d4ff0, 0xe24dd014) ||
        !morph_weapon_entry(0xa4eb9c, 0xe92d48f0, 0xe28db010))
        return;
    forge_hook_create((void *)(uintptr_t)(base + 0xa4feb4), (void *)draw_cb_hud_sprite,
        (void **)&native_cb_hud_sprite);
    forge_hook_create((void *)(uintptr_t)(base + 0xa4eb9c), (void *)draw_cb_hud_matrix,
        (void **)&native_cb_hud_matrix);
}
