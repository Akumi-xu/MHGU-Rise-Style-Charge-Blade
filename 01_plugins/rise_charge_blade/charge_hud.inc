/* Only the native hud14_chargeAx nodes use these image IDs. */
enum {
    CB_HUD_SWORD = 0x5422, CB_HUD_SHIELD, CB_HUD_AXE,
    CB_HUD_ACTIVE = 1 << 0, CB_HUD_SWORD_ON = 1 << 1, CB_HUD_SHIELD_ON = 1 << 2,
    CB_HUD_AXE_ON = 1 << 3,
    CB_HUD_IMAGE_ID = 0x100, CB_HUD_SET_RECT = 0xa4fb58, CB_HUD_SHIFT = 49,
    STOCK_HUD_IMAGE = 1, STOCK_HUD_ALTERNATE_IMAGE = 4,
};

static Word cb_hud_state;
static Word (*native_cb_hud_sprite)(Word, Word, Word);
static void (*native_cb_hud_matrix)(Word, const float *);

static void update_cb_hud(Word actor)
{
    Word state = 0;
    if (actor && native_cb_hud_sprite && native_cb_hud_matrix) {
        state = CB_HUD_ACTIVE;
        if (sword_buff_active(actor)) state |= CB_HUD_SWORD_ON;
        if (FIELD(Word, actor, SHIELD_CHARGE) == RED_SHIELD && FIELD(float, actor, SHIELD_TIME) > 0.f)
            state |= CB_HUD_SHIELD_ON;
        if (saw_buff_active(actor)) state |= CB_HUD_AXE_ON;
    }
    __atomic_store_n(&cb_hud_state, state, __ATOMIC_RELEASE);
}

static bool is_cb_gauge_node(Word node)
{
    Word owner = FIELD(Word, node, 0x78);
    /* Use the resource's image table to recognize the patched hud14 only. */
    return owner && FIELD(Word, owner, 0x64) && call(0xb80fd0, owner, CB_HUD_SWORD, 0, 0);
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
    if (id < CB_HUD_SWORD || id > CB_HUD_AXE) {
        if (state && is_stock_cb_image(id) && is_legacy_cb_shield(node) && is_cb_gauge_node(node)) return 0;
        return native_cb_hud_sprite(node, context, blend);
    }
    if (!state) return 0;

    unsigned icon = id - CB_HUD_SWORD;
    unsigned cell = 2 * icon + !!(state & (CB_HUD_SWORD_ON << icon));
    /* Matches the atlas cell layout in build_charge_hud.py. */
    float x = (float)(cell % 5 * 48 + 2), y = (float)(cell / 5 * 48 + 2);
    float rect[] = {x, y, x + 44.f, y + 44.f};
    void (*set_rect)(Word, const float *) = (void (*)(Word, const float *))(uintptr_t)(base + CB_HUD_SET_RECT);
    set_rect(node, rect);
    return native_cb_hud_sprite(node, context, blend);
}

static void draw_cb_hud_matrix(Word context, const float *matrix)
{
    /* f_c4fc9c passes the uGUITexture matrix at node+0x10. */
    Word caller = (Word)(uintptr_t)__builtin_return_address(0);
    Word node = (Word)(uintptr_t)matrix - 0x10;
    if (caller == base + 0xa4fd14 && __atomic_load_n(&cb_hud_state, __ATOMIC_ACQUIRE) &&
        is_stock_cb_image(FIELD(Word, node, CB_HUD_IMAGE_ID)) && !is_legacy_cb_shield(node) &&
        is_cb_gauge_node(node)) {
        _Alignas(16) float shifted[16];
        for (unsigned i = 0; i < 16; ++i) shifted[i] = matrix[i];
        for (unsigned i = 0; i < 3; ++i) shifted[12 + i] += matrix[i] * CB_HUD_SHIFT;
        native_cb_hud_matrix(context, shifted);
        return;
    }
    native_cb_hud_matrix(context, matrix);
}

static void install_cb_hud(void)
{
    /* Leave the outer uGUITexture draw hook available for the native sharpness mod. */
    if (!morph_weapon_entry(0xa4feb4, 0xe92d4ff0, 0xe24dd014) ||
        !morph_weapon_entry(0xa4eb9c, 0xe92d48f0, 0xe28db010) ||
        !morph_weapon_entry(CB_HUD_SET_RECT, 0xe92d4010, 0xe1a04000) ||
        !morph_weapon_entry(0xb80fd0, 0xe5903064, 0xe3a00000))
        return;
    forge_hook_create((void *)(uintptr_t)(base + 0xa4feb4), (void *)draw_cb_hud_sprite,
        (void **)&native_cb_hud_sprite);
    forge_hook_create((void *)(uintptr_t)(base + 0xa4eb9c), (void *)draw_cb_hud_matrix,
        (void **)&native_cb_hud_matrix);
}
