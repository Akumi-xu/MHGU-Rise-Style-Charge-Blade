"""Import an existing local Rise MOT330 into the enhanced World-style bank."""
import argparse
from pathlib import Path
import struct
import sys
import zlib

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "01_plugins/hbg_mobile_repair/hbg_mobile_shot"))
from build_animation_bank import convert, gu_lmt
from build_runtime_bank import encode_bank
from rise_motion import MotionList, qmul, qnorm, qrotate, read

SOURCE_MOTION = 330
GU_SLOT = 247
GU_STANDING_SHEATHE = 3


def read_member(arc):
    magic, version, count = read(arc, "4sHH", 0)
    if (magic, version) != (b"ARC\0", 17):
        raise ValueError("Expected the enhanced ARC17")
    for i in range(count):
        entry = 12 + i * 80
        name, _, size, flags, offset = read(arc, "64sIIII", entry)
        if name.rstrip(b"\0").replace(b"\\", b"/") == b"player/mot/w07/w07":
            data = zlib.decompress(arc[offset:offset + size])
            if len(data) != flags & 0x3fffffff:
                raise ValueError("Invalid GU motion member size")
            return entry, flags & 0xc0000000, data
    raise ValueError("Missing GU longsword motion member")


def import_clip(arc, motion):
    entry, flags, original = read_member(arc)
    clip = convert(motion, SOURCE_MOTION, fps=60)
    if clip["name"] != "plw_LongSword_100_330" or clip["frames"] != 122:
        raise ValueError("Unexpected Rise clip")
    root = next(t for t in clip["tracks"] if (t["bone"], t["usage"]) == (255, 4))
    origin = root["values"][0][:3]
    root["values"] = [tuple(a - b for a, b in zip(v[:3], origin)) + (v[3],) for v in root["values"]]
    clip.update(index=0, native_index=GU_STANDING_SHEATHE)
    bank = bytearray(encode_bank(original, [clip]))
    header = gu_lmt.anims(bank)[0]
    struct.pack_into("<I", bank, header + 8, clip["frames"])
    struct.pack_into("<4f", bank, header + 16, *root["values"][-1][:3], 0)
    # Preserve the common sheathe layer's native event ordering over the
    # imported clip. Its end condition follows the imported motion clock.
    event = read(bank, "I", header + 0x34)[0]
    orig_header = gu_lmt.anims(original)[GU_STANDING_SHEATHE]
    orig_frames = read(original, "I", orig_header + 8)[0]
    for group in range(4):
        count, pointer = read(bank, "II", event + group * 72 + 64)
        source_end = target_end = 0
        for row in range(count):
            field = pointer + 8 * row + 4
            source_end += read(bank, "I", field)[0]
            next_end = round(source_end * clip["frames"] / orig_frames)
            struct.pack_into("<I", bank, field, next_end - target_end)
            target_end = next_end
    existing = gu_lmt.anims(original)[GU_SLOT]
    if existing:
        if gu_lmt._view(original, existing) != gu_lmt._view(bank, header):
            raise ValueError(f"GU motion slot {GU_SLOT} is occupied by a different clip")
        return arc
    output = gu_lmt.splice(original, bytes(bank), [(0, GU_SLOT)])
    packed = zlib.compress(output, 9)
    result = bytearray(arc)
    struct.pack_into("<III", result, entry + 68, len(packed), flags | len(output), len(arc))
    result.extend(packed)
    assert read_member(result)[2] == output
    return bytes(result)


def attachment_header(motion):
    """Transfer both source controls into the same GU wrist space."""
    joints = ("R_Weapon_00", "L_Weapon_00")
    arms = {side: tuple(f"{side}_Arm_{index:02}" for index in range(4)) for side in ("R", "L")}
    curves = motion.curves(SOURCE_MOTION, set(joints + arms["R"] + arms["L"]))
    skeleton = motion.skeleton(SOURCE_MOTION)
    bones = {b["name"]: b for b in skeleton}
    for joint in joints:
        if skeleton[bones[joint]["parent"]]["name"] != joint[0] + "_Arm_03":
            raise ValueError(f"Unexpected Rise weapon parent for {joint}")

    def sample(joint, kind, frame):
        curve = curves.get((joint, kind))
        return curve.sample(frame) if curve else bones[joint]["quat" if kind else "pos"]

    def arm_pose(chain, frame):
        position, rotation = (0., 0., 0.), (0., 0., 0., 1.)
        for joint in chain:
            offset = qrotate(rotation, sample(joint, 0, frame))
            position = tuple(a + b for a, b in zip(position, offset))
            rotation = qnorm(qmul(rotation, sample(joint, 1, frame)))
        return position, rotation

    def format_pose(position, rotation):
        values = tuple(100 * v for v in position) + tuple(rotation)
        return "{" + ",".join(f"{v:.9e}f" for v in values) + "}"

    def pose_row(frame):
        blade = format_pose(sample(joints[0], 0, frame), sample(joints[0], 1, frame))
        right_position, right_rotation = arm_pose(arms["R"], frame)
        left_position, left_rotation = arm_pose(arms["L"] + (joints[1],), frame)
        inverse = tuple(-v for v in right_rotation[:3]) + (right_rotation[3],)
        scabbard = format_pose(qrotate(inverse, tuple(a-b for a,b in zip(left_position,right_position))),
                               qnorm(qmul(inverse, left_rotation)))
        return " {" + blade + "," + scabbard + "},\n"

    return ("/* Imported from the local MOT330. */\n#pragma once\n"
            "static const float rise_sheathe330_pose[][2][7]={\n" +
            "".join(pose_row(frame) for frame in range(122)) +
            "};\n")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("motlist", type=Path)
    cli.add_argument("arc", type=Path)
    cli.add_argument("output_arc", type=Path)
    cli.add_argument("output_header", type=Path)
    args = cli.parse_args()
    motion = MotionList(args.motlist.read_bytes())
    converted = import_clip(args.arc.read_bytes(), motion)
    attachment = attachment_header(motion)
    args.output_arc.write_bytes(converted)
    args.output_header.write_text(attachment, encoding="ascii")
    print("Imported MOT330 to GU slot 247, 122 samples at 60 Hz")


if __name__ == "__main__":
    main()
