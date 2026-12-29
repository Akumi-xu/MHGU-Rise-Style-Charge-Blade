"""Extract only the owned Rise HBG resources and GU HBG archive, read-only."""
from pathlib import Path
import hashlib
import json
import struct
import sys
import zlib
try:
    from compression import zstd
except ImportError:
    import zstandard as zstd

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT.parent / "rise_audio_source_20261115"))
from extract_longsword import GAME, table, path_hash

RISE_NAMES = [
    "natives/stm/player/fsm/heavybowgun/heavybowgun.motfsm2.43",
    "natives/stm/player/fsm/heavybowgun/heavybowgunlower.motfsm2.43",
    *["natives/stm/player/mot/" + n for n in [
        "fbw_heavybowgun_100.motlist.528",
        "mbw_heavybowgun_100.motlist.528",
        "plw_heavybowgun_100.motlist.528",
        "plw_heavybowgun_tree_51.motlist.528",
        "wpg_heavybowgun_main_00_common_000.motlist.528",
        "wpg_heavybowgun_main_00_special_002.motlist.528",
        "wpg_heavybowgun_main_00_unique_001.motlist.528",
    ]],
]
GU_ARC = ROOT.parent / "support/gu_original/w04.arc"
GU_SHA = "fc3f981e980865ffaabfea5239b4f6dd423232e1cede796e96747ebf9067b710"


def sha(data):
    return hashlib.sha256(data).hexdigest()


def write_once(path, data):
    assert path.resolve().is_relative_to(ROOT.resolve()), path
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists():
        if path.read_bytes() != data:
            raise ValueError("Refusing to overwrite different data: " + str(path))
    else:
        path.write_bytes(data)


def arc_members(data):
    magic, version, count = struct.unpack_from("<4sHH", data)
    assert magic == b"ARC" + bytes(1) and version == 17
    assert 0 < count < 10000 and 12 + 80 * count <= len(data)
    for i in range(count):
        raw, typ, packed, flags, off = struct.unpack_from("<64sIIII", data, 12 + 80 * i)
        name = raw.split(bytes(1))[0].decode("ascii").replace(chr(92), "/")
        assert off >= 12 + 80 * count and off + packed <= len(data)
        size = flags & 0x3fffffff
        assert 0 < size < 128 * 1024 * 1024
        obj = zlib.decompressobj()
        decoded = obj.decompress(data[off:off + packed], size + 1)
        assert obj.eof and not obj.unused_data and len(decoded) == size
        yield dict(index=i, name=name, type=hex(typ), size=size, sha256=sha(decoded)), decoded


def main():
    assert path_hash("abc") == path_hash("ABC")
    found, archives = {}, []
    wanted = {path_hash(n): n for n in RISE_NAMES}
    assert len(wanted) == len(RISE_NAMES)
    for pak in sorted(GAME.glob("*.pak")):
        entries, info = table(pak)
        archives.append(info)
        for key, name in wanted.items():
            if key in entries:
                found[name] = (pak, entries[key])
        print("TABLE", pak.name, info["count"], flush=True)
    assert len(found) == len(wanted), sorted(set(RISE_NAMES) - set(found))
    assert sum(v[1][2] for v in found.values()) < 256 * 1024 * 1024
    records = []
    for name in RISE_NAMES:
        pak, (off, packed, size, attr, checksum) = found[name]
        assert 0 < size < 96 * 1024 * 1024 and packed < 96 * 1024 * 1024
        assert (attr >> 16) & 255 == 0
        with pak.open("rb") as f:
            f.seek(off)
            compressed = f.read(packed)
        assert len(compressed) == packed
        comp = attr & 15
        if comp == 0:
            data = compressed
        elif comp in (1, 2):
            obj = zlib.decompressobj(-15) if comp == 1 else zstd.ZstdDecompressor()
            data = obj.decompress(compressed, size + 1) if comp == 1 else obj.decompress(compressed, max_length=size + 1)
            assert obj.eof
        else:
            raise ValueError((name, "compression", comp))
        assert len(data) == size
        write_once(ROOT / "source/rise" / name, data)
        records.append(dict(resource=name, source_pak=str(pak), offset=off, compressed_size=packed,
                            size=size, attributes=hex(attr), pak_checksum=hex(checksum), sha256=sha(data)))
        print("EXTRACT", name, size, flush=True)
    gu = GU_ARC.read_bytes()
    assert sha(gu) == GU_SHA, "GU build/resource mismatch"
    members = []
    for info, data in arc_members(gu):
        members.append(info)
        if info["type"] == "0x76820d81" and info["name"] in ("player/mot/w04/w04", "player/mot/w04/w04_sa"):
            write_once(ROOT / "source/gu" / (Path(info["name"]).name + ".lmt"), data)
    report = dict(scope="Research source assets only; not a deployable mod. Game files opened read-only.",
                  archive_order="sorted base/patch paths, last matching entry wins",
                  archives=archives, rise_files=records, gu_arc=str(GU_ARC), gu_sha256=sha(gu), gu_members=members)
    (ROOT / "research/source_manifest.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    print("DONE", len(records), len(members))


if __name__ == "__main__":
    main()
