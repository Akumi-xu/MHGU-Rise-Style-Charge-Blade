"""Add a native, right-aligned value field to the equipment box's style rows."""
from pathlib import Path
import struct
import zlib

from build_charge_hud import LANGUAGES, ROOT, parse, u32, write


def add_value_column(original):
    data = bytearray(original)
    names, _, booleans, _, vectors = struct.unpack_from("<5I", original, 260)

    def append(blob):
        data.extend(bytes(-len(data) % 4))
        offset = len(data)
        data.extend(blob)
        return offset

    def table(pointer, count, stride):
        start = u32(original, pointer)
        return [bytearray(original[p:p + stride])
                for p in range(start, start + stride * u32(original, count), stride)]

    def name(row, offset):
        at = names + u32(row, offset)
        return original[at:original.index(0, at)].decode("ascii")

    scenes = table(0xa4, 0x28, 24)
    nodes = table(0xac, 0x30, 36)
    states = table(0xb0, 0x34, 16)
    props = table(0xb4, 0x38, 20)
    scene = next(s for s in scenes if name(s, 16) == "style_name")
    first = u32(scene, 12)
    count, frames = struct.unpack_from("<HH", scene, 4)
    if (count, frames) != (3, 1) or [name(n, 16) for n in nodes[first:first+3]] != [
        "style_name", "Tex_icon0", "Mes_name0"
    ]:
        raise ValueError("Unexpected native style row layout")
    label = nodes[first + 2]
    template = next(s for s in scenes if name(s, 16) == "waza_s")
    right = nodes[u32(template, 12) + 2]
    if name(right, 16) != "Mes_name":
        raise ValueError("Missing native skill value field")

    def properties(node):
        start = u32(node, 24)
        return props[start:start + node[4]]

    geometry = {name(p, 12): p for p in properties(right)}
    if u32(geometry["LetterHAlign"], 16) != 2:
        raise ValueError("Expected right-aligned native skill value")
    # Keep the row's original font, baseline, colour and highlight. Borrow
    # the native skill field's horizontal alignment, bounds and control point.
    value = label.copy()
    struct.pack_into("<I", value, 0, max(u32(n, 0) for n in nodes[first:first+3]) + 1)
    struct.pack_into("<I", value, 16, append(b"Mes_rise_skill_value\0") - names)
    struct.pack_into("<II", value, 24, len(props), len(states))
    states.append(states[u32(label, 28)].copy())
    for prop in properties(label):
        field = name(prop, 12)
        new = prop.copy()
        if field in ("PosX", "ControlPoint", "Layout", "LetterHAlign"):
            new[16:20] = geometry[field][16:20]
        elif field == "Size":
            dimensions = list(struct.unpack_from("<4f", original, vectors + u32(prop, 16)))
            dimensions[0] = struct.unpack_from("<f", original, vectors + u32(geometry[field], 16))[0]
            struct.pack_into("<I", new, 16, append(struct.pack("<4f", *dimensions)) - vectors)
        elif field == "Visible":
            struct.pack_into("<I", new, 16, append(b"\0") - booleans)
        props.append(new)

    insert = first + count
    for node in nodes:
        for field in (8, 12):
            target = u32(node, field)
            if insert <= target < len(nodes):
                struct.pack_into("<I", node, field, target + 1)
    for other in scenes:
        if u32(other, 12) >= insert:
            struct.pack_into("<I", other, 12, u32(other, 12) + 1)
    struct.pack_into("<I", label, 8, insert)
    nodes.insert(insert, value)
    struct.pack_into("<H", scene, 4, count + 1)
    struct.pack_into("<H", scene, 8, struct.unpack_from("<H", scene, 8)[0] + 1)
    for pointer, count_at, rows in ((0xa4, 0x28, scenes), (0xac, 0x30, nodes),
                                    (0xb0, 0x34, states), (0xb4, 0x38, props)):
        struct.pack_into("<I", data, pointer, append(b"".join(rows)))
        struct.pack_into("<I", data, count_at, len(rows))
    data.extend(bytes(-len(data) % 16))
    struct.pack_into("<I", data, 8, len(data))
    return data


def build(destination):
    donor = ROOT / "04_assets/MHGU_romfs/romfs/nativeNX"
    for lang in LANGUAGES:
        path = Path(lang) / "arc/village" / f"common_{lang}.arc"
        revision, entries = parse(donor / path)
        [row] = [e for e in entries if e["name"].endswith(r"\home\item_box\menu_style")]
        data = add_value_column(zlib.decompress(row["blob"]))
        row["blob"], row["dsize"] = zlib.compress(data, 9), len(data)
        (destination / path).parent.mkdir(parents=True, exist_ok=True)
        write(destination / path, revision, entries)


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output_nativeNX", type=Path)
    build(parser.parse_args().output_nativeNX)
