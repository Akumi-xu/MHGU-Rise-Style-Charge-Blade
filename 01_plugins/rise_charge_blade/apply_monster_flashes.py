"""Recolor the private Charge Blade flash bank with two native monster donors."""

import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

import numpy as np
from PIL import Image, ImageOps

from rebuild_gu_vfx import (
    FORGE_ARC, NATIVE_ARC, PRIVATE, TEX, decode_tex, encode_tex, entries,
    finish_bank, load_mask, parse_tex, set_member, sprite,
)
from replace_gu_move_fx import PLUGIN, WIRE_BANK


def colored_layer(stamps, edge, core):
    alpha = np.asarray(sprite(*stamps), dtype=np.float32) / 255
    heat = np.clip((alpha - .28) / .72, 0, 1)[..., None]
    color = np.asarray(edge) + heat * (np.asarray(core) - np.asarray(edge))
    pixels = np.dstack((color, 255 * alpha ** .70))
    return Image.fromarray(np.rint(pixels).astype(np.uint8))


def layered_texture(*layers):
    image = Image.new("RGBA", (256, 256))
    for stamps, edge, core in layers:
        image = Image.alpha_composite(image, colored_layer(stamps, edge, core))
    return encode_tex(np.asarray(image), fmt="DXT5", mip_count=1)


def feather_edges(mask, fraction=.23):
    # Some native sheets have a hard rectangle around the light's outer haze.
    # Fade that rectangle before rotating and reusing the sprite on the player.
    x = np.linspace(0, 1, mask.width)
    y = np.linspace(0, 1, mask.height)
    horizontal = np.clip(np.minimum(x, 1 - x) / fraction, 0, 1)
    vertical = np.clip(np.minimum(y, 1 - y) / fraction, 0, 1)
    fade = np.sin(np.pi / 2 * vertical[:, None]) ** 2 * np.sin(np.pi / 2 * horizontal) ** 2
    return Image.fromarray(np.rint(np.asarray(mask) * fade).astype(np.uint8))


def valstrax_atlases(donor):
    # The wing-jet branch of em086_00_301 references this tapered jet and wake.
    jet = feather_edges(load_mask(donor, "em086_00_002"), .10)
    hot = load_mask(donor, "em086_00_000")
    wake = feather_edges(load_mask(donor, "cm101_000"))
    glow = load_mask(donor, "cm100_001_GSM")
    ruby = ((229, 12, 52), (255, 59, 111))
    rose = ((245, 28, 108), (255, 128, 163))
    heated = ((255, 52, 84), (255, 204, 183))
    white = ((255, 98, 128), (255, 236, 214))

    return {
        "red_sword": layered_texture(
            (((glow, (166, 85), (129, 128), 25, .52),), *ruby),
            (((wake, (158, 76), (129, 126), 25, .68),), *rose),
            (((jet, (42, 186), (129, 128), -63),), *heated),
            (((hot, (66, 24), (154, 113), 24, .76),), *white),
        ),
        "red_sword_start": layered_texture(
            (((glow, (192, 106), (126, 130), 33, .70),), *ruby),
            (((wake, (171, 126), (119, 131), 25, .92),), *rose),
            (((jet, (74, 202), (128, 128), -54),), *heated),
            (((hot, (99, 47), (148, 112), 29, .95),), *white),
        ),
        "red_shield": layered_texture(
            (((glow, (152, 144), (128, 129), 0, .61),), *ruby),
            (((wake, (167, 130), (130, 129), 15, .73),), *rose),
            (((jet, (35, 122), (97, 132), -137, .86),
              (jet, (35, 122), (159, 132), 137, .86)), *heated),
            (((hot, (53, 43), (128, 126), 0, .86),), *white),
        ),
        "red_shield_attach": layered_texture(
            (((glow, (182, 155), (128, 128), 0, .62),), *ruby),
            (((wake, (194, 159), (128, 128), 12, .82),), *rose),
            (((jet, (54, 147), (93, 123), -116),
              (jet, (54, 147), (163, 123), 116)), *heated),
            (((hot, (80, 69), (128, 124)),), *white),
        ),
        "torso_charge": layered_texture(
            (((glow, (170, 148), (128, 128), 0, .72),), *ruby),
            (((wake, (175, 159), (128, 132), -20, .85),), *rose),
            (((jet, (48, 149), (100, 132), -54),
              (jet, (48, 149), (156, 132), 54)), *heated),
            (((hot, (91, 76), (128, 126)),), *white),
        ),
        "sword_charge_spark": layered_texture(
            (((glow, (147, 91), (127, 130), -34, .66),), *ruby),
            (((wake, (149, 104), (128, 132), -25, .82),), *rose),
            (((jet, (48, 163), (128, 128), 59),), *heated),
            (((hot, (66, 38), (105, 111), -27, .91),), *white),
        ),
        "saw_rim": layered_texture(
            (((glow, (161, 146), (127, 128), 0, .56),), *ruby),
            (((wake, (185, 162), (131, 129), 41, .95),), *rose),
            (((jet, (44, 160), (113, 110), -67),
              (jet, (38, 145), (143, 151), 113, .84)), *heated),
            (((hot, (78, 31), (150, 96), 17, .96),), *white),
        ),
    }


def boltreaver_atlases(donor):
    # The body corona comes from em081_04_002. The long and hooked forks are
    # cut from the exclusive blue Boltreaver atlas and the 015/017 lightning.
    corona = feather_edges(load_mask(donor, "cm200_218_GSM"))
    glow = load_mask(donor, "cm100_001_GSM")
    fork = load_mask(donor, "em081_04_000", (.01, .015, .67, .215))
    hook = load_mask(donor, "em081_04_000", (.51, .52, .99, .99))
    bolt = load_mask(donor, "cm100_010", (.24, 0, .50, 1))
    reflected_fork = ImageOps.mirror(fork)
    violet = ((70, 43, 236), (141, 112, 255))
    blue = ((13, 78, 246), (57, 167, 255))
    cyan = ((8, 163, 255), (90, 244, 255))
    ice = ((56, 176, 255), (228, 247, 255))

    return {
        "torso_swap": layered_texture(
            (((corona, (181, 173), (119, 129), -27, .71),), *violet),
            (((glow, (154, 120), (128, 128), -23, .78),), *blue),
            (((fork, (154, 68), (135, 123), 24, .99),
              (hook, (105, 120), (135, 144), 14, .87)), *cyan),
            (((glow, (83, 89), (119, 131), 0, .95),), *ice),
        ),
        "torso_evade": layered_texture(
            (((corona, (163, 151), (113, 132), -35, .67),), *violet),
            (((glow, (160, 123), (128, 126), 24, .78),), *blue),
            (((reflected_fork, (165, 77), (132, 125), 34),
              (hook, (97, 111), (154, 127), -19, .76)), *cyan),
            (((glow, (85, 78), (115, 135), 0, .92),), *ice),
        ),
        "torso_aiki": layered_texture(
            (((corona, (173, 166), (128, 123), 35, .77),), *violet),
            (((hook, (132, 127), (124, 146), 18, .84),
              (glow, (133, 120), (128, 130), 0, .78)), *blue),
            (((fork, (174, 74), (121, 131), -13),
              (reflected_fork, (94, 68), (149, 112), 22, .84)), *cyan),
            (((glow, (82, 79), (128, 130)),), *ice),
        ),
        "torso_counter": layered_texture(
            (((corona, (181, 183), (122, 118), 23, .86),
              (corona, (160, 180), (144, 136), 158, .66)), *violet),
            (((glow, (162, 150), (128, 128), 0, .87),), *blue),
            (((bolt, (71, 190), (133, 122), 35, .89),
              (reflected_fork, (173, 69), (134, 130), -16),
              (hook, (109, 118), (117, 134), 11, .84)), *cyan),
            (((glow, (104, 105), (128, 128)),), *ice),
        ),
    }


def remake_wire(archive):
    members = entries(archive)
    valstrax = entries((NATIVE_ARC / "enemy/em086_00.arc").read_bytes())
    boltreaver = entries((NATIVE_ARC / "enemy/em081_04.arc").read_bytes())
    atlases = valstrax_atlases(valstrax)
    blue_atlases = boltreaver_atlases(boltreaver)
    for name, blob in blue_atlases.items():
        pixels = np.asarray(decode_tex(parse_tex(blob)).convert("RGBA"), dtype=np.int16)
        visible = pixels[..., 3] >= 24
        if np.any(visible & (pixels[..., 2] < pixels[..., 0])):
            raise ValueError(f"Warm color in Boltreaver flash {name}")
    atlases.update(blue_atlases)
    for name, blob in atlases.items():
        key = PRIVATE + name + "_atlas", TEX
        if key not in members:
            raise ValueError(f"Missing original atlas {name}")
        set_member(members, key, blob)
    return finish_bank(members, WIRE_BANK)


def build_package(base, output, nro):
    if base.resolve() == output.resolve():
        raise ValueError("Write the monster flashes to a separate package")
    plugin = nro.read_bytes()
    if plugin[0x10:0x14] != b"NRO0":
        raise ValueError(f"Expected a Forge NRO in {nro}")
    wire = FORGE_ARC + "rise_cb_wire.arc"
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(base) as old:
        note = old.read("说明.txt").decode("utf-8-sig").splitlines()
        note[0] = "崛起风格盾斧 v0.11.7-Recomp 双怪物特效试玩"
        note[2:2] = [
            "天彗龙翼喷流用于红剑、红盾、A 蓄力和电锯，配以赤红、玫红和暖白。",
            "青电主电龙的分叉电光用于切书、先驱、合气和完全充能反击成功，配以蓝紫、青蓝和冰白。",
            "猎人闪光扩到全身。剑刃光从根部向尖端流动，盾光沿盾面运动，锯光跟随转子。",
        ]
        changed = {
            wire: remake_wire(old.read(wire)),
            PLUGIN: plugin,
            "说明.txt": ("\r\n".join(note) + "\r\n").encode("utf-8-sig"),
        }
        temp = output.with_suffix(".tmp")
        with ZipFile(temp, "w", ZIP_DEFLATED, compresslevel=6) as target:
            for name in old.namelist():
                target.writestr(name, changed[name] if name in changed else old.read(name))
        temp.replace(output)
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="v0.11.6-Recomp package")
    parser.add_argument("output", type=Path)
    parser.add_argument("--nro", required=True, type=Path)
    args = parser.parse_args()
    build_package(args.base, args.output, args.nro)
