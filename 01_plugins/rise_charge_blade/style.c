#include <stdbool.h>
#include <stdint.h>

typedef uint32_t Word;
typedef Word (*Call)(Word, Word, Word, Word);
typedef struct { uint16_t major, minor, patch; char name[64]; } PluginInitParam;
typedef struct { void *target, *detour, *original, *context; void **cell; bool has_context; } Hook;
extern Word forge_mem_getMainTextAddr(void);
extern Hook forge_hook_create(void *, void *, void **);
extern void forge_log(int, const char *, ...);
extern bool forge_fs_mountSaveData(void);
extern void forge_fs_unmountSaveData(void);
extern bool forge_graphics_isMenuOpen(void);
extern void *fopen(const char *, const char *);
extern Word fread(void *, Word, Word, void *);
extern Word fwrite(const void *, Word, Word, void *);
extern int fclose(void *);

#define EXPORT __attribute__((visibility("default")))
#define FIELD(type, object, offset) (*(type *)(uintptr_t)((object) + (offset)))

enum {
    EQUIP_BOX = 0x1856fe8, PLAYER_MANAGER = 0x1885b58, LOCAL_ACTOR = 0x2772c4,
    PLAYER_RECORD = 0x275a30, EQUIP_RECORD = 0x13c4, WEAPON_KIND = 1236,
    NATIVE_STYLE = 1241, CHARGE_BLADE = 14, CHARGE_BLADE_VTABLE = 0x1750d20,
    MENU_PAD = 0x188c670, PRESSED = 0x6bfc, ACCEPT = 0x2000, SETTINGS = 0x1000,
    SETTINGS_MORPH = 0x800,
    SETTINGS_BOOK_LEFT = 0x100, SETTINGS_BOOK_RIGHT = 0x200,
    STYLE_ROW = 6, STYLE_NODE = 0x4e, GUILD_NODE = 7,
    SETS = 254028, SET_SIZE = 136, SET_COUNT = 40, SET_EQUIPMENT = 42,
    SELECTED_TAG = 98, SET_NATIVE_STYLE = 130, SET_TAG = 135,
    RISE_TAG = 0x4342, RISE_SAW_TAG = 0x5342,
    RISE_SET = 0x43, RISE_SAW_SET = 0x53, WORLD_TAG = 0x574c,
    RISE_PIN_RED = 1, RISE_PIN_BLUE = 4, RISE_BLUE_SAME = 8,
    RISE_MORPH_RED = 16, RISE_MORPH_BLUE = 32,
    RISE_BOOK_FLAGS = RISE_PIN_RED | RISE_PIN_BLUE | RISE_BLUE_SAME | RISE_MORPH_RED | RISE_MORPH_BLUE,
    RISE_SET_PIN_RED = 0x20, RISE_SET_PIN_BLUE = 0x80,
    RISE_BOOK_SET = 0x80, RISE_BOOK_SET_MASK = 0xc0,
    WIREBUG_COUNT = 3,
};

static Word base, style_box, preview_label;
extern void update_rise_control_menu(Word main_text);
#ifdef RISE_LS_ITEMS
extern unsigned ml_ls_item_control(void);
#define rise_control_mode ml_ls_item_control
#else
extern unsigned rise_control_mode(void);
#endif
static unsigned preview_slot;
static bool attempted, installed, pending_choice;
static Call native_open, native_tick, native_description, native_status_large, native_status_small;
static Call native_reset, native_register, native_apply, native_clear, native_swap;
static Call native_preview, native_preview_label;
static const char style_name[] = "崛起风格";
static const char style_help[] = "盾斧专用。可在装备箱切回原版风格。";
static bool book_slide_enabled(Word actor);

static Word call(Word offset, Word a, Word b, Word c, Word d)
{
    return ((Call)(uintptr_t)(base + offset))(a, b, c, d);
}

static Word current_box(void) { return FIELD(Word, base, EQUIP_BOX); }
static Word set_row(Word box, unsigned slot) { return box + SETS + slot * SET_SIZE; }
static Word local_record(void)
{
    Word manager = FIELD(Word, base, PLAYER_MANAGER);
    return manager ? call(PLAYER_RECORD, manager, 0, 0, 0) : 0;
}

static bool is_charge_blade(Word record)
{
    return record && FIELD(uint8_t, record, WEAPON_KIND) == CHARGE_BLADE;
}

static uint16_t current_tag(void)
{
    Word box = current_box();
    return box ? FIELD(uint16_t, set_row(box, 0), SELECTED_TAG) : 0;
}

static bool is_rise_tag(uint16_t tag)
{
    tag &= ~RISE_BOOK_FLAGS;
    return tag == RISE_TAG || tag == RISE_SAW_TAG;
}

static bool rise_tag_selects_saw(uint16_t tag, unsigned book)
{
    bool red = (tag & ~RISE_BOOK_FLAGS) == RISE_SAW_TAG;
    return red != (book && !(tag & RISE_BLUE_SAME));
}

static void select_style(uint16_t selected)
{
    Word box = current_box();
    if (!box) return;
    uint16_t *tag = &FIELD(uint16_t, set_row(box, 0), SELECTED_TAG);
    if (is_rise_tag(selected) && (*tag == 0 || *tag == WORLD_TAG || is_rise_tag(*tag)))
        *tag = selected;
    else if (!selected && is_rise_tag(*tag))
        *tag = 0;
}

static uint16_t set_selected(unsigned slot)
{
    Word box = current_box();
    if (!box || slot >= SET_COUNT) return 0;
    Word row = set_row(box, slot);
    if (FIELD(uint8_t, row, SET_NATIVE_STYLE)) return 0;
    uint8_t tag = FIELD(uint8_t, row, SET_TAG);
    if ((tag & RISE_BOOK_SET_MASK) == RISE_BOOK_SET)
        return (tag & 32 ? RISE_SAW_TAG : RISE_TAG) | (tag & 1) | ((tag & 0x1e) << 1);
    unsigned style = tag & ~(RISE_SET_PIN_RED | RISE_SET_PIN_BLUE);
    if (style != RISE_SET && style != RISE_SAW_SET) return 0;
    return (style << 8) | 0x42 | (tag & RISE_SET_PIN_RED ? RISE_PIN_RED : 0) |
        (tag & RISE_SET_PIN_BLUE ? RISE_PIN_BLUE : 0);
}

static void mark_set(Word row, uint16_t selected)
{
    uint8_t *tag = &FIELD(uint8_t, row, SET_TAG);
    unsigned style = *tag & ~(RISE_SET_PIN_RED | RISE_SET_PIN_BLUE);
    if (is_rise_tag(selected)) {
        unsigned flags = selected & RISE_BOOK_FLAGS;
        *tag = RISE_BOOK_SET | (rise_tag_selects_saw(selected, 0) ? 32 : 0) | (flags & 1) | ((flags & 0x3c) >> 1);
    } else if (style == RISE_SET || style == RISE_SAW_SET || (*tag & RISE_BOOK_SET_MASK) == RISE_BOOK_SET) {
        *tag = 0;
    }
}

static Word reset_box(Word box, Word b, Word c, Word d)
{
    Word result = native_reset(box, b, c, d);
    if (installed && box && box == current_box()) {
        select_style(0);
        for (unsigned slot = 0; slot < SET_COUNT; ++slot)
            mark_set(set_row(box, slot), 0);
    }
    return result;
}

static Word register_set(Word box, Word slot, Word c, Word d)
{
    Word result = native_register(box, slot, c, d);
    if (installed && result == 1 && box == current_box() && slot < SET_COUNT) {
        Word row = set_row(box, slot);
        mark_set(row, FIELD(uint8_t, row, SET_NATIVE_STYLE) == 0 &&
            is_charge_blade(local_record()) ? current_tag() : 0);
    }
    return result;
}

static Word apply_set(Word box, Word slot, Word c, Word d)
{
    bool applies = false;
    uint16_t selected = 0;
    if (installed && box && box == current_box() && slot < SET_COUNT) {
        const uint16_t *ids = &FIELD(uint16_t, set_row(box, slot), SET_EQUIPMENT);
        for (unsigned i = 0; i < 7; ++i) {
            if (ids[i] != UINT16_MAX) {
                Word manager = FIELD(Word, base, PLAYER_MANAGER);
                applies = manager && call(LOCAL_ACTOR, manager, 0, 0, 0);
                break;
            }
        }
        selected = set_selected(slot);
    }
    Word result = native_apply(box, slot, c, d);
    if (applies)
        select_style(is_charge_blade(local_record()) ? selected : 0);
    return result;
}

static Word clear_set(Word box, Word slot, Word c, Word d)
{
    Word result = native_clear(box, slot, c, d);
    if (installed && box == current_box() && slot < SET_COUNT)
        mark_set(set_row(box, slot), 0);
    return result;
}

static Word swap_sets(Word box, Word category, Word left, Word right)
{
    bool tracked = installed && box == current_box() && !category && left < SET_COUNT && right < SET_COUNT;
    uint16_t left_rise = tracked ? set_selected(left) : 0;
    uint16_t right_rise = tracked ? set_selected(right) : 0;
    Word result = native_swap(box, category, left, right);
    if (left_rise || right_rise) {
        mark_set(set_row(box, left), right_rise);
        mark_set(set_row(box, right), left_rise);
    }
    return result;
}

static void set_text(Word ui, Word node, Word part, const char *text)
{
    call(0x56ea08, ui, node, part, (Word)(uintptr_t)text);
}

static void label_current(Word menu)
{
    bool guild = FIELD(Word, menu, 104) == 0;
    uint16_t tag = current_tag();
    bool selected = is_rise_tag(tag);
    call(0x56e530, menu, STYLE_NODE, 1, guild && selected);
    if (!guild || (!selected && tag != WORLD_TAG)) return;
    call(0x56e530, menu, GUILD_NODE, 1, !selected);
    set_text(menu, 0x55, 1, selected ? style_name : "公会风格");
}

static void refresh_list(Word box, bool restore_selection)
{
    Word menu = FIELD(Word, box, 4);
    Word list = FIELD(Word, menu, 88);
    Word cursor = box + 12;
    uint8_t row = FIELD(uint8_t, cursor, 13);
    call(0x54edec, cursor, STYLE_ROW + 1, 1, 0);
    bool selected = FIELD(Word, menu, 104) == 0 && is_rise_tag(current_tag());
    if (restore_selection && selected)
        row = STYLE_ROW;
    else if (restore_selection && row == STYLE_ROW)
        row = 0;  /* The chained World menu maps its extra row to Guild. */
    FIELD(uint8_t, cursor, 13) = row;
    call(0x5c5500, list, STYLE_ROW + 1, 0, 0);
    set_text(menu, STYLE_NODE, 2, style_name);
    label_current(menu);
    call(0x548e24, box, 0, 0, 0);
}

static bool shows_rise(Word record)
{
    return is_charge_blade(record) && record == local_record() &&
        FIELD(uint8_t, record, NATIVE_STYLE) == 0 && is_rise_tag(current_tag());
}

static bool combat_active(Word actor)
{
#ifdef RISE_LS_ITEMS
    extern unsigned ml_ls_item_active(Word actor);
    return actor && ml_ls_item_active(actor);
#else
    if (!installed || !actor || !is_rise_tag(current_tag()) ||
        FIELD(Word, actor, 0) != base + CHARGE_BLADE_VTABLE || FIELD(Word, actor, 0x13c8) != 0)
        return false;
    Word manager = FIELD(Word, base, PLAYER_MANAGER);
    Word equip = FIELD(Word, actor, EQUIP_RECORD);
    return manager && actor == call(LOCAL_ACTOR, manager, 0, 0, 0) && is_charge_blade(equip) &&
        FIELD(uint8_t, equip, NATIVE_STYLE) == 0 && FIELD(int16_t, actor, 0x13d6) > 0;
#endif
}

#include "counter.inc"
#include "books.inc"
#include "redirection.inc"
#ifdef RISE_LS_ITEMS
#include "rise_item_bindings.inc"
#endif
#include "wiredash.inc"
#include "field_slope.inc"
#include "running.inc"
#include "medicine.inc"
#include "radial.inc"
#include "wall_run.inc"
#include "wall_crest.inc"
#ifndef RISE_LS_ITEMS
#include "sheathe.inc"
#include "controls.inc"
#include "manual_mount.inc"
#include "wire_fx.inc"
#include "wire_line.inc"
#include "counter_wire_line.inc"
#include "counter_wire_bursts.inc"
#include "ready_wire_line.inc"
#include "weapon_audio.inc"
#include "charge_hud.inc"
#endif

typedef struct { float x, y; } Vec2;
#include "radial_editor.inc"
#include "book_menu.inc"
typedef struct { Word id, flags; Vec2 pos, size; } Viewport;
extern const Viewport *igGetMainViewport(void);
extern void *igGetFont(void);
extern void *igGetForegroundDrawList_Nil(void);
extern void ImDrawList_AddRectFilled(void *, Vec2, Vec2, Word, float, Word);
extern void ImDrawList_AddText_FontPtr(void *, void *, float, Vec2, Word, const char *, const char *, float, const void *);
#ifdef RISE_LS_ITEMS
extern const char *ml_ls_book_label(unsigned page,unsigned row);
static unsigned ls_wire_hud=0xffffff;
#endif
static unsigned scroll_hud;
#ifdef RISE_LS_ITEMS
#include "ls_scroll_hud_data.h"
#else
#include "scroll_hud_data.h"
#endif
enum ScrollGuide { GUIDE_HIDDEN, GUIDE_WEAPON, GUIDE_SILKBIND, GUIDE_FIELD };
static struct {
    Word actor;
    float entrance, remaining;
    enum ScrollGuide guide;
    bool modifier, book;
} scroll_hud_view;
typedef struct { void *data; uint64_t id; } TextureRef;
extern void *ImTextureData_ImTextureData(void);
extern void ImTextureData_Create(void *, int, int, int);
extern unsigned char *ImTextureData_GetPixels(void *);
extern void ImTextureData_destroy(void *);
extern void igRegisterUserTexture(void *);
extern TextureRef ImTextureData_GetTexRef(void *);
extern void ImDrawList_AddImage(void *, TextureRef, Vec2, Vec2, Vec2, Vec2, Word);
#include "gu_item_icons.inc"
static void *scroll_texture;
static const char *guide_names[3];
static bool guide_ready[3];
extern Vec2 ImFont_CalcTextSizeA(void *, float, float, float, const char *, const char *, const char **);

static void draw_pad_chord(void *draw, void *font, TextureRef texture, const unsigned *glyphs,
    unsigned count, float cx, float cy, float size, Word color)
{
    float gap = size * .56f;
    float left = cx - (count * size + (count - 1) * gap) * .5f;
    for (unsigned i = 0; i < count; ++i) {
        const float *uv = scroll_uv[5 + glyphs[i]];
        ImDrawList_AddImage(draw, texture, (Vec2){left, cy-size*.5f}, (Vec2){left+size, cy+size*.5f},
            (Vec2){uv[0], uv[1]}, (Vec2){uv[2], uv[3]}, color);
        if (i + 1 < count)
            ImDrawList_AddText_FontPtr(draw, font, size * .8f, (Vec2){left+size, cy-size*.4f},
                color, "+", 0, 0.f, 0);
        left += size + gap;
    }
}

struct ScrollText { const char *fly; float width, prefix, advance; };

static struct ScrollText measure_scroll_text(void *font, const char *text, float size)
{
    const char *glyph = text;
    while (*glyph && !((unsigned char)glyph[0]==0xe7 && (unsigned char)glyph[1]==0xbf &&
                       (unsigned char)glyph[2]==0x94)) ++glyph; /* 翔, U+7FD4 */
    if (!*glyph)
        return (struct ScrollText){.width=ImFont_CalcTextSizeA(font,size,4096.f,0.f,text,0,0).x};
    float prefix = ImFont_CalcTextSizeA(font,size,4096.f,0.f,text,glyph,0).x;
    float advance = ImFont_CalcTextSizeA(font,size,4096.f,0.f,"飞",0,0).x;
    float tail = ImFont_CalcTextSizeA(font,size,4096.f,0.f,glyph+3,0,0).x;
    return (struct ScrollText){glyph, prefix+advance+tail, prefix, advance};
}

static const Vec2 scroll_text_passes[] = {
    {-1.f,0.f}, {1.f,0.f}, {0.f,-1.f}, {0.f,1.f}, {0.f,0.f},
#ifndef RISE_LS_ITEMS
    {1.f,0.f},
#endif
};

static void draw_scroll_text(void *draw, void *font, const char *text, struct ScrollText metrics,
    Vec2 centre, float size, Word color)
{
    Vec2 origin = {centre.x-metrics.width*.5f,centre.y-size*.5f};
    for (unsigned i=0;i<sizeof(scroll_text_passes)/sizeof(*scroll_text_passes);++i) {
        Word tint = i>=4 ? color : (color & 0xff000000)|0x101010;
        Vec2 p={origin.x+scroll_text_passes[i].x,origin.y+scroll_text_passes[i].y};
        if (metrics.fly) {
            ImDrawList_AddText_FontPtr(draw,font,size,p,tint,text,metrics.fly,0.f,0);
            float x=p.x+metrics.prefix,y=centre.y-metrics.advance*.5f+scroll_text_passes[i].y;
            const float *uv=scroll_uv[10];
            ImDrawList_AddImage(draw,ImTextureData_GetTexRef(scroll_texture),(Vec2){x,y},
                (Vec2){x+metrics.advance,y+metrics.advance},(Vec2){uv[0],uv[1]},(Vec2){uv[2],uv[3]},tint);
            p.x=x+metrics.advance;
            ImDrawList_AddText_FontPtr(draw,font,size,p,tint,metrics.fly+3,0,0.f,0);
            continue;
        }
        ImDrawList_AddText_FontPtr(draw,font,size,p,tint,text,0,0.f,0);
    }
}

#ifndef RISE_LS_ITEMS
static void draw_scroll_guide_back(void *draw, TextureRef texture, Vec2 centre, float width, float height, Word alpha)
{
    const float *uv = scroll_guide_back_uv;
    Vec2 min = {centre.x-width*.5f, centre.y-height*.5f};
    Vec2 max = {centre.x+width*.5f, centre.y+height*.5f};
    ImDrawList_AddImage(draw, texture, min, max, (Vec2){uv[0],uv[1]}, (Vec2){uv[2],uv[3]}, 0xffffff | alpha);
}
#endif

static void draw_scroll_guide(void *draw, void *font, TextureRef texture, float cx, float cy, float scale)
{
    static const unsigned buttons[][2] = {{1}, {1,2}, {2}};
#ifdef RISE_LS_ITEMS
    static const char *const weapon_commands[] = {"移动中 X", "气刃连段 ZR", "攻击后 ZR+B"};
#else
    static const char *const weapon_commands[] = {"剑：ZR+X、斧：ZR", "充能中长按X后松开", "剑强化状态下攻击"};
#endif
    if (scroll_hud_view.guide == GUIDE_HIDDEN) return;
    Word alpha = (Word)(255.f * scroll_hud_view.entrance / SCROLL_FADE_FRAMES) << 24;
#ifdef RISE_LS_ITEMS
    float name_size = scale > 13.f/27.f ? 27.f*scale : 13.f;
    float command_size = scale > 12.f/21.f ? 21.f*scale : 12.f;
#else
    float name_size = scale > 14.f/29.f ? 29.f*scale : 14.f;
    float command_size = scale > 13.f/23.f ? 23.f*scale : 13.f;
    Word back_alpha = (Word)(160.f * scroll_hud_view.entrance / SCROLL_FADE_FRAMES) << 24;
#endif
    for (unsigned i = 0; i < 3; ++i) {
        Word color = alpha | (guide_ready[i] ? 0xffffff : 0xb0b0b0);
        Vec2 chord = {cx + scroll_guide_pos[i][0].x*scale, cy + scroll_guide_pos[i][0].y*scale};
        Vec2 name = {cx + scroll_guide_pos[i][1].x*scale, cy + scroll_guide_pos[i][1].y*scale};
        bool weapon = scroll_hud_view.guide == GUIDE_WEAPON;
        struct ScrollText command_text = weapon ? measure_scroll_text(font, weapon_commands[i], command_size) :
            (struct ScrollText){.width=(i == 1 ? 82.f : 32.f) * scale};
        struct ScrollText name_text = measure_scroll_text(font, guide_names[i], name_size);
#ifndef RISE_LS_ITEMS
        float pad = 39.f * scale + 8.f;
        draw_scroll_guide_back(draw, texture, chord, command_text.width + pad, command_size + 14.f*scale, back_alpha);
        draw_scroll_guide_back(draw, texture, name, name_text.width + pad, name_size + 14.f*scale, back_alpha);
#endif
        if (weapon)
            draw_scroll_text(draw, font, weapon_commands[i], command_text, chord, command_size, color);
        else
            draw_pad_chord(draw, font, texture, buttons[i], i == 1 ? 2 : 1, chord.x, chord.y, 32.f*scale, color);
        draw_scroll_text(draw, font, guide_names[i], name_text, name, name_size, color);
    }
}

extern void ImDrawList_AddCircleFilled(void *, Vec2, float, Word, int);
extern void ImDrawList_AddTriangleFilled(void *, Vec2, Vec2, Vec2, Word);
extern void ImDrawList_AddConcavePolyFilled(void *, const Vec2 *, int, Word);

static float hud_wire_fill(unsigned i)
{
#ifdef RISE_LS_ITEMS
    return ((ls_wire_hud >> (8*i)) & 255) / 255.f;
#else
    if (book_session.remaining[i] <= 0.f) return 1.f;
    return 1.f - book_session.remaining[i] / book_session.duration[i];
#endif
}

static void draw_wirebugs(void *draw, TextureRef texture, float cx, float cy, float scale)
{
    _Static_assert(sizeof(wire_centres) / sizeof(*wire_centres) == WIREBUG_COUNT, "wirebug HUD layout");
    for (unsigned i = 0; i < WIREBUG_COUNT; ++i) {
        float fill = hud_wire_fill(i);
        bool ready = fill >= 1.f;
        float x = cx + (wire_centres[i] - scroll_anchor.x) * scale;
        float y = cy + (wire_anchor_y - scroll_anchor.y) * scale;
        float half_w = (ready ? 25.f : 14.f)*scale;
        float half_h = (ready ? 21.f : 14.f)*scale;
        if (ready) y -= 4.f*scale;
        else {
            ImDrawList_AddCircleFilled(draw, (Vec2){x,y}, 13.f*scale, 0xc8202020, 24);
            float angle = 65536.f * fill;
            Vec2 prev = {x,y-12.5f*scale};
            for (unsigned j = 1; j <= 24; ++j) {
                uint16_t a = (unsigned)(angle*j/24.f);
                Vec2 next = {x + hopper_sine(a)*12.5f*scale, y - hopper_sine(a + 16384u)*12.5f*scale};
                ImDrawList_AddTriangleFilled(draw, (Vec2){x,y}, prev, next, 0xffb8f3b9);
                prev = next;
            }
        }
        const float *uv = scroll_uv[ready ? 8 : 9];
        ImDrawList_AddImage(draw, texture, (Vec2){x-half_w,y-half_h}, (Vec2){x+half_w,y+half_h},
            (Vec2){uv[0],uv[1]}, (Vec2){uv[2],uv[3]}, 0xffffffff);
    }
}

static void load_item_hud_texture(void)
{
    if (!scroll_texture) {
        scroll_texture = ImTextureData_ImTextureData();
        if (!scroll_texture) return;
        ImTextureData_Create(scroll_texture, 0, SCROLL_WIDTH, SCROLL_HEIGHT);
        unsigned char *pixels = ImTextureData_GetPixels(scroll_texture);
        if (!pixels) {
            ImTextureData_destroy(scroll_texture);
            scroll_texture = 0;
            return;
        }
        for (unsigned i = 0; i < sizeof(scroll_pixels); ++i) pixels[i] = scroll_pixels[i];
        igRegisterUserTexture(scroll_texture);
    }
}

static void draw_scroll_icon(void *draw, void *font, const Viewport *view)
{
    load_item_hud_texture();
    if (!scroll_texture) return;
    TextureRef texture = ImTextureData_GetTexRef(scroll_texture);
    float scale = view->size.y / 1080.f;
    float cx = view->pos.x + view->size.x * 0.5f + (scroll_anchor.x - 960.f) * scale;
    /* Keep the book, commands and Wirebugs together. At 1080p the lowest
     * ready icon ends at y=1063, leaving 17 pixels below the group. */
    float cy = view->pos.y + (scroll_anchor.y + 32.f) * scale;
    draw_wirebugs(draw, texture, cx, cy, scale);
    if (scroll_hud_view.book) {
        float opacity = scroll_hud_view.entrance / SCROLL_FADE_FRAMES;
        unsigned frame = scroll_hud_age < 11.f ? (unsigned)scroll_hud_age : 11;
        const struct ScrollLayer *layers = scroll_layers[scroll_hud == 2][frame];
        for (unsigned i = 0; i < 5; ++i) {
            Word alpha = (Word)(layers[i].alpha * opacity);
            if (!alpha || layers[i].size <= 0.f) continue;
            float half = layers[i].size * scale * 0.5f;
            const float *uv = scroll_uv[i];
            ImDrawList_AddImage(draw, texture, (Vec2){cx-half, cy-half}, (Vec2){cx+half, cy+half},
                (Vec2){uv[0], uv[1]}, (Vec2){uv[2], uv[3]}, 0xffffff | (alpha << 24));
        }
        static const unsigned modifier[] = {0}, chord[] = {1,2};
        bool wire = scroll_hud_view.modifier;
        Vec2 pos = wire ? scroll_chord_pos : scroll_modifier_pos;
        draw_pad_chord(draw, font, texture, wire ? chord : modifier, wire ? 2 : 1, cx + pos.x*scale,
                       cy + pos.y*scale, 18.f*scale, 0xffffff | ((Word)(255.f*opacity) << 24));
    }
    draw_scroll_guide(draw, font, texture, cx, cy, scale);
}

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
            unsigned entry = current_radial_entry(i), mode = entry & ~RADIAL_ITEM_MASK;
            const struct RadialItem *item = radial_catalog_item(entry & RADIAL_ITEM_MASK);
            if (!item->id) continue;
            if (!draw_gu_item(draw,item,p,radius*1.8f,alpha))
                draw_radial_text(draw,font,item->name,p,radius*.8f,radius*1.7f,white);
            unsigned count = radial.counts[i];
            if (!radial.available[i]) wheel_sprite(draw,texture,WHEEL_CROSS,p,radius*2.f,white);
            if (mode) {
                Vec2 badge = {p.x-radius*.73f,p.y-radius*.68f};
                ImDrawList_AddCircleFilled(draw,badge,10.f*ring_scale,alpha|0x181818,12);
                draw_radial_text(draw,font,mode == RADIAL_CRAFT_ALL ? "全" : "调",badge,
                    15.f*ring_scale,17.f*ring_scale,alpha|0x8be0ff);
            }
            if (count || mode) {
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
#ifndef RISE_LS_ITEMS
EXPORT void forge_onImGuiFreeRender(void)
{
    if (!scroll_hud) return;
    const Viewport *view = igGetMainViewport();
    void *draw = igGetForegroundDrawList_Nil();
    void *font = igGetFont();
    if (!view || !draw || !font || view->size.y < 100.f) return;
    draw_scroll_icon(draw, font, view);
    draw_radial(draw, font, view);
}
#endif

static void update_scroll_hud(Word actor, float step)
{
    if (scroll_hud_view.actor != actor) {
        scroll_hud_view.actor = actor;
        scroll_hud_view.entrance = 0.f;
        scroll_hud_view.remaining = 0.f;
        scroll_hud_view.modifier = false;
    }
    scroll_hud_view.book = false;
    scroll_hud_view.guide = GUIDE_HIDDEN;
    if (!actor) return;
#ifndef RISE_LS_ITEMS
    if (!counter_ready) return;
#endif
    bool modifier = art_modifier_held();
    bool changed = modifier != scroll_hud_view.modifier;
    scroll_hud_view.modifier = modifier;
    if (scroll_menu_open() || forge_graphics_isMenuOpen() || radial.open) {
        scroll_hud_view.remaining = 0.f;
        return;
    }
    if (step > 0.f && scroll_hud_view.entrance < SCROLL_FADE_FRAMES) {
        scroll_hud_view.entrance += step;
        if (scroll_hud_view.entrance > SCROLL_FADE_FRAMES)
            scroll_hud_view.entrance = SCROLL_FADE_FRAMES;
    }
    struct ScrollHudOptions options = scroll_hud_options(book_character());
    scroll_hud_view.book = options.visible & SCROLL_HUD_BOOK;
    bool drawn = FIELD(uint8_t, actor, DRAWN) & 1;
    if (!drawn || !(options.visible & SCROLL_HUD_SKILLS) || !options.dynamic_skills)
        scroll_hud_view.remaining = 0.f;
    else if (changed)
        scroll_hud_view.remaining = 60.f * options.seconds;
    else if (step > 0.f && scroll_hud_view.remaining > 0.f)
        scroll_hud_view.remaining -= step;

    if (!(options.visible & SCROLL_HUD_SKILLS)) return;
#ifndef RISE_LS_ITEMS
    if (book_session.actor != actor) return;
#endif
    if (drawn && options.dynamic_skills && scroll_hud_view.remaining <= 0.f) return;
    if (!drawn && !modifier) return;
    if (!modifier) {
#ifdef RISE_LS_ITEMS
        for (unsigned i=0;i<3;++i) guide_names[i]=ml_ls_book_label(scroll_blue,i);
#else
        uint16_t tag = current_tag();
        guide_names[0] = tag & (scroll_blue ? RISE_MORPH_BLUE : RISE_MORPH_RED) ? "变形斩" : "反击特化变形斩";
        guide_names[1] = rise_tag_selects_saw(tag, scroll_blue) ? "高压回填斩" : "高压属性斩";
        guide_names[2] = firing_pin_selected(actor) ? "瓶追击【撞针】" : "瓶追击";
#endif
        guide_ready[0] = guide_ready[1] = guide_ready[2] = true;
        scroll_hud_view.guide = GUIDE_WEAPON;
        return;
    }

#ifdef RISE_LS_ITEMS
    unsigned ready = 0;
    for (unsigned i=0;i<WIREBUG_COUNT;++i) ready += hud_wire_fill(i) >= 1.f;
    bool bug = ready > 0;
#else
    bool bug = available_bug() < WIREBUG_COUNT;
#endif
    guide_names[1] = "迅速切换";
    guide_ready[1] = !FIELD(uint8_t, actor, PHYSICS_MODE);
    if (drawn) {
#ifdef RISE_LS_ITEMS
        guide_names[0] = ml_ls_book_label(scroll_blue,3);
        guide_names[2] = ml_ls_book_label(scroll_blue,4);
        guide_ready[0] = bug && guide_ready[1];
        guide_ready[2] = ready >= 2 && guide_ready[1];
#else
        enum SilkSkill up = current_skill(0), down = current_skill(1);
        guide_names[0] = silk_names[up];
        guide_names[2] = silk_names[down];
        guide_ready[0] = bug && silk_motion_available(actor, up);
        guide_ready[2] = bug && silk_motion_available(actor, down);
#endif
        scroll_hud_view.guide = GUIDE_SILKBIND;
    } else {
        guide_names[0] = "疾翔（上方）";
        guide_names[2] = "疾翔（前方）";
        guide_ready[0] = guide_ready[2] = bug;
        scroll_hud_view.guide = GUIDE_FIELD;
    }
}

#ifdef RISE_LS_ITEMS
#include "rise_item_runtime.inc"
#else
static Word status_large(Word ui, Word record, Word detail, Word d)
{
    Word result = native_status_large(ui, record, detail, d);
    if (installed && shows_rise(record)) {
        set_text(ui, 0x5c, 1, style_name);
        Word cursor = FIELD(Word, ui, 80);
        if (detail && cursor && FIELD(uint8_t, cursor, 13) == 0) {
            set_text(ui, 0x14, 1, style_name);
            set_text(ui, 0x14, 2, style_help);
        }
    }
    return result;
}

static Word status_small(Word ui, Word b, Word c, Word d)
{
    Word result = native_status_small(ui, b, c, d);
    if (installed && shows_rise(FIELD(Word, ui, 76)))
        set_text(ui, 0x69, 2, style_name);
    return result;
}

static Word preview_set(Word panel, Word slot, Word c, Word d)
{
    Word result = native_preview(panel, slot, c, d);
    if (!installed) return result;
    preview_label = call(0x65cb3c, panel, 22, 0, 0);
    preview_slot = slot;
    if (FIELD(Word, panel, 840) && set_selected(slot)) {
        Word ui = call(0x65cb3c, panel, 21, 0, 0);
        if (ui && FIELD(Word, ui, 76) == panel + 3052 && is_charge_blade(panel + 3052))
            set_text(ui, 2, 3, style_name);
    }
    return result;
}

static Word paint_preview(Word ui, Word b, Word c, Word d)
{
    Word result = native_preview_label(ui, b, c, d);
    if (installed && ui == preview_label && FIELD(Word, ui, 76) == 0 && set_selected(preview_slot))
        set_text(ui, 0, 3, style_name);
    return result;
}

EXPORT void forge_onLoad(PluginInitParam *params)
{
    params->major = 2;
    params->minor = 0;
    params->patch = 0;
    const char name[] = "Rise Charge Blade Style";
    for (unsigned i = 0; i < sizeof(name); ++i)
        params->name[i] = name[i];
}

static void install(void)
{
    const struct { Word address, first, second; Call replacement; Call *original; } hooks[] = {
        {0x141b70, 0xe92d4ff0, 0xe24dd004, reset_box, &native_reset},
        {0x146cb8, 0xe92d4ff0, 0xe24dd014, register_set, &native_register},
        {0x146560, 0xe92d4ff0, 0xe24ddf6f, apply_set, &native_apply},
        {0x147250, 0xe92d4070, 0xe1a05001, clear_set, &native_clear},
        {0x1480b4, 0xe92d4bf0, 0xe24dde11, swap_sets, &native_swap},
        {0x6394b8, 0xe92d48f0, 0xe24dd008, describe, &native_description},
        {0x62fb78, 0xe92d4ff0, 0xe24dd004, status_large, &native_status_large},
        {0x633450, 0xe92d4ff0, 0xe24dd014, status_small, &native_status_small},
        {0x72d3d8, 0xe92d4bf0, 0xe28db018, preview_set, &native_preview},
        {0x58a44c, 0xe92d4830, 0xe1a04000, paint_preview, &native_preview_label},
        {0x5490fc, 0xe92d4ff0, 0xe24dd004, tick_menu, &native_tick},
        {0x548b7c, 0xe92d4ff0, 0xe24dd014, open_menu, &native_open},
    };
    unsigned total = sizeof(hooks) / sizeof(hooks[0]);
    for (unsigned i = 0; i < total; ++i) {
        Word address = hooks[i].address;
        Word first = FIELD(Word, base, address);
        Word second = FIELD(Word, base, address + 4);
        if ((first != hooks[i].first || second != hooks[i].second) &&
            (first != 0xe51ff004 || !second)) {
            forge_log(3, "[rise-cb] unsupported menu or save entry %x", address);
            return;
        }
    }
    for (unsigned i = 0; i < total; ++i) {
        forge_hook_create((void *)(uintptr_t)(base + hooks[i].address),
            (void *)hooks[i].replacement, (void **)hooks[i].original);
        if (!*hooks[i].original) {
            forge_log(3, "[rise-cb] failed to attach at %x", hooks[i].address);
            return;
        }
    }
    installed = true;
    forge_log(1, "[rise-cb] equipment style ready");
}

EXPORT void forge_onInit(void)
{
    base = forge_mem_getMainTextAddr();
}

EXPORT void forge_onUpdate(float dt)
{
    update_rise_control_menu(base);
    scroll_hud = 0;
    static Word previous_actor;
    /* The World style installs its menu in onInit and validates pristine
     * save entries. Chain after all onInit callbacks on either load order. */
    if (!attempted && base) {
        attempted = true;
        install();
        if (installed) {
            install_counter();
            install_manual_mount();
        }
        if (counter_ready) {
            install_hopper();
            install_morph_equipment();
            install_rise_roll();
            install_airdash();
            if (original_airdash_shell) {
                install_phial_hits();
            }
            install_book_arts();
            install_medicine();
            install_rise_running(native_before_ground_collision != 0);
            if (hopper_ready) install_field_dive();
            if (drink_pose_ready) install_field_slope();
            install_radial();
            install_wall_run();
            install_wire_fx();
            install_wire_line();
            install_blade_feedback_gain();
            install_cb_hud();
        }

    }
    update_radial_settings();
    if (!installed || !is_rise_tag(current_tag())) {
        update_cb_hud(0);
        update_scroll_hud(0, 0.f);
        stop_wirefall_recovery_clock(0);
        update_weapon_audio(0);
        update_wire_fx(0);
        update_travel_wire_line(0);
        update_counter_wire_line(0);
        update_counter_bursts(0);
        update_ready_wire_line(0);
        update_scroll_owner(0);
        update_medicine(0);
        clear_rise_running();
        wall_runner.actor = 0;
        update_radial(0);
        wiredash.actor = 0;
        update_book_arts(0);
        update_pins(0);
        update_saed_phials(0);
        previous_actor = 0;
        counter_actor = 0;
        ordinary_guard.actor = 0;
        drawn_walk.actor = drawn_walk.forward_entry = 0;
        ready_actor = 0;
        morph_actor = 0;
        morph_recoil.actor = 0;
        sword_actor = 0;
        load_actor = sword_buff_actor = 0;
        sword_buff_left = 0.f;
        saw_buff_actor = saw_attack_actor = 0;
        saw_parent_hit = 0;
        axe_actor = 0;
        release_actor = 0;
        roll_pending_actor = roll_actor = 0;
        roll_draw_actor = roll_draw_follow_actor = 0;
        native_morph_actor = 0;
        advance_actor = 0;
        hopper_actor = 0;
        airdash_actor = airdash_combo_actor = 0;
        air_actor = ledge_actor = 0;
        return;
    }
    Word manager = FIELD(Word, base, PLAYER_MANAGER);
    Word actor = manager ? call(LOCAL_ACTOR, manager, 0, 0, 0) : 0;
    if (!combat_active(actor)) {
        update_cb_hud(0);
        update_scroll_hud(0, 0.f);
        stop_wirefall_recovery_clock(actor);
        update_weapon_audio(0);
        update_wire_fx(0);
        update_travel_wire_line(0);
        update_counter_wire_line(0);
        update_counter_bursts(0);
        update_ready_wire_line(0);
        update_scroll_owner(0);
        update_medicine(0);
        clear_rise_running();
        wall_runner.actor = 0;
        update_radial(0);
        wiredash.actor = 0;
        update_book_arts(0);
        update_pins(0);
        update_saed_phials(0);
        previous_actor = 0;
        counter_actor = 0;
        ordinary_guard.actor = 0;
        drawn_walk.actor = drawn_walk.forward_entry = 0;
        ready_actor = 0;
        morph_actor = 0;
        morph_recoil.actor = 0;
        sword_actor = 0;
        load_actor = sword_buff_actor = 0;
        sword_buff_left = 0.f;
        if (actor) close_saw_attack(actor);
        saw_buff_actor = saw_attack_actor = 0;
        saw_parent_hit = 0;
        axe_actor = 0;
        release_actor = 0;
        roll_pending_actor = roll_actor = 0;
        roll_draw_actor = roll_draw_follow_actor = 0;
        native_morph_actor = 0;
        advance_actor = 0;
        hopper_actor = 0;
        airdash_actor = airdash_combo_actor = 0;
        air_actor = ledge_actor = 0;
        return;
    }
    if (actor != previous_actor) {
        previous_actor = actor;
        forge_log(1, "[rise-cb] selected for the local Charge Blade hunter");
    }
    if (field_dive.actor && !field_dive_owned(actor)) field_dive.actor = 0;
    if (field_slope.actor && (!field_run_loop_bound(actor) || FIELD(uint8_t, actor, PHYSICS_MODE)))
        field_slope.actor = 0;
    if (wiredash.actor && !dash_bound(actor)) {
        if (actor == wiredash.actor) {
            if (FIELD(float, actor, GRAVITY) == 0.f)
                FIELD(float, actor, GRAVITY) = wiredash.gravity;
            if (wire_uses_fast_landing(actor)) {
                if (FIELD(float, actor, PLAYER_MOTION_RATE) == 1.3f) FIELD(float, actor, PLAYER_MOTION_RATE) = 1.f;
                if (FIELD(float, actor, MAIN_MOTION_RATE) == 1.3f) FIELD(float, actor, MAIN_MOTION_RATE) = 1.f;
            }
        }
        wiredash.actor = 0;
    }
    update_book_arts(actor);
    update_medicine(actor);
    update_sheathe_follow(actor, radial.pending != 0);
    update_radial(actor);
    update_wall_entry(actor);
    if (!scroll_menu_open() && !(dash_bound(actor) && wiredash.phase == DASH_HANG))
        tick_wirebugs(FIELD(float, actor, 0x1c));
    /* The style can become active after GU has already bound its standing loop. */
    if (is_action(actor, 1, 0) && (FIELD(uint8_t, actor, DRAWN) & 1)) {
        unsigned slot = standing_motion(actor);
        if (FIELD(uint16_t, actor, MAIN_MOTION) == (slot == 293 ? 0x501 : 0x514) &&
                contains_motion_set(actor, &slot, 1)) {
            /* GU already began blending into its idle after a climb or get-up.
             * Preserve the outgoing body pose when substituting the Rise stance. */
            bool getting_up = wire_recovery_clock.actor == actor && wire_recovery_clock.motion &&
                FIELD(uint16_t, actor, PREVIOUS_ACTION_GROUP) == 64 &&
                FIELD(uint16_t, actor, PREVIOUS_ACTION_NO) == wire_recovery_clock.motion->action;
            bool climbed_ledge = FIELD(uint16_t, actor, PREVIOUS_ACTION_GROUP) == 1 &&
                FIELD(uint16_t, actor, PREVIOUS_ACTION_NO) == NATIVE_DRAWN_LEDGE_CLIMB &&
                FIELD(float, actor, MAIN_FRAME) <= FIELD(float, actor, 0x1c);
            play_blade_motion_blended(actor, private_motion_slot(actor, slot), 0.f, 1.f,
                getting_up || climbed_ledge ? 10 : 0);
        }
    }
    update_wire_fx(actor);
    update_travel_wire_line(actor);
    update_counter_wire_line(actor);
    update_counter_bursts(actor);
    update_ready_wire_line(actor);
    update_weapon_audio(actor);
    update_wirefall_recovery_clock(actor);
    update_scroll_owner(actor);
    update_saed_phials(actor);
    update_pins(actor);
    update_cb_hud(actor);
    update_scroll_hud(actor, dt);
    if (counter_ready && !scroll_menu_open() && !forge_graphics_isMenuOpen())
        scroll_hud = scroll_blue ? 2 : 1;
    if (scroll_hud_first_frame) scroll_hud_first_frame = false;
    else if (scroll_hud_age < 11.f) scroll_hud_age += FIELD(float, actor, 0x1c);
    if (saw_buff_actor && !saw_buff_active(actor)) {
        close_saw_attack(actor);
        saw_buff_actor = saw_attack_actor = 0;
        saw_parent_hit = 0;
    }
    if (saw_buff_actor == actor) {
        saw_visual_frame += FIELD(float, actor, 0x1c);
        if (saw_visual_frame >= 12.f) saw_visual_frame -= 12.f;
    }
    if (counter_actor && (counter_actor != actor || FIELD(uint16_t, actor, ACTION_GROUP) != 32))
        counter_actor = 0;
    if (ready_actor && (ready_actor != actor || FIELD(uint16_t, actor, ACTION_GROUP) != 32))
        ready_actor = 0;
    if (morph_actor && (morph_actor != actor || !morph_active(actor))) {
        if (morph_actor == actor) close_morph_hit(actor);
        morph_actor = 0;
    }
    if (morph_recoil.actor && !morph_recoil_active(actor)) morph_recoil.actor = 0;
    if (sword_actor && (sword_actor != actor || !sword_active(actor))) {
        if (sword_actor == actor) close_sword_hit(actor);
        sword_actor = 0;
    }
    if (load_actor && (load_actor != actor || !load_bound(actor))) load_actor = 0;
    if (sword_buff_actor == actor) {
        sword_buff_left -= FIELD(float, actor, 0x1c);
        if (sword_buff_left <= 0.f) sword_buff_actor = 0;
    } else {
        sword_buff_actor = 0;
        sword_buff_left = 0.f;
    }
    if (axe_actor && (axe_actor != actor || !axe_active(actor))) {
        if (axe_actor == actor) close_axe_hit(actor);
        axe_actor = 0;
    }
    if (release_actor && (release_actor != actor || !release_active(actor))) {
        if (release_actor == actor) close_release_hit(actor);
        release_actor = 0;
    }
    if (native_morph_actor && (native_morph_actor != actor || !is_action(actor, 16, native_morph_action)))
        native_morph_actor = 0;
    if (roll_pending_actor && (roll_pending_actor != actor || FIELD(uint16_t, actor, ACTION_GROUP) != 1 ||
            !roll_action(FIELD(uint16_t, actor, ACTION_NO))))
        roll_pending_actor = 0;
    if (roll_actor && (roll_actor != actor || !rise_roll_bound(actor))) roll_actor = 0;
    else update_roll_follow(actor);
    if (roll_draw_actor && (roll_draw_actor != actor || !roll_draw_bound(actor))) roll_draw_actor = 0;
    if (roll_draw_follow_actor && !roll_draw_follow_bound(actor)) roll_draw_follow_actor = 0;
    if (advance_actor && (advance_actor != actor || !is_action(actor, 16, ENERGY_BLADE_ACTION))) {
        if (advance_actor == actor && FIELD(uint16_t, actor, MAIN_MOTION) == 0x500 + advance_start_slot)
            set_main_motion_rate(actor, 1.f);
        advance_actor = 0;
    }
    if (hopper_actor && (hopper_actor != actor || !is_action(actor, 16, LIMIT_BREAK_ACTION))) {
        if (hopper_actor == actor) close_hopper_hit(actor);
        hopper_actor = 0;
    }
    if (airdash_actor && (airdash_actor != actor || !airdash_bound(actor))) {
        if (airdash_actor == actor) close_airdash_hit(actor);
        airdash_actor = 0;
    }
    if (air_actor && (air_actor != actor || !air_follow_bound(actor))) {
        if (air_actor == actor) close_air_hit(actor);
        air_actor = 0;
    }
    if (ledge_actor && (ledge_actor != actor || !ledge_bound(actor))) ledge_actor = 0;
}

#endif /* RISE_LS_ITEMS */
