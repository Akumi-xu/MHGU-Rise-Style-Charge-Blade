"""Retarget Sunbreak's independent shield and sword tracks to GU weapon LMTs."""
from dataclasses import replace
from pathlib import Path
import struct
import sys
import zlib

PROJECT = Path(__file__).resolve().parent
sys.path.insert(0, str(PROJECT.parent / "mhw_ls_rebuild/tools"))
import animation_port as lmt
import arc_pack
from rise_motion import qmul, qnorm, qrotate


ARC = Path("nativeNX/arc/weapon/w14/g00.arc")
SHIELD = r"weapon\w14\mot\wg14_R\wg14_R_00"
SWORD = r"weapon\w14\mot\wg14_L\wg14_L_00"
AXE_POSE = 20
SWORD_POSE = 1
SAW_CLIPS = ((155, 42, AXE_POSE), (156, 41, AXE_POSE), (157, 40, AXE_POSE), (334, 247, AXE_POSE))
# Ready Stance: hold, axe recovery, successful guard and both discharge branches.
READY_CLIPS = ((170, 78, SWORD_POSE), (174, 76, AXE_POSE), (183, 75, SWORD_POSE),
               (344, 74, AXE_POSE), (357, 73, AXE_POSE))
DRAW_CLIPS = ((300, 233, SWORD_POSE), (314, 235, AXE_POSE), (119, 236, AXE_POSE))
# Independent weapon clips accompanying the silkbinds and their follow-ups.
SILKBIND_CLIPS = ((159, 200, SWORD_POSE), (160, 201, AXE_POSE), (161, 202, SWORD_POSE),
                  (162, 203, SWORD_POSE), (164, 204, SWORD_POSE), (335, 205, AXE_POSE),
                  (336, 206, AXE_POSE), (337, 207, AXE_POSE), (356, 208, SWORD_POSE),
                  (168, 209, AXE_POSE), (169, 210, AXE_POSE))
# GU's body uses slots 211–213 during native reactions. Its equipment banks
# leave those slots empty so the native update falls back to the held pose.
SWORD_STANDING_WEAPON_SLOT = 225
AXE_STANDING_WEAPON_SLOT = 226
STANDING_CLIPS = ((1, SWORD_STANDING_WEAPON_SLOT, SWORD_POSE), (17, AXE_STANDING_WEAPON_SLOT, AXE_POSE))
SHEATHE_CLIPS = ((3, 227, SWORD_POSE), (9, 214, SWORD_POSE), (65, 215, AXE_POSE), (29, 216, AXE_POSE))
# All other weapon-specific donors used by the ported ground and follow-up actions.
GROUND_MOTIONS = (109, 110, 111, 116, 117, 118, 121, 130, 131, 132, 133, 134,
                  136, 153, 154, 305, 306, 307, 308, 309, 312, 313, 315, 318,
                  319, 320, 321, 322, 332, 338, 339, 340, 345, 346, 347, 348)
GROUND_CLIPS = tuple((mot, slot, SWORD_POSE) for mot, slot in
                     zip(GROUND_MOTIONS, (*range(43, 73), *range(79, 85)), strict=True))

def equipment_slot_map():
    slots = {mot: slot for mot, slot, _ in (*DRAW_CLIPS, *SILKBIND_CLIPS, *STANDING_CLIPS, *SHEATHE_CLIPS, *GROUND_CLIPS, *SAW_CLIPS)}
    slots.update({2: 232, 619: slots[1], 629: slots[17]})
    return slots


def draw_keys(keys):
    return [tuple(x + (y - x) * (frame - start) / (end - start) for x, y in zip(a, b))
            for (start, a), (end, b) in zip(keys, keys[1:])
            for frame in range(start, end)] + [keys[-1][1]]


def pose_tracks(template, frames):
    return {(track.header.bone_id, track.header.usage):
            [lmt.compile_pose_curve(track).sample(0)] * (frames + 1) for track in template.tracks}


def make_draw_clips(original, source, shield, clips):
    templates = {pose: lmt.read_gu(original, pose) for pose in (SWORD_POSE, AXE_POSE)}
    for motion, slot, pose in clips:
        frames = int(source.motions[motion]["frames"]) if motion != 2 else 44
        template = templates[pose]
        tracks = pose_tracks(template, frames)
        if motion == 2:
            # Steam wpg_ChargeAxe_{Main,Sub}_00_Common_000 MOT 2.
            if shield:
                keys = [(0, (0., 0.)), (12, (0., 0.)), (14, (12., 0.)), (15, (12., 0.)),
                        (16, (12., -5.200391)), (17, (12., -14.819158)), (18, (12., -20.)),
                        (22, (12., -20.)), (23, (12., -16.891495)), (25, (12., -3.128055)),
                        (26, (12., 0.)), (28, (0., 0.)), (44, (0., 0.))]
                edges = draw_keys(keys)
                for bone, side in ((1, -1), (2, 1)):
                    tracks[bone, 1] = [(x * side, 0., z) for x, z in edges]
            else:
                keys = [(0, (.7,)), (14, (.723929405,)), (39, (.796419501,)), (44, (.8,))]
                tracks[0, 2] = [scale * 3 for scale in draw_keys(keys)]
        else:
            curves = source.curves(motion, {"_j001", "_j002", "_j003", "_j004"}, allow_scale=True)
            for frame in range(frames + 1):
                scale = curves["_j001", 2].sample(frame)
                tracks[0, 2][frame] = scale
                if not shield:
                    continue
                # Collapse the source's shield parent and rotor into GU's single joint.
                parent = curves["_j001", 1].sample(frame)
                rotor = curves["_j002", 1].sample(frame)
                x, y, z, w = qnorm(qmul(parent, rotor))
                tracks[0, 0][frame] = (w, x, y, z)
                pos = curves["_j002", 0].sample(frame)
                offset = qrotate(parent, tuple(p * s for p, s in zip(pos, scale)))
                origin = curves["_j001", 0].sample(frame)
                tracks[0, 1][frame] = tuple(100 * (p + t) for p, t in zip(offset, origin))
                for bone, name in ((1, "_j003"), (2, "_j004")):
                    tracks[bone, 1][frame] = tuple(100 * p for p in curves[name, 0].sample(frame))
        clip = replace(template, header=replace(template.header, id=slot, frame_count=frames + 1, loop_frame=-1))
        yield slot, clip, tracks


def make_shield_clips(original, source):
    axe = lmt.read_gu(original, AXE_POSE)
    built = []

    sword = lmt.read_gu(original, SWORD_POSE)
    for motion, slot, pose in READY_CLIPS:
        frames = int(source.motions[motion]["frames"])
        template = sword if pose == SWORD_POSE else axe
        curves = source.curves(motion, {"_j001", "_j002", "_j003", "_j004"}, allow_scale=True)
        tracks = pose_tracks(template, frames)
        for frame in range(frames + 1):
            parent = curves["_j001", 1].sample(frame)
            rotor = curves["_j002", 1].sample(frame)
            x, y, z, w = qnorm(qmul(parent, rotor))
            tracks[0, 0][frame] = (w, x, y, z)
            # GU combines the source's parent flip and rotor in one joint.
            scale = curves["_j001", 2].sample(frame)
            offset = curves["_j002", 0].sample(frame)
            if max(scale) - min(scale) > 0.00001:
                raise ValueError("Flattened Ready Stance shield joint requires uniform scale")
            local = qrotate(parent, tuple(p * s for p, s in zip(offset, scale)))
            tracks[0, 1][frame] = tuple(100 * p for p in local)
            tracks[0, 2][frame] = scale
            for bone, donor in ((1, "_j003"), (2, "_j004")):
                tracks[bone, 1][frame] = tuple(100 * p for p in curves[donor, 0].sample(frame))
        clip = replace(template, header=replace(template.header, id=slot, frame_count=frames + 1, loop_frame=-1))
        built.append((slot, clip, tracks))
    return built


def make_sword_clips(original, source):
    templates = {pose: lmt.read_gu(original, pose) for pose in (SWORD_POSE, AXE_POSE)}
    built = []
    for motion, slot, pose in READY_CLIPS:
        frames = int(source.motions[motion]["frames"])
        template = templates[pose]
        tracks = pose_tracks(template, frames)
        # GU's handle bank has a single animated weapon joint. The Rise
        # blade and grip have separate children, but share this parent scale.
        scale = source.curves(motion, {"_j001"}, kinds=(2,), allow_scale=True)["_j001", 2]
        tracks[0, 2] = [scale.sample(frame) for frame in range(frames + 1)]
        clip = replace(template, header=replace(template.header, id=slot, frame_count=frames + 1, loop_frame=-1))
        built.append((slot, clip, tracks))
    return built


def build_weapon_motions(romfs, output, shield_source, sword_source, shield_common, sword_common, saw_special,
                         *, extra_weapons=None):
    version, entries = arc_pack.parse(romfs / ARC)
    if version != 17:
        raise ValueError("Unexpected weapon ARC version")
    for name, source, make_clips in ((SHIELD, shield_source, make_shield_clips),
                                     (SWORD, sword_source, make_sword_clips)):
        entry, = [entry for entry in entries if entry["name"] == name]
        original = zlib.decompress(entry["blob"])
        if len(original) != entry["dsize"] or struct.unpack_from("<H", original, 6)[0] != 256:
            raise ValueError(f"Unexpected weapon bank {name}")
        shield = name == SHIELD
        clips = make_clips(original, source)
        if shield:
            # Wpg_ChargeAxe_Sub_00_Special_002: 701_Loop and 702 coast.
            # 156 is the charging loop only, not the powered rotor.
            if tuple(int(saw_special.motions[m]["frames"]) for m in (701,702)) != (24,76):
                raise ValueError("Unexpected saw loop or coast length")
            clips.extend(make_draw_clips(original,saw_special,True,
                         ((701,38,AXE_POSE),(702,39,AXE_POSE))))
        clips.extend(make_draw_clips(original, source, shield, ((2, 232, SWORD_POSE), *DRAW_CLIPS,
                                                              *SILKBIND_CLIPS, *GROUND_CLIPS, *SAW_CLIPS)))
        clips.extend(make_draw_clips(original, shield_common if shield else sword_common, shield,
                                     (*STANDING_CLIPS, *SHEATHE_CLIPS)))
        if extra_weapons:
            clips.extend(extra_weapons(original, shield))
            if len({slot for slot, _, _ in clips}) != len(clips):
                raise ValueError(f"Duplicate equipment slot in {name}")
        bank = lmt.write_bank(clips)
        lmt.verify_readback(bank, clips)
        changed = lmt.append_preview_bank(original, bank)
        entry["blob"] = zlib.compress(changed, 9)
        entry["dsize"] = len(changed)
    target = output / ARC
    target.parent.mkdir(parents=True, exist_ok=True)
    arc_pack.write(target, version, entries)
