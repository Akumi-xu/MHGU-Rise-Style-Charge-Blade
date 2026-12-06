"""Assemble the local v0.12 package with the verified audiovisual assets."""
import argparse
from pathlib import Path
import struct
from zipfile import ZIP_DEFLATED, ZipFile
import zlib

from build_motions import ARC, WALL_ONLY_SLOTS, body_bank, gu_lmt

PLUGIN = "romfs/nativeNX/plugins/rise_charge_blade.nro"
WALL_AUDIO = "romfs/nativeNX/arc/forge/rise_cb_wall_audio.arc"
BODY = "romfs/" + ARC.as_posix()
README = """崛起风格盾斧 v0.12-Recomp

适用于 Windows MHGU Recomp。将压缩包里的 romfs 解压到 Recomp 的 mods/崛起风格盾斧/ 下，确保路径是 mods/崛起风格盾斧/romfs。更新时先移除旧版 MOD 文件夹，避免同时加载两版。启动游戏后，在装备箱给盾斧选择「崛起风格」，选中该风格按 A 可设置红蓝书替换技。

MOD 为盾斧加入《崛起》风格的剑斧连段、滑步斩、红剑、电锯、属性解放和替换技。支持疾替、合气及盾斧铁虫丝技。特效仍未完善。
"""


def strip_wall_motions(data):
    directory, flags, source = body_bank(data)
    headers = gu_lmt.anims(source)
    if not all(headers[slot] for slot in WALL_ONLY_SLOTS):
        raise ValueError("Expected the v0.11.9 motion bank")
    empty = source[:6] + struct.pack("<H", len(headers)) + bytes(4 * len(headers))
    bank = gu_lmt.splice(empty, source, [(i, i) for i, header in enumerate(headers)
                                         if header and i not in WALL_ONLY_SLOTS])
    packed = zlib.compress(bank, 9)
    size, _, pos = struct.unpack_from("<III", data, directory + 68)
    if pos + size != len(data):
        raise ValueError("Expected the patched body bank to be the last payload")
    archive = bytearray(data[:pos])
    struct.pack_into("<III", archive, directory + 68, len(packed), flags | len(bank), pos)
    archive.extend(packed)
    if body_bank(archive)[2] != bank:
        raise ValueError("Body bank did not round-trip")
    return archive


def build(base, nro, output):
    plugin = nro.read_bytes()
    if plugin[0x10:0x14] != b"NRO0" or output.resolve() == base.resolve():
        raise ValueError("Expected a separate output and a Recomp NRO")
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(".tmp")
    with ZipFile(base) as old, ZipFile(temporary, "w", ZIP_DEFLATED) as new:
        if "v0.11.9-Recomp" not in old.read("说明.txt").decode("utf-8-sig").splitlines()[0]:
            raise ValueError("Expected the v0.11.9-Recomp local package")
        changes = {PLUGIN: plugin, BODY: strip_wall_motions(old.read(BODY)),
                   "说明.txt": README.replace("\n", "\r\n").encode("utf-8-sig")}
        for name in old.namelist():
            if name != WALL_AUDIO:
                new.writestr(name, changes[name] if name in changes else old.read(name))
    temporary.replace(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("base", "nro", "output"):
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    build(args.base, args.nro, args.output)
