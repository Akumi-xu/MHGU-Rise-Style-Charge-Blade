"""Build the quest HUD's red/blue scroll sprites and timelines from local Sunbreak data."""
from pathlib import Path
import struct
import sys
import zlib

from PIL import Image

from build_motions import RISE_PAK, ROOT
from mhrs_pak import Pak

sys.path[:0] = [str(ROOT / "01_plugins/sharpness_hud"), str(ROOT / ".tools/reasy-8c35b7c/source")]
from rise_hud_inputs import decode_rise_texture, read_dump
from rise_sharpness_fx import RiseGui, sample, wide_string
from file_handlers.uvs.uvs_file import UvsFile
from build_radial_hud import write_wheel


def pad_glyphs(resources, font, keymap, key_texture):
    data = resources[font]
    if struct.unpack_from("<I4s", data) != (4, b"IFNT"):
        raise ValueError("Unexpected Switch icon font")
    table, = struct.unpack_from("<Q", data, 24)
    count, path = struct.unpack_from("<QQ", data, table)
    if wide_string(data, path).lower() + ".7" != keymap:
        raise ValueError("Unexpected icon font UV table")
    uv = UvsFile()
    uv.read(resources[keymap], 7)
    atlas = decode_rise_texture(resources[key_texture])
    entries = {}
    for i in range(count):
        name, sequence, pattern, width, height = struct.unpack_from("<QIIff", data, table + 16 + i * 24)
        label = wide_string(data, name)
        if label not in ("PAD_ZL", "PAD_X", "PAD_A"):
            continue
        item = uv.sequences[sequence >> 16].patterns[pattern]
        if uv.textures[item.texture_index].path.lower() + ".28" != key_texture:
            raise ValueError(f"Unexpected controller icon atlas for {label}")
        rect = tuple(round(v * dim) for v, dim in zip(
            (item.left, item.top, item.right, item.bottom), atlas.size * 2))
        entries[label] = atlas.crop(rect)
        if entries[label].size != (width, height):
            raise ValueError(f"Unexpected native controller glyph metrics for {label}")
    return [entries[label] for label in ("PAD_ZL", "PAD_X", "PAD_A")]


def guide_plate(gui, source):
    back = gui.children("pnl_ActionCommand")["tex_SkillNameBack_B"]
    sequence = wide_string(gui.data, back["UVSequence"]).lower() + ".7"
    uv = UvsFile()
    uv.read(read_dump(source, [sequence])[sequence], 7)
    pattern = uv.sequences[back.get("UVSequenceNo", 0)].patterns[back.get("UVPatternNo", 0)]
    texture = uv.textures[pattern.texture_index].path.lower() + ".28"
    atlas = decode_rise_texture(read_dump(source, [texture])[texture])
    u = (pattern.left + pattern.right) * .5
    v = (pattern.top + pattern.bottom) * .5
    red, green, blue, opacity = atlas.getpixel((int(u * atlas.width), int(v * atlas.height)))
    # Use the source panel's central fill for the expanded text-width strip.
    width, height = 96, 16
    pixels = [(red, green, blue, round(opacity * min(1, x / 16, (width-1-x) / 16)
                                             * min(1, y / 2, (height-1-y) / 2)))
              for y in range(height) for x in range(width)]
    strip = Image.new("RGBA", (width, height))
    strip.putdata(pixels)
    return strip


def scroll_fly_glyph():
    # Forge's CJK font omits 翔. Use GU's own font_festa cell at the same scale.
    sys.path[:0] = [str(ROOT / "06_tools"), str(ROOT / "06_tools/appearance_studio/vendor")]
    from arc_pack import parse
    from texwrite import parse_tex, decode_tex

    native = ROOT / "Windows-MHGUXX-Relink/data/romfs/nativeNX"
    font = (native / "chS/GUI/02_common/font/font_festa.gfd").read_bytes()
    if struct.unpack_from("<4sI", font) != (b"GFD\0", 69382):
        raise ValueError("Unknown GU font format")
    count, = struct.unpack_from("<I", font, 28)
    start = len(font) - 20 * count
    (packed, dimensions), = [(packed, dimensions) for code, packed, dimensions, _, _ in
                             struct.iter_unpack("<5I", font[start:]) if code == ord("翔")]
    page, x, y = packed & 255, (packed >> 8) & 4095, packed >> 20
    width, height = dimensions & 4095, (dimensions >> 12) & 4095
    _, entries = parse(native / "loc/arc/resident.arc")
    texture, = [entry for entry in entries if entry["name"].endswith(f"font_festa_{page:02d}_HQ")]
    atlas = decode_tex(parse_tex(zlib.decompress(texture["blob"])))
    if (width, height) != (21, 21) or x + width > atlas.width or y + height > atlas.height:
        raise ValueError("Unexpected GU CJK glyph metrics")
    ink = atlas.getchannel("A").crop((x, y, x + width, y + height))
    if ink.getextrema() != (0, 255):
        raise ValueError("Missing GU CJK glyph ink")
    sprite = Image.new("RGBA", ink.size, "white")
    sprite.putalpha(ink)
    return sprite


def write_scroll_hud(output, *, guide_back=False, item_wheel=True, charge_blade=False):
    layout = "gui/04_quest/hud/hud_weapontechniquemyset.gui.430033"
    bases = ("cmn_icon_mr", "start_window_mr")
    sequences = {name: f"gui/70_uvsequence/{name}.uvs.7" for name in bases}
    textures = {name: f"gui/80_texture/{name}_iam.tex.28" for name in bases}
    font = "gui/01_common/font/inputiconfont.ift.4"
    keymap = "gui/70_uvsequence/keyassign.uvs.7"
    key_texture = "gui/80_texture/keyassign_iam.tex.28"
    resources = read_dump(RISE_PAK.parent, [layout, font, keymap, key_texture, *sequences.values(), *textures.values()])
    gui = RiseGui(resources[layout])
    atlases = {}
    for name in bases:
        uv = UvsFile()
        uv.read(resources[sequences[name]], 7)
        atlases[name] = uv, decode_rise_texture(resources[textures[name]])
    scrolls = gui.children("pnl_ScrollIcon")
    # GUI child list is front to back.
    layers = [("tex_MysetIcon_bg", gui.children("pnl_WeaponTechniqueMyset")["tex_MysetIcon_bg"]),
              *reversed(scrolls.items())]
    sheet = Image.new("RGBA", (560, 384))
    entries = []
    x = 1
    for label, node in layers:
        name = Path(wide_string(gui.data, node["UVSequence"])).stem.lower()
        uv, atlas = atlases[name]
        pattern = uv.sequences[node["UVSequenceNo"]].patterns[node["UVPatternNo"]]
        coords = pattern.left, pattern.top, pattern.right, pattern.bottom
        rect = tuple(round(point * dimension) for point, dimension in zip(coords, atlas.size * 2))
        sprite = atlas.crop(rect)
        if x + sprite.width >= sheet.width:
            raise ValueError(f"Scroll sprite overflow: {label}")
        sheet.paste(sprite, (x, 1))
        entries.append((x / sheet.width, 1 / sheet.height,
                        (x + sprite.width) / sheet.width, (1 + sprite.height) / sheet.height))
        x += sprite.width + 2
    for glyph in pad_glyphs(resources, font, keymap, key_texture):
        if x + glyph.width >= sheet.width:
            raise ValueError("Controller glyph exceeds the HUD atlas")
        sheet.paste(glyph, (x, 1))
        entries.append((x / sheet.width, 1 / sheet.height,
                        (x + glyph.width) / sheet.width, (1 + glyph.height) / sheet.height))
        x += glyph.width + 2
    wire_pak = Pak(RISE_PAK.with_name("re_chunk_000.pak.patch_012.pak"))
    try:
        wire_gui = RiseGui(wire_pak.data(17749))
    finally:
        wire_pak.f.close()
    control = wire_gui.children("pnl_HunterWireItem")["pnl_HunterWireControl"]
    anchor_x, anchor_y = wire_gui.position(control)
    layout = wire_gui.clip("pnl_HunterWire", "HunterWire3", 0)
    centres = [anchor_x + sample(layout[f"pnl_HunterWireItem{i}"], "Position.x", 0, 0) for i in (1, 2, 3)]
    cover = wire_gui.children("pnl_maru")["tex_GaugeCover"]
    bug = wire_gui.children("pnl_mushi_color")["tex_mushi"]
    sequence = wide_string(wire_gui.data, cover["UVSequence"]).lower() + ".7"
    uv = UvsFile()
    uv.read(read_dump(RISE_PAK.parent, [sequence])[sequence], 7)
    tex = uv.textures[0].path.lower() + ".28"
    atlas = decode_rise_texture(read_dump(RISE_PAK.parent, [tex])[tex])
    for node in (bug, cover):
        pattern = uv.sequences[node["UVSequenceNo"]].patterns[node.get("UVPatternNo", 0)]
        coords = (pattern.left, pattern.top, pattern.right, pattern.bottom)
        rect = tuple(round(v * d) for v, d in zip(coords, atlas.size * 2))
        art = atlas.crop(rect)
        if x + art.width >= sheet.width or art.height >= sheet.height:
            raise ValueError("Wirebug sprite exceeds the HUD atlas")
        sheet.paste(art, (x, 1))
        entries.append((x / sheet.width, 1 / sheet.height, (x + art.width) / sheet.width,
                        (1 + art.height) / sheet.height))
        x += art.width + 2
    glyph = scroll_fly_glyph()
    if x + glyph.width >= sheet.width:
        raise ValueError("Guide glyph exceeds the HUD atlas")
    sheet.paste(glyph, (x, 1))
    entries.append((x/sheet.width, 1/sheet.height,
                    (x+glyph.width)/sheet.width, (1+glyph.height)/sheet.height))
    lines = ["/* Generated from the local quest GUI, UV sequences and textures. */",
             f"enum {{ SCROLL_WIDTH = {sheet.width}, SCROLL_HEIGHT = {sheet.height} }};",
             "static const float scroll_uv[][4] = {"]
    lines.extend("    {" + ", ".join(f"{v:.8f}f" for v in row) + "}," for row in entries)
    lines.append("};")
    if guide_back:
        strip = guide_plate(gui, RISE_PAK.parent)
        # The second row leaves room for the original animation and icon sprites.
        x, y = 1, 180
        sheet.paste(strip, (x, y))
        bounds = (x / sheet.width, y / sheet.height,
                  (x + strip.width) / sheet.width, (y + strip.height) / sheet.height)
        lines.append("static const float scroll_guide_back_uv[] = {" +
                     ", ".join(f"{v:.8f}f" for v in bounds) + "};")
    centres_c = ", ".join(f"{value:.2f}f" for value in centres)
    lines.append(f"static const float wire_centres[] = {{{centres_c}}};")
    lines.append(f"static const float wire_anchor_y = {anchor_y:.2f}f;")
    anchor = gui.position(gui.children("Root")["pnl_hudWeaponTechnique"])
    lines.append(f"static const Vec2 scroll_anchor = {{{anchor[0]:.2f}f, {anchor[1]:.2f}f}};")
    buttons = gui.children("pnl_Button")
    for suffix, node in (("modifier", "tex_Button_L"), ("chord", "tex_Button_B")):
        bx, by = gui.position(buttons[node])
        lines.append(f"static const Vec2 scroll_{suffix}_pos = {{{bx:.2f}f, {by:.2f}f}};")
    groups = gui.children("pnl_hudWeaponTechnique")
    fade_frames = 10
    for name, start, end in (("FADE_IN", 0, 1), ("FADE_OUT", 1, 0)):
        tracks = gui.clip("pnl_hudWeaponTechnique", name, fade_frames)
        for group in groups:
            if tracks[group]["ColorScale.w"].keys != ((0, 2, start), (fade_frames, 1, end)):
                raise ValueError(f"Unexpected scroll HUD opacity for {name}/{group}")
    lines.append(f"enum {{ SCROLL_FADE_FRAMES = {fade_frames} }};")
    caption = gui.children("pnl_ActionCommand")
    lines.append("static const Vec2 scroll_guide_pos[][2] = {")
    for group in ("pnl_ActionCommand1", "pnl_ActionCommand2", "pnl_ActionCommand3"):
        gx, gy = gui.position(groups[group])
        pair = []
        for label in ("txt_ActionCommand", "txt_ActionName"):
            lx, ly = gui.position(caption[label])
            pair.append(f"{{{gx + lx:.2f}f, {gy + ly:.2f}f}}")
        lines.append("    {" + ", ".join(pair) + "},")
    lines.append("};")
    lines.append("static const struct ScrollLayer { float size, alpha; } scroll_layers[][12][5] = {")
    for blue in (False, True):
        rest_name = "DEFAULT_BLUE" if blue else "DEFAULT_RED"
        changing = gui.clip("pnl_ScrollIcon", "RED_TO_BLUE" if blue else "BLUE_TO_RED", 10)
        rest = gui.clip("pnl_ScrollIcon", rest_name, 0)
        lines.append("  {")
        for frame in range(12):
            row = []
            for label, node in layers:
                track = (rest if frame == 11 else changing).get(label, {})
                size = sample(track, "Size.w", frame, gui.size(node)[0])
                alpha = sample(track, "Color.a", frame, 255)
                if not sample(track, "Visible", frame, not label.endswith("_effect")):
                    alpha = 0
                row.append(f"{{{size:.5f}f, {alpha:.5f}f}}")
            lines.append("    {" + ", ".join(row) + "},")
        lines.append("  },")
    lines.append("};")
    if item_wheel:
        lines.extend(write_wheel(RISE_PAK.parent, sheet))
    if charge_blade:
        from build_charge_hud import embedded_icons
        lines.extend(embedded_icons(sheet))
    lines.append("static const unsigned char scroll_pixels[] = {")
    raw = sheet.tobytes()
    lines.extend(",".join(str(v) for v in raw[i:i + 64]) + "," for i in range(0, len(raw), 64))
    lines.append("};")
    output.write_text("\n".join(lines) + "\n", encoding="ascii")
