"""Rebuild the two red exhaust sprites in a local v0.11.8-Recomp package."""
import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

from PIL import ImageOps

from apply_monster_flashes import feather_edges, layered_texture
from rebuild_gu_vfx import (
    EFX, FORGE_ARC, NATIVE_ARC, PRIVATE, TEX, entries, finish_bank, load_mask, set_member,
)
from replace_gu_move_fx import PLUGIN, WIRE_BANK


def red_exhaust(data):
    members = entries(data)
    valstrax = entries((NATIVE_ARC / "enemy/em086_00.arc").read_bytes())
    donor = valstrax["effect/em/em086/em086_00_301", EFX][1]
    if b"cm101_002" not in donor or b"em086_00_002" not in donor:
        raise ValueError("Unexpected Valstrax cloud and jet references")
    cloud = feather_edges(load_mask(valstrax, "cm101_002"), .32)
    wisp = feather_edges(load_mask(valstrax, "cm100_003"), .32)
    jet = feather_edges(load_mask(valstrax, "em086_00_002"))
    plume = layered_texture(
        (((cloud, (193, 169), (121, 102), -27, .94),
          (ImageOps.mirror(cloud), (138, 136), (156, 141), 23, .80)), (104, 13, 34), (222, 39, 54)),
        (((wisp, (143, 161), (116, 115), 15, .75),), (147, 21, 47), (249, 69, 68)),
    )
    throat = layered_texture(
        (((cloud, (143, 154), (124, 120), 15, .95),), (152, 18, 34), (246, 55, 48)),
        (((jet, (62, 120), (125, 147), -12, .70),), (195, 34, 48), (255, 111, 79)),
    )
    for name, texture in (("discharge_plume", plume), ("discharge_throat", throat)):
        set_member(members, (PRIVATE + name + "_atlas", TEX), texture)
    return finish_bank(members, WIRE_BANK)


def build(base, output, nro):
    if base.resolve() == output.resolve():
        raise ValueError("Provide a separate output package")
    output.parent.mkdir(parents=True, exist_ok=True)
    wire = FORGE_ARC + "rise_cb_wire.arc"
    with ZipFile(base) as old:
        note = old.read("说明.txt").decode("utf-8-sig").splitlines()
        if "v0.11.8-Recomp" not in note[0]:
            raise ValueError("Expected the v0.11.8-Recomp local package")
        note[0] = "崛起风格盾斧 v0.11.9-Recomp 红雾排气试玩"
        note[2:2] = ["大解、超解、开红剑、开电锯与完全充能反击超时使用 GU 天彗龙素材重组的红雾。",
                     "红剑在蓄压时从盾面排气，电锯在转子接合时排气。"]
        changes = {wire: red_exhaust(old.read(wire)), PLUGIN: nro.read_bytes(),
                   "说明.txt": ("\r\n".join(note) + "\r\n").encode("utf-8-sig")}
        temporary = output.with_suffix(".tmp")
        with ZipFile(temporary, "w", ZIP_DEFLATED) as new:
            for name in old.namelist():
                new.writestr(name, changes[name] if name in changes else old.read(name))
        temporary.replace(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("base", "output", "nro"):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    build(args.base, args.output, args.nro)
