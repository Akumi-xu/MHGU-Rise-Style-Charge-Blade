"""Read Sacred Sheathe motions from a local Switch dump and patch an enhanced w07.arc."""

import argparse
from pathlib import Path
import struct
import sys
import zlib

from import_rise_sheathe330 import ROOT, MotionList, convert, encode_bank, gu_lmt, read, read_member

sys.path.insert(0, str(ROOT / "06_tools"))
from mhrs_pak import Pak

BODY_ENTRY = 66381
SOURCE_FRAMES = {161: 167, 162: 74, 163: 229, 164: 198, 170: 74, 171: 92, 172: 150, 173: 90}
FIRST_SLOT = 208
STEP_FRAMES = {165: 48, 166: 44, 167: 44, 168: 52}
FIRST_STEP_SLOT = 248
FOLLOWUP_SLOTS = {338: (20, 219), 339: (16, 220), 352: (19, 222), 353: (19, 223)}


def closed_blade(mid, frame):
    # The GU blade submodel needs its native closed/drawn state in addition
    # to the authored placement of the sword and scabbard.
    if mid in (163, 164) or mid in STEP_FRAMES:
        return True
    if mid == 161:
        return frame >= 167
    if mid in (162, 170, 173):
        return frame < (4 if mid == 173 else 6)
    return False


def attachment_rows(motion, mid, frames):
    skeleton = motion.skeleton(mid)
    bones = {bone["name"]: bone for bone in skeleton}
    hands = ("R_Weapon_00", "L_Weapon_00")
    curves = motion.curves(mid, set(hands))
    for joint in hands:
        if skeleton[bones[joint]["parent"]]["name"] != joint[0] + "_Arm_03":
            raise ValueError(f"Unexpected parent for MOT {mid} {joint}")

    def sample(joint, kind, frame):
        track = curves.get((joint, kind))
        return track.sample(frame) if track else bones[joint]["quat" if kind else "pos"]

    for frame in range(frames):
        pose = []
        for joint in hands:
            pose.extend(100 * v for v in sample(joint, 0, frame))
            pose.extend(sample(joint, 1, frame))
        yield pose


def convert_bank(original, motion):
    slots = gu_lmt.anims(original)
    if len(slots) != 256 or not slots[247]:
        raise ValueError("Expected the enhanced World-style bank with MOT330")
    clips = []
    source_slots = [
        (mid, last_frame, first_slot + offset)
        for frames, first_slot in ((SOURCE_FRAMES, FIRST_SLOT), (STEP_FRAMES, FIRST_STEP_SLOT))
        for offset, (mid, last_frame) in enumerate(frames.items())
    ]
    source_slots.extend((mid, last_frame, slot) for mid, (last_frame, slot) in FOLLOWUP_SLOTS.items())
    for index, (mid, last_frame, slot) in enumerate(source_slots):
        clip = convert(motion, mid, fps=60)
        if not clip["name"].startswith(f"plw_LongSword_100_{mid}") or clip["frames"] != last_frame + 1:
            raise ValueError(f"Unexpected Sunbreak motion {mid}")
        clip.update(index=index, native_index=3, slot=slot)
        root = next(track for track in clip["tracks"] if (track["bone"], track["usage"]) == (255, 4))
        origin = root["values"][0][:3]
        root["values"] = [tuple(a - b for a, b in zip(v[:3], origin)) + (v[3],) for v in root["values"]]
        clips.append(clip)

    encoded = bytearray(encode_bank(original, clips))
    for header, clip in zip(gu_lmt.anims(encoded), clips):
        root = next(track for track in clip["tracks"] if track["usage"] == 4)
        struct.pack_into("<II4f", encoded, header + 8, clip["frames"],
                         0 if clip["loop"] else 0xffffffff, *root["values"][-1][:3], 0)
        # The private gameplay state owns events. Remove the borrowed GU
        # template's event pointer so it cannot trigger a native sheathe.
        struct.pack_into("<I", encoded, header + 0x34, 0)
    additions = []
    for index, (clip, imported) in enumerate(zip(clips, gu_lmt.anims(encoded))):
        slot = clip["slot"]
        if not slots[slot]:
            additions.append((index, slot))
        elif gu_lmt._view(original, slots[slot]) != gu_lmt._view(encoded, imported):
            raise ValueError(f"GU slot {slot} contains a different animation")
    return (gu_lmt.splice(original, encoded, additions) if additions else original), clips


def write_attachment_header(output, motion, clips):
    lines = ["/* Generated from the user's local Sunbreak motion bank. */", "#pragma once",
             "static const MLAttachmentClip rise_sacred_clips[]={"]
    offset = 0
    for clip in clips:
        lines.append(f" {{{clip['slot']},{clip['frames']},{offset}}},")
        offset += clip["frames"]
    lines += ["};", "static const float rise_sacred_pose[][14]={"]
    for clip in clips:
        for row in attachment_rows(motion, clip["source_motion_id"], clip["frames"]):
            lines.append(" {" + ",".join(f"{value:.9e}f" for value in row) + "},")
    lines += ["};", "static const unsigned char rise_sacred_closed[]={"]
    for clip in clips:
        mid = clip["source_motion_id"]
        lines.append(" " + ",".join(str(int(closed_blade(mid, f))) for f in range(clip["frames"])) + ",")
    lines += ["};", ""]
    output.write_text("\n".join(lines), encoding="ascii")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("patch_001", type=Path)
    cli.add_argument("arc", type=Path)
    cli.add_argument("output_arc", type=Path)
    cli.add_argument("output_header", type=Path)
    args = cli.parse_args()

    pak = Pak(args.patch_001)
    try:
        motion = MotionList(pak.data(BODY_ENTRY))
    finally:
        pak.f.close()
    arc = bytearray(args.arc.read_bytes())
    entry, flags, bank = read_member(arc)
    updated, clips = convert_bank(bank, motion)
    if updated != bank:
        packed = zlib.compress(updated, 9)
        struct.pack_into("<III", arc, entry + 68, len(packed), flags | len(updated), len(arc))
        arc.extend(packed)
    assert read_member(arc)[2] == updated
    write_attachment_header(args.output_header, motion, clips)
    args.output_arc.write_bytes(arc)
    print("Imported local Sunbreak MOT→GU slots:", {c["source_motion_id"]: c["slot"] for c in clips})


if __name__ == "__main__":
    main()
