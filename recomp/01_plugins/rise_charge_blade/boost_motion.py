"""Convert Ascendance 2ad91002 wpEX09_00 motions to Rise inputs."""
from pathlib import Path
import struct
import sys

from build_draw_mounts import MHR_MOTION_FORMAT_CODEC, MotionList, Pak, RISE_PAK
from rise_motion import Curve, read, qslerp


class SuperCurve:
    """Map EX50 contact and discharge to the existing GU attack clock."""
    def __init__(self, curve, lead, rest, rotation):
        self.lead, self.rest, self.rotation = lead, rest, rotation
        self.curve = curve
        self.values = curve.values

    def sample(self, frame):
        # The high EX50 arc misses GU's low target during the first hit.
        # Preserve MOT133 through its last active frame, then ease into EX50.
        if frame >= 63:
            return self.source(frame)
        start = self.lead.sample(frame) if self.lead else self.rest
        if frame <= 47:
            return start
        u = (frame-47)/16
        u = u*u*(3-2*u)
        end = self.source(frame)
        if self.rotation:
            return qslerp(start, end, u)
        return tuple(x+(y-x)*u for x,y in zip(start, end))

    def source(self, frame):
        # Both body and hand sockets use this mapping. EX49 rejoins at 88.
        for start, src, end, dst in ((0, 0, 40, 36), (40, 36, 64, 64),
                                     (64, 64, 88, 82), (88, 82, 110, 104),
                                     (110, 104, 142, 139)):
            if frame <= end:
                return self.curve.sample(src + (frame-start)*(dst-src)/(end-start))
        return self.curve.sample(min(152, frame-3))


class Leap(MotionList):
    """The baked mesh has extra twist channels. Bind by name hash, not mesh index."""
    def curves(self, mid, names, *, kinds=(0, 1), allow_scale=False):
        data, base = self.data, self.motions[mid]["offset"]
        names_by_hash = {j["hash"]: j["name"] for j in self.skeleton(mid)}
        table = base + read(data, "Q", base + 24)[0]
        out = {}
        for i in range(read(data, "H", base + 114)[0]):
            _, flags, key, offset = read(data, "HHII", table + i*12)
            name = names_by_hash.get(key)
            for kind in (0, 1):
                if flags & (1 << kind):
                    if name in names and kind in kinds:
                        out[name, kind] = Curve(data, base, offset, kind == 1)
                    offset += 20
        if mid != 663:
            return out
        pak = Pak(RISE_PAK)
        try:
            native = MotionList(pak.data(87161))
        finally:
            pak.f.close()
        lead = native.curves(133, names)
        bones = {j["name"]: j for j in native.skeleton(133)}
        return {k: SuperCurve(v, lead.get(k), bones[k[0]]["quat" if k[1] else "pos"], k[1])
                for k, v in out.items()}


# Donor ID, source offset, end frame, Rise intermediate, GU slot, feature key.
# EX40 follows the field links in the current Recomp bank. Earlier builders
# still generate the contiguous base slots 463..468 without this overlay.
AXE_BOOST = (40, 119200, 242, 677, 479, "CB_AXE_BOOST")
BOOST_CLIPS = (
    (51, 433664, 80, 666, 468, "CB_FULL_MOVE"),
    (41, 182080, 277, 665, 467, "CB_BOOST_GP"),
    (60, 521840, 219, 660, 463, "CB_BOOST_LEAP"),
    (48, 341456, 45, 661, 464, "CB_QUICK_NORMAL"),
    (50, 376160, 152, 663, 466, "CB_BOOST_SAED"),
    (49, 361376, 22, 662, 465, "CB_QUICK_BOOST"),
)


def source_motion(source, mid, motion, end):
    from file_handlers.motion.wilds.codec import WILDS_MOTION_FORMAT_CODEC
    raw = bytearray(source.read_bytes())
    # This backport inserted a CLIP block before the shared skeleton without
    # rebasing its intra-motion offsets. Only fix the in-memory donor copy.
    base = 528
    if (len(raw) != 1152864 or struct.unpack_from("<I", raw, 48)[0] != 55 or
            struct.unpack_from("<QQ", raw, base+0x575c) != (0x52b0, 72) or
            raw[motion+4:motion+8] != b"mot "):
        raise ValueError("Expected Ascendance 2ad91002 wpEX09_00.motlist.992")
    struct.pack_into("<Q", raw, base+0x575c, 0x576c)
    for joint in range(72):
        for field in (0, 8, 16, 24):
            pos = base + 0x576c + joint*80 + field
            pointer = struct.unpack_from("<Q", raw, pos)[0]
            if pointer:
                struct.pack_into("<Q", raw, pos, pointer+0x4bc)
    for i in range(55):
        if struct.unpack_from("<Q", raw, 80+8*i)[0] not in (base, motion):
            struct.pack_into("<Q", raw, 80+8*i, 0)
    struct.pack_into("<Q", raw, motion+16, struct.unpack_from("<I", raw, motion+12)[0])
    donor = WILDS_MOTION_FORMAT_CODEC.parse(bytes(raw))
    clip = next(s.payload.value for s in donor.slots if s.motion_id == mid)
    if (clip.name != f"wpEX09_00_{mid:03d}" or clip.end_frame != end or
            [j.binding_hash for j in clip.skeleton.joints[72:]] != [0x1A51A815, 0x803641D7]):
        raise ValueError(f"Unexpected EX{mid} rig")
    # These external channels have no bind pose or target hunter joint.
    clip.animation_nodes[:] = [n for n in clip.animation_nodes if not n.joint.name.startswith("Bone hash")]
    del clip.skeleton.joints[72:]
    return donor


def bake(source, steam, expansion, *, only=None):
    from file_handlers.motion.wilds.bake import bake_wilds_segments
    from file_handlers.motion.mhr.bake import MotionSegment
    from file_handlers.motion.preview.mhr_assets import MeshHandler, rig_from_re_engine_mesh
    from file_handlers.pak.reader import CachedPakReader
    reader = CachedPakReader.from_paks(sorted(str(x) for x in steam.glob("re_chunk_000.pak*")
                                              if x.is_file()), game="mhrise")
    path = "natives/STM/player/mod/m/bone/m_shadow.mesh.2109148288"
    reader.prepare([path])
    mesh = MeshHandler()
    mesh.filepath = path
    mesh.read(reader.get_file(path).read())
    rig = rig_from_re_engine_mesh(mesh.mesh)
    pak = Pak(RISE_PAK)
    try:
        doc = MHR_MOTION_FORMAT_CODEC.parse(pak.data(87161))
    finally:
        pak.f.close()
    clips = (*BOOST_CLIPS, AXE_BOOST) if only and 40 in only else BOOST_CLIPS
    for mid, offset, end, target, _, _ in clips:
        if only is not None and mid not in only:
            continue
        donor = source_motion(source, mid, offset, end)
        clip, _ = bake_wilds_segments(doc, donor, [MotionSegment(mid, 0, end, 1)], rig,
                                      doc, target, family="chargeaxe")
        with (expansion / f"boost_ex{mid}.528").open("xb") as out:
            out.write(MHR_MOTION_FORMAT_CODEC.write(clip))


if __name__ == "__main__":
    bake(*map(Path, sys.argv[1:]))
