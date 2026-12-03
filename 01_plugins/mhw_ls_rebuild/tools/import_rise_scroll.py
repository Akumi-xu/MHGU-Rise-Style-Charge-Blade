"""Import local Sunbreak longsword clips for the enhanced GU scrolls."""

import argparse
from pathlib import Path
import struct
import zlib

from import_rise_sacred import BODY_ENTRY, Pak, attachment_rows
from import_rise_sheathe330 import MotionList, convert, encode_bank, gu_lmt, read_member


DIVIDING_BODY = 111
DIVIDING_JOIN = 22
DIVIDING_GU_SLOT = 185
DIVIDING_STARTS = (315, 316)
DRAW_DOUBLE_MOTION = 125
DRAW_DOUBLE_FRAMES = 137
DRAW_DOUBLE_REVEAL = 28
FIRST_SLOT = 216
DRAW_DOUBLE_SLOT = FIRST_SLOT + len(DIVIDING_STARTS)


def merge_attack(motion, start_id, body_id, join, step):
    start = convert(motion, start_id, fps=60)
    main = convert(motion, body_id, fps=60)
    start_count = start["frames"]
    body_count = main["frames"]
    tracks = {(t["usage"], t["bone"]): t["values"] for t in start["tracks"]}
    for track in main["tracks"]:
        key = track["usage"], track["bone"]
        opening = tracks[key]
        recovery = track["values"][join + 1:]
        if key == (4, 255):
            start_pos = opening[0][:3]
            joint_pos = track["values"][join][:3]
            recovery = [
                tuple(x + y - z for x, y, z in zip(v[:3], opening[-1][:3], joint_pos)) + (v[3],)
                for v in recovery
            ]
            track["values"] = [
                tuple(a - b for a, b in zip(v[:3], start_pos)) + (v[3],)
                if step else (0.0, 0.0, 0.0, v[3])
                for v in opening + recovery
            ]
        else:
            track["values"] = opening + recovery
    main["frames"] += start_count - join - 1
    return main, start_count, body_count


def append_draw_hits(arc):
    count, = struct.unpack_from("<H", arc, 6)
    for slot in range(count):
        entry = 12 + 80 * slot
        size, flags, offset = struct.unpack_from("<III", arc, entry + 68)
        if flags & 0x3fffffff != 16 + 122 * 56:
            continue
        original = zlib.decompress(arc[offset:offset + size])
        if original[:4] != b"HDP\0":
            continue
        rows, = struct.unpack_from("<I", original, 8)
        if rows != 122:
            raise ValueError("Expected 122 enhanced attack rows")
        updated = bytearray(original)
        struct.pack_into("<I", updated, 8, rows + 2)
        # Sunbreak RCOL requests 31/32 specify SpecialPoint 20/30 on hit.
        for damage, spirit in ((20, 20), (35, 30)):
            row = bytearray(original[16 + 30 * 56:16 + 31 * 56])
            struct.pack_into("<HHI", row, 0, 0, 1, damage)
            row[0x26] = spirit
            struct.pack_into("<ffI", row, 40, 1.0, 1.0, damage)
            updated.extend(row)
        packed = zlib.compress(updated, 9)
        struct.pack_into("<III", arc, entry + 68, len(packed),
                         (flags & 0xc0000000) | len(updated), len(arc))
        arc.extend(packed)
        return
    raise ValueError("Missing the enhanced longsword attack table")


def remake_events(bank, header, start_count):
    """Keep the native attack, audio and transition events on the matching pose."""
    event, = struct.unpack_from("<I", bank, header + 0x34)
    last_start = start_count - 1
    for group in range(4):
        count, pointer = struct.unpack_from("<II", bank, event + 72 * group + 0x40)
        cursor = 0
        remapped = 0
        for offset in range(pointer, pointer + 8 * count, 8):
            ticks, = struct.unpack_from("<I", bank, offset + 4)
            cursor += ticks
            end = (round(cursor * last_start / DIVIDING_JOIN) if cursor < DIVIDING_JOIN
                   else cursor + last_start - DIVIDING_JOIN)
            struct.pack_into("<I", bank, offset + 4, end - remapped)
            remapped = end


def draw_clip(motion):
    draw = convert(motion, DRAW_DOUBLE_MOTION, fps=60)
    if draw["frames"] != DRAW_DOUBLE_FRAMES:
        raise ValueError("Unexpected Sunbreak Drawn Double Slash motion length")
    draw["native_index"] = 101
    root = next(track for track in draw["tracks"] if track["usage"] == 4)
    origin = root["values"][0][:3]
    root["values"] = [
        tuple(value - start for value, start in zip(sample[:3], origin)) + (sample[3],)
        for sample in root["values"]
    ]
    return draw


def write_attachment(output, motion):
    # Only Drawn Double Slash changes the equipment placement. Dividing Slash
    # keeps the native drawn grip and the scabbard on the hunter's back.
    rows = attachment_rows(motion, DRAW_DOUBLE_MOTION, DRAW_DOUBLE_FRAMES)
    lines = ["/* Generated from the user's local Sunbreak motion bank. */", "#pragma once",
             f"static const MLAttachmentClip rise_draw_double_clip={{{DRAW_DOUBLE_SLOT},{DRAW_DOUBLE_FRAMES},0}};",
             "static const float rise_scroll_pose[][14]={"]
    lines += [" {" + ",".join(f"{value:.9e}f" for value in row) + "}," for row in rows]
    lines += ["};", "static const unsigned char rise_scroll_closed[]={"]
    lines.append(" " + ",".join(str(int(frame < DRAW_DOUBLE_REVEAL))
                                 for frame in range(DRAW_DOUBLE_FRAMES)) + ",")
    lines += ["};", ""]
    output.write_text("\n".join(lines), encoding="ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for argument in ("patch_001", "arc", "output_arc", "output_header"):
        parser.add_argument(argument, type=Path)
    parser.add_argument("--draw-only", action="store_true", help="Rebind slot 218 in an existing scroll ARC")
    args = parser.parse_args()
    pak = Pak(args.patch_001)
    try:
        motion = MotionList(pak.data(BODY_ENTRY))
    finally:
        pak.f.close()
    arc = bytearray(args.arc.read_bytes())
    entry, flags, original = read_member(arc)
    clips = []
    if args.draw_only:
        slots = gu_lmt.anims(original)
        if (len(slots) <= DRAW_DOUBLE_SLOT or not slots[DRAW_DOUBLE_SLOT] or
                struct.unpack_from("<I", original, slots[DRAW_DOUBLE_SLOT] + 8)[0]
                not in (143, DRAW_DOUBLE_FRAMES)):
            raise ValueError("Expected an enhanced ARC with Drawn Double Slash in slot 218")
        original = bytearray(original)
        struct.pack_into("<I", original, 8 + 4 * DRAW_DOUBLE_SLOT, 0)
    else:
        for i, mid in enumerate(DIVIDING_STARTS):
            clip, start_count, _ = merge_attack(motion, mid, DIVIDING_BODY, DIVIDING_JOIN, bool(i))
            if clip["frames"] != (159 if not i else 175):
                raise ValueError("Unexpected Sunbreak Dividing Slash motion length")
            clip["native_index"] = DIVIDING_GU_SLOT
            clips.append((FIRST_SLOT + i, clip, start_count))
    clips.append((DRAW_DOUBLE_SLOT, draw_clip(motion), 0))
    for index, (_, clip, _) in enumerate(clips):
        clip["index"] = index
    source = bytearray(encode_bank(original, [clip for _, clip, _ in clips]))
    for header, (slot, clip, start_count) in zip(gu_lmt.anims(source), clips):
        root = next(track for track in clip["tracks"] if track["usage"] == 4)
        struct.pack_into("<II4f", source, header + 8, clip["frames"], 0xffffffff,
                         *root["values"][-1][:3], 0)
        # Imported tracks use the same encoding as the World and Sacred
        # player clips, including their root-position evaluation flags.
        struct.pack_into("<I", source, header + 0x30, 0x00800000)
        if slot != DRAW_DOUBLE_SLOT:
            remake_events(source, header, start_count)
        else:
            struct.pack_into("<I", source, header + 0x34, 0)
    updated = gu_lmt.splice(original, source,
                            [(i, slot) for i, (slot, _, _) in enumerate(clips)])
    packed = zlib.compress(updated, 9)
    struct.pack_into("<III", arc, entry + 68, len(packed), flags | len(updated), len(arc))
    arc.extend(packed)
    assert read_member(arc)[2] == updated
    if not args.draw_only:
        append_draw_hits(arc)
    args.output_arc.write_bytes(arc)
    write_attachment(args.output_header, motion)
    print(f"Imported source MOT {DRAW_DOUBLE_MOTION} into slot {DRAW_DOUBLE_SLOT}")


if __name__ == "__main__":
    main()
