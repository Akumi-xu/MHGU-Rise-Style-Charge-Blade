static void draw_phial_selection(void *draw, TextureRef atlas, float x, float y, float k)
{
    Word marks=__atomic_load_n(&cb_hud_phials,__ATOMIC_ACQUIRE);
    unsigned count=marks&7, pulse=marks>>24;
    bool paid=(marks&8)!=0;
    const float *uv=cb_select_uv;
    for (unsigned i=0; i<count; ++i) {
        float cx=x+(100.f+16.f*i)*k;
        unsigned flash=paid || i+1==count ? pulse : 0;
        unsigned alpha=paid ? pulse : 212u+flash/6;
        float w=(8.6f+flash*.008f)*k, h=(23.f+flash*.028f)*k;
        Word tint=flash>130 ? 0xfff4df : 0xffac95;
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
    static const float center[] = {17.f,43.f,73.f};
    Word bottles=__atomic_load_n(&cb_bottle_hud,__ATOMIC_ACQUIRE);
    unsigned capacity=bottles&15, stock=(bottles>>4)&15, over=(bottles>>8)&15;
    unsigned pulse=(bottles>>12)&15, energy=bottles>>16;
    Word tint=energy>=46 ? 0xff4138ffu : 0xff29ecffu;
    for (unsigned i=0;i<capacity;++i) {
        float cx=x+(100.f+16.f*i)*k;
        Vec2 tl={cx-11.55f*k,y-18.9f*k},br={cx+11.55f*k,y+18.9f*k};
        const float *uv=cb_bottle_uv[i<stock];
        ImDrawList_AddImage(draw,atlas,tl,br,(Vec2){uv[0],uv[1]},(Vec2){uv[2],uv[3]},0xffffffffu);
        if (energy>=30 || (pulse && i<over)) {
            Word color=energy>=30 ? tint : (pulse*24u<<24)|0x006cffffu;
            for (unsigned layer=3;layer>=2;--layer) {
                uv=cb_bottle_uv[layer];
                ImDrawList_AddImage(draw,atlas,tl,br,(Vec2){uv[0],uv[1]},(Vec2){uv[2],uv[3]},color);
            }
        }
        if (i<over) {
            uv=cb_over_uv;
            ImDrawList_AddImage(draw,atlas,(Vec2){cx-8*k,y-28*k},(Vec2){cx+8*k,y+13.6f*k},
                (Vec2){uv[0],uv[1]},(Vec2){uv[2],uv[3]},0xffffffffu);
        }
    }
    draw_phial_selection(draw,atlas,x,y,k);
    Word timer=__atomic_load_n(&boost_icon,__ATOMIC_ACQUIRE);
    if (timer) {
        /* Twin gold chevrons below the shield. The phial ring stays independent. */
        float bx=x+43.f*k, by=y+26.f*k;
        Word gold=timer<=300 && (timer/15)%2 ? 0xff5086bb : 0xff44dfff;
        ImDrawList_AddCircleFilled(draw,(Vec2){bx,by},12.f*k,0xe51b120c,24);
        for (int row=0;row<2;row++) for (int j=-6;j<=6;j++) {
            float dx=bx+j*k,dy=by+(row*6-7+(j<0?-j:j)*.65f)*k;
            ImDrawList_AddRectFilled(draw,(Vec2){dx-k,dy},(Vec2){dx+k,dy+3*k},gold,0.f,0);
        }
    }
    unsigned meter = __atomic_load_n(&expansion_meter, __ATOMIC_ACQUIRE);
    if (meter) {
        unsigned index = meter & 255, energy = index - 1, cap = capacity;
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
        float cx=x+center[i]*k;
        /* Each pair shares its source pivot. Only the active layer grows
           on activation. A low timer fades it back toward the idle icon. */
        unsigned alpha=cell>=CB_HUD_WARNING ? cb_timeup[cell-CB_HUD_WARNING] : 255;
        for (unsigned active=0; active<=1; ++active) {
            if (active ? !cell : cell && alpha==255) continue;
            float zoom=active && cell<CB_HUD_STEADY ? 1.f+.012f*(16-cell) : 1.f;
            float h=17.4f*k*zoom, w=i ? h : .75f*h;
            const float *uv=cb_icon_uv[2*i+active];
            Word opacity=active ? alpha : 255;
            ImDrawList_AddImage(draw,atlas,(Vec2){cx-w,y-h},(Vec2){cx+w,y+h},
                (Vec2){uv[0],uv[1]},(Vec2){uv[2],uv[3]},0xffffffu|(opacity<<24));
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
