"""Read selected Long Sword audio from the owner's MHRise PAKs; never edit them.

Format reference: Ekey/REE.PAK.Tool @ d22c15314e84eecd31480acfe692092c48043ac0.
Sources and their SHA-256 hashes are recorded in research/sources.json.
"""
from pathlib import Path
import hashlib
import json
import re
import struct
import zlib
try:
    from compression import zstd
except ImportError:
    import zstandard as zstd

ROOT = Path(__file__).resolve().parent
GAME = Path(r"D:\Steam\steamapps\common\MonsterHunterRise")
MASK = 0xFFFFFFFF


def sha(data):
    return hashlib.sha256(data).hexdigest()


def murmur32(data, seed=MASK):
    h = seed
    for offset in range(0, len(data), 4):
        block = data[offset:offset + 4]
        k = (int.from_bytes(block, "little") * 0xCC9E2D51) & MASK
        k = ((k << 15) | (k >> 17)) & MASK
        k = (k * 0x1B873593) & MASK
        h ^= k
        if len(block) == 4:
            h = ((h << 13) | (h >> 19)) & MASK
            h = (h * 5 + 0xE6546B64) & MASK
    h ^= len(data)
    h ^= h >> 16
    h = (h * 0x85EBCA6B) & MASK
    h ^= h >> 13
    h = (h * 0xC2B2AE35) & MASK
    return (h ^ (h >> 16)) & MASK


def path_hash(path):
    return (murmur32(path.upper().encode("utf-16le")) << 32
            | murmur32(path.lower().encode("utf-16le")))


def table(path):
    with path.open("rb") as f:
        header = f.read(16)
        magic, major, minor, flags, count, fingerprint = struct.unpack("<4sBBHII", header)
        assert magic == b"KPKA" and (major, minor) == (4, 0)
        assert flags in (0, 8) and 0 < count < 1_000_000
        raw = f.read(count * 48)
        assert len(raw) == count * 48
        encrypted_sha = sha(raw)
        if flags == 8:
            key = f.read(128)
            assert len(key) == 128
            source = (ROOT / "research/PakCipher.cs").read_text(encoding="utf-8-sig")
            values = re.search(r"lpModulus = \{(.*?)\};", source, re.S).group(1)
            modulus = int.from_bytes(bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", values)), "little")
            decoded = pow(int.from_bytes(key, "little"), 65537, modulus).to_bytes(129, "little")
            raw = bytes(value ^ ((i + decoded[i % 32] * decoded[i % 29]) & 255)
                        for i, value in enumerate(raw))
    entries = {}
    size = path.stat().st_size
    for pos in range(0, len(raw), 48):
        lower, upper, offset, compressed, original, attr, checksum = struct.unpack_from("<IIQQQQQ", raw, pos)
        assert offset <= size and compressed <= size - offset, (path.name, pos, offset, compressed)
        key = (upper << 32) | lower
        assert key not in entries
        entries[key] = (offset, compressed, original, attr, checksum)
    return entries, {"path": str(path), "size": size, "mtime_ns": path.stat().st_mtime_ns,
                     "header": header.hex(), "count": count, "encrypted_table_sha256": encrypted_sha,
                     "decoded_table_sha256": sha(raw)}


def main():
    assert murmur32(b"", 0) == 0
    assert murmur32(b"foo", 0) == 0xF6A5C420
    assert murmur32(b"hello", 0) == 0x248BFA47
    known = (ROOT / "research/MHR_STM_Release.list").read_text().splitlines()
    selected = [name for name in known if (
        name.startswith("natives/stm/sound/wwise/pl_wp_l_swd_")
        and any(part in name for part in ("_com.", "_com_media.", "_epv_media.", "_epv_khk_media.")))
        or name in (
            "natives/stm/sound/asset/pl/pl_wp/l_swd/container/pl_wp_l_swd.wcc.2",
            "natives/stm/sound/asset/pl/pl_wp/l_swd/eventlist/pl_wp_l_swd_com.wel.11",
            "natives/stm/sound/asset/pl/pl_wp/l_swd/eventlist/pl_wp_l_swd_epvsp.wel.11",
            "natives/stm/sound/asset/pl/pl_wp/l_swd/banklist/pl_wp_l_swd_com.wcbk.3",
            "natives/stm/sound/asset/pl/pl_wp/l_swd/banklist/pl_wp_l_swd_epv.wcbk.3",
            "natives/stm/sound/asset/pl/pl_wp/l_swd/banklist/pl_wp_l_swd_epv_khk.wcbk.3")]
    assert 6 <= len(selected) <= 16
    wanted = {path_hash(name): name for name in selected}
    assert len(wanted) == len(selected)
    found = {}
    archives = []
    for pak in sorted(GAME.glob("*.pak")):
        entries, info = table(pak)
        archives.append(info)
        print("READ_TABLE", pak.name, info["count"], flush=True)
        for key, name in wanted.items():
            if key in entries:
                found[name] = (pak, entries[key])
    assert len(found) == len(wanted), sorted(set(selected) - set(found))
    total = sum(entry[2] for _, entry in found.values())
    assert total < 96 * 1024 * 1024
    records = []
    for name in selected:
        pak, (offset, compressed, original, attr, checksum) = found[name]
        assert original < 64 * 1024 * 1024 and compressed < 64 * 1024 * 1024
        assert (attr >> 16) & 255 == 0, (name, "encrypted resource", hex(attr))
        with pak.open("rb") as f:
            f.seek(offset)
            packed = f.read(compressed)
        assert len(packed) == compressed
        comp = attr & 15
        if comp == 0:
            data = packed
        elif comp == 1:
            obj = zlib.decompressobj(-15)
            data = obj.decompress(packed, original + 1)
            assert obj.eof
        elif comp == 2:
            obj = zstd.ZstdDecompressor()
            data = obj.decompress(packed, max_length=original + 1)
            assert obj.eof
        else:
            raise ValueError((name, "unknown compression", comp))
        assert len(data) == original, (name, original, len(data))
        out = ROOT / "extracted" / name
        assert out.resolve().is_relative_to((ROOT / "extracted").resolve())
        out.parent.mkdir(parents=True, exist_ok=True)
        if out.exists():
            assert out.read_bytes() == data, "Refusing to overwrite different data"
        else:
            out.write_bytes(data)
        records.append({"resource": name, "source_pak": str(pak), "offset": offset,
                        "compressed_size": compressed, "size": original, "attributes": hex(attr),
                        "pak_checksum": hex(checksum), "sha256": sha(data), "magic_hex": data[:16].hex()})
        print("EXTRACT", name, len(data), data[:16].hex(), flush=True)
    report = {"scope": "Selective local-only analysis; game files opened read-only. Not a GU-compatible mod.",
              "archive_order": "base then numbered patches; last matching entry wins",
              "archives": archives, "files": records}
    (ROOT / "extraction_manifest.json").write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")
    print("TOTAL", len(records), total, flush=True)


if __name__ == "__main__":
    main()
