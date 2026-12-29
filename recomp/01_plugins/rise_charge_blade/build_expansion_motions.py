"""Append the PC Charge Axe expansion to the regular Rise style motion banks."""
import argparse
import struct
import zlib
from dataclasses import replace
from pathlib import Path

import build_motions
from build_motions import MotionList
from build_saw_weapon import AXE_POSE, SWORD_POSE, make_draw_clips


BODY_SLOTS = {motion: motion - 198 for motion in range(630, 660)}
BODY_SLOTS[409] = 462  # Stock Bank 100 clip, also present in the PC source.
# Native body 90 can select the same-numbered weapon motion on a reaction.
WEAPON_SLOTS = {641: 85, 642: 86, 643: 87, 644: 88, 645: 89, 657: 93}
BODY_FILE = "plw_chargeaxe_100.motlist.528"
MAIN_FILE = "wpg_chargeaxe_main_00_unique_001.motlist.528"
SUB_FILE = "wpg_chargeaxe_sub_00_unique_001.motlist.528"

# The PC exporter uses four different track IDs for auxiliary twist joints.
# None maps to a GU body bone or a weapon socket. Keep the original skeleton
# for the unmodified clips and never infer a mapped bone from its track order.
TWIST_IDS = {
    "L_Arm_00_T": 0x9E556587, "R_Arm_00_T": 0x8E043247,
    "L_leg_02_T": 0xE195DB02, "R_leg_02_T": 0xA4FDE5FF,
}


class ExpansionBody(MotionList):
    def skeleton(self, mid):
        bones = super().skeleton(mid)
        if 630 <= mid <= 635 or 640 <= mid <= 659:
            return [dict(bone, hash=TWIST_IDS[bone["name"]]) if bone["name"] in TWIST_IDS else bone
                    for bone in bones]
        return bones

    def curves(self, mid, names, *, kinds=(0, 1, 2), allow_scale=False):
        curves = super().curves(mid, names, kinds=kinds, allow_scale=True)
        if not allow_scale:
            for name, kind in list(curves):
                if kind == 2:
                    scale = curves.pop((name, kind))
                    if any(abs(v - 1.) > 1e-6 for key in scale.values for v in key):
                        raise ValueError(f"Non-unit body scale in MOT{mid} on {name}")
        return curves


def weapon_clips(original, source, shield):
    specs = [(mid, slot, AXE_POSE if mid == 657 else SWORD_POSE) for mid, slot in WEAPON_SLOTS.items()]
    clips = make_draw_clips(original, source, shield, specs)
    for (mid, _, _), (slot, clip, tracks) in zip(specs, clips, strict=True):
        # Keep the drawn sword and shield at their standing size. The PC
        # release clips shrink both roots to 0.64, then snap to 0.8 on exit.
        if mid in (643, 644):
            tracks[0, 2] = [(0.8, 0.8, 0.8)] * clip.header.frame_count
        if mid == 642:
            clip = replace(clip, header=replace(clip.header, loop_frame=0))
        if shield:
            # These clips also rotate the two sliding edges around their own pivots.
            edges = source.curves(mid, {"_j003", "_j004"}, kinds=(1,))
            for bone, name in ((1, "_j003"), (2, "_j004")):
                curve = edges[name, 1]
                rotations = (curve.sample(f) for f in range(clip.header.frame_count))
                tracks[bone, 0] = [(w, x, y, z) for x, y, z, w in rotations]
        yield slot, clip, tracks


def air_dash_sizes(src):
    """Add a separate MOT177 edge and haft on GU's axe joint, sharing a hit ID."""
    if len(src) != 0x540 or struct.unpack_from('<I', src, 8)[0] != 16:
        raise ValueError("Air Dash requires the four full release groups")
    dst = bytearray(src[:144] + bytes(8) + src[144:])
    struct.pack_into('<I', dst, 8, 17)
    for i in range(16):
        count, offset = struct.unpack_from('<II', src, 16+8*i)
        if offset < 144 or offset+48*count > len(src):
            raise ValueError("Unexpected expanded Charge Blade HTS range")
        struct.pack_into('<I', dst, 20+8*i, offset+8)
    struct.pack_into('<II', dst, 16+8*16, 2, len(dst))
    # RCOL 64 uses 1.05 m and 0.60 m. Keep GU's outer axe endpoints.
    offset = struct.unpack_from('<I', src, 20+8*2)[0]
    for radius, start, x, end in ((105.,180.,82.,270.), (60.,23.,0.,100.)):
        shape = bytearray(src[offset:offset+48])
        struct.pack_into('<8f', shape, 12, radius,0.,0.,start,0.,x,0.,end)
        dst.extend(shape)
    assert len(dst) == 0x5a8
    return dst


def full_hit_sizes(archive):
    """Keep the 12 native groups followed by four Full Release and one Air Dash group."""
    at = 12 + 2 * 80
    name, _, size, flags, pos = struct.unpack_from('<64s4I', archive, at)
    if name.rstrip(b'\0').replace(b'\\', b'/') != b'player/hit/pl_we14_hitsize':
        raise ValueError("Missing GU Charge Blade HTS")
    src = zlib.decompress(archive[pos:pos+size])
    if len(src) != 928 or struct.unpack_from('<4sIII', src) != (b'HTS\0', 0x20131015, 12, 0):
        raise ValueError("Unexpected GU Charge Blade HTS")
    count, offset = struct.unpack_from('<II', src, 16+8*2)
    axe = src[offset:offset+48]
    if count != 1 or struct.unpack_from('<3H6x8f', axe) != (8,0,3,85,0,0,180,0,82,0,270):
        raise ValueError("Full release needs the original group 2 axe capsule")
    dst = bytearray(src[:112] + bytes(32) + src[112:])
    struct.pack_into('<I', dst, 8, 16)
    for i in range(12):
        count, offset = struct.unpack_from('<II', src, 16+8*i)
        if offset < 112 or offset+count*48 > len(src):
            raise ValueError("Bad GU Charge Blade HTS range")
        struct.pack_into('<I', dst, 20+8*i, offset+32)
    # One contact ID per swing. Keep the original inner volume as-is.
    for i, reach in enumerate((350.,385.,408.,431.)):
        extension = bytearray(axe)
        # The stock tip points down at the floor. Extend along the bright
        # upper edge while retaining the original low capsule for the feet.
        struct.pack_into('<8f', extension, 12, 85.,0.,0.,180.,0.,12.,0.,reach)
        struct.pack_into('<II', dst, 16+8*(12+i), 2, len(dst))
        dst.extend(extension + axe)
    if len(dst) != 0x540:
        raise ValueError("Full release HTS must match the runtime size guard")
    from full_contacts import blade_sizes
    dst = blade_sizes(air_dash_sizes(dst))
    packed = zlib.compress(dst, 9)
    out = bytearray(archive)
    struct.pack_into('<III', out, at+68, len(packed), (flags & 0xc0000000) | len(dst), len(out))
    out.extend(packed)
    return out


def main(source_dir, romfs):
    source_dir = Path(source_dir)
    body = ExpansionBody((source_dir / BODY_FILE).read_bytes())
    sword = MotionList((source_dir / MAIN_FILE).read_bytes())
    shield = MotionList((source_dir / SUB_FILE).read_bytes())
    for mid in BODY_SLOTS:
        meta = body.motions[mid]
        if meta["fps"] != 60 or not meta["frames"].is_integer() or meta["frames"] <= 0:
            raise ValueError(f"Unexpected body timing in MOT{mid}")
        if mid in WEAPON_SLOTS:
            for source in (sword, shield):
                weapon = source.motions[mid]
                if weapon["fps"] != 60 or weapon["frames"] != meta["frames"]:
                    raise ValueError(f"Equipment timing differs from body in MOT{mid}")
    # The body name lost its loop suffix in the PC export. Both equipment
    # banks and the charge timer in CAXE.lua use a ten-frame cycle.
    if body.motions[642]["frames"] != 10 or not all(
            source.motions[642]["name"].endswith("_Loop") for source in (sword, shield)):
        raise ValueError("Unexpected MOT642 charge loop")

    def extra_weapons(original, is_shield):
        return weapon_clips(original, shield if is_shield else sword, is_shield)

    extra = [(body, mid, slot) for mid, slot in BODY_SLOTS.items()]
    from boost_motion import BOOST_CLIPS, Leap
    for mid, _, end, target, slot, _ in BOOST_CLIPS:
        path = source_dir / f"boost_ex{mid}.528"
        if path.is_file():
            source = Leap(path.read_bytes())
            if source.motions[target]["frames"] != end:
                raise ValueError(f"Unexpected EX{mid} length")
            extra.append((source, target, slot))
    build_motions.main(Path(romfs), extra_motions=extra,
                       extra_loops={BODY_SLOTS[642]}, extra_weapons=extra_weapons)
    player = Path(romfs) / build_motions.ARC
    player.write_bytes(full_hit_sizes(player.read_bytes()))
    for mid, slot in BODY_SLOTS.items():
        print(f"Bank 100: {mid} -> {slot}, end={body.motions[mid]['frames']:.0f}, "
              f"loop={mid == 642}, equipment={WEAPON_SLOTS.get(mid, '-')}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source-dir", type=Path, required=True)
    parser.add_argument("--romfs", type=Path, required=True)
    args = parser.parse_args()
    main(args.source_dir, args.romfs)
