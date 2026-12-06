"""Build the GU model and cyan light of the wirebug endpoint."""
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image, ImageChops

PROJECT = Path(__file__).resolve().parent
ROOT = PROJECT.parents[1]
sys.path.insert(0, str(ROOT / "05_reference/fx_test23/source_reference"))
sys.path.insert(0, str(ROOT / "06_tools/appearance_studio/vendor"))
from build_effect_assets import entries, pack, pel_groups
from effect_resource_graph import dependency_closure
from texwrite import decode_tex, encode_tex, parse_tex
from build_pin_fx import SOURCE_BODY_LAYERS, build_weapon_mark_atlases

EFX, PEL = 0x6D5AE854, 0x5A525C16
EAN, TEX = 0x4E397417, 0x241F5DEB
BUG_UID, HANG_UID = 0x3E50, 0x3E51
GLOW_UID, HANG_GLOW_UID = 0x3E52, 0x3E53
READY_FLASH_UID, READY_LIGHT_UID = 0x3E54, 0x3E55
WIRE_ARRIVE_UID, WIRE_MOTES_UID = 0x3E56, 0x3E57
PIN_IMPACT_UID, PIN_ELEMENT_UID = 0x3E62, 0x3E63
SCROLL_BODY_SCALE, REDIRECTION_BODY_SCALE = 6.2, 6.8
BUG_EFFECT = "effect/rise_cb/wirebug"
HANG_EFFECT = "effect/rise_cb/wirebug_hang"
GLOW_EFFECT = "effect/rise_cb/wirebug_glow"
HANG_GLOW_EFFECT = "effect/rise_cb/wirebug_hang_glow"
READY_FLASH = "effect/rise_cb/ready_flash"
READY_LIGHT = "effect/rise_cb/ready_light"
GLOW_ATLAS = "effect/rise_cb/wirebug_glow_atlas"
WIRE_MOTES_ATLAS = "effect/rise_cb/wirebug_motes_atlas"
BODY_FLASH_ATLAS = "effect/rise_cb/body_flash_atlas"
REDIRECTION_FLASH_ATLAS = "effect/rise_cb/redirection_flash_atlas"
SCROLL_ARC_ATLAS = "effect/rise_cb/scroll_arc_atlas"
STEAM_ATLAS = "effect/rise_cb/shield_steam_atlas"
PIN_ATLAS = "effect/rise_cb/pin_atlas"
SHIELD_SPARK_ATLAS = "effect/rise_cb/shield_spark_atlas"
SHIELD_PHIAL_ATLAS = "effect/rise_cb/shield_phial_atlas"
IMPACT_ATLAS = "effect/rise_cb/phial_impact_atlas"
ELEMENT_ATLAS = "effect/rise_cb/phial_element_atlas"
BUG_MODEL = "effect/base/ems017_00_000"
WIRE_PEL = "effect/pel/pl/rise_cb_wire"
AIRDASH_IMPACT_UID = 0x3e96
SOURCE_BODY_FIRST_UID = 0x3e8c
GU_SAED_LAYERS = (
    ("saed_gu_core", 0x3ec0, "saed_impact", 0x3e72, 0xFF56BFFF, 1.8),
    ("saed_gu_electric", 0x3ec1, "saed_impact_electric", 0x3e9b, 0xFF55BDFF, 3.4),
)


def source_body_uid(index):
    uid = SOURCE_BODY_FIRST_UID + index
    return uid + (uid >= AIRDASH_IMPACT_UID)


def gu_saed_textures(common):
    def alpha(name):
        path = f"effect/base/{name}_HQ_NOMIP"
        return decode_tex(parse_tex(common[path, TEX][1])).convert("RGBA").getchannel("A")

    # Fit the GU flash inside the existing sphere quad. Stack its soft halo
    # with the denser center from the neighboring common light texture.
    halo = alpha("cm110_001_GSM").resize((246, 246), Image.Resampling.BICUBIC)
    hot = alpha("cm100_001_GSM").resize((150, 150), Image.Resampling.BICUBIC)
    core = Image.new("L", (256, 256))
    core.paste(halo.point(lambda value: value * .62), (5, 5))
    hot_layer = Image.new("L", core.size)
    hot_layer.paste(hot, (53, 53))
    core = ImageChops.lighter(core, hot_layer)

    # cm100_010 has four GU lightning cells along U. Place three distinct
    # bolts around the same center, with clear space around the sphere.
    sheet = alpha("cm100_010")
    cell_width = sheet.width // 4
    electric = Image.new("L", core.size)
    for cell, size, angle, center in (
        (0, (56, 122), 26, (77, 128)),
        (2, (48, 108), -34, (176, 114)),
        (3, (40, 86), 73, (143, 184)),
    ):
        cell_mask = sheet.crop((cell * cell_width, 0, (cell + 1) * cell_width, sheet.height))
        bolt = cell_mask.crop(cell_mask.getbbox()).resize(size, Image.Resampling.LANCZOS)
        bolt = bolt.rotate(angle, resample=Image.Resampling.BICUBIC, expand=True)
        layer = Image.new("L", electric.size)
        layer.paste(bolt, (center[0] - bolt.width // 2, center[1] - bolt.height // 2))
        electric = ImageChops.lighter(electric, layer)

    def encode(mask, highlight):
        rgba = Image.new("RGBA", mask.size)
        rgba.putdata([(255, min(255, 164 + value // 2), min(255, highlight + value), value)
                      for value in mask.getdata()])
        return encode_tex(np.asarray(rgba), fmt="RGBA8", mip_count=1)

    return encode(core, 65), encode(electric, 42)


def add_gu_saed_effects(members, common):
    """Append ordinary SAED visuals while retaining the existing bank and timing."""
    bank_key = (WIRE_PEL, PEL)
    bank = bytearray(members[bank_key][1])
    groups = pel_groups(bank)
    if not all(("effect/rise_cb/" + layer[2], EFX) in members for layer in GU_SAED_LAYERS):
        return 0
    group2_count = 8 + sum(4 + sum(len(row["raw"]) for row in group) for group in groups[:2])
    for (name, uid, template_name, template_uid, color, scale), texture in zip(
            GU_SAED_LAYERS, gu_saed_textures(common)):
        path = "effect/rise_cb/" + name
        atlas = path + "_atlas"
        if any(row["uid"] == uid for row in groups[2]) or (path, EFX) in members:
            raise ValueError(f"Duplicate SAED effect {name}")
        template = bytearray(members["effect/rise_cb/" + template_name, EFX][1])
        sprite = 48 + (struct.unpack_from("<I", template, 52)[0] >> 8)
        struct.pack_into("<f", template, sprite + 40, scale)
        struct.pack_into("<2I", template, sprite + 72, color, color)
        for off in (sprite + 0x70, sprite + 0x130):
            template[off:off + 64] = atlas.encode().ljust(64, b"\0")
        members[path, EFX] = (0x40000000 | len(template), bytes(template))
        members[atlas, TEX] = (0x40000000 | len(texture), texture)
        members[atlas, EAN] = common["effect/base/cm300_101", EAN]

        row = next(row for row in groups[2] if row["uid"] == template_uid)
        payload = bytearray(row["raw"][row["payload"]:])
        struct.pack_into("<H", payload, 48, uid)
        bank.extend(bytes([len(path)]) + path.encode() + b"\x01\0" + payload)
    struct.pack_into("<I", bank, group2_count, len(groups[2]) + len(GU_SAED_LAYERS))
    members[bank_key] = (0x40000000 | len(bank), bytes(bank))
    return 3 * len(GU_SAED_LAYERS)


def glow_texture():
    # Match the native 256-square one-frame EAN. The soft mask leaves the GU
    # insect shapes visible through the color and works over lit ground.
    axis = (np.arange(256) + 0.5) / 128 - 1
    radius = np.sqrt(axis[:, None] ** 2 + axis[None, :] ** 2)
    alpha = np.maximum(1 - radius, 0) ** 2
    pixels = np.full((256, 256, 4), 255, dtype=np.uint8)
    pixels[:, :, 3] = np.rint(alpha * 255).astype(np.uint8)
    return encode_tex(pixels, fmt="RGBA8", mip_count=1)


def body_flash_texture():
    axis = (np.arange(256) + .5) / 128 - 1
    x, y = np.meshgrid(axis, axis)
    radius = np.hypot(x, y)
    core = np.clip((.43 - radius) / .20, 0, 1)
    halo = .60 * np.clip(1 - radius, 0, 1) ** .85
    ray = np.clip(1 - np.abs(x) / .17 - np.abs(y) / .93, 0, 1)
    ray = np.maximum(ray, np.clip(1 - np.abs(y) / .17 - np.abs(x) / .93, 0, 1))
    pixels = np.full((256, 256, 4), 255, dtype=np.uint8)
    pixels[:, :, 3] = np.rint(np.maximum.reduce((core, halo, ray)) * 255).astype(np.uint8)
    return encode_tex(pixels, fmt="RGBA8", mip_count=1)


def redirection_flash_texture():
    axis = (np.arange(256) + .5) / 128 - 1
    x, y = np.meshgrid(axis, axis)
    beam = np.clip(1 - np.abs(x), 0, 1) ** .65 * np.exp(-np.abs(y) * 44)
    core = np.clip((.33 - np.hypot(x * 1.1, y * 2.2)) / .21, 0, 1)
    glow = .76 * np.clip(1 - np.hypot(x, y * 3), 0, 1) ** 1.25
    pixels = np.full((256, 256, 4), 255, dtype=np.uint8)
    pixels[:, :, 3] = np.rint(np.maximum.reduce((beam, core, glow)) * 255).astype(np.uint8)
    return encode_tex(pixels, fmt="RGBA8", mip_count=1)


def scroll_arc_texture():
    axis = (np.arange(256) + .5) / 128 - 1
    x, y = np.meshgrid(axis, axis)
    alpha = np.zeros_like(x)
    for turn, lift in ((-.28, -.17), (.30, .14)):
        u = x * np.cos(turn) - y * np.sin(turn)
        v = x * np.sin(turn) + y * np.cos(turn) - lift
        angle = np.arctan2(v * 1.9, u)
        radius = np.hypot(u, v * 1.9)
        scatter = .018 * np.sin(19 * angle) + .013 * np.sin(37 * angle)
        arc = np.clip(1 - np.abs(radius - .71 - scatter) / .086, 0, 1)
        arc *= .35 + .65 * np.clip(.15 + np.cos(2 * angle - turn), 0, 1)
        alpha = np.maximum(alpha, arc)
    pixels = np.full((256, 256, 4), 255, dtype=np.uint8)
    pixels[:, :, 3] = np.rint(alpha * 255).astype(np.uint8)
    return encode_tex(pixels, fmt="RGBA8", mip_count=1)


def steam_texture():
    axis = (np.arange(256) + .5) / 128 - 1
    x, y = np.meshgrid(axis, axis)
    density = np.zeros_like(x)
    for cx, cy, sx, sy, weight in (
        (-.19, .20, .30, .41, .60), (.21, .01, .40, .43, .65),
        (-.26, -.19, .39, .32, .54), (.15, -.32, .31, .25, .39),
    ):
        radius = ((x - cx) / sx) ** 2 + ((y - cy) / sy) ** 2
        density += weight * np.exp(-2.4 * radius)
    modulation = .83 + .10 * np.sin(18 * x + 11 * y) + .07 * np.sin(26 * y - 14 * x)
    border = np.clip((1 - np.hypot(x, y)) * 3, 0, 1)
    pixels = np.empty((256, 256, 4), dtype=np.uint8)
    brightness = np.rint(145 + 110 * np.clip(density, 0, 1)).astype(np.uint8)
    pixels[:, :, :3] = brightness[:, :, None]
    pixels[:, :, 3] = np.rint(255 * np.clip(1.45 * density * modulation * border, 0, 1)).astype(np.uint8)
    return encode_tex(pixels, fmt="RGBA8", mip_count=1)


def discharge_texture(column):
    axis = (np.arange(256) + .5) / 128 - 1
    x, y = np.meshgrid(axis, axis)
    if column:
        # A tapered vertical column with a narrow white-hot core.
        body = np.clip(1 - np.hypot(x / .33, y), 0, 1)
        tip = np.clip(1 - np.hypot(x / .12, y / .86), 0, 1)
        alpha = np.maximum(.7 * body ** .55, tip)
    else:
        # A short opaque core and a loose oval shock ring near the floor.
        radius = np.hypot(x, y / .68)
        body = np.clip(1 - radius / .43, 0, 1)
        ring = np.clip(1 - abs(radius - .69) / .18, 0, 1)
        alpha = np.maximum(body ** .6, .62 * ring ** 2)
    pixels = np.full((256, 256, 4), 255, dtype=np.uint8)
    pixels[:, :, 3] = np.rint(alpha * 255)
    return encode_tex(pixels, fmt="RGBA8", mip_count=1)


def wire_motes_texture():
    axis = (np.arange(256) + .5) / 128 - 1
    x, y = np.meshgrid(axis, axis)
    alpha = np.zeros_like(x)
    # Collapse the eight-point RE emitter to a few distinct flecks around
    # the GU insect model. The clear center leaves the wings and flash readable.
    points = ((-.54, -.24, .17), (-.29, -.61, .10), (.15, -.48, .14),
              (.54, -.38, .10), (.60, .13, .16), (.26, .56, .13),
              (-.22, .55, .10), (-.58, .29, .14))
    for cx, cy, size in points:
        radius = np.hypot((x - cx) / size, (y - cy) / (size * .68))
        alpha = np.maximum(alpha, np.maximum(1 - radius, 0) ** 1.4)
    pixels = np.full((256, 256, 4), 255, dtype=np.uint8)
    pixels[:, :, 3] = np.rint(alpha * 255).astype(np.uint8)
    return encode_tex(pixels, fmt="RGBA8", mip_count=1)


def glow_effect(template, keep, fade=8, color=0xFFFFFF59, scale=0.4, atlas=GLOW_ATLAS,
                appear=0, refraction=False):
    data = bytearray(template)
    emitter, sprite, life, _ = (48 + (word >> 8) for word in struct.unpack_from("<4I", data, 48))
    assert data[52] == 0 and data[56] == 18 and b"cm300_101" in data[sprite + 0x70:sprite + 0xB0]
    struct.pack_into("<H", data, emitter + 12, 1)
    struct.pack_into("<2f4I2f", data, emitter + 64, 1, 0, 1, 1, 1, 0, 0, 0)
    struct.pack_into("<6f", data, emitter + 96, 0, 0, 0, 0, 0, 0)
    struct.pack_into("<6f", data, emitter + 136, 1, 0, 1, 0, 1, 0)
    # Native alpha blend preserves the tint on bright backgrounds.
    data[sprite + 3] = 1
    if refraction:
        # Scene-sampling route 12 is GU's distortion pass.
        struct.pack_into("<I", data, sprite + 4, 0x10000000)
        struct.pack_into("<I", data, sprite + 12, 0xFFFFFF6A)
        struct.pack_into("<H", data, sprite + 22, 10)
    struct.pack_into("<6f", data, sprite + 32, 1, 0, scale, 0, 0, 0)
    struct.pack_into("<2I", data, sprite + 72, color, color)
    for at in (sprite + 0x70, sprite + 0x130):
        data[at:at + 64] = atlas.encode().ljust(64, b"\0")
    struct.pack_into("<4I", data, life, appear, keep, fade, 0)
    return bytes(data)


def wirebug_effect(template, lifetime):
    data = bytearray(template)
    emitter, model, life, _ = (48 + (word >> 8) for word in struct.unpack_from("<4I", data, 48))
    assert data[52] == 5 and data[56] == 18 and b"cm014_001" in data[model + 0x50:model + 0x90]
    # The original EFL is a single type-5 Model generator. Remove its
    # projectile motion, scaling and tint while preserving the native renderer.
    struct.pack_into("<H", data, emitter + 12, 1)
    struct.pack_into("<2f4I2f", data, emitter + 64, 1, 0, 1, 1, 1, 0, 0, 0)
    struct.pack_into("<6f", data, emitter + 96, 0, 0, 0, 0, 0, 0)
    struct.pack_into("<6f", data, emitter + 136, 1, 0, 1, 0, 1, 0)
    struct.pack_into("<6f", data, model + 32, 1, 0, 1, 0, 0, 1)
    struct.pack_into("<2I", data, model + 72, 0xFFFFFFFF, 0xFFFFFFFF)
    data[model + 0x50:model + 0x90] = BUG_MODEL.encode().ljust(64, b"\0")
    struct.pack_into("<6f", data, model + 0x90, 0, 0, 0, 0, 0, 0)
    # The Great Thunderbug's EFL uses mesh group 0. The slash template selects group 1.
    struct.pack_into("<I", data, model + 0x100, 0x64)
    struct.pack_into("<4I", data, life, 0, 0, lifetime, 0)
    return bytes(data)


def build_wire_fx(latest, local_source_feedback=False):
    native = ROOT / "04_assets/MHGU_romfs/romfs/nativeNX/arc"
    bug = entries((native / "enemy/ems017_00.arc").read_bytes())
    common = entries((native / "shell/pl/com.arc").read_bytes())
    glow = common["effect/cm/cm139_000", EFX][1]
    texture = glow_texture()
    bug[GLOW_ATLAS, TEX] = (0x40000000 | len(texture), texture)
    bug[GLOW_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    texture = body_flash_texture()
    bug[BODY_FLASH_ATLAS, TEX] = (0x40000000 | len(texture), texture)
    bug[BODY_FLASH_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    for atlas, make_texture in ((SCROLL_ARC_ATLAS, scroll_arc_texture),
                                (REDIRECTION_FLASH_ATLAS, redirection_flash_texture)):
        texture = make_texture()
        bug[atlas, TEX] = (0x40000000 | len(texture), texture)
        bug[atlas, EAN] = common["effect/base/cm300_101", EAN]
    texture = wire_motes_texture()
    bug[WIRE_MOTES_ATLAS, TEX] = (0x40000000 | len(texture), texture)
    bug[WIRE_MOTES_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    (pin_texture, (spark_texture, spark_color), phial_texture, counter_ring,
     body_layers, aiki_ribbon, phial_layers, saw_ribbon, steam) = build_weapon_mark_atlases(latest, local_source_feedback)
    texture = steam if steam is not None else steam_texture()
    bug[STEAM_ATLAS, TEX] = (0x40000000 | len(texture), texture)
    bug[STEAM_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    source_columns = {row[0]: row[1:] for row in phial_layers}
    impact = source_columns.get(0)
    if impact:
        texture, impact_color, _, _, keep, fade, _ = impact
    else:
        texture, impact_color, keep, fade = discharge_texture(False), 0xFF6AD4FF, 3, 14
    bug[IMPACT_ATLAS, TEX] = (0x40000000 | len(texture), texture)
    bug[IMPACT_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    texture = discharge_texture(True)
    bug[ELEMENT_ATLAS, TEX] = (0x40000000 | len(texture), texture)
    bug[ELEMENT_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    bug[PIN_ATLAS, TEX] = (0x40000000 | len(pin_texture), pin_texture)
    bug[PIN_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    bug[SHIELD_SPARK_ATLAS, TEX] = (0x40000000 | len(spark_texture), spark_texture)
    bug[SHIELD_SPARK_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    bug[SHIELD_PHIAL_ATLAS, TEX] = (0x40000000 | len(phial_texture), phial_texture)
    bug[SHIELD_PHIAL_ATLAS, EAN] = common["effect/base/cm300_101", EAN]
    source = entries((native / "shell/pl/w04.arc").read_bytes())
    template = source["effect/pl/w04/w04_150", EFX][1]
    source = entries((native / "shell/pl/w07.arc").read_bytes())
    pel = source["effect/pel/pl/w07_800", PEL][1]
    row = next(row for row in pel_groups(pel)[2] if row["uid"] == 800)
    payload = bytearray(row["raw"][row["payload"]:])
    struct.pack_into("<3f", payload, 0, 0, 0, 0)
    struct.pack_into("<3f", payload, 16, 0, 0, 0)
    struct.pack_into("<3f", payload, 32, 1, 1, 1)
    # 9010 bag1/kona give the normal endpoints their RGBA 59 FF FF FF.
    # The two Ready support flashes keep the source 3/16-frame fade. Their
    # cyan tints are compensated for GU's narrower alpha-blended pass.
    effects = (
        (BUG_EFFECT, BUG_UID, wirebug_effect(template, 96)),
        (HANG_EFFECT, HANG_UID, wirebug_effect(template, 640)),
        (GLOW_EFFECT, GLOW_UID, glow_effect(glow, 36)),
        (HANG_GLOW_EFFECT, HANG_GLOW_UID, glow_effect(glow, 640)),
        (READY_FLASH, READY_FLASH_UID, glow_effect(glow, 0, 3, 0xE8F0F0B0, 0.62)),
        (READY_LIGHT, READY_LIGHT_UID, glow_effect(glow, 0, 16, 0xE0FFF883, 0.45)),
        ("effect/rise_cb/wirebug_arrive", WIRE_ARRIVE_UID, glow_effect(glow, 0, 8, 0xD4FFFF91, 0.72)),
        ("effect/rise_cb/wirebug_motes", WIRE_MOTES_UID,
         glow_effect(glow, 3, 20, 0xD6ECD05C, 1.45, WIRE_MOTES_ATLAS)),
        # Source 250:500/501 Color0. Scale the baked core for GU's quest camera.
        ("effect/rise_cb/pin_impact", PIN_IMPACT_UID,
         glow_effect(glow, 1600, 6, 0xFF549CE5, 1.55, PIN_ATLAS)),
        ("effect/rise_cb/pin_element", PIN_ELEMENT_UID,
         glow_effect(glow, 1600, 6, 0xFF69E7A6, 1.55, PIN_ATLAS)),
    )
    # All are GU type-0 sprite generators. The sustained layers are
    # refreshed before their expiry while the corresponding buff is active.
    effects += (
        ("effect/rise_cb/saw_rim", 0x3e70, glow_effect(glow, 84, 5, 0xF047DFFF, .74)),
        ("effect/rise_cb/red_shield", 0x3e71, glow_effect(glow, 84, 5, 0xE74531FF, 1.04)),
        ("effect/rise_cb/red_sword", 0x3e80, glow_effect(glow, 84, 5, 0xF85E62FF, 1.14)),
        ("effect/rise_cb/shield_spark", 0x3e82, glow_effect(glow, 84, 4, spark_color, 1.44, SHIELD_SPARK_ATLAS)),
        ("effect/rise_cb/saed_impact", 0x3e72, glow_effect(glow, keep, fade, impact_color, 1.70, IMPACT_ATLAS)),
        ("effect/rise_cb/swap_red", 0x3e79, glow_effect(glow, 3, 18, 0xF45765FF, SCROLL_BODY_SCALE, GLOW_ATLAS)),
        ("effect/rise_cb/swap_blue", 0x3e7a, glow_effect(glow, 3, 18, 0xF4FDC251, SCROLL_BODY_SCALE, GLOW_ATLAS)),
        ("effect/rise_cb/redirection", 0x3e7b, glow_effect(glow, 2, 17, 0xFF9FE5FF, REDIRECTION_BODY_SCALE, GLOW_ATLAS)),
        ("effect/rise_cb/swap_flash", 0x3e7c, glow_effect(glow, 4, 12, 0xFFFFFFDF, 32.0, BODY_FLASH_ATLAS)),
        ("effect/rise_cb/redirection_flash", 0x3e7d,
         glow_effect(glow, 4, 14, 0xFFFFF9D4, 65.0, REDIRECTION_FLASH_ATLAS)),
        ("effect/rise_cb/swap_arc", 0x3e7e, glow_effect(glow, 4, 20, 0xFFFFC44F, 56.0, SCROLL_ARC_ATLAS)),
        ("effect/rise_cb/swap_wake", 0x3e7f, glow_effect(glow, 4, 23, 0xF0FDF98F, 60.0, SCROLL_ARC_ATLAS)),
        ("effect/rise_cb/vent_steam", 0x3e89, glow_effect(glow, 1, 25, 0xEEFFFBF7, 26.0, STEAM_ATLAS)
         if steam is not None else glow_effect(glow, 5, 20, 0xEEFFFBF7, 26.0, STEAM_ATLAS)),
        ("effect/rise_cb/vent_steam_core", 0x3e8a, glow_effect(glow, 1, 8, 0xF8FFFFFF, 15.0, STEAM_ATLAS)
         if steam is not None else glow_effect(glow, 4, 15, 0xF8FFFFFF, 15.0, STEAM_ATLAS)),
    )
    # Indexed by GU weapon property 17: neutral, fire, water, thunder, dragon, ice.
    colors = (0xE5FFE5FF, 0xF03567FF, 0xECFFB042, 0xE861E9FF, 0xEEB261EA, 0xECFFD59C)
    for index, color in enumerate(colors):
        name = f"effect/rise_cb/saed_element_{index}"
        if index and index in source_columns:
            texture, tint, _, appear, keep, fade, refraction = source_columns[index]
            atlas = name + "_atlas"
            bug[atlas, TEX] = (0x40000000 | len(texture), texture)
            bug[atlas, EAN] = common["effect/base/cm300_101", EAN]
            effect = glow_effect(glow, keep, fade, tint, 2.14, atlas, appear, bool(refraction))
        else:
            effect = glow_effect(glow, 7, 21, color, 2.14, ELEMENT_ATLAS)
        effects += ((name, 0x3e73 + index, effect),)
    delays = [source_columns[index][2] if index in source_columns else 0 for index in range(len(colors))]
    (latest / "source_phial_fx.h").write_text(
        f"#define RISE_CB_SOURCE_PHIAL_AUDIO {int(local_source_feedback)}\n"
        f"enum {{ AIRDASH_IMPACT_UID = {AIRDASH_IMPACT_UID} }};\n"
        "static const unsigned source_phial_delays[] = {" + ", ".join(map(str, delays)) + "};\n",
        encoding="ascii")
    # 50:10 uses 40_0001's small discharge at _j004 with EPV scale 1.1.
    # 50:20 selects its sword group at _j004 - .7 m Z. 50:30 uses 50_0001
    # with EPV -.3 m Z and emitter offset (-.15, 0, .8) m.
    rgb = ((204,112,20), (204,51,20), (6,104,153), (8,73,204), (153,15,15), (61,153,138))
    families = (
        ("shield_phial", 0x3e83, 1.85 * 1.1, 4, 4, 0., 0.),
        ("sword_phial", 0x3ea0, 1.45, 2, 6, 0., -70.),
        ("discharge_phial", 0x3ea6, 1.85, 8, 8, -15., 50.),
    ) if local_source_feedback else (("shield_phial", 0x3e83, 1.85, 84, 5, 0., 0.),)
    phial_specs = []
    for label, first, size, keep, fade, x, z in families:
        for index, (r, g, b) in enumerate(rgb):
            color = r | (g << 8) | (b << 16) | 0xff000000
            name, uid = f"effect/rise_cb/{label}_{index}", first + index
            effects += ((name, uid, glow_effect(glow, keep, fade, color, size, SHIELD_PHIAL_ATLAS)),)
            refresh = keep + fade - 2 if local_source_feedback else 78
            phial_specs.append(f'    {{"{name}", {uid}, {refresh}, {x:.1f}f, {z:.1f}f}},')
    (latest / "shield_phial_fx.h").write_text(
        "static const struct ShieldPhialFx { const char *path; unsigned uid, refresh; float x, z; }\n"
        "shield_phial_fx[] = {\n" + "\n".join(phial_specs) + "\n};\n"
        "enum { SHIELD_PHIAL_EFFECTS = sizeof(shield_phial_fx) / sizeof(*shield_phial_fx) };\n",
        encoding="ascii")
    if counter_ring:
        atlas = "effect/rise_cb/cpp_charge_ring_atlas"
        ring_texture, ring_color = counter_ring
        bug[atlas, TEX] = (0x40000000 | len(ring_texture), ring_texture)
        bug[atlas, EAN] = common["effect/base/cm300_101", EAN]
        effects += (("effect/rise_cb/cpp_charge_ring", 0x3e8b,
                     glow_effect(glow, 0, 44, ring_color, 3.8, atlas)),)
    if impact:
        # 20_0040 reuses the 20_0030 core mesh with a two-frame hold.
        effects += (("effect/rise_cb/airdash_phial_impact", AIRDASH_IMPACT_UID,
                     glow_effect(glow, 2, 0, impact_color, 1.70, IMPACT_ATLAS)),)
    layer_lines = ["/* SOURCE_BODY_LAYER rows for the selected Switch effect layers. */"]
    body_atlases = set()
    for index, (label, texture, tint, scale, delay, appear, keep, fade) in enumerate(body_layers):
        name = "effect/rise_cb/" + label.lower()
        uid = source_body_uid(index)
        atlas = "effect/rise_cb/aed_phial_buildup_atlas" if label == "AED_ELEMENT_BUILDUP" else name + "_atlas"
        if atlas not in body_atlases:
            bug[atlas, TEX] = (0x40000000 | len(texture), texture)
            bug[atlas, EAN] = common["effect/base/cm300_101", EAN]
            body_atlases.add(atlas)
        elif texture != bug[atlas, TEX][1]:
            raise ValueError(f"Different texture for shared atlas {atlas}")
        effect = glow_effect(glow, keep, fade, tint, scale, atlas, appear)
        effects += ((name, uid, effect),)
        layer_lines.append(f'SOURCE_BODY_LAYER({label}, "{name}", {uid}, {delay}, {appear + keep + fade})')
    if not body_layers:
        for index, (_, _, label, _) in enumerate(SOURCE_BODY_LAYERS):
            uid = source_body_uid(index)
            layer_lines.append(f'SOURCE_BODY_LAYER({label}, "effect/rise_cb/{label.lower()}", {uid}, 0, 0)')
    (latest / "source_body_fx.h").write_text("\n".join(layer_lines) + "\n", encoding="ascii")
    bank = bytearray(pel[:8] + struct.pack("<3I", 0, 0, len(effects)))
    if len({uid for _, uid, _ in effects}) != len(effects):
        raise ValueError("Duplicate Charge Blade effect UID")
    for path, uid, effect in effects:
        bug[path, EFX] = (0x40000000 | len(effect), effect)
        struct.pack_into("<H", payload, 48, uid)
        bank.extend(bytes([len(path)]) + path.encode() + b"\x01\0" + payload)
    bank = bytes(bank)
    bug[WIRE_PEL, PEL] = (0x40000000 | len(bank), bank)
    gu_saed_members = add_gu_saed_effects(bug, common)
    selected, _, missing = dependency_closure(bug, [(WIRE_PEL, PEL)], pel_groups)
    expected_count = (26 + len(effects) + gu_saed_members +
                      2 * (len(body_atlases) + bool(counter_ring) + len(phial_layers) - bool(impact)))
    if missing or len(selected) != expected_count:
        raise ValueError(f"Wire effect dependency graph: {len(selected)}/{expected_count} members, missing {missing}")
    members = {key: value for key, value in bug.items() if key in selected}

    out = latest / "romfs/nativeNX/arc/forge/rise_cb_wire.arc"
    out.parent.mkdir(parents=True, exist_ok=True)
    archive = pack(members)
    assert entries(archive) == members
    out.write_bytes(archive)
    print(f"Charge Blade wirebug ARC: {len(members)} members, {len(archive)} bytes")
    return aiki_ribbon, saw_ribbon


if __name__ == "__main__":
    build_wire_fx(ROOT / "02_build/latest/rise_charge_blade")
