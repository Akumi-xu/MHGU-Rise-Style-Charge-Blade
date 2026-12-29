"""Build the Charge Blade motions from local Rise and GU Switch dumps."""
import argparse
from math import atan2, cos, sin, tau
from pathlib import Path
import struct
import sys
import zlib

PROJECT = Path(__file__).resolve().parent
ROOT = PROJECT.parents[1]
sys.path[:0] = [
    str(ROOT / "06_tools"),
    str(ROOT / "01_plugins/hbg_mobile_repair/hbg_mobile_shot"),
]
from build_animation_bank import convert, gu_lmt
from build_runtime_bank import encode_bank
from build_saw_weapon import build_weapon_motions
from mhrs_pak import Pak
from rise_motion import MotionList, qmul, qnorm, qrotate, qslerp

ARC = Path("nativeNX/arc/player/quest/w14.arc")
RISE_PAK = ROOT / "04_assets/MHRS_dump/0100559011740000/romfs/re_chunk_000.pak.patch_001.pak"
GU_ROMFS = ROOT / "04_assets/MHGU_romfs/romfs"
# Bank 0, plc_Field_000.motlist.528 in patch_001, entry 33641.
COMMON_ROLL = (18, 214)
# Bank 4, plc_Wire_000.motlist.528 in patch_001, entry 9001.
WIRE_MOTIONS = [
    (250, 27), (251, 28),
    (5, 295), (1, 296), (99, 297), (9, 298), (98, 299), (107, 300),
    (15, 430), (16, 431),  # From field wait and walk/run/dash endings.
    (6, 301), (2, 302), (83, 303), (77, 304), (80, 305), (62, 306),
    (63, 307), (108, 308),
    # Charge Axe escape_damage_fly: cast, release and fall.
    (130, 311), (131, 312), (55, 313),
    (7, 319), (3, 320), (84, 321), (78, 322), (81, 323),
    (20, 324), (109, 325), (56, 429),
]
# Grounded landings keep their horizontal root motion.
WIRE_LAND_MOTIONS = [
    (4, 309), (8, 317), (12, 328), (13, 329), (14, 330),
    (10, 331), (66, 332), (67, 333),
    *[(motion, 334 + index) for index, motion in enumerate(range(110, 119))],
]
WIRE_FIELD_LAND_MOTIONS = [(72, 314), (73, 315), (74, 316), (19, 318), (70, 326), (71, 327)]
WIRE_LAND_TURN_SLOTS = {318, 328, 329, 330, *range(332, 343)}
# Bank 0 leaves of the field run and dash slope trees. The middle leaf
# differs by gait; both trees share the two outer leaves.
FIELD_SLOPE_LEAVES = ((11, 364, "RUN"), (38, 365, "DASH"), (12, 392, "12"), (13, 393, "13"))
FIELD_SLOPE_CYCLE = 51
FIELD_SLOPE_SLOTS = {slot for _, slot, _ in FIELD_SLOPE_LEAVES}
FIELD_GAIT_MOTIONS = [
    (5, 362), (8, 363), *[(motion, slot) for motion, slot, _ in FIELD_SLOPE_LEAVES], (29, 366),
    (14, 367), (39, 368), (40, 369), (30, 370), (31, 371),
    (23, 372), (26, 373), (82, 374), (83, 375),
]
FIELD_GAIT_ENDS = {362: 30, 363: 30, 372: 40, 373: 40}
# Fatigued running, escape dash, and the four field dive phases (Bank 0).
FIELD_ESCAPE_MOTIONS = [(117, 394), (122, 395), (123, 396), (124, 397), (125, 398), (126, 399)]
# Bank 4 wall-run states from ChargeAxe.motfsm2: five approach/loop pairs,
# foot plants, steering and kick-offs. Bank 0 MOT420 is the lip climb.
WALL_RUN_MOTIONS = (
    (31, 406), (74, 407), (35, 408), (75, 409), (39, 410), (76, 411),
    (132, 412), (133, 413), (135, 414), (136, 415), (30, 416), (29, 417),
    (119, 418), (120, 419), (121, 420), (123, 421), (124, 422), (134, 423), (137, 424),
    (34, 425), (38, 426), (42, 427),
)
WALL_RUN_LIP = (420, 428)
WALL_ONLY_SLOTS = frozenset(slot for _, slot in (*WALL_RUN_MOTIONS, WALL_RUN_LIP)) | {429}
WALL_RUN_LOOPS = {407, 409, 411, 413, 415}
FIELD_GAIT_LOOPS = FIELD_SLOPE_SLOTS | {366, 394, 395, 398}
# Four CommonTree start families, each with 45/90/135/180-degree
# variants. The 90/180-degree leaves are authored; diagonals blend
# the two surrounding leaves within the same left/right tree.
FIELD_START_FAMILIES = ((5, 6, 7, 30), (8, 9, 10, 30), (23, 24, 25, 40), (26, 27, 28, 40))
FIELD_DIRECTIONAL_STARTS = {
    376 + family * 4 + step: (leaves[step // 2], leaves[(step + 2) // 2], 0.5 if not step % 2 else 1.0, leaves[3])
    for family, leaves in enumerate(FIELD_START_FAMILIES) for step in range(4)
}
# Source root turns for lateral Swap Evades and drawn movement starts.
ROOT_TURN_MOTIONS = ((616, 35), (617, 34), (626, 29), (627, 26),
                     (6, 349), (7, 350), (18, 352), (19, 353), (20, 354), (21, 355))
# Bank 100, read from ChargeAxe.motfsm2.43 (patch_015, entry 62).
MOTIONS = [
    (160, 244), (161, 245), (162, 246), (334, 247), (335, 248), (336, 249), (337, 250),
    (164, 251), (163, 242), (165, 243), (86, 239), (24, 238),
    (158, 237), (159, 236), (331, 230), (332, 229), (338, 228),
    (339, 227), (153, 226), (154, 225),
    (10, 224), (11, 223), (12, 220), (13, 219),
    (25, 218), (26, 217), (27, 216), (28, 215),
    (101, 210), (102, 209), (108, 208), (103, 207), (109, 206),
    (112, 205), (113, 204), (114, 203), (115, 200),
    (301, 199), (104, 193), (105, 168), (106, 167), (107, 132),
    (126, 129), (127, 124), (125, 123), (119, 117), (128, 114), (327, 102), (129, 101),
    (316, 100), (317, 99), (323, 98), (324, 97), (325, 94), (326, 93), (321, 89), (322, 88),
    (130, 87), (131, 86), (132, 85), (133, 84), (134, 83), (307, 82), (320, 79),
    (170, 78), (173, 77), (174, 76), (183, 75), (344, 74), (357, 73), (346, 72), (348, 71),
    (175, 70), (356, 69), (176, 68), (177, 67), (178, 66), (179, 65), (180, 64),
    (181, 63), (182, 62), (85, 60), (87, 59), (88, 58),
    (110, 57), (111, 56), (116, 55), (117, 50), (118, 49), (305, 48),
    (306, 47), (309, 46), (310, 45), (311, 44), (313, 43),
    (155, 42), (156, 41), (157, 40), (333, 39),
    (619, 38), (629, 37), (615, 36), (616, 35), (617, 34), (618, 31),
    (625, 30), (626, 29), (627, 26), (628, 25),
    (352, 23), (353, 22), (354, 21), (355, 19),
    (315, 18), (347, 17), (345, 11),
]
# Extended slots are played through unused native action indices 0, 8 and 10.
EXTENDED_MOTIONS = [
    (122, 256), (123, 257), (124, 258), (135, 259), (136, 260),
    (137, 261), (138, 262), (139, 263), (166, 264), (167, 265),
    (168, 266), (169, 267),
    (120, 268), (121, 269),
    (74, 270), (75, 271), (76, 272), (77, 273), (78, 274), (79, 275),
    (8, 276), (83, 277), (84, 278),
    (420, 279), (421, 280), (422, 281),
    (2, 282), (300, 283), (314, 284),
    (308, 285), (302, 286), (303, 287), (318, 288), (319, 289), (340, 290),
    (330, 291), (312, 292), (1, 293), (17, 294),
    (430, 343), (431, 344), (432, 345), (433, 346),
    (4, 347), (5, 348), (6, 349), (7, 350),
    (18, 352), (19, 353), (20, 354), (21, 355), (22, 356), (23, 357),
    (3, 358), (9, 359), (65, 360), (29, 361),
]
PHYSICS_LIFT_MOTIONS = {
    74, 75, 76, 83, 84, 85, 120, 121, 122, 123, 135, 136, 137, 138, 163, 166, 167, 168, 169,
    176, 177, 178, 179, 180, 181,
}
MEDICINE_POSE_SLOT = 310


def body_bank(archive):
    magic, version, count = struct.unpack_from("<4sHH", archive)
    if (magic, version) != (b"ARC\0", 17):
        raise ValueError("Expected GU ARC17")
    for index in range(count):
        directory = 12 + 80 * index
        path, _, size, flags, offset = struct.unpack_from("<64sIIII", archive, directory)
        if path.rstrip(b"\0").replace(b"\\", b"/") == b"player/mot/w14/w14":
            data = zlib.decompress(archive[offset:offset + size])
            if len(data) != flags & 0x3fffffff:
                raise ValueError("Invalid w14 bank size")
            return directory, flags & 0xc0000000, data
    raise ValueError("The GU shield axe bank is missing")


def expand_motion_table(original, capacity):
    """Grow the directory while retaining the native payload and its layout."""
    headers = gu_lmt.anims(original)
    table_end = 8 + 4 * len(headers)
    shift = (4 * (capacity - len(headers)) + 15) & ~15
    expanded = bytearray(original[:table_end] + bytes(shift) + original[table_end:])
    pointer_fields = set()
    for slot, header in enumerate(headers):
        if not header:
            continue
        gu_lmt.blocks(original, header)
        pointer_fields.update((8 + slot * 4, header, header + 0x34))
        tracks, count = struct.unpack_from("<II", original, header)
        for i in range(count):
            track = tracks + i * gu_lmt.TRACK
            pointer_fields.update((track + 0x0c, track + 0x20))
        events = struct.unpack_from("<I", original, header + 0x34)[0]
        if events:
            pointer_fields.update(events + group * gu_lmt.GROUP + 0x44 for group in range(gu_lmt.GROUPS))
    for field in pointer_fields:
        pointer = struct.unpack_from("<I", original, field)[0]
        if pointer:
            if not table_end <= pointer < len(original):
                raise ValueError("Native motion pointer outside the payload")
            offset = field if field < table_end else field + shift
            struct.pack_into("<I", expanded, offset, pointer + shift)
    struct.pack_into("<H", expanded, 6, capacity)
    return bytes(expanded)


def root_turn_angles(source, motion, starts_reversed=False):
    curve = source.curves(motion, {"Root"})["Root", 1]
    angles = []
    for frame in range(int(source.motions[motion]["frames"]) + 1):
        x, _, z = qrotate(curve.sample(frame), (0., 0., 1.))
        angle = atan2(x, z)
        if angles and angle - angles[-1] > tau / 2:
            angle -= tau
        elif angles and angle - angles[-1] < -tau / 2:
            angle += tau
        angles.append(angle)
    if starts_reversed is not None and abs(abs(angles[0]) - (tau / 2 if starts_reversed else 0.)) > 1e-5:
        raise ValueError(f"Unexpected starting root heading in motion {motion}")
    return angles


def split_root_rotation(clip, angles, *, keep_root_track=True):
    rotations = [(0., sin(angle * .5), 0., cos(angle * .5)) for angle in angles]
    # GU removes the heading in this track when rotating the native displacement.
    # Keep the original horizontal samples and remove the same yaw from the hips.
    inverses = [(0., -y, 0., w) for _, y, _, w in rotations]
    pelvis_rotation = next(t for t in clip["tracks"] if (t["bone"], t["usage"]) == (0, 0))
    pelvis_position = next(t for t in clip["tracks"] if (t["bone"], t["usage"]) == (0, 1))
    pelvis_rotation["values"] = [qnorm(qmul(q, p)) for q, p in zip(inverses, pelvis_rotation["values"], strict=True)]
    pelvis_position["values"] = [(*qrotate(q, p[:3]), 1.) for q, p in zip(inverses, pelvis_position["values"], strict=True)]
    if keep_root_track:
        clip["tracks"].insert(0, dict(bone=255, usage=3, values=rotations))


def field_start_angles(source, blend):
    a, b, weight, end = blend
    left = root_turn_angles(source, a)[:end + 1]
    right = root_turn_angles(source, b)[:end + 1]
    return [x + (y - x) * weight for x, y in zip(left, right, strict=True)]


def field_start_clip(source, blend):
    a, b, weight, end = blend
    clip = convert(source, b if weight == 1.0 else a, fps=60)
    right = None if weight == 1.0 else convert(source, b, fps=60)
    clip["frames"] = end + 1
    for i, track in enumerate(clip["tracks"]):
        values = track["values"][:end + 1]
        if right:
            others = right["tracks"][i]["values"][:end + 1]
            if track["usage"] == 0:
                values = [qslerp(x, y, weight) for x, y in zip(values, others, strict=True)]
            else:
                values = [tuple(m + (n - m) * weight for m, n in zip(x, y, strict=True))
                          for x, y in zip(values, others, strict=True)]
        track["values"] = values
    split_root_rotation(clip, field_start_angles(source, blend))
    return clip


def write_root_turns(output, additional_turns=()):
    pak = Pak(RISE_PAK)
    try:
        source = MotionList(pak.data(87161))
        field = MotionList(pak.data(33641))
        wire = MotionList(pak.data(9001))
    finally:
        pak.f.close()
    rows, angles = [], []
    turns = [(slot, root_turn_angles(source, motion)) for motion, slot in ROOT_TURN_MOTIONS]
    turns.append((425, root_turn_angles(wire, 34, starts_reversed=True)))
    turns.extend((slot, root_turn_angles(bank, motion, starts_reversed=None))
                 for bank, clips in ((wire, WIRE_LAND_MOTIONS), (field, WIRE_FIELD_LAND_MOTIONS))
                 for motion, slot in clips if slot in WIRE_LAND_TURN_SLOTS)
    turns.extend((slot, field_start_angles(field, blend)) for slot, blend in FIELD_DIRECTIONAL_STARTS.items())
    turns.extend(additional_turns)
    for slot, trajectory in turns:
        rows.append(f"    {{{slot}, {len(angles)}, {len(trajectory) - 1}}},")
        angles.extend(angle * (65536. / tau) for angle in trajectory)
    output.write_text("\n".join([
        "/* Generated from the original yaw curves. */",
        "static const struct RootTurnTrack root_turn_tracks[] = {", *rows, "};",
        "static const float root_turn_values[] = {",
        *(f"    {angle:.8f}f," for angle in angles), "};", "",
    ]), encoding="ascii")


def field_slope_clip(field, motion):
    clip = convert(field, motion, fps=60)
    layout = [(255, 4), (0, 0), (0, 1), *((bone, 0) for bone in (*range(1, 13), *range(14, 20)))]
    if (not clip["loop"] or clip["frames"] != FIELD_SLOPE_CYCLE + 1 or
            [(track["bone"], track["usage"]) for track in clip["tracks"]] != layout):
        raise ValueError(f"Unexpected Bank 0 slope clip or track layout in MOT{motion}")
    return clip


def relative_root(values, keep_y=True):
    x0, y0, z0, _ = values[0]
    return [(x - x0, y - y0 if keep_y else 0., z - z0, 1.) for x, y, z, _ in values]


def settle_sheathe_root(values, exit_frame):
    # GU reuses the outgoing clip's last step during the idle blend. Reach the
    # authored exit position with zero motion for the last two frames.
    start = exit_frame - 14
    settled = exit_frame - 2
    length = settled - start
    result = values[:start + 1]
    for frame in range(start + 1, settled):
        t = (frame - start) / length
        sample = start + (t * t * (3. - 2. * t)) * (exit_frame - start) + t * (1. - t) ** 2 * length
        index = int(sample)
        fraction = sample - index
        result.append(tuple(a + fraction * (b - a) for a, b in zip(values[index], values[index + 1], strict=True)))
    return result + [values[exit_frame]] * (len(values) - settled)


def wire_wait_lines(wire):
    standing = wire.curves(15, {"Root"}, kinds=(0,))["Root", 0]
    heights = [100 * (standing.sample(frame)[1] - standing.sample(0)[1])
               for frame in range(int(wire.motions[15]["frames"]) + 1)]
    first = next(i for i, y in enumerate(heights) if abs(y) > 1e-5) - 1
    return [
        f"enum {{ WIRE_WAIT_LIFT_START = {first} }};",
        "static const float wire_wait_lift[] = {" + ", ".join(f"{v:.9e}f" for v in heights[first:]) + "};",
        "",
    ]


def write_wire_wait_data(output):
    pak = Pak(RISE_PAK)
    try:
        wire = MotionList(pak.data(9001))
    finally:
        pak.f.close()
    output.write_text("\n".join(wire_wait_lines(wire)), encoding="ascii")


def write_wall_run_data(output):
    pak = Pak(RISE_PAK)
    try:
        wire = MotionList(pak.data(9001))
    finally:
        pak.f.close()
    curves, clips = [], []
    for motion, slot in WALL_RUN_MOTIONS:
        # ChargeAxe's wall basis has +X toward the hunter's left and +Y up.
        end = int(wire.motions[motion]["frames"])
        root = wire.curves(motion, {"Root"}, kinds=(0,))["Root", 0]
        x0, y0, _ = root.sample(0)
        clips.append(f"    [{slot} - 406] = {{{len(curves)}, {end}}},")
        for frame in range(end + 1):
            x, y, _ = root.sample(frame)
            curves.append(f"    {{{100 * (x - x0):.9e}f, {100 * (y - y0):.9e}f}},")
    # MOT34 has no acceleration action on node 446. The full translation
    # takes the hunter away from the wall before the parent sets velocity.
    root = wire.curves(34, {"Root"}, kinds=(0,))["Root", 0]
    origin = root.sample(0)
    kick = []
    for frame in range(int(wire.motions[34]["frames"]) + 1):
        delta = [100 * (a - b) for a, b in zip(root.sample(frame), origin, strict=True)]
        kick.append("    {" + ", ".join(f"{v:.9e}f" for v in delta) + "},")
    output.write_text("\n".join([
        "/* Bank 4 wall-local displacements from F0, in GU units. */",
        "struct WallRunRoot { unsigned offset, end; };",
        "static const struct WallRunRoot wall_run_clips[] = {", *clips, "};",
        "static const float wall_run_root[][2] = {", *curves, "};",
        "static const float wall_kick_root[][3] = {", *kick, "};",
        *wire_wait_lines(wire),
    ]), encoding="ascii")


def write_field_slope_data(output):
    pak = Pak(RISE_PAK)
    try:
        field = MotionList(pak.data(33641))
    finally:
        pak.f.close()
    lines = [
        "/* Bank 0 local root displacement from F0, in GU units. F51 closes a cycle. */",
        "enum {",
        *(f"    FIELD_SLOPE_ROOT_{name}," for _, _, name in FIELD_SLOPE_LEAVES),
        f"    FIELD_SLOPE_ROOT_CYCLE = {FIELD_SLOPE_CYCLE}",
        "};",
        "static const float field_slope_root[4][FIELD_SLOPE_ROOT_CYCLE + 1][3] = {",
    ]
    for motion, _, _ in FIELD_SLOPE_LEAVES:
        clip = field_slope_clip(field, motion)
        lines.append(f"    {{ /* MOT{motion} */")
        for x, y, z, _ in relative_root(clip["tracks"][0]["values"]):
            # Round as the GU LMT position codec does before emitting round-trip float literals.
            xyz = struct.unpack("<3f", struct.pack("<3f", x, y, z))
            lines.append("        {" + ", ".join(f"{value:.9e}f" for value in xyz) + "},")
        lines.append("    },")
    output.write_text("\n".join([*lines, "};", ""]), encoding="ascii")


def encode_motion_batch(original, clips):
    for index, clip in enumerate(clips):
        clip["index"] = index
    bank = bytearray(encode_bank(original, clips))
    for header, clip in zip(gu_lmt.anims(bank), clips, strict=True):
        root = next(track for track in clip["tracks"] if track["usage"] == 4)
        struct.pack_into("<II4f", bank, header + 8, clip["frames"], 0 if clip["loop_in_engine"] else 0xffffffff,
                         *root["values"][-1][:3], 0)
        root_rotation = next((track for track in clip["tracks"] if track["usage"] == 3), None)
        if root_rotation:
            struct.pack_into("<4f", bank, header + 0x20, *root_rotation["values"][-1])
        # These clips use their own dispatch events. Template events do not follow them.
        struct.pack_into("<I", bank, header + 0x34, 0)
    return bytes(bank)


def motion_sources(source, common, wire, include_wall=True):
    motions = [(source, motion, slot) for motion, slot in MOTIONS + EXTENDED_MOTIONS]
    motions.append((common, *COMMON_ROLL))
    motions.extend((common, motion, slot) for motion, slot in WIRE_FIELD_LAND_MOTIONS)
    motions.extend((common, motion, slot) for motion, slot in FIELD_GAIT_MOTIONS)
    motions.extend((common, blend[1], slot) for slot, blend in FIELD_DIRECTIONAL_STARTS.items())
    motions.extend((wire, motion, slot) for motion, slot in WIRE_MOTIONS + WIRE_LAND_MOTIONS)
    motions.extend((common, motion, slot) for motion, slot in FIELD_ESCAPE_MOTIONS)
    if include_wall:
        motions.extend((wire, motion, slot) for motion, slot in WALL_RUN_MOTIONS)
        motions.append((common, *WALL_RUN_LIP))
    return motions if include_wall else [entry for entry in motions if entry[2] not in WALL_ONLY_SLOTS]


def make_bank(original, source, common, wire, *, travel_slots=None, extra_motions=(), extra_loops=()):
    stock = gu_lmt.anims(original)
    motions = motion_sources(source, common, wire, include_wall=travel_slots is not None)
    if travel_slots is not None:
        motions = [entry for entry in motions if entry[2] in travel_slots]
        if {entry[2] for entry in motions} != travel_slots:
            raise ValueError("Missing source for a requested travel slot")
    motions.extend(extra_motions)
    slots = {slot for _, _, slot in motions}
    if (len(stock) != 256 or len(slots) != len(motions) or
            any(stock[slot] for slot in slots if slot < len(stock)) or
            any(stock[slot] or slot in slots for slot in (0, 8, 10))):
        raise ValueError("At least one Rise style motion slot is already occupied")
    clips = []
    for motion_list, motion, slot in motions:
        directional = FIELD_DIRECTIONAL_STARTS.get(slot)
        if directional:
            clip = field_start_clip(motion_list, directional)
        elif slot in FIELD_SLOPE_SLOTS:
            clip = field_slope_clip(motion_list, motion)
        else:
            clip = convert(motion_list, motion, fps=60)
        clip["native_index"] = 2
        if motion_list is source and (motion, slot) in ROOT_TURN_MOTIONS:
            split_root_rotation(clip, root_turn_angles(source, motion))
        if motion_list is wire and slot == 425:
            split_root_rotation(clip, root_turn_angles(wire, motion, starts_reversed=True))
        # LS v1.7.10 keeps MOT42's authored turn at slot 427. The current
        # Charge Blade bank omits the wall slots entirely.
        if slot in WIRE_LAND_TURN_SLOTS:
            split_root_rotation(clip, root_turn_angles(motion_list, motion, starts_reversed=None))
        if slot in FIELD_GAIT_ENDS:
            clip["frames"] = FIELD_GAIT_ENDS[slot] + 1
            for track in clip["tracks"]:
                track["values"] = track["values"][:clip["frames"]]
        clip["loop_in_engine"] = slot in FIELD_GAIT_LOOPS or slot in WALL_RUN_LOOPS or (motion_list is source and motion in (1, 4, 17, 23, 431, 433)) or (
            motion_list is wire and motion in (3, 7, 55, 56, 63, 78, 81, 84, 109))
        if clip["loop_in_engine"] and not clip["loop"]:
            raise ValueError(f"Expected a looping source motion: {motion}")
        if slot in extra_loops:
            clip["loop_in_engine"] = True
        root = next(track for track in clip["tracks"] if track["usage"] == 4)
        if (motion_list is wire and (motion, slot) in WALL_RUN_MOTIONS) or (motion_list is common and (motion, slot) == WALL_RUN_LIP):
            # GU moves the hunter in its native climbable-wall collision basis.
            root["values"] = [(0., 0., 0., 1.) for _ in root["values"]]
        # GU supplies the ballistic movement. Keep the authored approach
        # on casts and the additional root travel measured on MOT 77 and 83.
        if motion_list is wire and (motion, slot) in WIRE_MOTIONS and motion not in (
                 250, 251, 5, 1, 99, 107, 15, 16, 77, 83):
            root["values"] = [(0., 0., 0., 1.) for _ in root["values"]]
        physics_lift = (motion_list is source and motion in PHYSICS_LIFT_MOTIONS) or (
            motion_list is wire and slot == 430)
        root["values"] = relative_root(root["values"], keep_y=not physics_lift)
        if slot in (359, 361):
            # These are the handoff frames in sheathe_motions.
            root["values"] = settle_sheathe_root(root["values"], 110 if slot == 359 else 100)
        if motion_list is wire and slot == 430:
            # Standing high Wiredash (MOT15) blends each horizontal root step
            # from idle over ten frames. Its paired low cast uses full steps.
            source_root = root["values"]
            blended = [source_root[0]]
            for frame, (previous, current) in enumerate(zip(source_root, source_root[1:]), 1):
                weight = min(frame / 10., 1.)
                x = blended[-1][0] + weight * (current[0] - previous[0])
                z = blended[-1][2] + weight * (current[2] - previous[2])
                blended.append((x, current[1], z, current[3]))
            root["values"] = blended
        if motion_list is source and motion in (2, 314, 619, 629):
            # These four entries start from F0 in GU. The carrier binds the body at F0
            # but starts root integration at F2. Recover its first two horizontal deltas
            # over F3–8. The source trajectory after F8 and the body pose stay intact.
            coords = root["values"]
            dx, _, dz, _ = coords[2]
            for frame in range(2, 8):
                t = (frame - 2) / 6
                weight = 1 - t * t * (3 - 2 * t)
                x, y, z, w = coords[frame]
                coords[frame] = (x - dx * weight, y, z - dz * weight, w)
        clips.append(clip)
    stock_bank = expand_motion_table(original, max(slots) + 1)
    result = stock_bank
    # Only the temporary encoder uses 8-bit indices. Each batch fills its
    # absolute destination slots in the same expanded, validated LMT table.
    for start in range(0, len(clips), 256):
        batch_slots = [slot for _, _, slot in motions[start:start + 256]]
        batch = encode_motion_batch(original, clips[start:start + 256])
        result = gu_lmt.splice(result, batch, list(enumerate(batch_slots)))
    directory_end = 8 + 4 * (max(slots) + 1)
    if result[directory_end:len(stock_bank)] != stock_bank[directory_end:]:
        raise ValueError("Native motion payload layout changed")
    for index, (before, after) in enumerate(zip(stock, gu_lmt.anims(result))):
        if before and gu_lmt._view(original, before) != gu_lmt._view(result, after):
            raise ValueError(f"Original animation {index} changed")
        if index not in slots and bool(before) != bool(after):
            raise ValueError(f"Original animation slot {index} changed")
    return result


def main(romfs, *, extra_motions=(), extra_loops=(), extra_weapons=None):
    source = Pak(RISE_PAK)
    try:
        motion_list = MotionList(source.data(87161))
        common = MotionList(source.data(33641))
        shield_motions = MotionList(source.data(10225))
        saw_special = MotionList(source.data(22236))
        sword_motions = MotionList(source.data(11946))
        shield_common = MotionList(source.data(69064))
        sword_common = MotionList(source.data(35230))
        wire = MotionList(source.data(9001))
    finally:
        source.f.close()
    archive = (GU_ROMFS / ARC).read_bytes()
    directory, flags, original = body_bank(archive)
    bank = make_bank(original, motion_list, common, wire,
                     extra_motions=extra_motions, extra_loops=extra_loops)
    packed = zlib.compress(bank, 9)
    wrapped = bytearray(archive)
    struct.pack_into("<III", wrapped, directory + 68, len(packed), flags | len(bank), len(archive))
    wrapped.extend(packed)
    if body_bank(wrapped)[2] != bank:
        raise ValueError("Incorrect ARC round trip")
    output = romfs / ARC
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(wrapped)
    build_weapon_motions(GU_ROMFS, romfs,
                         shield_motions, sword_motions, shield_common, sword_common, saw_special,
                         extra_weapons=extra_weapons)
    print("Rise motion -> GU slot (source frames)")
    for motion, slot in MOTIONS + EXTENDED_MOTIONS:
        print(motion, slot, int(motion_list.motions[motion]["frames"]))
    motion, slot = COMMON_ROLL
    print(f"Bank 0: {motion} -> {slot} ({common.motions[motion]['frames']:.0f} frames)")
    for motion, slot in WIRE_FIELD_LAND_MOTIONS + FIELD_GAIT_MOTIONS + FIELD_ESCAPE_MOTIONS:
        print(f"Bank 0: {motion} -> {slot} ({common.motions[motion]['frames']:.0f} frames)")
    for motion, slot in WIRE_MOTIONS + WIRE_LAND_MOTIONS:
        print(f"Bank 4: {motion} -> {slot} ({wire.motions[motion]['frames']:.0f} frames)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--romfs", type=Path, default=ROOT / "02_build/latest/rise_charge_blade/romfs")
    main(parser.parse_args().romfs.resolve())
