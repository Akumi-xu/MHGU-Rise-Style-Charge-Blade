"""Build original Iai and Helm particles over the accepted World style ARC."""
import argparse
import struct
import sys
from pathlib import Path
from types import SimpleNamespace

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / '05_reference/fx_test23/source_reference'))
from build_effect_assets import entries, pack, pel_groups
from effect_resource_graph import dependency_closure
from prepare_world_effect_textures import native_ean
from world_helm_iai_fx import EFL, EAN, TEX, color_curve, group_efl, single_parts
import mtgu_tex

PEL = 'effect/pel/pl/world_simple', 0x5a525c16
RIBBON = 'effect/world/style_taper'
SPARK = 'effect/world/style_glints'
LANDING_RIBBON = 'effect/world/helm_core'
LIFT = 'effect/world/style_lift'
LIFT_ID = 0x3f86
SIZE = 256


def store(catalog, path, kind, data):
    catalog[path, kind] = 0x40000000 | len(data), data


def author_textures(catalog):
    y, x = np.mgrid[:SIZE, :SIZE] / (SIZE - 1) * 2 - 1
    envelope = np.clip(1 - x ** 2, 0, 1) ** 1.2
    width = .2 + .29 * envelope
    center = .16 * x ** 2 - .06
    main = np.exp(-((y - center) / width) ** 2 * 3.5)
    edge = .48 * np.exp(-((y - center + .43) / .09) ** 2)
    # Native ribbons sample the outer V edges as part of their emissive strip.
    # Keep an edge floor on the strip and let the geometry set its width.
    ribbon = envelope * np.maximum(.6, np.maximum(main, edge))

    spark = np.zeros_like(x)
    for px, py, w, h, slope, strength in [
        (0, 0, .19, .18, -.45, 1), (-.44, .17, .17, .055, -.62, .8),
        (.44, -.23, .23, .043, -.48, .87), (-.2, -.43, .11, .045, .58, .66),
        (.19, .38, .08, .035, -.6, .67),
    ]:
        along = x - px
        across = y - py - slope * along
        spark = np.maximum(spark, strength * np.exp(-(along / w) ** 2 - (across / h) ** 2))

    frame = SimpleNamespace(uv0=(0., 0.), uv1=(1., 1.))
    for name, mask, color in (
        (RIBBON, ribbon, (255, 255, 255)),
        (SPARK, spark, (255, 228, 202)),
        (LANDING_RIBBON, ribbon, (255, 103, 91)),
    ):
        # The additive material reads RGB as well as alpha. Clear both at the edges.
        rgba = np.empty((SIZE, SIZE, 4), dtype=np.uint8)
        rgba[:, :, :3] = np.rint(np.sqrt(mask)[:, :, None] * color).astype(np.uint8)
        rgba[:, :, 3] = np.rint(mask * 255).astype(np.uint8)
        pixels = mtgu_tex.swizzle_mip(rgba, SIZE, SIZE, 1, 1, 4)
        store(catalog, name, TEX, mtgu_tex._pack_tex(SIZE, SIZE, 1, 7, [0], pixels, 8, 0, 2, 1, 1))
        store(catalog, name, EAN, native_ean([frame], SIZE, SIZE))


def tint(unit, rgba, energy, texture):
    color = int.from_bytes(bytes(rgba), 'little')
    struct.pack_into('<2f', unit, 32, energy, 0)
    struct.pack_into('<2I', unit, 72, color, color)
    struct.pack_into('<2I', unit, 96, SIZE // 2, SIZE // 2)
    for offset in (0x70, 0x130):
        unit[offset:offset+64] = texture.encode().ljust(64, b'\0')
    return color


def strip(template, rgba, energy, width, ends, life, keys=(), texture=RIBBON):
    tags, blocks = single_parts(template)
    unit = blocks[1]
    color = tint(unit, rgba, energy, texture)
    struct.pack_into('<2I2f', unit, 0x178, color, color, width, 0)
    for offset, point in zip((544, 560), ends):
        struct.pack_into('<3f', unit, offset, *point)
    struct.pack_into('<4I', blocks[2], 0, *life, 0)
    if keys:
        # Authored colour keys replace the curve from the layout template.
        del unit[576:]
        struct.pack_into('<H', unit, 66, 0)
        struct.pack_into('<I', unit, 80, struct.unpack_from('<I', unit, 80)[0] & ~0xc00)
        color_curve(unit, keys)
    return tags, blocks


def glint(template, rgba, energy, scale, duration):
    tags, blocks = single_parts(template)
    unit = blocks[1]
    tint(unit, rgba, energy, SPARK)
    struct.pack_into('<2f', unit, 40, scale, 0)
    struct.pack_into('<4I', blocks[2], 0, 0, 1, duration - 1, 0)
    return tags, blocks


def stage(raw):
    # ARC loading resolves an emitter's texture and atlas as the emitter opens.
    base = entries(raw)
    catalog = {}
    author_textures(catalog)
    catalog.update((key, value) for key, value in base.items() if key not in catalog)
    flags, pel = catalog[PEL]
    groups = pel_groups(pel)
    rows = {row['uid']: row for row in groups[2]}

    def path(uid):
        row = rows[uid]['raw']
        return row[1:1+row[0]].decode()

    def current(uid):
        return catalog[path(uid), EFL][1]
    flash, line = current(0x3f83), current(0x3f64)

    def ribbon(uid, rgba, energy, width, ends, life, keys=(), texture=RIBBON):
        template = current(uid)
        part = strip(template, rgba, energy, width, ends, life, keys, texture)
        store(catalog, path(uid), EFL, group_efl(template, [part]))

    # The first line is short and cool. The second uses muted red at each
    # spirit rank while retaining its rank-specific reach and width.
    ribbon(0x3f64, (180, 242, 255, 240), 11, 7, ((-245, 10, 0), (250, -10, 0)), (0, 2, 12))
    for uid, energy, width, life in (
        (0x3d17, 2.0, 2.0, (0, 3, 5)),
        (0x3d1c, 3.0, 3.0, (0, 2, 6)),
        (0x3d16, 2.0, 2.0, (0, 1, 5)),
    ):
        ribbon(uid, (168, 222, 255, 205), energy, width,
               ((0, 0, 0), (178, 0, 0)), life)
    color = (168, 82, 87)
    for uid, reach, width in (
        (0x3f6b, 1180, 5),
        (0x3f70, 1450, 6.5),
        (0x3f71, 1720, 8),
    ):
        ribbon(uid, (*color, 240), 1.15, width, ((420, -7, 0), (-reach, 22, 0)), (0, 25, 58),
               [(0, (*color, 240)), (15, (*color, 218)), (39, (*color, 130)), (83, (*color, 0))])

    for uid, color, energy, scale, life in (
        (0x3fc2, (202, 245, 255, 255), 2.2, .65, 14),
        (0x3fc3, (165, 236, 255, 215), 1.2, .72, 16),
        (0x3fc4, (255, 183, 150, 210), 1.4, .78, 17),
        (0x3fc5, (179, 241, 255, 207), 1.6, .45, 13),
        (0x3fc6, (209, 232, 255, 226), 1.8, .5, 13),
        (0x3d1b, (157, 224, 255, 220), 1.9, .58, 13),
        (0x3f83, (255, 156, 97, 218), .8, .28, 15),
        (0x3fc0, (255, 205, 142, 240), 1.5, .4, 12),
    ):
        store(catalog, path(uid), EFL, group_efl(flash, [glint(flash, color, energy, scale, life)]))

    # The landing pulse is separate from target glints and has a narrowing tail.
    ribbon(0x3f81, (255, 143, 113, 250), 22, 16, ((-218, 0, 0), (268, 0, 0)),
           (0, 1, 5), texture=LANDING_RIBBON)
    ribbon(0x3f84, (255, 81, 99, 225), 12, 7, ((-213, 0, 0), (221, 0, 0)),
           (0, 2, 15), texture=LANDING_RIBBON)
    ribbon(0x3f82, (255, 129, 76, 220), 8, 6, ((-18, 0, 0), (24, 0, 0)),
           (0, 4, 17), texture=LANDING_RIBBON)

    lift = strip(line, (142, 232, 255, 230), 13, 10, ((-200, 0, 0), (200, 0, 0)), (0, 13, 8))
    store(catalog, LIFT, EFL, group_efl(line, [lift]))
    assert LIFT_ID not in rows
    blade = rows[0x3f85]
    payload = bytearray(blade['raw'][blade['payload']:])
    struct.pack_into('<H', payload, 48, LIFT_ID)
    groups[2].append({'raw': bytes([len(LIFT)]) + LIFT.encode() + b'\x01\0' + payload})
    updated = pel[:8] + b''.join(
        struct.pack('<I', len(group)) + b''.join(row['raw'] for row in group) for group in groups
    )
    del catalog[PEL]
    catalog[PEL] = (flags & 0xe0000000) | len(updated), updated
    archive = pack(catalog)
    assert entries(archive) == catalog
    _, _, missing = dependency_closure(catalog, [PEL], pel_groups)
    assert not missing, missing
    return archive, len(catalog)


def brighten_iai_second_line(raw, energy):
    base = entries(raw)
    catalog = base.copy()
    wanted = {0x3f6b, 0x3f70, 0x3f71}
    for row in pel_groups(base[PEL][1])[2]:
        if row['uid'] not in wanted:
            continue
        payload = row['raw']
        key = payload[1:1+payload[0]].decode(), EFL
        flags, original = catalog[key]
        single_parts(original)
        unit = 48 + (struct.unpack_from('<I', original, 52)[0] >> 8)
        patched = bytearray(original)
        struct.pack_into('<f', patched, unit+32, energy)
        catalog[key] = flags, bytes(patched)
        wanted.remove(row['uid'])
    if wanted:
        raise ValueError(f'Missing second-line emitters {wanted}')
    packed = pack(catalog)
    assert entries(packed) == catalog
    return packed, len(catalog)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--iai-second-line-energy', type=float)
    args = parser.parse_args()
    raw = args.base.read_bytes()
    if args.iai_second_line_energy is None:
        archive, count = stage(raw)
    else:
        archive, count = brighten_iai_second_line(raw, args.iai_second_line_energy)
    args.output.write_bytes(archive)
    print(f'{count} resources in {args.output}')
