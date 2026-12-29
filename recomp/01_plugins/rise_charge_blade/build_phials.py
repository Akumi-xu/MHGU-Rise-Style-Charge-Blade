"""Append private Sunbreak discharge and guard rows to the local GU shell archive."""
from pathlib import Path
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "06_tools"))
import arc_pack

ARC = Path("nativeNX/arc/shell/pl/w14.arc")
ATTACHED = r"shell\pl\pl_w14_002\pl_w14_002"
AREA = r"shell\pl\pl_w14_003\pl_w14_003"
HDS_ROW_SIZE = 0x38
HTS_SHAPE_SIZE = 0x30


def stock_shape(raw, kind):
    if (len(raw) != 24 + HTS_SHAPE_SIZE or
            struct.unpack_from("<4sIIIII", raw) != (b"HTS\0", 0x20131015, 1, 0, 1, 24) or
            struct.unpack_from("<HHH", raw, 24) != (255, 0, kind)):
        raise ValueError("Unexpected stock phial HTS")
    return raw[24:]


def patch_hitsizes(raw, attached):
    original = stock_shape(raw, 1)
    sphere = stock_shape(attached, 0)
    if struct.unpack_from("<4f", sphere, 0x0c) != (100., 0., 0., 0.):
        raise ValueError("Expected a centered stock phial sphere with radius 100")
    group_count = 8
    result = bytearray(struct.pack("<4sIII", b"HTS\0", 0x20131015, group_count, 0))
    result.extend(b"".join(struct.pack("<II", 1, 16 + 8 * group_count + HTS_SHAPE_SIZE * i)
                            for i in range(group_count)))
    result.extend(original)
    # Sunbreak chargeaxe_shell_collider.rcol.20, rows 12 and 13.
    # Both endpoints lie on the vertical axis. Preserve GU's joint mapping.
    for radius, top in ((150., 120.), (200., 155.)):
        shape = bytearray(original)
        struct.pack_into("<f", shape, 0x0c, radius)
        struct.pack_into("<f", shape, 0x14, top)
        struct.pack_into("<f", shape, 0x24, 100.)
        result.extend(shape)
    # Sunbreak guard and Pin use a one-meter sphere. Air Dash 22/23 use two meters.
    result.extend(sphere)
    dash = bytearray(sphere)
    struct.pack_into("<f", dash, 0x0c, 200.)
    result.extend(dash)
    # The independent SAED slam uses the same capsule for both bottle types.
    slam = bytearray(original)
    struct.pack_into("<f", slam, 0x0c, 120.)
    struct.pack_into("<f", slam, 0x14, 180.)
    struct.pack_into("<f", slam, 0x24, 0.)
    result.extend(slam)
    # EX50/51 only. Vertical capsules, GU centimetres, one ID per shell.
    for radius, bottom in ((200.,150.), (120.,0.)):
        shape = bytearray(original)
        struct.pack_into("<8f", shape, 12, radius,0.,450.,0.,0.,0.,bottom,0.)
        result.extend(shape)
    return result


def append_hitdata(raw, stock_count, rows):
    if (len(raw) != 16 + stock_count * HDS_ROW_SIZE or
            struct.unpack_from("<4sIII", raw) != (b"HDS\0", 0x20160209, stock_count, 0)):
        raise ValueError("Unexpected stock Charge Blade HDS")
    result = bytearray(raw)
    struct.pack_into("<I", result, 8, stock_count + len(rows))
    for template, group, power, ko, exhaust in rows:
        offset = 16 + template * HDS_ROW_SIZE
        row = bytearray(raw[offset:offset + HDS_ROW_SIZE])
        if row[0x19] != 0:
            raise ValueError("Expected stock phial shape group 0")
        struct.pack_into("<hh", row, 0, 0, 10)
        struct.pack_into("<h", row, 4, power)
        row[0x19] = group
        row[0x1d] = ko
        row[0x23] = exhaust
        result.extend(row)
    return result


def build(gu_romfs, output_romfs):
    version, entries = arc_pack.parse(gu_romfs / ARC)
    if version != 17:
        raise ValueError("Expected GU shell ARC17")
    stock_attached, = (e for e in entries if e["name"] == ATTACHED + "_hitsize")
    for name, patch in (
        (ATTACHED + "_hitdata", lambda raw: append_hitdata(raw, 10, (
            (3, 0, 7, 35, 7), (3, 0, 9, 35, 7), (2, 0, 1, 0, 0), (2, 0, 1, 0, 0),
        ))),
        (AREA + "_hitdata", lambda raw: append_hitdata(raw, 30, (
            (3, 1, 22, 40, 10), (11, 2, 0, 0, 0), (3, 1, 27, 40, 10), (11, 2, 0, 0, 0),
            (3, 3, 5, 20, 10), (11, 3, 0, 0, 0),
            (3, 3, 5, 10, 3), (11, 3, 1, 0, 0),
            (3, 4, 40, 80, 10), (11, 4, 20, 0, 0),
            (3, 5, 72, 0, 0), (3, 5, 90, 0, 0),
            (3, 6, 135, 0, 0), (3, 7, 38, 40, 10), (11, 7, 0, 0, 0),
            (3, 7, 45, 45, 13), (11, 7, 0, 0, 0),
        ))),
        (AREA + "_hitsize", lambda raw: patch_hitsizes(raw, zlib.decompress(stock_attached["blob"]))),
    ):
        entry, = (e for e in entries if e["name"] == name)
        original = zlib.decompress(entry["blob"])
        if len(original) != entry["dsize"]:
            raise ValueError(f"Corrupt original shell member {name}")
        data = patch(original)
        entry["blob"] = zlib.compress(data, 9)
        entry["dsize"] = len(data)
    output = output_romfs / ARC
    output.parent.mkdir(parents=True, exist_ok=True)
    arc_pack.write(output, version, entries)


if __name__ == "__main__":
    build(ROOT / "04_assets/MHGU_romfs/romfs", ROOT / "02_build/latest/rise_charge_blade/romfs")
