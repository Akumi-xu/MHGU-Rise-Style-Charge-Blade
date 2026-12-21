/* Sunbreak GUI layers are front-to-back in c_axe. Draw them back-to-front. */
static void cb_icon_layer(void *draw, TextureRef atlas, Vec2 center, float scale,
                          unsigned index, unsigned alpha, const float *focus)
{
    const float *uv = cb_icon_uv[index];
    if (focus) alpha = (unsigned)focus[2];
    if (!alpha) return;
    float w = (focus ? focus[0] : uv[6]) * scale;
    float h = (focus ? focus[1] : uv[7]) * scale;
    Vec2 p = {center.x + uv[4]*scale - .5f*w, center.y + uv[5]*scale - .5f*h};
    ImDrawList_AddImage(draw, atlas, p, (Vec2){p.x+w,p.y+h},
        (Vec2){uv[0],uv[1]}, (Vec2){uv[2],uv[3]}, 0xffffffu | (alpha << 24));
}

static void cb_draw_meter(void *draw, const Viewport *view, Word origin, Word state)
{
    TextureRef atlas = ImTextureData_GetTexRef(scroll_texture);
    float k = view->size.y / 720.f;
    if (view->size.x < 1280.f*k) k = view->size.x / 1280.f;
    float x = view->pos.x + (view->size.x-1280.f*k)*.5f + (int16_t)origin*k;
    float y = view->pos.y + ((int16_t)(origin>>16) + 14.f)*k;
    static const unsigned start[] = {0,3,7}, effect[] = {0,1,3};
    static const float center[] = {17.f,43.f,73.f};
    unsigned meter = __atomic_load_n(&expansion_meter, __ATOMIC_ACQUIRE);
    if (meter) {
        unsigned seconds = meter;
        float left = x + 261.f*k;
        if (seconds) {
            char label[] = {'0'+seconds/10, '0'+seconds%10, 's', 0};
            void *font = igGetFont();
            Vec2 at = {left, y-8*k};
            if (font) {
                ImDrawList_AddText_FontPtr(draw,font,16*k,(Vec2){at.x+k,at.y+k},0xff101010,label,0,0,0);
                ImDrawList_AddText_FontPtr(draw,font,16*k,at,0xff90e7ff,label,0,0,0);
            }
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        unsigned cell = (state >> (8*i)) & 255;
        Vec2 point = {x + center[i]*k, y};
        float scale = .52f*k;
        unsigned base_icon = start[i];
        cb_icon_layer(draw, atlas, point, scale, base_icon, 255, 0);
        if (!cell) continue;
        unsigned alpha = cell >= CB_HUD_WARNING ? cb_timeup[cell-CB_HUD_WARNING] : 255;
        if (i != 1 || cell > 10)
            cb_icon_layer(draw, atlas, point, scale, base_icon+1, alpha, 0);
        if (cell < CB_HUD_STEADY) {
            cb_icon_layer(draw, atlas, point, scale, base_icon+2, 255, cb_focus[effect[i]][cell-1]);
            if (i == 1)
                cb_icon_layer(draw, atlas, point, scale, base_icon+3, 255, cb_focus[2][cell-1]);
        }
    }
}

EXPORT void forge_onImGuiFreeRender(void)
{
    Word origin = __atomic_exchange_n(&cb_hud_requested, 0, __ATOMIC_ACQ_REL);
    Word state = __atomic_load_n(&cb_hud_state, __ATOMIC_ACQUIRE);
    if (!state && !scroll_hud) return;
    const Viewport *view = igGetMainViewport();
    void *draw = igGetForegroundDrawList_Nil();
    if (!view || !draw || view->size.y < 100.f) {
        __atomic_store_n(&cb_hud_ready, 0, __ATOMIC_RELEASE);
        return;
    }
    load_item_hud_texture();
    __atomic_store_n(&cb_hud_ready, scroll_texture != 0, __ATOMIC_RELEASE);
    if (!scroll_texture) return;
    if (state && origin) cb_draw_meter(draw, view, origin, state);
    if (scroll_hud) {
        void *font = igGetFont();
        if (font) draw_scroll_icon(draw, font, view);
    }
}
