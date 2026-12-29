"""Embed the Ascendance gauge in the plugin. Keep the pre-1.5.4 native builder for older releases."""
import argparse
from pathlib import Path
import struct
import sys
import zlib

from PIL import Image

from build_motions import ROOT, RISE_PAK
from build_scroll_hud import RiseGui, UvsFile, decode_rise_texture, read_dump

sys.path[:0] = [str(ROOT / "06_tools"), str(ROOT / "06_tools/appearance_studio/vendor")]
from make_hud_patch import parse, write
from texwrite import encode_tex

GUI = "gui/04_quest/hud/c_axe.gui.430033"
UVS = "gui/70_uvsequence/c_axe.uvs.7"
TEX = "gui/80_texture/hud2_iam.tex.28"
ATLAS_PATH = "GUI/99_texture/RiseChargeBlade"
LANGUAGES = ("chS", "chT", "eng", "fre", "ger", "ita", "spa")
FIRST_CB_IMAGE = 0x5422
CELL = 48
ATLAS_SIZE = 256
EMPTY_RECT = (0, 0, 4, 4)


def u32(data, at):
    return struct.unpack_from("<I", data, at)[0]


def crop(atlas, pattern):
    uv = pattern.left, pattern.top, pattern.right, pattern.bottom
    return atlas.crop(tuple(round(f * n) for f, n in zip(uv, atlas.size * 2)))


def cell(index):
    x, y = index % 5 * CELL + 2, index // 5 * CELL + 2
    return x, y, x + CELL - 4, y + CELL - 4


def auto_charge_uv(sheet):
    """GUI020034 UV sequence 4, frame 4 and circular mask 2, BC7 alpha only."""
    from math import atan2, tau
    raw = (ROOT / "04_assets/hud_patch/charge_auto_alpha.bin").read_bytes()
    if len(raw) != 60*52 + 32*32 or sheet.crop((0, 200, 560, 364)).getbbox():
        raise ValueError("Invalid AutoCharge masks or occupied HUD tiles")
    def put(x, y, w, h, alpha):
        sprite = Image.new("RGBA", (w, h), "white")
        sprite.putalpha(Image.frombytes("L", (w, h), alpha))
        sheet.paste(sprite, (x, y))
        return "{" + ",".join(f"{v:.8f}f" for v in
            (x/sheet.width, y/sheet.height, (x+w)/sheet.width, (y+h)/sheet.height)) + "}"
    # GUI020034 / sequence 4 pattern 0. Standalone alpha, tinted in the HUD.
    selection = (ROOT / "04_assets/hud_patch/charge_select_alpha.bin").read_bytes()
    if len(selection)!=44*140 or sheet.crop((501, 1, 547, 143)).getbbox():
        raise ValueError("Invalid BoostCharge mask or occupied HUD tiles")
    # GUI020034 texture 1, forked crown + bottle inset from Ascendance 2ad91002.
    badge=(ROOT / "04_assets/hud_patch/charge_over.rgba").read_bytes()
    if len(badge)!=30*78*4 or sheet.crop((4,92,38,174)).getbbox():
        raise ValueError("Invalid overcharge sprite or occupied HUD tile")
    sheet.paste(Image.frombytes("RGBA",(30,78),badge),(6,94))
    over_uv="{"+",".join(f"{v:.8f}f" for v in
        (6/sheet.width,94/sheet.height,36/sheet.width,172/sheet.height))+"}"
    selected_uv = put(502, 2, 44, 140, selection)
    uv = [put(1, 310, 60, 52, raw[:3120])]
    # Ascendance GUI020034 UVS entries 1, 0, 14 and 15. Preserve the
    # transparent margins so all four layers use the same centre.
    bottles=(ROOT / "04_assets/hud_patch/charge_bottles.rgba").read_bytes()
    stride=44*72*4
    if len(bottles)!=4*stride or sheet.crop((65,307,249,381)).getbbox():
        raise ValueError("Invalid bottle sprites or occupied HUD tiles")
    bottle_uv=[]
    for i in range(4):
        x=66+i*46
        sheet.paste(Image.frombytes("RGBA",(44,72),bottles[i*stride:(i+1)*stride]),(x,308))
        bottle_uv.append("{"+",".join(f"{v:.8f}f" for v in
            (x/sheet.width,308/sheet.height,(x+44)/sheet.width,380/sheet.height))+"}")
    # Clockwise from noon. Bake one mask per actual energy value, so the
    # HUD only needs two image draws and never reads actor memory.
    angles = [atan2(x-15.5, 15.5-y) % tau / tau for y in range(32) for x in range(32)]
    for energy in range(47):
        fill = energy/30 if energy < 30 else (energy-30)/16 if energy < 46 else 0
        mask = bytes(a if t < fill or energy == 46 else a//6
                     for t, a in zip(angles, raw[3120:]))
        uv.append(put(1+34*(energy%16), 201+34*(energy//16), 32, 32, mask))
    return ("static const float cb_bottle_uv[4][4] = {" + ",".join(bottle_uv) + "};\n"
            "static const float cb_over_uv[4] = " + over_uv + ";\n"
            "static const float cb_select_uv[4] = " + selected_uv + ";\n"
            "static const float cb_auto_uv[48][4] = {" + ",".join(uv) + "};")


def embedded_icons(sheet):
    """Ascendance GUI020034 UVS entries 4/3, 6/5, 8/7, idle then active."""
    raw=(ROOT / "04_assets/hud_patch/charge_equipment.rgba").read_bytes()
    if len(raw)!=440*80*4 or sheet.crop((43,95,496,177)).getbbox():
        raise ValueError("Invalid equipment sprites or occupied HUD tiles")
    sprites=[]
    x,offset=44,0
    for w in (60,60,80,80,80,80):
        end=offset+w*80*4
        sheet.paste(Image.frombytes("RGBA",(w,80),raw[offset:end]),(x,96))
        coords=(x/sheet.width,96/sheet.height,(x+w)/sheet.width,176/sheet.height)
        sprites.append("{"+",".join(f"{v:.8f}f" for v in coords)+"}")
        x+=w+2
        offset=end
    # Preserve the previous 30-frame TIMEUP opacity curve.
    warning=[round(255-205*min(i,30-i)/15) for i in range(30)]
    return [auto_charge_uv(sheet), "static const float cb_icon_uv[6][4] = {" + ",".join(sprites) + "};",
            "static const unsigned char cb_timeup[30] = {" + ",".join(map(str,warning)) + "};"]


def make_atlas():
    resources = read_dump(RISE_PAK.parent, [GUI, UVS, TEX])
    layout = RiseGui(resources[GUI])
    uv = UvsFile()
    uv.read(resources[UVS], 7)
    source = decode_rise_texture(resources[TEX])
    if uv.textures[0].path.lower() + ".28" != TEX:
        raise ValueError("Unexpected Sunbreak Charge Blade texture")
    weapons = (
        ("pnl_Sword", "tex_Sword", "tex_Sword_Powerup"),
        ("pnl_Shield", "pnl_Shield", "pnl_Shield_Powerup"),
        ("pnl_Chainsaw", "tex_Chainsaw", "tex_Chainsaw_Powerup"),
    )
    sheet = Image.new("RGBA", (ATLAS_SIZE, ATLAS_SIZE))

    def paste(index, image):
        x0, y0, x1, y1 = cell(index)
        sheet.alpha_composite(image, (x0 + (x1 - x0 - image.width) // 2,
                                      y0 + (y1 - y0 - image.height) // 2))

    for index, (panel, off, on) in enumerate(weapons):
        nodes = layout.children(panel)
        pattern = nodes[on]["UVPatternNo"]
        base = nodes[off].get("UVPatternNo", pattern - 1)
        for lit, sprite in enumerate((base, pattern)):
            art = crop(source, uv.sequences[nodes[on]["UVSequenceNo"]].patterns[sprite])
            art.thumbnail((32, 35), Image.Resampling.LANCZOS)
            paste(index * 2 + lit, art)
    return encode_tex(sheet, "DXT5", mip_count=1)


def patch_layout(original):
    if original[:8] != struct.pack("<4sI", b"GUI\0", 141077):
        raise ValueError("Unexpected GU Charge Blade GUI revision")
    raw = bytearray(original)
    names, _, _, common, vectors = struct.unpack_from("<5I", original, 0x104)

    def table(pointer, count, stride):
        start = u32(original, pointer)
        return [bytearray(original[at:at + stride])
                for at in range(start, start + stride * u32(original, count), stride)]

    def add(data):
        raw.extend(b"\0" * (-len(raw) % 4))
        at = len(raw)
        raw.extend(data)
        return at

    def label(row, field):
        at = names + u32(row, field)
        return raw[at:raw.index(0, at)].decode("ascii")

    def value(row, key, fmt, payload, pool):
        first = u32(row, 24)
        prop = next(p for p in properties[first:first + row[4]] if label(p, 12) == key)
        struct.pack_into("<I", prop, 16, add(struct.pack(fmt, *payload)) - pool)

    scenes = table(0xa4, 0x28, 24)
    nodes = table(0xac, 0x30, 36)
    states = table(0xb0, 0x34, 16)
    properties = table(0xb4, 0x38, 20)
    images = table(0xe8, 0x70, 64)
    if [label(scene, 16) for scene in scenes] != ["shield", "bottle", "charge", "bottle_efx", "bottle2"]:
        raise ValueError("Unexpected GU Charge Blade scenes")
    shield, *phials = scenes
    first = u32(shield, 12)
    count, frames = struct.unpack_from("<HH", shield, 4)
    root, flame, body, glow = nodes[first:first + count]
    if frames != 7 or [label(n, 16) for n in (root, flame, body, glow)] != [
        "shield", "Txt_s_flame", "Txt_shield", "Txt_shield_efx"
    ]:
        raise ValueError("Unexpected GU Charge Blade shield nodes")

    path = add(ATLAS_PATH.replace("/", "\\").encode("ascii") + b"\0")
    legacy = next(image for image in images if u32(image, 0) == 4)
    for id in range(FIRST_CB_IMAGE, FIRST_CB_IMAGE + 3):
        image = legacy.copy()
        struct.pack_into("<I", image, 0, id)
        struct.pack_into("<2I", image, 0x2c, path - names, 0)
        images.append(image)

    layout = (
        ("Sword", 0, -2, 34), ("Shield", 22, -2, 34), ("Axe", 46, -2, 34),
    )
    insert = first + count
    for node in nodes:
        for field in (8, 12):
            at = u32(node, field)
            if insert <= at < len(nodes):
                struct.pack_into("<I", node, field, at + len(layout))
    for scene in phials:
        struct.pack_into("<I", scene, 12, u32(scene, 12) + len(layout))
    struct.pack_into("<H", shield, 4, count + len(layout))
    struct.pack_into("<H", shield, 8, struct.unpack_from("<H", shield, 8)[0] + len(layout))
    struct.pack_into("<I", glow, 8, insert)
    for index, (name, x, y, size) in enumerate(layout):
        node = body.copy()
        node[0] = 5 + index
        following = insert + index + 1 if index + 1 < len(layout) else 0xffffffff
        struct.pack_into("<2I", node, 8, following, 0xffffffff)
        struct.pack_into("<I", node, 16, add(f"Txt_cb_rise_{name}".encode("ascii") + b"\0") - names)
        at = u32(body, 24)
        struct.pack_into("<2I", node, 24, len(properties), len(states))
        properties.extend(prop.copy() for prop in properties[at:at + body[4]])
        initial = u32(root, 28)
        states.extend(state.copy() for state in states[initial:initial + frames])
        value(node, "Texture", "<I", (FIRST_CB_IMAGE + index,), common)
        value(node, "PosX", "<f", (x,), common)
        value(node, "PosY", "<f", (y,), common)
        value(node, "Size", "<4f", (size, size, 0, 0), vectors)
        value(node, "mTextureRect", "<4f", EMPTY_RECT, vectors)
        nodes.insert(insert + index, node)

    for ptr, cnt, rows in ((0xa4, 0x28, scenes), (0xac, 0x30, nodes), (0xb0, 0x34, states),
                           (0xb4, 0x38, properties), (0xe8, 0x70, images)):
        struct.pack_into("<I", raw, ptr, add(b"".join(rows)))
        struct.pack_into("<I", raw, cnt, len(rows))
    raw.extend(b"\0" * (-len(raw) % 16))
    struct.pack_into("<I", raw, 8, len(raw))
    return raw


def build(destination):
    atlas = make_atlas()
    asset = destination / f"{ATLAS_PATH}.tex"
    asset.parent.mkdir(parents=True, exist_ok=True)
    asset.write_bytes(atlas)
    donor = ROOT / "04_assets/MHGU_romfs/romfs/nativeNX"
    for lang in LANGUAGES:
        rel = Path(lang) / "arc" / f"quest_{lang}.arc"
        revision, entries = parse(donor / rel)
        [row] = [entry for entry in entries if entry["name"].endswith(r"\hud\hud14_chargeAx")]
        data = patch_layout(zlib.decompress(row["blob"]))
        row["blob"], row["dsize"] = zlib.compress(data, 9), len(data)
        target = destination / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        write(target, revision, entries)
        print(f"{rel}: native sword, shield and axe")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    build(args.destination)
