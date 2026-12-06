"""Rebuild the Charge Blade's private visual banks using a verified local package."""

import argparse
from pathlib import Path
import struct
import sys
from zipfile import ZIP_DEFLATED, ZipFile

import numpy as np
from PIL import Image, ImageChops, ImageOps

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "05_reference/fx_test23/source_reference"),
               str(ROOT / "06_tools/appearance_studio/vendor")]
from build_effect_assets import entries, pack, pel_groups
from effect_resource_graph import dependency_closure
from texwrite import decode_tex, encode_tex, parse_tex

TEX, EAN, EFX, PEL = 0x241F5DEB, 0x4E397417, 0x6D5AE854, 0x5A525C16
PRIVATE = "effect/rise_cb/"
FORGE_ARC = "romfs/nativeNX/arc/forge/"
NATIVE_ARC = ROOT / "04_assets/MHGU_romfs/romfs/nativeNX/arc"
DONOR_ARCS = {
    "common": "shell/pl/com.arc",
    "boltreaver": "enemy/em081_04.arc",
    "zinogre": "enemy/em057_00.arc",
    "teostra": "enemy/em027_00.arc",
    "brachydios": "enemy/em063_00.arc",
    "ukanlos": "enemy/em038_00.arc",
}


def load_mask(archive, name, region=None):
    blob = archive[f"effect/base/{name}_HQ_NOMIP", TEX][1]
    rgba = decode_tex(parse_tex(blob)).convert("RGBA")
    mask = rgba.getchannel("A")
    if mask.getextrema() == (255, 255):
        mask = ImageOps.grayscale(rgba)
    if region:
        width, height = mask.size
        left, top, right, bottom = region
        mask = mask.crop((round(left * width), round(top * height),
                          round(right * width), round(bottom * height)))
    mask = mask.point(lambda value: max(0, value - 6))
    box = mask.getbbox()
    if box is None:
        raise ValueError(f"Empty mask in {name}")
    return ImageOps.autocontrast(mask.crop(box))


def stamp(target, source, size, center=(128, 128), angle=0, opacity=1.):
    part = source.resize(size, Image.Resampling.LANCZOS)
    if angle:
        part = part.rotate(angle, resample=Image.Resampling.BICUBIC, expand=True)
    if opacity != 1.:
        part = part.point(lambda alpha: round(alpha * opacity))
    overlay = Image.new("L", target.size)
    overlay.paste(part, (center[0] - part.width // 2, center[1] - part.height // 2))
    return ImageChops.lighter(target, overlay)


def sprite(*stamps):
    mask = Image.new("L", (256, 256))
    for layer in stamps:
        mask = stamp(mask, *layer)
    return mask


def paint_atlases(donors):
    common = donors["common"]
    hot = load_mask(common, "cm110_001_GSM")
    halo = load_mask(common, "cm100_001_GSM")
    sphere = load_mask(common, "cm139_000")
    cloud = load_mask(common, "cm100_003")

    bolt = load_mask(donors["boltreaver"], "em081_04_000", (.01, .01, .66, .21))
    fork = load_mask(donors["boltreaver"], "em081_04_000", (.53, .53, .99, .99))
    streak = load_mask(donors["zinogre"], "cm200_212", (0., .21, 1., .76))
    flame = load_mask(donors["teostra"], "em027_00_000", (.015, .07, .36, .41))
    blast = load_mask(donors["brachydios"], "em063_00_000", (.015, .018, .47, .44))
    frost = load_mask(donors["ukanlos"], "em038_00_000", (.51, .015, .89, .34))

    axis = (np.arange(256) + .5) / 128. - 1.
    radius = np.hypot(axis[:, None], axis[None, :])
    edge = np.clip((1. - radius) * 4, 0, 1)
    hollow = np.clip((radius - .58) / .27, 0, 1) * edge
    ring = ImageChops.multiply(sphere.resize((256, 256)), Image.fromarray(np.uint8(hollow * 255)))
    soft_cloud = ImageChops.multiply(cloud.resize((256, 256)), Image.fromarray(np.uint8(edge * 255)))

    spark = sprite((streak, (202, 33), (127, 128), 31),
                   (streak, (150, 25), (131, 129), -49, .68),
                   (hot, (84, 84)))
    arc = sprite((bolt, (215, 40), (121, 115), -20),
                 (fork, (103, 101), (163, 156), -17, .66))
    warm_core = sprite((halo, (218, 202), (128, 132), 0, .74),
                       (blast, (177, 150), (128, 128), 0, .87),
                       (hot, (118, 102), (126, 133)))
    shock = sprite((ring, (234, 139), (128, 139), 0, .92),
                   (blast, (112, 94), (128, 127), 0, .58))
    flash = sprite((halo, (192, 192), (128, 128), 0, .69),
                   (streak, (217, 51), (128, 126), 19),
                   (hot, (96, 96)))
    gather = sprite((ring, (228, 205), (128, 132)),
                    (halo, (128, 128), (128, 130), 0, .68),
                    (hot, (70, 70), (128, 130), 0, .74))
    return {
        "wirebug_glow_atlas": sprite((halo, (204, 204), (128, 128), 0, .69),
                                    (streak, (202, 31), (128, 128), 23, .78),
                                    (hot, (112, 112))),
        "body_flash_atlas": flash,
        "scroll_arc_atlas": sprite((ring, (240, 144), (125, 141), 22),
                                  (streak, (222, 28), (135, 119), -12, .83)),
        "redirection_flash_atlas": sprite((streak, (236, 40)), (hot, (96, 96))),
        "shield_steam_atlas": sprite((soft_cloud, (150, 225), (125, 120), 13, .78),
                                     (soft_cloud, (115, 166), (146, 145), -18, .76),
                                     (halo, (97, 151), (123, 143), 0, .75)),
        "phial_impact_atlas": warm_core,
        "phial_element_atlas": shock,
        "pin_atlas": sprite((halo, (130, 130), (128, 128), 0, .83),
                            (fork, (120, 130), (126, 132), -12, .80),
                            (hot, (89, 89))),
        "shield_spark_atlas": spark,
        "shield_phial_atlas": arc,
        "saed_element_1_atlas": sprite((blast, (168, 156), (128, 157), 0, .66),
                                      (flame, (176, 220), (128, 120)),
                                      (hot, (86, 105), (130, 160))),
        "saed_element_3_atlas": sprite((halo, (160, 160), (128, 134), 0, .58),
                                      (bolt, (214, 55), (122, 124), -53),
                                      (fork, (156, 145), (142, 147), -15)),
        "saed_element_4_atlas": sprite((blast, (152, 170), (128, 144), -8, .72),
                                      (fork, (181, 166), (127, 123), 47),
                                      (hot, (115, 143), (123, 137), 0, .80)),
        "saed_element_5_atlas": sprite((frost, (177, 205), (128, 110)),
                                      (ring, (226, 94), (128, 174), 0, .83),
                                      (halo, (114, 125), (129, 154), 0, .74)),
        "cpp_charge_ring_atlas": gather,
        "switch_sign_atlas": gather,
        "switch_line_atlas": sprite((streak, (236, 33), (128, 130), 24),
                                    (streak, (192, 24), (126, 137), -26, .63)),
        "switch_core_atlas": flash,
        "aiki_ready_atlas": gather,
        "aiki_line_atlas": sprite((streak, (241, 23)), (hot, (68, 68))),
        "aiki_core_atlas": flash,
        "phial_casing_flash_atlas": spark,
        "weapon_spark_flash_atlas": spark,
        "airdash_phial_ring_atlas": shock,
        "airdash_phial_flash_atlas": warm_core,
        "pin_phial_burst_atlas": sprite((blast, (185, 159)), (bolt, (207, 34), (132, 130), 39)),
        "aed_phial_buildup_atlas": arc,
        "cpp_charge_halo_atlas": gather,
        "cpp_charge_flash_atlas": flash,
        "saed_impact_electric_atlas": arc,
        "saed_gu_core_atlas": warm_core,
        "saed_gu_electric_atlas": arc,
        "red_shield_atlas": sprite((halo, (162, 162), (128, 128), 0, .74),
                                   (ring, (233, 209)), (hot, (96, 96))),
        "red_sword_atlas": sprite((streak, (178, 54), (128, 128), -23),
                                  (halo, (143, 137), (128, 128), 0, .77),
                                  (hot, (74, 74))),
        "saw_rim_atlas": spark,
    }


def set_member(members, key, blob):
    flags = members.get(key, (0x40000000, None))[0]
    members[key] = ((flags & 0xe0000000) | len(blob), blob)


def encode_mask(mask):
    pixels = Image.new("RGBA", mask.size, "white")
    pixels.putalpha(mask)
    return encode_tex(np.asarray(pixels), fmt="RGBA8", mip_count=1)


def sprite_offset(data, name):
    marker, = struct.unpack_from("<I", data, 52)
    if marker & 0xff:
        raise ValueError(f"Expected a native sprite for {name}")
    return 48 + (marker >> 8)


def bind_sprite(members, name):
    atlas = PRIVATE + name + "_atlas"
    key = (PRIVATE + name, EFX)
    data = bytearray(members[key][1])
    sprite_at = sprite_offset(data, name)
    old = PRIVATE + "wirebug_glow_atlas"
    for offset in (sprite_at + 0x70, sprite_at + 0x130):
        if data[offset:offset + 64].split(b"\0", 1)[0] != old.encode():
            raise ValueError(f"Unexpected atlas reference for {name}")
        data[offset:offset + 64] = atlas.encode().ljust(64, b"\0")
    members[atlas, EAN] = members[old, EAN]
    set_member(members, key, bytes(data))


def finish_bank(members, bank):
    selected, _, missing = dependency_closure(members, [(bank, PEL)], pel_groups)
    if missing or set(selected) != set(members):
        raise ValueError(f"Invalid dependencies for {bank}: {missing}, unused {set(members) - selected}")
    data = pack(members)
    if entries(data) != members:
        raise ValueError(f"ARC did not round-trip for {bank}")
    return data


def remake_wire(archive, donors):
    members = entries(archive)
    for name in ("red_shield", "red_sword", "saw_rim"):
        bind_sprite(members, name)
    for name, mask in paint_atlases(donors).items():
        key = (PRIVATE + name, TEX)
        if (key[0], EAN) not in members or not mask.getbbox():
            raise ValueError(f"Missing EAN or empty mask for {name}")
        set_member(members, key, encode_mask(mask))
    # The lightning should still read above the stock orange ground flare.
    name = "saed_gu_electric"
    key = (PRIVATE + name, EFX)
    pulse = bytearray(members[key][1])
    sprite_at = sprite_offset(pulse, name)
    struct.pack_into("<f", pulse, sprite_at + 40, 4.25)
    struct.pack_into("<2I", pulse, sprite_at + 72, 0xFFF5F6CF, 0xFFF5F6CF)
    set_member(members, key, bytes(pulse))
    return finish_bank(members, "effect/pel/pl/rise_cb_wire")


def remake_lines(archive, donors):
    members = entries(archive)
    streak = load_mask(donors["zinogre"], "cm200_212", (0., .21, 1., .76)).rotate(90, expand=True)
    bolt = load_mask(donors["boltreaver"], "em081_04_000", (.01, .01, .66, .21)).rotate(90, expand=True)
    for name, shape, width in (("line_atlas", streak, 11), ("travel_atlas", streak, 18),
                               ("counter_ring_atlas", bolt, 20), ("saw_ribbon_atlas", bolt, 33),
                               ("aiki_ribbon_atlas", streak, 24)):
        key = (PRIVATE + name, TEX)
        old = decode_tex(parse_tex(members[key][1])).convert("RGBA")
        mask = old.getchannel("A")
        donor = stamp(Image.new("L", mask.size), shape, (width, mask.height),
                      (mask.width // 2, mask.height // 2), opacity=.84)
        # Keep a continuous filament under the new texture, including short curves.
        blend = ImageChops.lighter(mask.point(lambda value: round(value * .60)), donor)
        set_member(members, key, encode_mask(blend))
    return finish_bank(members, "effect/pel/pl/rise_cb_line")


def rebuild_package(source, output, plugin):
    if source.resolve() == output.resolve():
        raise ValueError("Use a separate package output path")
    donors = {name: entries((NATIVE_ARC / path).read_bytes()) for name, path in DONOR_ARCS.items()}
    nro = plugin.read_bytes()
    if nro[0x10:0x14] != b"NRO0":
        raise ValueError(f"Expected a Forge NRO in {plugin}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(source) as base:
        changed = {
            FORGE_ARC + "rise_cb_wire.arc": remake_wire(base.read(FORGE_ARC + "rise_cb_wire.arc"), donors),
            FORGE_ARC + "rise_cb_line.arc": remake_lines(base.read(FORGE_ARC + "rise_cb_line.arc"), donors),
            "romfs/nativeNX/plugins/rise_charge_blade.nro": nro,
        }
        note = base.read("说明.txt").decode("utf-8-sig").splitlines()
        for index, line in enumerate(note):
            if line.startswith("基于普通榴弹超解球芯"):
                note[index] = "本包包含合并 R 标志。"
        note[0] = "崛起风格盾斧 v0.11.3-Recomp 特效重制试玩"
        note[2:2] = [
            "以 GU 共用和怪物素材重制主要招式特效，包括瓶爆、盾面和剑刃强化、蒸汽、电锯、翔虫丝线、疾替及合气。",
            "榴弹超解使用较小的贴地火光和浅青色电弧，强属性超解按武器属性选主效果。",
        ]
        changed["说明.txt"] = ("\r\n".join(note) + "\r\n").encode("utf-8-sig")
        temp = output.with_suffix(".tmp")
        with ZipFile(temp, "w", ZIP_DEFLATED, compresslevel=6) as candidate:
            for member in base.namelist():
                candidate.writestr(member, changed[member] if member in changed else base.read(member))
        temp.replace(output)
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base_package", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--nro", type=Path, required=True, help="matching local Forge build")
    args = parser.parse_args()
    rebuild_package(args.base_package, args.output, args.nro)
