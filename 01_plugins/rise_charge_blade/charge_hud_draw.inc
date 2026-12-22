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

static void draw_phial_selection(void *draw, TextureRef atlas, float x, float y, float k)
{
    Word marks=__atomic_load_n(&cb_hud_phials,__ATOMIC_ACQUIRE);
    unsigned count=marks&7, pulse=marks>>24;
    bool paid=(marks&8)!=0;
    const float *uv=cb_select_uv;
    for (unsigned i=0; i<count; ++i) {
        float cx=x+(101.f+16.f*i)*k;
        unsigned flash=paid || i+1==count ? pulse : 0;
        unsigned alpha=paid ? pulse : 212u+flash/6;
        float w=(8.6f+flash*.008f)*k, h=(23.f+flash*.028f)*k;
        Word tint=flash>130 ? 0xedffff : 0x54d6ff;
        ImDrawList_AddImage(draw,atlas,(Vec2){cx-w,y-h},(Vec2){cx+w,y+h},
            (Vec2){uv[0],uv[1]},(Vec2){uv[2],uv[3]},(alpha<<24)|tint);
        ImDrawList_AddRectFilled(draw,(Vec2){cx-3.f*k,y-3.f*k},(Vec2){cx+3.f*k,y+6.f*k},
            ((paid ? pulse : 170u+flash/3)<<24)|tint,1.f*k,0);
    }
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
    draw_phial_selection(draw,atlas,x,y,k);
    unsigned meter = __atomic_load_n(&expansion_meter, __ATOMIC_ACQUIRE);
    if (meter) {
        unsigned index = meter & 255, energy = index - 1, cap = (meter >> 8) & 255;
        Word alpha = meter & 0xff000000u;
        Word tint = alpha | (energy < 30 ? 0xf3f6ff : energy < 46 ? 0x36d5ff : 0x424aff);
        float cx = x + (117.f + 16.f*cap)*k, u = .68f*k;
        const float *rim = cb_auto_uv[0], *fill = cb_auto_uv[index];
        ImDrawList_AddCircleFilled(draw,(Vec2){cx,y},17.f*u,alpha|0x141110,32);
        ImDrawList_AddImage(draw, atlas, (Vec2){cx-16*u,y-16*u}, (Vec2){cx+16*u,y+16*u},
            (Vec2){fill[0],fill[1]}, (Vec2){fill[2],fill[3]}, tint);
        /* The pointer on the left puts the circle centre at (36,28). */
        ImDrawList_AddImage(draw, atlas, (Vec2){cx-36*u,y-28*u}, (Vec2){cx+24*u,y+24*u},
            (Vec2){rim[0],rim[1]}, (Vec2){rim[2],rim[3]}, tint);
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
