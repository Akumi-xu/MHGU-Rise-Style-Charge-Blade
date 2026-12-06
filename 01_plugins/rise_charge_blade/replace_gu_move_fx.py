"""Replace the seven Charge Blade move effects with artwork from local GU ARCs."""

import argparse
from pathlib import Path
import struct
from zipfile import ZIP_DEFLATED, ZipFile

from PIL import Image, ImageChops, ImageOps

from rebuild_gu_vfx import (
    EAN, EFX, FORGE_ARC, NATIVE_ARC, PEL, PRIVATE, TEX, encode_mask, entries,
    finish_bank, load_mask, parse_tex, pel_groups, set_member, sprite, sprite_offset, stamp,
)

DONORS = {
    "common": "shell/pl/com.arc",
    "blade": "shell/pl/w14.arc",
    "mizutsune": "enemy/em082_00.arc",
    "teostra": "enemy/em027_00.arc",
    "boltreaver": "enemy/em081_04.arc",
    "zinogre": "enemy/em057_00.arc",
}
WIRE_BANK = "effect/pel/pl/rise_cb_wire"
LINE_BANK = "effect/pel/pl/rise_cb_line"
PLUGIN = "romfs/nativeNX/plugins/rise_charge_blade.nro"


def color_bytes(rgba):
    return bytes.fromhex(rgba)


def replace_sprite(members, name, scale, rgba):
    key = PRIVATE + name, EFX
    blob = bytearray(members[key][1])
    unit = sprite_offset(blob, name)
    struct.pack_into("<f", blob, unit + 40, scale)
    blob[unit + 72:unit + 80] = color_bytes(rgba) * 2
    set_member(members, key, bytes(blob))


def rebind_atlas(blob, unit, atlas):
    for offset in (unit + 0x70, unit + 0x130):
        blob[offset:offset + 64] = atlas.encode().ljust(64, b"\0")


def add_sprites(members):
    """Append private visual-only PEL rows using existing group-2 descriptors."""
    key = WIRE_BANK, PEL
    bank = bytearray(members[key][1])
    groups = pel_groups(bank)
    group = groups[2]
    count_at = 8 + sum(4 + sum(len(row["raw"]) for row in rows) for rows in groups[:2])
    additions = (
        ("sword_charge_spark", 0x3ec2, "shield_spark", 0x3e82, (3, 78, 5)),
        ("red_sword_start", 0x3ec3, "red_sword", 0x3e80, (0, 3, 14)),
        ("scroll_evade_motes", 0x3ec4, "wirebug_motes", 0x3e57, (0, 4, 19)),
    )
    for name, uid, template, template_uid, timing in additions:
        path = PRIVATE + name
        atlas = path + "_atlas"
        if (path, EFX) in members or any(row["uid"] == uid for row in group):
            raise ValueError(f"Effect already assigned: {name} ({uid:#x})")
        blob = bytearray(members[PRIVATE + template, EFX][1])
        rebind_atlas(blob, sprite_offset(blob, template), atlas)
        life = 48 + (struct.unpack_from("<I", blob, 56)[0] >> 8)
        struct.pack_into("<4I", blob, life, *timing, 0)
        set_member(members, (path, EFX), bytes(blob))
        members[atlas, EAN] = members[PRIVATE + "red_sword_atlas", EAN]

        row = next(row for row in group if row["uid"] == template_uid)
        payload = bytearray(row["raw"][row["payload"]:])
        struct.pack_into("<H", payload, 48, uid)
        bank.extend(bytes([len(path)]) + path.encode() + b"\x01\0" + payload)
    struct.pack_into("<I", bank, count_at, len(group) + len(additions))
    set_member(members, key, bytes(bank))
    updated = pel_groups(bank)
    if [[row["raw"] for row in rows] for rows in groups] != [
            [row["raw"] for row in rows[:len(old)]] for old, rows in zip(groups, updated)]:
        raise ValueError("An existing effect descriptor changed")


def artwork(donors):
    common = donors["common"]
    halo = load_mask(common, "cm110_001_GSM")
    cross = load_mask(donors["blade"], "cm100_015")
    sword = load_mask(donors["blade"], "cm153_000", (0, 0, .24, 1))
    slash = load_mask(common, "cm120_005", (0, 0, 1, .24))
    sweep = load_mask(common, "cm120_005", (0, .24, 1, .48))
    ring = load_mask(donors["mizutsune"], "em082_00_001_GSM", (.58, .025, .995, .975))
    bubbles = load_mask(donors["mizutsune"], "em082_00_001_GSM", (.17, .14, .50, .38))
    foam = load_mask(donors["mizutsune"], "em082_00_003", (.025, .02, .52, .51))
    ember = load_mask(donors["teostra"], "em027_00_000", (.68, .64, .995, .99))
    arc = load_mask(donors["boltreaver"], "em081_04_000", (.015, .015, .67, .215))
    filament = load_mask(donors["zinogre"], "cm200_212", (0, .21, 1, .76))
    reverse = ImageOps.mirror(ring)
    orbit = ((ring, (92, 202), (170, 126)), (reverse, (92, 202), (86, 126), 0, .7))

    sprites = {
        "sword_charge_spark": sprite((sword, (47, 185), (125, 132), -53),
                                    (cross, (158, 135), (129, 128), 18),
                                    (halo, (101, 94), (130, 127), 0, .75)),
        "weapon_spark_flash": sprite((cross, (202, 155), (128, 128), 15),
                                     (sweep, (217, 59), (126, 129), -18),
                                     (halo, (106, 106), (128, 128), 0, .8)),
        "red_sword": sprite((sword, (32, 201), (128, 128), -46),
                            (halo, (77, 68), (128, 128), 0, .71)),
        "red_sword_start": sprite((ember, (126, 109), (128, 127), 0, .73),
                                  (sweep, (216, 49), (130, 123), -22),
                                  (cross, (142, 132), (125, 129), 16)),
        "saw_rim": sprite((sweep, (188, 59), (128, 127), 19),
                          (cross, (130, 93), (115, 131), -11),
                          (halo, (83, 74), (124, 129))),
        "scroll_arc": sprite((ring, (102, 217), (173, 123), -24),
                             (reverse, (103, 213), (78, 133), -23, .83),
                             (sweep, (202, 40), (130, 149), -22, .72),
                             (filament, (193, 45), (130, 140), 26, .59)),
        "body_flash": sprite((cross, (192, 150), (128, 128), 12),
                             (halo, (124, 116), (128, 128), 0, .90)),
        "switch_sign": sprite(*orbit, (bubbles, (43, 46), (138, 112), 0, .76)),
        "switch_line": sprite((filament, (218, 47), (128, 128), 26)),
        "switch_core": sprite((ring, (93, 166), (159, 134), 19),
                              (cross, (131, 126), (113, 123), 8)),
        "aiki_ready": sprite((cross, (155, 145), (128, 128)),
                             (halo, (100, 100), (128, 128), 0, .78)),
        "aiki_line": sprite((slash, (248, 33), (128, 127)),
                            (filament, (208, 28), (128, 130), -3, .73)),
        "aiki_core": sprite(*orbit, (cross, (158, 139), (128, 128), 12),
                            (halo, (132, 132), (128, 128), 0, .82)),
        "redirection_flash": sprite((slash, (246, 36), (128, 128)),
                                    (cross, (161, 102), (128, 126), 0, .82)),
        "scroll_evade_wake": sprite((filament, (237, 67), (127, 145), 14),
                                    (sweep, (218, 83), (127, 124), 12),
                                    (foam, (155, 92), (152, 117), 10, .56)),
        "scroll_evade_motes": sprite((bubbles, (35, 35), (86, 146), 0, .52),
                                     (bubbles, (59, 59), (143, 104), 0, .85),
                                     (cross, (70, 67), (166, 154), 22, .75)),
        "cpp_charge_ring": sprite(*orbit, (arc, (189, 43), (131, 128), 24, .74)),
        "cpp_charge_halo": sprite((reverse, (89, 197), (86, 126)),
                                  (ring, (89, 197), (170, 126)),
                                  (cross, (125, 115), (128, 128), 0, .77)),
        "cpp_charge_flash": sprite((cross, (202, 184), (128, 128), 22),
                                   (halo, (128, 114), (128, 128), 0, .83)),
    }
    return sprites, (filament, sword, sweep)


def replace_wire(archive, sprites):
    members = entries(archive)
    add_sprites(members)
    wake_key = PRIVATE + "swap_wake", EFX
    wake = bytearray(members[wake_key][1])
    wake_atlas = PRIVATE + "scroll_evade_wake_atlas"
    rebind_atlas(wake, sprite_offset(wake, "swap_wake"), wake_atlas)
    set_member(members, wake_key, bytes(wake))
    members[wake_atlas, EAN] = members[PRIVATE + "scroll_arc_atlas", EAN]

    for name, mask in sprites.items():
        atlas = PRIVATE + name + "_atlas"
        if (atlas, EAN) not in members or not mask.getbbox():
            raise ValueError(f"Missing atlas animation or empty donor mask: {name}")
        set_member(members, (atlas, TEX), encode_mask(mask))
    for name, size, tint in (
        ("sword_charge_spark", 3.75, "ffd197ff"),
        ("weapon_spark_flash", 8.8, "ffd898eb"),
        ("red_sword", 1.08, "ff675bdf"),
        ("red_sword_start", 3.35, "ffd194f8"),
        ("saw_rim", .91, "ffe4a4e8"),
        ("swap_arc", 72., "65b4ffff"),
        ("swap_flash", 35., "e5eeffff"),
        ("switch_sign", 20., "90b3ff60"),
        ("switch_line", 26., "a1d3ff7a"),
        ("switch_core", 22., "c5acff72"),
        ("aiki_ready", 3.5, "99c9ff69"),
        ("aiki_line", 68., "e6fcffff"),
        ("aiki_core", 29., "9df3ffff"),
        ("redirection_flash", 61., "e3ffecf7"),
        ("swap_wake", 73., "4effbfff"),
        ("scroll_evade_motes", 32., "a4ffe5ee"),
        ("cpp_charge_ring", 4.8, "aef7fff0"),
        ("cpp_charge_halo", 16., "6debd6e6"),
        ("cpp_charge_flash", 5.4, "edfff0f2"),
    ):
        replace_sprite(members, name, size, tint)
    return finish_bank(members, WIRE_BANK)


def replace_lines(archive, donors):
    members = entries(archive)
    filament, sword, sweep = (shape.rotate(90, expand=True) for shape in donors)
    # The long side of a GU type-1 texture follows the polyline. Rebuild its
    # cross-section entirely from native light cuts, including the faint tips.
    for name, shape, width, tint in (
        ("counter_ring", filament, 24, "90f8ffff"),
        ("saw_ribbon", sword, 43, "ffd7a3ff"),
        ("aiki_ribbon", sweep, 35, "a6edffff"),
        ("counter_anchor", filament, 19, "c9f6ffff"),
    ):
        source = PRIVATE + ("line_atlas" if name == "counter_anchor" else name + "_atlas")
        atlas = PRIVATE + name + "_atlas"
        texture = members[source, TEX][1]
        # The original private EAN still selects one full-width texture tile.
        parsed = parse_tex(texture)
        size = parsed.width, parsed.height
        center = size[0] // 2, size[1] // 2
        image = stamp(Image.new("L", size), shape, (width, size[1]), center)
        line_core = shape.resize((max(2, width // 3), size[1]), Image.Resampling.LANCZOS)
        core = Image.new("L", size)
        core.paste(line_core, (center[0] - line_core.width // 2, 0))
        members[atlas, EAN] = members[source, EAN]
        set_member(members, (atlas, TEX), encode_mask(ImageChops.lighter(image, core)))
        effects = ("counter_ring_2", "counter_ring_3", "counter_ring_4") if name == "counter_ring" else (
            "saw_spark_ribbon" if name == "saw_ribbon" else name,
        )
        for effect in effects:
            key = PRIVATE + effect, EFX
            blob = bytearray(members[key][1])
            marker, = struct.unpack_from("<I", blob, 52)
            if marker & 0xff != 1:
                raise ValueError(f"Expected a native line generator in {effect}")
            unit = 48 + (marker >> 8)
            rebind_atlas(blob, unit, atlas)
            for offset in (72, 0x178):
                blob[unit + offset:unit + offset + 8] = color_bytes(tint) * 2
            set_member(members, key, bytes(blob))
    return finish_bank(members, LINE_BANK)


def build_package(base, output, nro):
    if base.resolve() == output.resolve():
        raise ValueError("Write the candidate to a separate package")
    donors = {name: entries((NATIVE_ARC / path).read_bytes()) for name, path in DONORS.items()}
    sprites, lines = artwork(donors)
    plugin = nro.read_bytes()
    if plugin[0x10:0x14] != b"NRO0":
        raise ValueError(f"Expected a Forge plugin in {nro}")
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(base) as source:
        wire, line = (FORGE_ARC + f"rise_cb_{name}.arc" for name in ("wire", "line"))
        note = source.read("说明.txt").decode("utf-8-sig").splitlines()
        note[0] = "崛起风格盾斧 v0.11.4-Recomp 七招 GU 特效试玩"
        note[2:2] = [
            "用 GU 原生盾斧、共用及怪物特效素材重做 A 蓄力、红剑、电锯、切书、切书闪避、合气和完全充能反击。",
            "蓄力为暖金刃光，红剑有出刃闪光及持续红光。切书为弧光，闪避为薄荷绿光带，合气为横闪，反击成功为盾面聚光。",
        ]
        changed = {
            wire: replace_wire(source.read(wire), sprites),
            line: replace_lines(source.read(line), lines),
            PLUGIN: plugin,
            "说明.txt": ("\r\n".join(note) + "\r\n").encode("utf-8-sig"),
        }
        temp = output.with_suffix(".tmp")
        with ZipFile(temp, "w", ZIP_DEFLATED, compresslevel=6) as target:
            for name in source.namelist():
                target.writestr(name, changed[name] if name in changed else source.read(name))
        temp.replace(output)
    print(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="v0.11.3-Recomp package")
    parser.add_argument("output", type=Path)
    parser.add_argument("--nro", type=Path, required=True)
    args = parser.parse_args()
    build_package(args.base, args.output, args.nro)
