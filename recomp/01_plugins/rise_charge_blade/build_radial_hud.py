"""Convert the Switch shortcut layout into the shared HUD atlas."""
import struct

from rise_hud_inputs import decode_rise_texture, read_dump
from rise_sharpness_fx import RiseGui, wide_string
from file_handlers.uvs.uvs_file import UvsFile
from rise_sharpness_fx import sample, u64
from PIL import Image

def write_wheel(dump, sheet):
    directory = "gui/01_common/common_hud/"
    layout = directory + "customshortcut.gui.430033"
    base = directory + "customshortcut_iconbase.gui.430033"
    item_gui = "gui/01_common/itemicon.gui.430033"
    font = "gui/01_common/font/inputiconfont.ift.4"
    maps = ("item_addonicon", "keyassign", "customshortcut")
    uv_paths = [f"gui/70_uvsequence/{m}.uvs.7" for m in maps]
    tex_paths = [f"gui/80_texture/{m}_iam.tex.28" for m in maps]
    resources = read_dump(dump, [layout, base, item_gui, font, *uv_paths, *tex_paths])
    gui = RiseGui(resources[layout])
    icons = RiseGui(resources[item_gui])
    frame = RiseGui(resources[base])
    lines = []

    def vectors(name, rows):
        lines.append("static const Vec2 " + name + "[] = {" +
                     ", ".join("{%.3ff,%.3ff}" % pair for pair in rows) + "};")

    parent = gui.position(gui.children("Root")["pnl_Customshortcut"])
    panels = gui.children("pnl_Customshortcut")
    anchors = [gui.position(panels["pnl_CustomShortcut_" + group]) for group in ("Circle", "PaletteSet")]
    vectors("wheel_anchors", [(x + parent[0], y + parent[1]) for x, y in anchors])
    vectors("wheel_slots", [gui.position(gui.children("pnl_ItemIcon")[f"pnl_IconBase_{angle}"])
                            for angle in range(0, 360, 45)])
    palette = gui.children("pnl_CustomShortcut_PaletteSet")
    vectors("wheel_pages", [gui.position(palette["pnl_Palette_" + key])
                            for key in ("Top", "Right", "Bottom", "Left")])
    vectors("wheel_sizes", [gui.size(gui.children("pnl_Palette")["sc9G_paletteBg_focus"]),
                            frame.size(frame.children("pnl_IconBase_Scaling")["crcl_IconBase"]),
                            gui.size(gui.children("pnl_CustomShortcut_Circle")["crcl_Circle"])])
    guide = gui.children("pnl_ChangePaletteGuide")
    vectors("wheel_zr", [gui.position(guide[k]) for k in ("tex_padZR", "tex_padRightAssign")])
    lines.append("static const Vec2 wheel_transition[2][8] = {")
    for name in ("FADE_IN", "FADE_OUT"):
        tracks = gui.clip("pnl_Customshortcut", name, 7)
        ring = tracks["pnl_CustomShortcut_Circle"]
        page = tracks["pnl_CustomShortcut_PaletteSet"]
        row = []
        for f in range(8):
            alpha = sample(ring, "ColorScale.w", f, 1)
            if alpha != sample(page, "ColorScale.w", f, 1):
                raise ValueError("Unexpected independent shortcut page opacity")
            row.append("{%.6ff,%.6ff}" % (sample(ring, "Scale.x", f, 1), alpha))
        lines.append("{" + ",".join(row) + "},")
    lines.append("};")
    atlases = {}
    for name, uvpath, texpath in zip(maps, uv_paths, tex_paths):
        seq = UvsFile()
        seq.read(resources[uvpath], 7)
        atlases[name] = seq, decode_rise_texture(resources[texpath])

    def sprite(atlas, pattern, sequence=0):
        seq, image = atlases[atlas]
        p = seq.sequences[sequence].patterns[pattern]
        part = image.crop(tuple(round(v * dim) for v, dim in zip(
            (p.left, p.top, p.right, p.bottom), image.size * 2)))
        return part.transpose(Image.Transpose.FLIP_LEFT_RIGHT) if p.flags & 4 else part

    cross = icons.children("pnl_CenterIcon")["tex_CrossIcon"]
    cross_art = sprite("item_addonicon", cross["UVPatternNo"])
    tint = icons.data[cross["Color"]:cross["Color"] + 4]
    cross_art = Image.merge("RGBA", tuple(ch.point(lambda x, t=t: round(x*t/255))
                            for ch, t in zip(cross_art.split(), tint)))
    sprites = [cross_art]
    keys = resources[font]
    table = u64(keys, 24)
    for label in ("KEY", "ANALOG_RS", "PAD_ZR"):
        for i in range(u64(keys, table)):
            name, seq, pattern = struct.unpack_from("<QII", keys, table + 16 + i * 24)
            if wide_string(keys, name) == label:
                sprites.append(sprite("keyassign", pattern, seq >> 16))
                break
        else:
            raise ValueError(label)
    sprites.append(sprite("customshortcut", 9, 1))
    lines.append("enum { WHEEL_CROSS, WHEEL_PAD, WHEEL_STICK, WHEEL_ZR, WHEEL_NEXT };")
    lines.append("static const float wheel_art[][4] = {")
    for i, icon in enumerate(sprites):
        x, y = 1 + i % 10 * 55, 99 + i // 10 * 55
        icon.thumbnail((50, 50), Image.Resampling.LANCZOS)
        if y + icon.height > sheet.height:
            raise ValueError("Wheel atlas overflow")
        sheet.paste(icon, (x, y))
        lines.append("{%.8ff,%.8ff,%.8ff,%.8ff}," %
                     (x/sheet.width, y/sheet.height, (x+icon.width)/sheet.width, (y+icon.height)/sheet.height))
    lines.append("};")
    # CustomShortcut UV sequence 1 contains left cap, stretch strip and right cap.
    # Pattern coordinates can be reflected in the UV table.
    uv, atlas = atlases["customshortcut"]
    palette_nodes = gui.children("pnl_Palette")
    lines.append("static const float wheel_bar_uv[][4] = {")
    for row, suffix in enumerate(("default", "focus")):
        node = palette_nodes["sc9G_paletteBg_" + suffix]
        width, height = map(round, gui.size(node))
        parts = []
        for pat in uv.sequences[1].patterns[(3 if row == 0 else 0):][:3]:
            if pat.texture_index != 1:
                raise ValueError("Unexpected shortcut bar atlas")
            box = [round(c*d) for c, d in zip((pat.left, pat.top, pat.right, pat.bottom), atlas.size*2)]
            part = atlas.crop((min(box[0],box[2]), min(box[1],box[3]), max(box[0],box[2]), max(box[1],box[3])))
            if (box[0] > box[2]) != bool(pat.flags & 4):
                part = part.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
            parts.append(part)
        left, middle, right = parts
        bar = Image.new("RGBA", (width, middle.height))
        bar.paste(left, (0,0))
        bar.paste(middle.resize((width-left.width-right.width, middle.height)), (left.width,0))
        bar.paste(right, (width-right.width,0))
        tint = gui.data[node["Color"]:node["Color"] + 4]
        bar = Image.merge("RGBA", tuple(ch.point(lambda x,t=t: round(x*t/255))
                          for ch,t in zip(bar.split(),tint)))
        x,y = 1, 265 + row * 60
        sheet.paste(bar.resize((width,height)), (x,y))
        lines.append("{%.8ff,%.8ff,%.8ff,%.8ff}," %
                     (x/sheet.width,y/sheet.height,(x+width)/sheet.width,(y+height)/sheet.height))
    return lines + ["};"]

