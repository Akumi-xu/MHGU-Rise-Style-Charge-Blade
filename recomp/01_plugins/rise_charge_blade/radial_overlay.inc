static void draw_radial_text(void *draw, void *font, const char *label, Vec2 center,
    float size, float width, Word color)
{
    Vec2 extent = ImFont_CalcTextSizeA(font, size, 4096.f, 0.f, label, 0, 0);
    if (extent.x > width) {
        float ratio = width / extent.x;
        size *= ratio;
        extent.x *= ratio;
    }
    ImDrawList_AddText_FontPtr(draw, font, size, (Vec2){center.x - extent.x * .5f, center.y - size * .5f},
        color, label, 0, 0.f, 0);
}

static Vec2 wheel_offset(Vec2 origin, Vec2 delta, float scale)
{
    return (Vec2){origin.x + delta.x * scale, origin.y + delta.y * scale};
}

static void wheel_sprite(void *draw, TextureRef texture, unsigned index, Vec2 at, float size, Word white)
{
    const float *uv = wheel_art[index];
    float ratio = (uv[2]-uv[0])*SCROLL_WIDTH / ((uv[3]-uv[1])*SCROLL_HEIGHT);
    float w = size * .5f, h = w;
    if (ratio > 1.f) h /= ratio;
    else w *= ratio;
    ImDrawList_AddImage(draw, texture, (Vec2){at.x-w, at.y-h}, (Vec2){at.x+w, at.y+h},
        (Vec2){uv[0], uv[1]}, (Vec2){uv[2], uv[3]}, white);
}

static void draw_radial(void *draw, void *font, const Viewport *view)
{
    if ((!radial.open && !radial.fading_out && radial.feedback_time <= 0.f) || !scroll_texture) return;
    float scale = view->size.y / 1080.f;
    if (view->size.x / 1920.f < scale) scale = view->size.x / 1920.f;
    Vec2 origin = {view->pos.x + (view->size.x - 1920.f * scale) * .5f,
                   view->pos.y + view->size.y - 1080.f * scale};
    Vec2 center = wheel_offset(origin, wheel_anchors[0], scale);
    Vec2 pad = wheel_offset(origin, wheel_anchors[1], scale);
    TextureRef texture = ImTextureData_GetTexRef(scroll_texture);
    const char *caption = radial.feedback_time > 0.f ? radial.feedback : 0;
    if (radial.open || radial.fading_out) {
        unsigned frame = (unsigned)radial.transition;
        const Vec2 *track = wheel_transition[radial.fading_out];
        Vec2 key = track[frame], next = track[frame < 7 ? frame + 1 : 7];
        float fraction = radial.transition - frame;
        float opacity = key.y + (next.y - key.y) * fraction;
        Word alpha = (Word)(255.f * opacity) << 24, white = alpha | 0xffffff;
        float ring_scale = scale * (key.x + (next.x - key.x) * fraction);
        static const char *const pages[] = {"快捷栏1", "快捷栏2", "快捷栏3", "快捷栏4"};
        float hw = wheel_sizes[0].x * scale * .5f, hh = wheel_sizes[0].y * scale * .5f;
        for (unsigned i = 0; i < RADIAL_PAGES; ++i) {
            Vec2 p = wheel_offset(pad, wheel_pages[i], scale);
            bool active = i == radial.page;
            const float *uv = wheel_bar_uv[active];
            ImDrawList_AddImage(draw, texture, (Vec2){p.x-hw,p.y-hh}, (Vec2){p.x+hw,p.y+hh},
                (Vec2){uv[0],uv[1]}, (Vec2){uv[2],uv[3]}, white);
            draw_radial_text(draw,font,pages[i],p,27.f*scale,hw*1.8f,white);
        }
        wheel_sprite(draw,texture,WHEEL_PAD,pad,45.f*scale,white);
        wheel_sprite(draw,texture,WHEEL_ZR,wheel_offset(pad,wheel_zr[0],scale),36.f*scale,white);
        wheel_sprite(draw,texture,WHEEL_NEXT,wheel_offset(pad,wheel_zr[1],scale),24.f*scale,white);
        ImDrawList_AddCircleFilled(draw,center,wheel_sizes[2].x*.5f*ring_scale,((Word)(30.f*opacity)<<24)|0x797979,48);
        wheel_sprite(draw,texture,WHEEL_STICK,center,46.f*ring_scale,white);
        for (unsigned i = 0; i < RADIAL_SLOTS; ++i) {
            Vec2 p = wheel_offset(center,wheel_slots[i],ring_scale);
            bool selected = radial.selected == i;
            float radius = wheel_sizes[1].x * (selected ? .59f : .5f) * ring_scale;
            ImDrawList_AddCircleFilled(draw,p,radius+2.f*ring_scale,alpha|0x1c1c1c,8);
            ImDrawList_AddCircleFilled(draw,p,radius,alpha|(selected ? 0x8be0ff : 0x9e9e9e),8);
            ImDrawList_AddCircleFilled(draw,p,radius-2.f*ring_scale,alpha|0x3a3a3a,8);
            const struct RadialItem *item = radial_catalog_item(current_radial_item(i));
            if (!item->id) continue;
            if (!draw_gu_item(draw,item,p,radius*1.8f,alpha))
                draw_radial_text(draw,font,item->name,p,radius*.8f,radius*1.7f,white);
            unsigned count = radial.counts[i];
            if (!radial.available[i]) wheel_sprite(draw,texture,WHEEL_CROSS,p,radius*2.f,white);
            if (count) {
                if (count > 99) count = 99;
                char digits[] = {'0'+count/10,'0'+count%10,0};
                const char *label = unlimited_whetstone(item->id) ? "∞" : digits+(count<10);
                Vec2 q = {p.x+radius*.73f,p.y+radius*.65f};
                draw_radial_text(draw,font,label,(Vec2){q.x+ring_scale,q.y+ring_scale},18.f*ring_scale,32.f*ring_scale,alpha);
                draw_radial_text(draw,font,label,q,18.f*ring_scale,32.f*ring_scale,white);
            }
            if (selected && radial.open && !caption) caption = item->name;
        }
    }
    if (caption) {
        Vec2 p = {center.x,center.y+43.f*scale};
        ImDrawList_AddRectFilled(draw,(Vec2){p.x-86.f*scale,p.y-15.f*scale},
            (Vec2){p.x+86.f*scale,p.y+15.f*scale},0xdf141414,4.f*scale,0);
        draw_radial_text(draw,font,caption,p,24.f*scale,162.f*scale,0xffffffff);
    }
}
