"""Append evasion exits, deflections, field links and the private EX40.

Run once in the isolated task after staging the EX51 player delta and matching
headers. Only appends to that delta. No new ROMFS member or game installation.
"""
import argparse
import os
from pathlib import Path
import struct
import zlib

import build_motions as bm
from build_draw_mounts import c_pose, qnorm, weapon_hold_properties, MHR_MOTION_FORMAT_CODEC
from package_re_efx import task, read
from boost_motion import AXE_BOOST, Leap, bake

# MOT409 already has a normal two-handed mount and body at slot 462.
LINKS = ((14, 469, 60), (15, 470, 95), (404, 471, 52), (329, 472, 40))
FIELD_LINKS = ((20, 473, 47), (22, 474, 29), (19, 475, 60), (21, 476, 61),
               (16, 477, 44), (41, 478, 54))  # straight, roll pivots, run/dash pivots
ALL_LINKS = LINKS + FIELD_LINKS + ((AXE_BOOST[3], AXE_BOOST[4], AXE_BOOST[2]),)


def axe_contacts(archive):
    """Append EX40 request group 6 to the existing two-entry player delta."""
    name, _, size, flags, offset = struct.unpack_from("<64s4I", archive, 12)
    next_offset = struct.unpack_from("<I", archive, 92 + 76)[0]
    if (name.rstrip(b"\0") != br"player\hit\pl_we14_hitsize" or
            flags != 0x40000648 or offset + size != next_offset or next_offset >= len(archive)):
        raise ValueError("Expected the EX50/51 player size table")
    src = zlib.decompress(archive[offset:next_offset])
    if len(src) != 0x648 or struct.unpack_from("<4sII", src) != (b"HTS\0", 0x20131015, 19):
        raise ValueError("Expected 19 complete player groups")
    head = 16 + 8 * 19
    dst = bytearray(src[:head] + bytes(8) + src[head:])
    struct.pack_into("<I", dst, 8, 20)
    for i in range(19):
        count, at = struct.unpack_from("<II", src, 16 + i * 8)
        if at < head or at + 48 * count > len(src):
            raise ValueError("Invalid base player contact")
        struct.pack_into("<I", dst, 20 + i * 8, at + 8)
    struct.pack_into("<II", dst, head, 2, len(dst))
    base = struct.unpack_from("<I", src, 36)[0]
    if struct.unpack_from("<3H", src, base) != (8, 0, 3):
        raise ValueError("Expected GU axe joint 8")
    # wp09_attack.rcol.38 sets 901 and 902 use the same two capsules.
    for radius, start, end in ((60, 23, 260), (80, 220, 240)):
        shape = bytearray(src[base:base + 48])
        struct.pack_into("<8f", shape, 12, radius, 0, 0, start, 0, 0, 0, end)
        dst.extend(shape)
    if len(dst) != 0x6b0:
        raise ValueError("Unexpected axe contact layout")
    compressed = zlib.compress(dst, 9)
    out = bytearray(archive[:offset]) + compressed + archive[next_offset:]
    struct.pack_into("<II", out, 12 + 68, len(compressed), 0x40000000 | len(dst))
    struct.pack_into("<I", out, 92 + 76, offset + len(compressed))
    return bytes(out)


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
    return axe_contacts(staged)


def prepare(run, steam=None):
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
    mid, _, end, target, slot, feature = AXE_BOOST
    donor = bm.ROOT / "05_reference/参考MOD/Ascendance-Backport-2ad91002/natives/STM/Motion/Player/Weapon/Wp09/wpEX09_00/wpEX09_00.motlist.992"
    steam = steam or Path(os.environ["CB_RISE_STEAM"])
    baked = run / f"boost_ex{mid}.528"
    if not baked.exists():
        bake(donor, steam, run, only={mid})
    source = Leap(read(baked))
    if source.motions[target]["frames"] != end or source.motions[target]["fps"] != 60:
        raise ValueError("EX40 must be the original 242-frame axe action")
    clip = bm.convert(source, target, fps=60)
    clip.update(native_index=2, loop_in_engine=False)
    root = next(t for t in clip["tracks"] if t["usage"] == 4)
    root["values"] = bm.relative_root(root["values"], keep_y=True)
    extra.append(clip)
    # Field clips 473..478 have no hand poses. Keep their entries empty.
    # EX40 and EX41 both carry the assembled axe on the left weapon socket.
    if clips.count("\n{") != 473 or base + 2 * (end + 1) > 65536:
        raise ValueError("Unexpected EX40 socket base")
    clips += "{0,0,0},\n" * len(FIELD_LINKS) + f"{{{start},{end},0}},\n"
    curves = source.curves(target, set(hands))
    for f in range(end + 1):
        for hand in hands:
            p = [100 * v for v in curves[hand, 0].sample(f)]
            poses += c_pose(p, qnorm(curves[hand, 1].sample(f))) + ",\n"
        frames += "{{%d,%d},{0,0}},\n" % (base, base + 1)
        start += 1
        base += 2
    sections[1:4] = [f"#define CB_ROLL_LINKS 3\n#define {feature} {slot}\n" + poses, frames, clips]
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
    print("MOT links 469..478 + EX40 -> 479, 243 paired poses, sockets", start, "delta bytes", len(output[arc]))


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("run", type=Path)
    ap.add_argument("--steam", type=Path, help="Local MonsterHunterRise game folder for EX40 retargeting")
    args = ap.parse_args()
    prepare(args.run, args.steam)
