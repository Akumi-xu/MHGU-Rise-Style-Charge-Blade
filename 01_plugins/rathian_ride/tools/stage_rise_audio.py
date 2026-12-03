"""Stage the private impact bank using a local Rise dump and native GU sound formats."""
import argparse
from array import array
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import wave
import zlib

import zstandard


ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "06_tools"))
from arc_tool import read_entries, unpack_one


WAVE_TYPE = 0x79C47B59
BANK_TYPE = 0x15D782FB
REQUEST_TYPE = 0x1BCC4966
BANK_NAME = r"sound\se\forge\ride\snd_rise"
ARC_PATH = "romfs/nativeNX/arc/forge/ride_audio.arc"
DUMP = ROOT / "04_assets/MHRS_dump/0100559011740000/romfs"
GU = ROOT / "04_assets/MHGU_romfs/romfs"
AUDIO_TOOLS = ROOT / ".cache/mhw_audio_tools"

# UTF-16 path keys for the Switch hit_com and em_com_env media banks.
HIT_BANK = (0x3735C6CF, 0x654B0308)
WALL_BANK = (0xAC45061B, 0xB76999AC)
# Request order matches ride_audio.c. The common hit's default branch uses
# pitch +990c and -7 dB. Raise its request level by 3 dB for riding feedback.
IMPACTS = (
    (HIT_BANK, 916311762, 990, -4.0, 0.0),
    (HIT_BANK, 163279150, 990, -4.0, 0.0),
    (HIT_BANK, 131716119, 990, -4.0, 0.0),
    (WALL_BANK, 735437304, 0, 0.0, 12.0),
)


def find_banks(romfs):
    found = {}
    for path in sorted(romfs.glob("re_chunk_000*.pak"), reverse=True):
        with path.open("rb") as stream:
            magic, version, count, _ = struct.unpack("<4sIII", stream.read(16))
            if (magic, version) != (b"KPKA", 4):
                raise ValueError(f"Unsupported Rise PAK header: {path}")
            table = stream.read(48 * count)
            for lo, hi, offset, stored, size, flags, _ in struct.iter_unpack("<II5Q", table):
                key = lo, hi
                if key not in (HIT_BANK, WALL_BANK) or key in found:
                    continue
                stream.seek(offset)
                data = stream.read(stored)
                method = flags & 0xF
                if method == 1:
                    data = zlib.decompress(data, -15)
                elif method == 2:
                    data = zstandard.ZstdDecompressor().decompress(data, max_output_size=size)
                elif method != 0:
                    raise ValueError(f"Unsupported PAK entry compression: {method}")
                if len(data) != size or not data.startswith(b"BKHD"):
                    raise ValueError(f"Unexpected Rise media bank payload: {path}")
                found[key] = data
        if len(found) == 2:
            return found
    raise FileNotFoundError(f"The two Switch media banks were not found in {romfs}")


def bank_media(data):
    chunks = {}
    offset = 0
    while offset < len(data):
        kind, size = struct.unpack_from("<4sI", data, offset)
        start = offset + 8
        offset = start + size
        if offset > len(data) or kind in chunks:
            raise ValueError("Invalid Wwise chunk bounds")
        chunks[kind] = data[start:offset]
    return {media: chunks[b"DATA"][start:start + size]
            for media, start, size in struct.iter_unpack("<III", chunks[b"DIDX"])}


def gu_templates(romfs):
    raw, _, entries = read_entries(romfs / "nativeNX/arc/weapon/w07/snd/mat.arc")
    def resource(kind, tail=""):
        return unpack_one(raw, next(e for e in entries if e["hash"] == kind and e["name"].endswith(tail)))[0]

    wave_header = resource(WAVE_TYPE)
    bank = resource(BANK_TYPE, "snd_wp_swo_com")
    request = resource(REQUEST_TYPE, "snd_wp_swo_com")
    assert wave_header[:8] == b"\2\0\0\0\1\0\0\1"
    assert struct.unpack_from("<4s4I", bank) == (b"SBKR", 4, 1, 8, 1)
    assert struct.unpack_from("<4sI", request) == (b"SRQR", 5)
    end = bank.index(0, 32)
    assert bank[32:end].endswith(b"swo_grd_imp")
    voice = bank[end + 5:end + 81]
    row = request[52 + 132 * 3:52 + 132 * 4]
    assert voice[71:75] == bytes([61, 61, 61, 0]) and row[:4] == bytes([61, 0, 61, 127])
    assert struct.unpack_from("<I", row, 84)[0] == 0
    return wave_header[:0x78], voice, struct.pack("<f", 1.0) + bank[-4:], row


def encode(wem, header, gain, work, media):
    if not wem.startswith(b"RIFF"):
        raise ValueError(f"Unexpected WEM wrapper: {media}")
    source, pcm, dsp = (work / f"{media}.{ext}" for ext in ("wem", "wav", "dsp"))
    source.write_bytes(wem)
    subprocess.run([str(AUDIO_TOOLS / "vgmstream-r2168/vgmstream-cli.exe"),
                    "-i", "-o", str(pcm), str(source)], check=True, capture_output=True)
    with wave.open(str(pcm), "rb") as clip:
        channels = clip.getnchannels()
        if channels not in (1, 2) or clip.getsampwidth() != 2:
            raise ValueError(f"Expected 16-bit mono or stereo PCM for {media}")
        rate, frames = clip.getframerate(), clip.getnframes()
        samples = array("h", clip.readframes(frames))
    if channels == 2:
        samples = array("h", (round((left + right) / 2) for left, right in zip(samples[::2], samples[1::2])))
    if gain or channels == 2:
        amp = 10 ** (gain / 20)
        with wave.open(str(pcm), "wb") as clip:
            clip.setparams((1, 2, rate, frames, "NONE", ""))
            clip.writeframes(array("h", (round(x * amp) for x in samples)).tobytes())
    subprocess.run([str(AUDIO_TOOLS / "VGAudioCli-2.2.1.exe"), str(pcm), str(dsp)],
                   check=True, capture_output=True)
    raw = dsp.read_bytes()
    count, nibbles, dsp_rate, loop, fmt = struct.unpack_from(">3I2H", raw)
    assert (count, dsp_rate, loop, fmt) == (frames, rate, 0, 0)
    assert struct.unpack_from(">2h", raw, 0x40) == (0, 0)
    size = (nibbles + 1) // 2
    head = bytearray(header)
    struct.pack_into("<If", head, 8, size, count / rate)
    struct.pack_into("<16h", head, 0x18, *struct.unpack_from(">16h", raw, 0x1C))
    struct.pack_into("<6I", head, 0x60, count, rate, 0, 0, count - 1, 0)
    assert len(raw[0x60:0x60 + size]) == size
    return bytes(head) + raw[0x60:0x60 + size] + bytes(-size % 256)


def stage(rise, gu, mod):
    banks = {key: bank_media(data) for key, data in find_banks(rise).items()}
    header, voice, volume_group, request = gu_templates(gu)
    entries, voices, requests = [], [], []
    with tempfile.TemporaryDirectory(prefix="ride_audio_") as scratch:
        for i, (bank, media, pitch, level, gain) in enumerate(IMPACTS):
            name = f"sound\\se\\forge\\ride\\wav\\w{media}".encode("ascii")
            sound = encode(banks[bank][media], header, gain, Path(scratch), media)
            entries.append((name, WAVE_TYPE, sound))
            key = 61 + i
            params = bytearray(voice)
            params[1], params[5] = 1, 127
            struct.pack_into("<3hH", params, 12, 0, 0, 0, 0)
            params[71:74] = bytes([key] * 3)
            voices.append(name + b"\0" + struct.pack("<I", WAVE_TYPE) + params)
            row = bytearray(request)
            struct.pack_into("<HB", row, 0, i, key)
            struct.pack_into("<h", row, 14, 0x310 + i)
            struct.pack_into("<2f2i", row, 36, level, level, pitch, 0)
            requests.append(row)

    count = len(IMPACTS)
    bank = (struct.pack("<4s4IHHII", b"SBKR", 4, 1, count, 1, 0, 0x800 + 2 * count, 0, 0)
            + b"".join(voices) + volume_group)
    name = BANK_NAME.encode("ascii")
    directory = 52 + 132 * count
    end = (directory + 4 + len(name) + 1 + 15) & ~15
    request = (struct.pack("<4s7I5I", b"SRQR", 5, count, 0, 0, 0, 0, 0x0291DF77,
                           directory, end, end, end, end)
               + b"".join(requests) + struct.pack("<I", directory + 4) + name + b"\0")
    entries += [(name, BANK_TYPE, bank), (name, REQUEST_TYPE, request.ljust(end, b"\0"))]
    directory_records, payload = [], []
    offset = 12 + 80 * len(entries)
    for name, kind, data in entries:
        blob = zlib.compress(data, 9)
        directory_records.append(struct.pack("<64s4I", name, kind, len(blob), len(data) | 0x40000000, offset))
        payload.append(blob)
        offset += len(blob)
    result = mod / ARC_PATH
    result.parent.mkdir(parents=True, exist_ok=True)
    result.write_bytes(struct.pack("<4sHHI", b"ARC\0", 17, len(entries), 0)
                       + b"".join(directory_records) + b"".join(payload))
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mod", type=Path, help="destination MOD directory")
    parser.add_argument("--rise", type=Path, default=DUMP, help="local Switch Rise RomFS folder")
    parser.add_argument("--gu", type=Path, default=GU, help="local GU RomFS folder")
    args = parser.parse_args()
    print(stage(args.rise, args.gu, args.mod))
