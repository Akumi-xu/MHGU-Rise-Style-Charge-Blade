"""Convert owned Rise HBG main-body clips into an isolated GU LMT67 candidate.

No gameplay hooks, attack events or installation are supplied by this script.
The result requires runtime integration and a weapon grip check before use.
"""
from pathlib import Path
import hashlib
import json
import math
import struct
import sys

from rise_motion import MotionList, read, qnorm, qmul, qrotate
from extract_sources import ROOT, write_once
sys.path.insert(0, str(ROOT / "research/format_sources"))
import gu_lmt

BONE_MAP = {
    0: "Waist_00", 1: "Spine_00", 2: "Spine_01", 3: "Neck_00", 4: "Head_00",
    5: "L_Arm_00", 6: "L_Arm_01", 7: "L_Arm_02", 8: "L_Arm_03",
    9: "R_Arm_00", 10: "R_Arm_01", 11: "R_Arm_02", 12: "R_Arm_03",
    14: "L_Leg_00", 15: "L_Leg_01", 16: "L_Leg_02",
    17: "R_Leg_00", 18: "R_Leg_01", 19: "R_Leg_02",
}
SELECTED = [1,22,23,24,33,37,38,39,40,41,42,43,45,46,48,49,50,116,119,128,129]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def convert(motions, mid, fps=30):
    meta = motions.motions[mid]
    assert meta["fps"] == 60
    bones = {b["name"]: b for b in motions.skeleton(mid)}
    names = set(BONE_MAP.values()) | {"Root", "Cog"}
    curves = motions.curves(mid, names)
    assert fps in (30, 60)
    count = math.ceil(meta["frames"] * fps / 60) + 1
    times = [min(i * 60 / fps, meta["frames"]) for i in range(count)]
    def sample(name, kind, frame):
        curve = curves.get((name, kind))
        return curve.sample(frame) if curve else bones[name]["quat" if kind == 1 else "pos"]
    # GU has one pelvis node; Rise separates the Cog translation and Waist rotation.
    tracks = []
    rootpos, pelvispos, pelvisquat = [], [], []
    for frame in times:
        qr = sample("Root", 1, frame)
        qc = sample("Cog", 1, frame)
        pc = sample("Cog", 0, frame)
        pw = sample("Waist_00", 0, frame)
        point = qrotate(qr, tuple(a + b for a,b in zip(pc, qrotate(qc, pw))))
        rootpos.append((*[100 * v for v in sample("Root", 0, frame)], 1.0))
        pelvispos.append((*[100 * v for v in point], 1.0))
        pelvisquat.append(qnorm(qmul(qmul(qr, qc), sample("Waist_00", 1, frame))))
    tracks.append(dict(bone=255, usage=4, values=rootpos))
    tracks.append(dict(bone=0, usage=0, values=pelvisquat))
    tracks.append(dict(bone=0, usage=1, values=pelvispos))
    for bone, name in BONE_MAP.items():
        if bone == 0: continue
        # Main bone lengths and axes are checked against the GU reference model below.
        if (name, 0) in curves:
            positions = curves[name, 0].values
            error = max(math.dist(p, bones[name]["pos"]) for p in positions)
            assert error < 0.0001, (mid, name, "animated local translation", error)
        tracks.append(dict(bone=bone, usage=0, values=[qnorm(sample(name, 1, t)) for t in times]))
    return dict(source_motion_id=mid, name=meta["name"], fps=fps, frames=count,
                loop="_Loop" in meta["name"], source_frames=meta["frames"], tracks=tracks)


def pack_quat(q, delta):
    # Native AFF090: signed 14-bit two's complement, scale 1/4096, normalize.
    mask = 16383
    values = []
    for v in q:
        scaled = min(mask // 2, int(abs(v) * 4096 + 0.5))
        values.append((-scaled if v < 0 else scaled) & mask)
    return struct.pack("<Q", (delta << 56) | (values[0] << 42) | (values[1] << 28) | (values[2] << 14) | values[3])


def append_clips(original, clips):
    old = gu_lmt.anims(original)
    new_count = len(old) + len(clips)
    assert new_count < 65536
    old_end = 8 + 4 * len(old)
    shift = (4 * len(clips) + 15) // 16 * 16
    out = bytearray(original[:old_end] + bytes(shift) + original[old_end:])
    fields = set()
    for i, offset in enumerate(old):
        if not offset: continue
        gu_lmt.blocks(original, offset)
        fields.add(8 + 4 * i)
        fields.update((offset, offset + 0x34))
        table, count = read(original, "II", offset)
        for k in range(count):
            fields.update((table + 36*k + 12, table + 36*k + 32))
        events = read(original, "I", offset + 0x34)[0]
        if events:
            fields.update(events + 72*g + 68 for g in range(4))
    for field in fields:
        pointer = read(original, "I", field)[0]
        if pointer:
            assert old_end <= pointer < len(original)
            struct.pack_into("<I", out, field if field < old_end else field + shift, pointer + shift)
    struct.pack_into("<H", out, 6, new_count)
    def put(data):
        out.extend(bytes(-len(out) % 16))
        pos = len(out); out.extend(data); return pos
    template = original[old[1]:old[1] + 64]
    for i, clip in enumerate(clips, len(old)):
        head = bytearray(template)
        struct.pack_into("<4I", head, 0, 0, len(clip["tracks"]), clip["frames"], 0 if clip["loop"] else 0xffffffff)
        struct.pack_into("<I", head, 0x34, 0)
        offset = put(head)
        table = put(bytes(36 * len(clip["tracks"])))
        struct.pack_into("<I", out, offset, table)
        struct.pack_into("<I", out, 8 + 4*i, offset)
        for j, track in enumerate(clip["tracks"]):
            values = track["values"]; rotation = track["usage"] == 0
            assert len(values) == clip["frames"]
            static = all(math.dist(values[0], v) < 0.000001 for v in values)
            typ = (2 if rotation else 1) if static else (6 if rotation else 3)
            data = b"" if static else b"".join(pack_quat(v, 1) if rotation else struct.pack("<3fI", *v[:3], 1) for v in values[1:])
            ptr = put(data) if data else 0
            struct.pack_into("<4BfII4fI", out, table + 36*j, typ, track["usage"], 0, track["bone"], 1.0,
                             len(data), ptr, *values[0], 0)
        clip["gu_lmt_index"] = i
    result = bytes(out)
    updated = gu_lmt.anims(result)
    for i, offset in enumerate(old):
        if offset:
            assert gu_lmt._view(original, offset) == gu_lmt._view(result, updated[i]), (i, "original animation changed")
        else:
            assert updated[i] == 0, (i, "original empty slot claimed")
    for offset in updated:
        if offset: gu_lmt.blocks(result, offset)
    return result


def main():
    src = ROOT / "source/rise/natives/stm/player/mot/plw_heavybowgun_100.motlist.528"
    original = (ROOT / "source/gu/w04.lmt").read_bytes()
    motions = MotionList(src.read_bytes())
    skeleton = json.loads((ROOT / "research/gu_skeleton.json").read_text(encoding="utf8"))
    gu_by_id = {b["index"]: b for b in skeleton["bone_list"]}
    rise_by_name = {b["name"]: b for b in motions.bones}
    errors = {}
    for bone, name in BONE_MAP.items():
        if bone == 0: continue
        error = math.dist(gu_by_id[bone]["pos"], [100*v for v in rise_by_name[name]["pos"]])
        assert error < 0.001, (bone, name, error)
        parent_idx = gu_by_id[bone]["parent"]
        gu_parent_id = skeleton["bone_list"][parent_idx]["index"]
        rise_parent = motions.bones[rise_by_name[name]["parent"]]["name"]
        assert BONE_MAP[gu_parent_id] == rise_parent, (name, "parent mismatch")
        errors[name] = error
    clips = [convert(motions, mid) for mid in SELECTED]
    candidate = append_clips(original, clips)
    write_once(ROOT / "candidate/w04_with_rise_clips.lmt", candidate)
    report = dict(status="ANIMATION CANDIDATE ONLY; no runtime integration or grip validation",
                  source_sha256=sha(src.read_bytes()), original_lmt_sha256=sha(original),
                  candidate_sha256=sha(candidate), original_directory_count=len(gu_lmt.anims(original)),
                  original_nonempty_count=sum(bool(x) for x in gu_lmt.anims(original)),
                  original_content_preserved=True, original_empty_slots_preserved=True,
                  new_directory_count=len(gu_lmt.anims(candidate)), bone_map=BONE_MAP,
                  max_local_position_error_gu_units=max(errors.values()), clips=clips)
    (ROOT / "candidate/animation_manifest.json").write_text(json.dumps(report,ensure_ascii=False,indent=2), encoding="utf8")
    print("CANDIDATE", len(clips), "added clips;", len(candidate), "bytes; original content preserved")


if __name__ == "__main__":
    raise SystemExit("Legacy append-only builder retired: use build_runtime_bank.py. Indices 256+ are not engine-addressable.")
