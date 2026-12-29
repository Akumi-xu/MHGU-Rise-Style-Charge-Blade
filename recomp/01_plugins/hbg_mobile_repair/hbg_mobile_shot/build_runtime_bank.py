"""Build a private, byte-addressable LMT bank; never replace GU's w04 bank."""
import copy
import json
import math
import struct
import zlib

from build_animation_bank import ROOT, convert, pack_quat, sha, gu_lmt
from extract_sources import write_once, arc_members
from rise_motion import MotionList, qmul, qnorm, qslerp, read

RESOURCE = "player/mot/forge/hbg_rise_mobile_v1"
ARC_PATH = ROOT / "runtime_candidate/romfs/nativeNX/arc/forge/hbg_rise_mobile_v1.arc"
DIRECTIONS = [38, 39, 41, 40]  # actor-local forward, right, back, left
SHOT_ROWS = [(105, 116), (101, 119), (108, 122)]
LOWER_LAYOUT = [(0,0,0,8),(1,0,8,16),*[(0,b,24+8*i,8) for i,b in enumerate(range(14,20))]]
CYCLE_FRAMES = 64
POSE_STRIDE = 72


def sample(values, frame, rotation=False, loop=False):
    period = len(values) - 1
    t = frame % period if loop else min(max(frame, 0), period)
    i = int(t); j = min(i + 1, period); f = t - i
    if rotation:
        return qslerp(values[i], values[j], f)
    v = tuple(a + (b - a) * f for a, b in zip(values[i], values[j]))
    return v


def track_map(clip):
    return {(t["usage"], t["bone"]): t["values"] for t in clip["tracks"]}


def native_root(data, index):
    """Decode only the position codecs actually used by these native roots."""
    off = gu_lmt.anims(data)[index]
    table, count, frames = read(data, "III", off)
    for k in range(count):
        t = table + 36 * k
        ty, usage, _, bone = read(data, "4B", t)
        if (usage, bone) != (4, 255):
            continue
        ref = read(data, "4f", t + 16)
        if ty == 1:
            return [ref] * frames
        if ty != 4:
            raise ValueError((index, "unsupported native root codec", ty))
        size, ptr = read(data, "II", t + 8)
        bounds = read(data, "8f", read(data, "I", t + 32)[0])
        assert size and size % 8 == 0
        keys = []; time = 0
        for p in range(ptr, ptr + size, 8):
            x, y, z, delta = read(data, "4H", p)
            # Native AFEB00 subtracts 8 and divides by 65520, not 65535.
            keys.append((time, tuple(bounds[j] * (v-8) / 65520 + bounds[j + 4] for j, v in enumerate((x,y,z))) + (1.0,)))
            assert delta > 0 or p + 8 == ptr + size
            time += delta
        assert time == frames - 1 and keys[-1][0] == frames - 1
        values = []; k = 0
        for f in range(frames):
            while k + 1 < len(keys) and keys[k + 1][0] <= f:
                k += 1
            if k + 1 == len(keys):
                values.append(keys[k][1]); continue
            a, b = keys[k], keys[k + 1]
            weight = (f - a[0]) / (b[0] - a[0])
            values.append(tuple(x + (y-x)*weight for x,y in zip(a[1], b[1])))
        return values
    raise ValueError((index, "missing native root"))


def reference_rotations(data, index):
    off = gu_lmt.anims(data)[index]
    table, count = read(data, "II", off)
    return {read(data, "B", table+36*k+3)[0]: qnorm(read(data, "4f", table+36*k+16))
            for k in range(count) if read(data, "B", table+36*k+1)[0] == 0}


def compose(motions, original):
    source_ids = [1,23,33,*DIRECTIONS,116,119,122]
    clips = {mid: convert(motions, mid, fps=60) for mid in source_ids}
    offsets = gu_lmt.anims(original)
    rows = []
    for native, source in [(1,1),(42,23),(43,23)]:
        frames = read(original, "I", offsets[native]+8)[0]
        clip = copy.deepcopy(clips[source])
        for t in clip["tracks"]:
            # Preserve the native movement distance and action period.
            t["values"] = native_root(original,native) if t["usage"] == 4 else [
                sample(t["values"], 0 if native == 1 else f*(clip["frames"]-1)/(frames-1), t["usage"] == 0) for f in range(frames)]
        clip.update(frames=frames, native_index=native, kind="idle" if native == 1 else "walk", direction=None)
        rows.append(clip)
    for base, upper_id in SHOT_ROWS:
        base_ref = reference_rotations(original, base)
        upper = track_map(clips[upper_id])
        # One clip per recoil/pitch. The runtime updates its lower-body gait.
        for direction, lower_id in [(0,DIRECTIONS[0])]:
            lower = track_map(clips[lower_id])
            for pitch in range(3):
                native = base + pitch
                frames = read(original, "I", offsets[native]+8)[0]
                pitch_ref = reference_rotations(original,native)
                tracks = []
                for key, values in upper.items():
                    usage,bone = key
                    if usage == 4:
                        result = native_root(original,native)
                    elif 14 <= bone <= 19:
                        result = [sample(lower[key], f, usage == 0, loop=True) for f in range(frames)]
                    else:
                        result = [sample(values, f*(clips[upper_id]["frames"]-1)/(frames-1), usage == 0) for f in range(frames)]
                        if usage == 0 and pitch:
                            inv = tuple(-v if j < 3 else v for j,v in enumerate(base_ref[bone]))
                            delta = qmul(pitch_ref[bone],inv)
                            # Reference-pose pitch correction, pending a weapon/IK check.
                            result = [qnorm(qmul(delta,q)) for q in result]
                    tracks.append(dict(usage=usage,bone=bone,values=result))
                rows.append(dict(frames=frames,native_index=native,source_motion_id=upper_id,
                                 lower_motion_id=lower_id,direction=direction,kind="shot",tracks=tracks))
    for index,row in enumerate(rows):
        row.update(index=index,logical=15000+index,packed=0xf00+index)
    return rows, clips


def encode_bank(original, clips):
    assert 0 < len(clips) <= 256
    old = gu_lmt.anims(original)
    out = bytearray(struct.pack("<4sHH",b"LMT\0",67,len(clips)) + bytes(4*len(clips)))
    def put(data):
        out.extend(bytes(-len(out)%16)); pos=len(out); out.extend(data); return pos
    for clip in clips:
        native = old[clip["native_index"]]
        header = bytearray(original[native:native+64])
        off = put(header)
        table = put(bytes(36*len(clip["tracks"])))
        struct.pack_into("<II",out,off,table,len(clip["tracks"])); struct.pack_into("<I",out,8+4*clip["index"],off)
        for k,track in enumerate(clip["tracks"]):
            values = track["values"]; rotation = track["usage"] in (0, 3)
            assert len(values) == clip["frames"]
            # Idle must share the editable lower layer so stopping can finish its blend.
            lower = track["bone"] in (0, 1) or 14 <= track["bone"] <= 19
            static = track["usage"] != 4 and not lower and all(math.dist(values[0],v)<0.000001 for v in values)
            typ = (2 if rotation else 1) if static else (6 if rotation else 3)
            # LMT buffers start at frame zero; the final key has zero delta.
            data = b"" if static else b"".join(pack_quat(v,int(j+1<len(values))) if rotation else
                struct.pack("<3fI",*v[:3],int(j+1<len(values))) for j,v in enumerate(values))
            ptr = put(data) if data else 0
            struct.pack_into("<4BfII4fI",out,table+36*k,typ,track["usage"],0,track["bone"],1.0,len(data),ptr,*values[0],0)
        event = read(original,"I",native+52)[0]
        if not event:  # Some GU movement and air carriers have no event channels.
            continue
        copied = put(original[event:event+288]); struct.pack_into("<I",out,off+52,copied)
        for group in range(4):
            count,ptr = read(original,"II",event+72*group+64)
            struct.pack_into("<I",out,copied+72*group+68,put(original[ptr:ptr+count*8]) if count else 0)
    for off in gu_lmt.anims(out): gu_lmt.blocks(out,off)
    return bytes(out)


def package_arc(bank):
    compressed = zlib.compress(bank,9)
    # Match ARC17's directory and alignment without introducing an original-bank override.
    offset = 96
    out = bytearray(struct.pack("<4sHHI",b"ARC\0",17,1,0))
    out += struct.pack("<64sIIII",RESOURCE.replace("/",chr(92)).encode(),0x76820d81,len(compressed),len(bank)|0x40000000,offset)
    out += bytes(offset-len(out)); out += compressed
    members = list(arc_members(out)); assert len(members)==1 and members[0][1]==bank
    return bytes(out)


def lower_cycles(clips):
    """Four cyclic gaits plus a fixed standing pose, embedded in the plugin."""
    out = bytearray()
    for mode, mid in enumerate([*DIRECTIONS,33]):
        tracks = track_map(clips[mid])
        if mode < 4:
            assert clips[mid]["frames"] == CYCLE_FRAMES + 1
        for frame in range(CYCLE_FRAMES):
            start = len(out)
            for usage,bone,offset,stride in LOWER_LAYOUT:
                assert len(out)-start == offset
                value = tracks[(usage,bone)][frame if mode < 4 else 0]
                out.extend(pack_quat(value,1) if usage == 0 else struct.pack("<3fI",*value[:3],1))
            assert len(out)-start == POSE_STRIDE
    return bytes(out)


def write_generated(path, data, previous_sha):
    # Rebuild only our own recorded outputs; refuse to replace hand-edited files.
    assert path.resolve().is_relative_to((ROOT/"runtime_candidate").resolve()), path
    if path.exists() and path.read_bytes() != data:
        if not previous_sha or sha(path.read_bytes()) != previous_sha:
            raise ValueError(f"Generated output changed outside the builder: {path}")
        path.write_bytes(data)
    else:
        write_once(path,data)


def main():
    source = ROOT/"source/rise/natives/stm/player/mot/plw_heavybowgun_100.motlist.528"
    original = (ROOT/"source/gu/w04.lmt").read_bytes()
    sources=json.loads((ROOT/"research/source_manifest.json").read_text(encoding="utf8"))
    expected=next(r["sha256"] for r in sources["gu_members"] if r["name"]=="player/mot/w04/w04")
    assert sha(original)==expected, "original GU animation bank changed"
    rows,source_clips = compose(MotionList(source.read_bytes()),original)
    bank=encode_bank(original,rows); arc=package_arc(bank); lower=lower_cycles(source_clips)
    manifest_path=ROOT/"runtime_candidate/manifest.json"
    previous=json.loads(manifest_path.read_text(encoding="utf8")) if manifest_path.exists() else {}
    write_generated(ROOT/"runtime_candidate/hbg_rise_mobile_v1.lmt",bank,previous.get("bank_sha256"))
    write_generated(ARC_PATH,arc,previous.get("arc_sha256"))
    write_generated(ROOT/"runtime_candidate/lower_cycles.bin",lower,previous.get("lower_cycles_sha256"))
    forward=track_map(source_clips[38])[(4,255)]
    speed=(forward[-1][2]-forward[0][2])/(len(forward)-1)
    report=dict(status="EXPERIMENTAL runtime integration; not tested in game",resource=RESOURCE,bank_slot=15,
        original_lmt_sha256=sha(original),original_bank_modified=False,bank_sha256=sha(bank),arc_sha256=sha(arc),
        lower_cycles_sha256=sha(lower),lower_source_ids=[*DIRECTIONS,33],lower_layout=LOWER_LAYOUT,
        lower_cycle_frames=CYCLE_FRAMES,lower_pose_stride=POSE_STRIDE,
        upper_body_layering="Keep source shot pelvis/recoil; runtime spine compensation preserves actor-local upper rotation across gait changes",
        root_speed_gu_units_per_animation_frame=speed,clips=rows,
        limitations=["Reference-pose pitch adaptation; weapon grip and IK unverified",
            "Runtime gait phase/direction and standing pose implemented; transition blending unverified",
            "Native collision response and animation clock require in-game validation"])
    (ROOT/"runtime_candidate/manifest.json").write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding="utf8")
    generated=["// Generated by build_runtime_bank.py; native IDs retain GU's event timing.",
        f"pub const CLIP_COUNT: usize = {len(rows)};",f"pub const SPEED: f32 = {speed:.9f};",f"pub const BANK_BYTES: u32 = {len(bank)};",
        f"pub const CYCLE_FRAMES: usize = {CYCLE_FRAMES};", f"pub const POSE_STRIDE: usize = {POSE_STRIDE};",
        f"pub const LOWER_LAYOUT: [(u8,u8,usize,usize);8] = {LOWER_LAYOUT!r};",
        'pub const LOWER_CYCLES: &[u8] = include_bytes!("../runtime_candidate/lower_cycles.bin");',
        "pub const CLIPS: [(u16,u16); CLIP_COUNT] = [",
        *[f"    ({r['native_index']},{r['frames']})," for r in rows],"];"]
    (ROOT/"src").mkdir(exist_ok=True)
    (ROOT/"src/generated.rs").write_text(chr(10).join(generated)+chr(10),encoding="utf8")
    print(json.dumps({k:v for k,v in report.items() if k not in ("clips","lower_layout")},ensure_ascii=False,indent=2))


if __name__ == "__main__": main()
