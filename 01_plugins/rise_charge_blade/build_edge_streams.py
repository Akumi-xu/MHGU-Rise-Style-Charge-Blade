"""Build the continuous blade/rotor and discharge-vapour banks from v0.11.7."""
import argparse
from pathlib import Path
import struct
from zipfile import ZIP_DEFLATED, ZipFile

import numpy as np
from PIL import Image, ImageOps

from apply_monster_flashes import feather_edges, layered_texture
from rebuild_gu_vfx import (
    DONOR_ARCS, EAN, EFX, FORGE_ARC, NATIVE_ARC, PEL, PRIVATE, TEX, decode_tex,
    encode_tex, entries, finish_bank, load_mask, parse_tex, pel_groups, set_member, sprite_offset,
)
from replace_gu_move_fx import LINE_BANK, PLUGIN, WIRE_BANK, rebind_atlas


def stream_bank(data):
    members = entries(data)
    name = PRIVATE + "saw_spark_ribbon"
    atlas = PRIVATE + "saw_ribbon_atlas"
    donor = entries((NATIVE_ARC / "enemy/em086_00.arc").read_bytes())
    old = decode_tex(parse_tex(members[atlas, TEX][1]))
    w, h = old.size
    jet = load_mask(donor, "em086_00_002").resize((w, h))
    wake = load_mask(donor, "cm101_000").resize((w, h))
    u = np.linspace(-1, 1, w)[None, :]
    v = np.linspace(0, 2*np.pi, h)[:, None]
    # V runs along the edge. Maintain a bright spine through the join of the two arcs.
    core = np.exp(-12 * (u - .16*np.sin(v))**2)
    envelope = np.maximum(0, 1-u*u)**1.6
    pattern = np.asarray(jet)/255 * .55 + np.asarray(wake)/255 * .45
    heat = core*(.27 + .40*pattern + .22*(1+np.cos(v))/2)
    alpha = envelope*(.76 + .24*pattern)
    rgba = np.stack((np.ones_like(heat)*255, 17+171*heat, 52+106*heat, 255*alpha), axis=-1)
    set_member(members, (atlas, TEX), encode_tex(np.uint8(rgba), fmt="DXT5", mip_count=1))
    effect = bytearray(members[name, EFX][1])
    marker, = struct.unpack_from("<I", effect, 52)
    unit = 48 + (marker >> 8)
    assert marker & 255 == 1 and effect[unit+0x171] == 13
    for offset in (72, 0x178):
        struct.pack_into("<2I", effect, unit+offset, 0xffffffff, 0xffffffff)
    struct.pack_into("<f", effect, unit+32, 1.55)
    struct.pack_into("<f", effect, unit+0x180, 25.)
    set_member(members, (name, EFX), bytes(effect))
    return finish_bank(members, LINE_BANK)


def feedback_bank(data):
    members = entries(data)
    common = entries((NATIVE_ARC / DONOR_ARCS["common"]).read_bytes())
    ice = entries((NATIVE_ARC / DONOR_ARCS["ukanlos"]).read_bytes())
    cloud = feather_edges(load_mask(common, "cm100_003"))
    frost = feather_edges(load_mask(ice, "em038_00_000", (.51,.015,.89,.34)))
    plume = layered_texture(
        (((cloud,(152,176),(123,100),-16,.72),(ImageOps.mirror(cloud),(108,138),(151,128),24,.64)), (73,87,100),(168,187,198)),
        (((frost,(75,134),(127,158),8,.72),), (114,145,161),(208,223,228)))
    throat = layered_texture(
        (((cloud,(96,132),(128,130),-9,.70),), (96,123,140),(173,196,208)),
        (((frost,(56,115),(128,142),7,.84),), (139,171,188),(218,233,237)))
    mapping = {}
    bank_key = WIRE_BANK, PEL
    groups = pel_groups(members[bank_key][1])
    for retired, name, template, texture in (
        ("red_shield","discharge_plume","vent_steam",plume),
        ("red_shield_attach","discharge_throat","vent_steam_core",throat),
    ):
        old, new = PRIVATE+retired, PRIVATE+name
        emitter = bytearray(members[PRIVATE+template, EFX][1])
        rebind_atlas(emitter, sprite_offset(emitter, name), new+"_atlas")
        set_member(members,(old, EFX),bytes(emitter))
        set_member(members,(old+"_atlas", TEX),texture)
        for suffix in ("","_atlas"):
            mapping[old+suffix] = new+suffix
        row, = [r for group in groups for r in group if r["raw"][1:].startswith(old.encode()+b"\x01\0")]
        row["raw"] = bytes([len(new)]) + new.encode() + row["raw"][1+len(old):]
    bank = members[bank_key][1][:8] + b"".join(struct.pack("<I",len(g))+b"".join(r["raw"] for r in g) for g in groups)
    set_member(members, bank_key, bank)
    for name in ("charge","swap","evade","aiki","counter"):
        key = PRIVATE+"torso_"+name+"_atlas", TEX
        pixels = np.array(decode_tex(parse_tex(members[key][1])).convert("RGBA"))
        rgb = pixels[:,:,:3].astype(float)
        # Reduce the white plateau so the native coloured forks survive additive blending.
        white = np.min(rgb,axis=2)/255
        rgb *= (1-.26*white**2)[:,:,None]
        pixels[:,:,:3] = np.rint(rgb).astype("uint8")
        set_member(members,key,encode_tex(pixels,fmt="DXT5",mip_count=1))
    return finish_bank({(mapping.get(path,path),kind):v for (path,kind),v in members.items()}, WIRE_BANK)


def build(base, output, nro):
    if base.resolve() == output.resolve():
        raise ValueError("Provide a separate output package")
    output.parent.mkdir(parents=True, exist_ok=True)
    with ZipFile(base) as old:
        plugin = nro.read_bytes()
        assert plugin[0x10:0x14] == b"NRO0"
        changes = {PLUGIN:plugin}
        for leaf, edit in (("line",stream_bank),("wire",feedback_bank)):
            path = FORGE_ARC+"rise_cb_"+leaf+".arc"
            changes[path] = edit(old.read(path))
        note = old.read("说明.txt").decode("utf-8-sig").splitlines()
        note[0] = "崛起风格盾斧 v0.11.8-Recomp 连续流光试玩"
        note[2:2] = ["本版红剑和锯齿使用连续赤红光带，取消上版红盾附着光。",
                     "电锯启动后，盾面同时使用 GU 原生红盾的闪光材质。红盾强化仍需正常装瓶开启。",
                     "猎人闪光保留原尺寸并收敛白芯。大解、超解和反击超时使用新喷雾。以下为底包说明。"]
        changes["说明.txt"] = ("\r\n".join(note)+"\r\n").encode("utf-8-sig")
        temporary = output.with_suffix(".tmp")
        with ZipFile(temporary,"w",ZIP_DEFLATED) as z:
            for path in old.namelist():
                z.writestr(path,changes[path] if path in changes else old.read(path))
        temporary.replace(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("base","output","nro"):
        parser.add_argument(arg,type=Path)
    args = parser.parse_args()
    build(args.base,args.output,args.nro)
