"""Retune the torso and equipment flashes with native Boltreaver artwork."""

import argparse
from pathlib import Path
import struct
from zipfile import ZIP_DEFLATED, ZipFile

import numpy as np
from PIL import Image, ImageOps

from rebuild_gu_vfx import (
    EAN, EFX, FORGE_ARC, NATIVE_ARC, PEL, PRIVATE, TEX, encode_tex, entries,
    finish_bank, load_mask, pel_groups, set_member, sprite, sprite_offset,
)
from replace_gu_move_fx import PLUGIN, WIRE_BANK, rebind_atlas, replace_sprite

FLASHES = (
    # Keep the native sprite alive through the same frame as its torso cue.
    ("torso_charge", 31., (101, 148, 255), (218, 238, 255), 3, 16),
    ("torso_swap", 36., (80, 168, 255), (224, 249, 255), 4, 18),
    ("torso_evade", 29., (80, 217, 188), (216, 255, 242), 2, 15),
    ("torso_aiki", 34., (79, 185, 248), (221, 250, 255), 4, 16),
    ("torso_counter", 41., (77, 213, 246), (232, 255, 254), 5, 22),
    ("red_shield_attach", 5.4, (244, 65, 101), (255, 225, 204), 7, 15),
    ("equipment_spark", 7.8, (125, 151, 254), (236, 247, 255), 1, 5),
)


def gradient_texture(mask, edge, core):
    alpha = np.asarray(mask)
    heat = np.clip((alpha.astype(np.float32) - 75) / 170, 0, 1)[..., None]
    color = np.asarray(edge) + heat * (np.asarray(core) - np.asarray(edge))
    pixels = np.dstack((np.rint(color).astype(np.uint8), alpha))
    return encode_tex(pixels, fmt="DXT5", mip_count=1)


def add_flashes(members, shapes):
    key = WIRE_BANK, PEL
    bank = bytearray(members[key][1])
    groups = pel_groups(bank)
    if len(groups) != 3:
        raise ValueError("Expected the three native PEL groups")
    group = groups[2]
    count_at = 8 + sum(4 + sum(len(row["raw"]) for row in rows) for rows in groups[:2])
    for index, ((name, scale, edge, core, keep, fade), mask) in enumerate(zip(FLASHES, shapes, strict=True)):
        uid = 0x3ec5 + index
        path = PRIVATE + name
        atlas = path + "_atlas"
        if (path, EFX) in members or any(row["uid"] == uid for row in group):
            raise ValueError(f"Duplicate torso flash: {name}")
        if name == "equipment_spark":
            template_name, template_uid = "weapon_spark_flash", 16019
        else:
            template_name, template_uid = "swap_flash", 0x3e7c
        descriptor = next(row for row in group if row["uid"] == template_uid)
        data = bytearray(members[PRIVATE + template_name, EFX][1])
        unit = sprite_offset(data, name)
        rebind_atlas(data, unit, atlas)
        life = 48 + (struct.unpack_from("<I", data, 56)[0] >> 8)
        struct.pack_into("<4I", data, life, 0, keep, fade, 0)
        set_member(members, (path, EFX), bytes(data))
        replace_sprite(members, name, scale, "ffffffff")
        set_member(members, (atlas, TEX), gradient_texture(mask, edge, core))
        members[atlas, EAN] = members[PRIVATE + "body_flash_atlas", EAN]
        payload = bytearray(descriptor["raw"][descriptor["payload"]:])
        struct.pack_into("<H", payload, 48, uid)
        bank.extend(bytes([len(path)]) + path.encode() + b"\x01\0" + payload)
    struct.pack_into("<I", bank, count_at, len(group) + len(FLASHES))
    set_member(members, key, bytes(bank))
    for old, new in zip(groups, pel_groups(bank), strict=True):
        if [r["raw"] for r in old] != [r["raw"] for r in new[:len(old)]]:
            raise ValueError("An existing PEL record was modified")


def remake_wire(archive, counter_baseline):
    members = entries(archive)
    previous = entries(counter_baseline)
    cast_spark = PRIVATE + "weapon_spark_flash"
    for key in ((cast_spark, EFX), (cast_spark + "_atlas", TEX), (cast_spark + "_atlas", EAN)):
        members[key] = previous[key]
    donor = entries((NATIVE_ARC / "enemy/em081_04.arc").read_bytes())
    # These three masks are referenced by em081_04_002, the Monado donor.
    cloud = load_mask(donor, "cm200_218_GSM")
    ridge = load_mask(donor, "cm153_000", (0, 0, .23, .99))
    current = load_mask(donor, "cm100_010", (.24, 0, .50, 1))
    glow = load_mask(donor, "cm100_001_GSM")
    fork = load_mask(donor, "em081_04_000", (.51, .52, .99, .99))
    flip = ImageOps.mirror(cloud)
    current_tip = ImageOps.mirror(current)

    add_flashes(members, (
        sprite((cloud, (143, 176), (114, 115), 27, .84),
               (current, (67, 139), (150, 132), -23, .61), (glow, (105, 118), (128, 128))),
        sprite((cloud, (157, 153), (121, 113), -33, .88),
               (flip, (141, 109), (145, 148), 150, .63), (glow, (116, 102), (128, 127))),
        sprite((flip, (169, 133), (136, 125), -24, .82),
               (glow, (106, 128), (118, 129)), (fork, (119, 116), (143, 138), 15, .57)),
        sprite((cloud, (147, 163), (111, 109), 22, .86),
               (fork, (128, 115), (150, 141), -25, .73), (glow, (129, 109), (127, 129))),
        sprite((cloud, (154, 178), (121, 109), -19, .92),
               (flip, (146, 151), (143, 139), 164, .71),
               (current_tip, (57, 143), (163, 135), 31, .66), (glow, (124, 124), (127, 126))),
        sprite((cloud, (131, 156), (115, 121), 36, .86),
               (fork, (146, 149), (131, 133), 22, .71), (glow, (113, 105), (128, 128))),
        sprite((fork, (158, 146), (136, 135), 26, .85),
               (cloud, (146, 156), (119, 120), 18, .73), (glow, (110, 105), (128, 127))),
    ))
    authored = {PRIVATE + row[0] for row in FLASHES}
    sword_start = PRIVATE + "red_sword_start", EFX
    data = bytearray(members[sword_start][1])
    life = 48 + (struct.unpack_from("<I", data, 56)[0] >> 8)
    struct.pack_into("<4I", data, life, 0, 10, 12, 0)
    set_member(members, sword_start, bytes(data))
    for name, mask, size, edge, core in (
        ("red_sword", sprite((ridge, (33, 193), (128, 128), -50),
                             (glow, (118, 75), (128, 129), 0, .71)),
         2.35, (237, 57, 103), (255, 224, 211)),
        ("red_sword_start", sprite((cloud, (117, 166), (121, 131), -57, .84),
                                   (current_tip, (64, 157), (139, 129), -51),
                                   (glow, (121, 90), (128, 128))),
         5.1, (242, 73, 92), (255, 236, 215)),
        ("sword_charge_spark", sprite((ridge, (43, 191), (128, 128), 41),
                                      (glow, (116, 92), (129, 128), 0, .78)),
         2.8, (127, 157, 255), (233, 246, 255)),
        ("red_shield", sprite((cloud, (121, 157), (128, 120), 13, .81),
                              (fork, (166, 158), (131, 137), 21, .75),
                              (glow, (100, 111), (128, 128), 0, .79)),
         1.95, (232, 61, 96), (255, 224, 220)),
        ("shield_spark", sprite((fork, (168, 157), (125, 133), -12),
                                (glow, (113, 97), (129, 127))),
         2.25, (105, 172, 255), (222, 253, 255)),
        ("saw_rim", sprite((current_tip, (74, 183), (129, 127), 66),
                           (cloud, (112, 135), (136, 123), -48, .76),
                           (glow, (100, 84), (119, 130))),
         3.45, (104, 151, 255), (226, 248, 255)),
    ):
        authored.add(PRIVATE + name)
        set_member(members, (PRIVATE + name + "_atlas", TEX), gradient_texture(mask, edge, core))
        replace_sprite(members, name, size, "ffffffff")
    # The streaming loader resolves references when it loads the consumer.
    # Move just these atlases and EFLs ahead of their PEL. Keep all other
    # members in their previous relative load order.
    atlases = {path + "_atlas" for path in authored}
    moved = {key: blob for key, blob in members.items()
             if (key[0] in atlases and key[1] in (TEX, EAN))}
    moved.update({key: blob for key, blob in members.items() if key[0] in authored and key[1] == EFX})
    ordered = {}
    for key, blob in members.items():
        if key == (WIRE_BANK, PEL):
            ordered.update(moved)
        if key not in moved:
            ordered[key] = blob
    return finish_bank(ordered, WIRE_BANK)


def build_package(base, counter_baseline, output, nro):
    if any(output.resolve() == path.resolve() for path in (base, counter_baseline)):
        raise ValueError("Write the new package to a separate path")
    line = FORGE_ARC + "rise_cb_line.arc"
    wire = FORGE_ARC + "rise_cb_wire.arc"
    plugin = nro.read_bytes()
    if plugin[0x10:0x14] != b"NRO0":
        raise ValueError(f"Expected a Forge NRO in {nro}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(base) as current, ZipFile(counter_baseline) as previous:
        note = previous.read("说明.txt").decode("utf-8-sig").splitlines()
        note[0] = "崛起风格盾斧 v0.11.5-Recomp 闪光重制试玩"
        note[2:4] = [
            "按部位重制闪光。A 蓄力、切书、先驱、合气和完全充能反击成功时的光贴随猎人躯干。",
            "红剑亮光由剑根滑向剑尖，红盾从盾心向两侧展开，随后保持附着光。电锯闪光沿转子走。",
            "反击放线和架势恢复 v0.11.3。光效造型取自 GU 本机资源，沿用原有判定和音效。",
        ]
        changed = {
            wire: remake_wire(current.read(wire), previous.read(wire)),
            line: previous.read(line),
            PLUGIN: plugin,
            "说明.txt": ("\r\n".join(note) + "\r\n").encode("utf-8-sig"),
        }
        temp = output.with_suffix(".tmp")
        with ZipFile(temp, "w", ZIP_DEFLATED, compresslevel=6) as target:
            for name in current.namelist():
                target.writestr(name, changed[name] if name in changed else current.read(name))
        temp.replace(output)
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="v0.11.4-Recomp package")
    parser.add_argument("counter_baseline", type=Path, help="v0.11.3-Recomp package")
    parser.add_argument("output", type=Path)
    parser.add_argument("--nro", type=Path, required=True)
    args = parser.parse_args()
    build_package(args.base, args.counter_baseline, args.output, args.nro)
