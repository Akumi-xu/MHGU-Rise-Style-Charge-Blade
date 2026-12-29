"""Append Sunbreak's evasion exits and deflection clips to the player delta.

Run once in the isolated task after staging the EX51 player delta and matching
headers. Only appends to that delta. No new ROMFS member or game installation.
"""
import argparse
from pathlib import Path
import struct
import zlib

import build_motions as bm
from build_draw_mounts import c_pose, qnorm, weapon_hold_properties, MHR_MOTION_FORMAT_CODEC
from package_re_efx import task, read

# MOT409 already has a normal two-handed mount and body at slot 462.
LINKS = ((14, 469, 60), (15, 470, 95), (404, 471, 52), (329, 472, 40))
FIELD_LINKS = ((20, 473, 47), (22, 474, 29), (19, 475, 60), (21, 476, 61),
               (16, 477, 44), (41, 478, 54))  # straight, roll pivots, run/dash pivots
ALL_LINKS = LINKS + FIELD_LINKS


def body(data, clips):
    directory, flags, bank = bm.body_bank(data)
    size, _, offset = struct.unpack_from("<III", data, directory + 68)
    if (directory != 92 or struct.unpack_from("<H", data, 6)[0] != 2
            or offset + size != len(data) or len(bm.gu_lmt.anims(bank)) != 469):
        raise ValueError("Expected the two-member EX51 player delta with 469 slots")
    template = bm.body_bank((bm.GU_ROMFS / bm.ARC).read_bytes())[2]
    batch = bm.encode_motion_batch(template, clips)
    table = bm.expand_motion_table(bank, ALL_LINKS[-1][1] + 1)
    new = bm.gu_lmt.splice(table, batch, [(i, row[1]) for i, row in enumerate(ALL_LINKS)])
    headers = bm.gu_lmt.anims(new)
    for _, slot, end in ALL_LINKS:
        if not headers[slot] or struct.unpack_from("<I", new, headers[slot] + 8)[0] != end + 1:
            raise ValueError(f"Missing roll exit slot {slot}")
    for slot in (224, 347, 348, 433, 459, 462, 467, 468):
        if bm.gu_lmt._view(new, headers[slot]) != bm.gu_lmt._view(bank, bm.gu_lmt.anims(bank)[slot]):
            raise ValueError(f"Unexpected change in slot {slot}")
    packed = zlib.compress(new, 9)
    staged = bytearray(data[:offset]) + packed
    struct.pack_into("<II", staged, directory + 68, len(packed), flags | len(new))
    return bytes(staged)


def prepare(run):
    run = task(run)
    arc = run / "ship/romfs" / bm.ARC
    mounts = run / "headers/draw_mount_data.h"
    turns = run / "headers/root_turn_data.h"
    inputs = {p: read(p) for p in (arc, mounts, turns)}
    if any(p.stat().st_nlink != 1 for p in inputs):
        raise ValueError("Use independent staging files")
    sections = inputs[mounts].decode("ascii").replace("\r\n", "\n").split("};\n")
    poses, frames, clips = sections[1:4]
    base, start = poses.count("\n{{"), frames.count("\n{{")
    if (base, start, clips.count("\n{")) != (24663, 18290, 469):
        raise ValueError("Expected the EX51 socket table")
    tracks, keys, tail = inputs[turns].decode("ascii").replace("\r\n", "\n").split("};\n")
    if tail or "{470," in tracks or not keys.startswith("static const float root_turn_values"):
        raise ValueError("Expected the unextended Charge Blade yaw table")
    pak = bm.Pak(bm.RISE_PAK)
    try:
        raw = pak.data(87161)
        field = bm.MotionList(pak.data(33641))
    finally:
        pak.f.close()
    source = bm.MotionList(raw)
    doc = MHR_MOTION_FORMAT_CODEC.parse(raw)
    extra = []
    for mid, slot, end in LINKS:
        meta = source.motions[mid]
        holds = weapon_hold_properties(next(s.payload.value for s in doc.slots if s.payload and s.motion_id == mid))
        axe = mid == 329
        grip = (("left", 4), ("right", 1)) if axe else (("left", 2), ("right", 3))
        if (meta["frames"] != end or meta["fps"] != 60 or
                any({int(k.value) for k in holds[hand].keys} != {want} for hand, want in grip)):
            raise ValueError(f"Unexpected source or WeaponHold in {mid}")
        clip = bm.convert(source, mid, fps=60)
        clip.update(native_index=2, loop_in_engine=False)
        if mid == 15:
            angles = bm.root_turn_angles(source, mid)
            bm.split_root_rotation(clip, angles)
            tracks += "    {%d, %d, %d},\n" % (slot, keys.count("f,"), end)
            keys += "".join("    %.8ff,\n" % (v * (65536. / bm.tau)) for v in angles)
        root = next(t for t in clip["tracks"] if t["usage"] == 4)
        root["values"] = bm.relative_root(root["values"], keep_y=True)
        extra.append(clip)
        hands = ("L_Weapon_00", "R_Weapon_00")
        curves = source.curves(mid, set(hands))
        clips += "{%d,%d,0},\n" % (start, end)
        for f in range(end + 1):
            for hand in hands:
                p = [100 * v for v in curves[hand, 0].sample(f)]
                poses += c_pose(p, qnorm(curves[hand, 1].sample(f))) + ",\n"
            frames += "{{%d,%d},{0,%d}},\n" % (base, base + 1, 0 if axe else 1)
            start += 1
            base += 2
    for mid, slot, end in FIELD_LINKS:
        meta = field.motions[mid]
        if meta["frames"] != end or meta["fps"] != 60:
            raise ValueError(f"Unexpected Field {mid}")
        clip = bm.convert(field, mid, fps=60)
        clip.update(native_index=2, loop_in_engine=False)
        if mid in (16,19,21,41):
            angles = bm.root_turn_angles(field, mid)
            bm.split_root_rotation(clip, angles)
            tracks += "    {%d, %d, %d},\n" % (slot, keys.count("f,"), end)
            keys += "".join("    %.8ff,\n" % (v * (65536. / bm.tau)) for v in angles)
        root = next(t for t in clip["tracks"] if t["usage"] == 4)
        root["values"] = bm.relative_root(root["values"], keep_y=True)
        extra.append(clip)
    sections[1:4] = ["#define CB_ROLL_LINKS 3\n" + poses, frames, clips]
    output = {mounts: "};\n".join(sections).encode("ascii"),
              turns: "};\n".join((tracks, keys, "")).encode("ascii"),
              arc: body(inputs[arc], extra)}
    written = []
    try:
        for p, data in output.items():
            if read(p) != inputs[p] or p.stat().st_nlink != 1:
                raise RuntimeError(f"Concurrent staging detected for {p.name}")
            written.append(p)
            p.write_bytes(data)
    except Exception:
        for p in reversed(written):
            if p.resolve() == p and p.stat().st_nlink == 1:
                p.write_bytes(inputs[p])
        raise
    print("MOT14/15/404/329 + Field20/22/19/21/16/41 -> 469..478, sockets", start, "delta bytes", len(output[arc]))


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("run", type=Path)
    prepare(ap.parse_args().run)
