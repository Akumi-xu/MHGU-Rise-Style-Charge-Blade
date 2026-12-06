"""Increase the visibility of the Rise Charge Blade's installed GU effects."""

import argparse
from pathlib import Path
import struct
from zipfile import ZIP_DEFLATED, ZipFile

import numpy as np

from rebuild_gu_vfx import (
    EAN, EFX, FORGE_ARC, PEL, PRIVATE, TEX, decode_tex, encode_tex, entries,
    finish_bank, parse_tex, set_member,
)
from replace_gu_move_fx import LINE_BANK, WIRE_BANK


SPRITE_SCALE = {
    "torso_charge": 1.90, "torso_swap": 1.86, "torso_evade": 1.90,
    "torso_aiki": 1.95, "torso_counter": 2.00,
    "red_sword": 2.12, "red_shield": 2.16, "saw_rim": 2.24,
    "red_sword_start": 1.98, "red_shield_attach": 2.00, "equipment_spark": 1.75,
    "sword_charge_spark": 1.82, "shield_spark": 1.83, "weapon_spark_flash": 1.45,
    "wirebug_glow": 1.70, "wirebug_hang_glow": 1.70, "wirebug_arrive": 1.60,
    "wirebug_motes": 1.40, "ready_flash": 1.55, "ready_light": 1.50,
    "vent_steam": 1.32, "vent_steam_core": 1.45,
    "saed_gu_core": 1.45, "saed_gu_electric": 1.72,
    "saed_impact_electric": 1.60, "saed_element_2": 1.21,
}
SOFT_FLASHES = {
    "torso_charge", "torso_swap", "torso_evade", "torso_aiki", "torso_counter",
    "red_sword", "red_sword_start", "red_shield", "red_shield_attach", "saw_rim",
    "equipment_spark", "sword_charge_spark", "shield_spark",
}


def scale_field(data, offset, gain):
    value, = struct.unpack_from("<f", data, offset)
    if not 0 < value < 1000:
        raise ValueError(f"Unexpected effect size {value}")
    struct.pack_into("<f", data, offset, value * gain)


def boost_color(data, offset, rgb_gain, alpha_gain):
    for channel, gain in enumerate((rgb_gain, rgb_gain, rgb_gain, alpha_gain)):
        data[offset + channel] = min(255, round(data[offset + channel] * gain))


def boost_wire(archive):
    members = entries(archive)
    bank = WIRE_BANK, PEL
    move_before_pel = {}
    past_pel = False
    for key, (_, original) in list(members.items()):
        path, kind = key
        if key == bank:
            past_pel = True
        if kind != EFX or not path.startswith(PRIVATE):
            continue
        data = bytearray(original)
        primitive, = struct.unpack_from("<I", data, 52)
        if primitive & 0xff == 5:
            # The insect model already has a dedicated halo and arrival flash.
            continue
        if primitive & 0xff:
            raise ValueError(f"Expected a native sprite in {path}")
        unit = 48 + (primitive >> 8)
        name = path.removeprefix(PRIVATE)
        scale_field(data, unit + 40, SPRITE_SCALE.get(name, 1.38))
        # Keep the water layer's scene-sampling parameters and color intact.
        if name != "saed_element_2":
            scale_field(data, unit + 32, 1.46 if name in SOFT_FLASHES else 1.24)
            for offset in (unit + 72, unit + 76):
                boost_color(data, offset, 1.13, 1.16)
        set_member(members, key, bytes(data))

        if name in SOFT_FLASHES:
            atlas = path + "_atlas", TEX
            old = parse_tex(members[atlas][1])
            pixels = decode_tex(old).convert("RGBA")
            rgb = np.asarray(pixels).copy()
            alpha = rgb[:, :, 3].astype(np.float32) / 255
            rgb[:, :, 3] = np.rint(255 * alpha ** .64).astype(np.uint8)
            set_member(members, atlas, encode_tex(rgb, fmt="DXT5", mip_count=1))

        if past_pel:
            atlas = data[unit + 0x70:unit + 0xb0].split(b"\0", 1)[0].decode()
            for resource in ((atlas, TEX), (atlas, EAN), key):
                move_before_pel[resource] = members[resource]

    # The loader needs the sprite and its texture ready before it binds the PEL.
    ordered = {}
    for key, value in members.items():
        if key == bank:
            ordered.update(move_before_pel)
        if key not in move_before_pel:
            ordered[key] = value
    return finish_bank(ordered, WIRE_BANK)


def boost_lines(archive):
    members = entries(archive)
    for key, (_, original) in list(members.items()):
        path, kind = key
        if kind != EFX or not path.startswith(PRIVATE):
            continue
        data = bytearray(original)
        primitive, = struct.unpack_from("<I", data, 52)
        if primitive & 0xff != 1:
            raise ValueError(f"Expected a native polyline in {path}")
        unit = 48 + (primitive >> 8)
        scale_field(data, unit + 0x180, 1.43)
        scale_field(data, unit + 32, 1.22)
        set_member(members, key, bytes(data))
    return finish_bank(members, LINE_BANK)


def build_package(base, output):
    if base.resolve() == output.resolve():
        raise ValueError("Write the stronger version to a separate package")
    wire = FORGE_ARC + "rise_cb_wire.arc"
    line = FORGE_ARC + "rise_cb_line.arc"
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(base) as old:
        note = old.read("说明.txt").decode("utf-8-sig").splitlines()
        note[0] = "崛起风格盾斧 v0.11.6-Recomp 特效加强试玩"
        note[2:2] = [
            "加强躯干闪光、剑盾附着、强化起手、电锯、飞丝、蒸汽与瓶爆的可见光效。",
            "强化起手的光仍从剑根向剑尖、从盾心向盾缘运动。完全充能反击沿用上版放线轨迹。",
        ]
        changed = {
            wire: boost_wire(old.read(wire)),
            line: boost_lines(old.read(line)),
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
    parser.add_argument("base", type=Path, help="v0.11.5-Recomp package")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    build_package(args.base, args.output)
