/* The stock item bar uses cItemBase's mIconType and mIconCol with group 1
 * of HD_cmn_icon. Read the already installed atlas through the RomFS mount. */
enum {
    GU_ITEM_COLORS = 0x183f1b4, GU_ITEM_ROW_SIZE = 44,
    GU_ATLAS_WIDTH = 512, GU_ATLAS_HEIGHT = 1024,
    GU_HUD_ICON_TOP = 416, GU_HUD_ICON_HEIGHT = 480, GU_ICON_SIZE = 48, GU_ICON_COLUMNS = 10,
    GU_ATLAS_BYTES = GU_ATLAS_WIDTH * GU_ATLAS_HEIGHT * 4,
};
extern void *igImFileOpen(const char *path, const char *mode);
extern bool igImFileClose(void *file);
extern uint64_t igImFileRead(void *data, uint64_t size, uint64_t count, void *file);

static void *gu_icon_texture;
static bool gu_icons_attempted;
static struct { uint8_t tile, color; bool present; } gu_icons[sizeof(radial_catalog) / sizeof(*radial_catalog)];

static bool read_gu_icon_mapping(void)
{
    void *file = igImFileOpen("app:/nativeNX/table/itemData.itm", "rb");
    if (!file) return false;
    unsigned last = 0;
    for (unsigned i = 1; i < sizeof(gu_icons) / sizeof(*gu_icons); ++i)
        if (radial_catalog[i].id > last) last = radial_catalog[i].id;
    Word header[2] = {0};
    bool valid = igImFileRead(header, sizeof(header), 1, file) == 1 &&
        header[0] == 0x41aa6666 && header[1] > last;
    unsigned mapped = 0;
    for (unsigned start = 0; valid && start <= last; start += 32) {
        uint8_t rows[32][GU_ITEM_ROW_SIZE];
        unsigned count = last - start + 1;
        if (count > 32) count = 32;
        valid = igImFileRead(rows, GU_ITEM_ROW_SIZE, count, file) == count;
        if (!valid) break;
        for (unsigned i = 0; i < count; ++i) {
            const uint8_t *row = rows[i];
            const struct RadialItem *item = radial_catalog_item(row[0] | row[1] << 8);
            unsigned index = (unsigned)(item - radial_catalog);
            if (index && row[16] < 95 && row[17] < 16) {
                gu_icons[index].tile = row[16];
                gu_icons[index].color = row[17];
                if (!gu_icons[index].present) ++mapped;
                gu_icons[index].present = true;
            }
        }
    }
    igImFileClose(file);
    return valid && mapped + 1 == sizeof(gu_icons) / sizeof(*gu_icons);
}

static bool read_gu_icon_pixels(void *file, Word *pixels)
{
    Word column[16 * 128];
    for (unsigned top = 0; top < GU_HUD_ICON_TOP + GU_HUD_ICON_HEIGHT; top += 128) {
        for (unsigned left = 0; left < GU_ATLAS_WIDTH; left += 16) {
            if (igImFileRead(column, sizeof(column), 1, file) != 1) return false;
            for (unsigned row = 0; row < 128; ++row) {
                unsigned y = top + row;
                if (y < GU_HUD_ICON_TOP || y >= GU_HUD_ICON_TOP + GU_HUD_ICON_HEIGHT) continue;
                /* 16x8-pixel Tegra GOBs with 16 interleaved GOB rows. */
                unsigned gob_pixel_row = (row >> 3) * 128 + ((row & 1) << 2) + ((row & 6) << 3);
                Word *output = pixels + (y - GU_HUD_ICON_TOP) * GU_ATLAS_WIDTH + left;
                for (unsigned x = 0; x < 16; ++x) {
                    unsigned pixel = (x & 3) | ((x & 4) << 1) | ((x & 8) << 3);
                    Word bgra = column[gob_pixel_row + pixel];
                    output[x] = (bgra & 0xff00ff00) | ((bgra & 255) << 16) | ((bgra >> 16) & 255);
                }
            }
        }
    }
    return true;
}

static bool load_gu_icon_atlas(void)
{
    if (gu_icons_attempted) return gu_icon_texture != 0;
    gu_icons_attempted = true;
    if (!read_gu_icon_mapping()) {
        forge_log(2, "[rise-cb] invalid GU item icon mapping");
        return false;
    }
    void *file = igImFileOpen("app:/nativeNX/eng/GUI/99_texture/HD_cmn_icon_GSM_NOMIP.tex", "rb");
    if (!file) return false;
    Word header[6] = {0};
    bool valid = igImFileRead(header, sizeof(header), 1, file) == 1 &&
        header[0] == 0x00584554 && (header[1] & 0xfff) == 160 &&
        header[2] == (1 | GU_ATLAS_WIDTH << 6 | GU_ATLAS_HEIGHT << 19) &&
        ((header[3] >> 8) & 0xff) == 7 && header[4] == GU_ATLAS_BYTES && header[5] == 0;
    if (valid) {
        gu_icon_texture = ImTextureData_ImTextureData();
        if (gu_icon_texture) {
            ImTextureData_Create(gu_icon_texture, 0, GU_ATLAS_WIDTH, GU_HUD_ICON_HEIGHT);
            Word *pixels = (Word *)ImTextureData_GetPixels(gu_icon_texture);
            if (pixels && read_gu_icon_pixels(file, pixels)) {
                igRegisterUserTexture(gu_icon_texture);
            } else {
                ImTextureData_destroy(gu_icon_texture);
                gu_icon_texture = 0;
            }
        }
    }
    igImFileClose(file);
    if (!valid) forge_log(2, "[rise-cb] unexpected GU item TEX header %x %x %x", header[0], header[2], header[3]);
    forge_log(gu_icon_texture ? 1 : 2, "[rise-cb] GU item atlas %s", gu_icon_texture ? "ready" : "unavailable");
    return gu_icon_texture != 0;
}

static bool draw_gu_item(void *draw, const struct RadialItem *item, Vec2 center, float size, Word alpha)
{
    unsigned index = (unsigned)(item - radial_catalog);
    if (!load_gu_icon_atlas()) return false;
    Word palette = FIELD(Word, base, GU_ITEM_COLORS);
    if (!palette) return false;
    unsigned tile = gu_icons[index].tile;
    unsigned x = GU_ICON_SIZE * (tile % GU_ICON_COLUMNS);
    unsigned y = GU_ICON_SIZE * (tile / GU_ICON_COLUMNS);
    Word tint = FIELD(Word, palette, gu_icons[index].color * 4);
    float half = size * .5f;
    ImDrawList_AddImage(draw, ImTextureData_GetTexRef(gu_icon_texture),
        (Vec2){center.x-half,center.y-half}, (Vec2){center.x+half,center.y+half},
        (Vec2){(float)x / GU_ATLAS_WIDTH, (float)y / GU_HUD_ICON_HEIGHT},
        (Vec2){(float)(x + GU_ICON_SIZE) / GU_ATLAS_WIDTH, (float)(y + GU_ICON_SIZE) / GU_HUD_ICON_HEIGHT},
        alpha | (tint & 0xffffff));
    return true;
}
