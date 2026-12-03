"""Stage the three-layer Big Iai streak and its verified yellow/red sound."""
import argparse
import re
import struct
import subprocess
import wave
from pathlib import Path

import numpy as np

from prepare_world_audio import decode
from stage_world_audio_balance import HEADER_SIZE, ROW_SIZE, SRQR
from stage_world_style_visuals import EFL, PEL, ROOT, entries, group_efl, pack, pel_groups, single_parts, strip


WAVE_KIND = 0x79c47b59
SBKR = SRQR[0], 0x15d782fb
YELLOW_RED_WAVES = (
    ("sound/se/pl/wp/swo/world/wav/w196974904", WAVE_KIND),
    ("sound/se/pl/wp/swo/world/wav/w1045293969", WAVE_KIND),
)
SECOND_LINE_UIDS = (0x3f6b, 0x3f70, 0x3f71)
# Keep the lead-in and extend the fade by 1 / 0.8. Native lifetimes are
# whole frames, so the 7-frame glow rounds from 8.75 to 9.
STREAK_LAYERS = (
    ((170, 53, 73, 164), 1.13, 3.8, (1, 1, 9), ((0, 164), (10, 0))),
    ((202, 70, 91, 195), 1.43, 1.9, (1, 1, 10), ((0, 195), (11, 0))),
    ((216, 151, 247, 237), 1.85, .80, (0, 2, 30), ((0, 237), (10, 211), (21, 116), (32, 0))),
)


def repack(raw, catalog):
    result = bytearray(pack(catalog))
    for i in range(len(catalog)):
        start = 12 + 80 * i
        result[start:start + 64] = raw[start:start + 64]
    assert entries(result) == catalog
    return bytes(result)


def staged_strip(blob, index):
    """Read one strip from a previously staged three-emitter EFL."""
    words = struct.unpack_from("<4I", blob, 48 + 16 * index)
    transform = 48 + struct.unpack_from("<I", blob, 96 + 4 * index)[0]
    end = 48 + (struct.unpack_from("<I", blob, 64 + 16 * index)[0] >> 8) if index < 2 else len(blob)
    offsets = [48 + (word >> 8) for word in words] + [transform, end]
    if offsets != sorted(offsets) or offsets[0] < 112 or offsets[-1] > len(blob):
        raise ValueError("Unexpected staged strip block order")
    tags = [word & 255 for word in words]
    blocks = [blob[start:stop] for start, stop in zip(offsets, offsets[1:])]
    return group_efl(blob, [(tags, blocks)])


def stage_effect(raw):
    catalog = entries(raw)
    bindings = {}
    for row in pel_groups(catalog[PEL][1])[2]:
        if row["uid"] in SECOND_LINE_UIDS:
            data = row["raw"]
            bindings[row["uid"]] = (data[1:1 + data[0]].decode(), EFL)
    if len(bindings) != len(SECOND_LINE_UIDS):
        raise ValueError("Expected all three existing Big Iai streak bindings")

    for uid in SECOND_LINE_UIDS:
        key = bindings[uid]
        flags, original = catalog[key]
        staged = struct.unpack_from("<HH", original, 16) == (3, 3)
        layers = []
        for index, (rgba, energy, scale, life, alpha_keys) in enumerate(STREAK_LAYERS):
            template = staged_strip(original, index) if staged else original
            _, blocks = single_parts(template)
            unit = blocks[1]
            width, = struct.unpack_from("<f", unit, 0x180)
            # Keep each strip on the same horizontal axis and preserve existing reach.
            ends = tuple((struct.unpack_from("<f", unit, off)[0], 0, 0) for off in (544, 560))
            keys = [(frame, (*rgba[:3], alpha)) for frame, alpha in alpha_keys]
            layers.append(strip(template, rgba, energy, width if staged else width * scale, ends, life, keys))
        data = group_efl(original, layers)
        catalog[key] = (flags & 0xE0000000) | len(data), data
    return repack(raw, catalog)


def extract_wem(raw, media_id):
    at = 0
    chunks = {}
    while at < len(raw):
        name, size = struct.unpack_from("<4sI", raw, at)
        at += 8
        if at + size > len(raw):
            raise ValueError("Wwise bank chunk is truncated")
        chunks[name] = raw[at:at + size]
        at += size
    for ident, offset, size in struct.iter_unpack("<3I", chunks[b"DIDX"]):
        if ident == media_id:
            clip = chunks[b"DATA"][offset:offset + size]
            if len(clip) == size and clip[:4] == b"RIFF":
                return clip
    raise ValueError(f"Missing or malformed WEM {media_id}")


def gu_samples(raw):
    size, = struct.unpack_from("<I", raw, 8)
    count, rate = struct.unpack_from("<2I", raw, 0x60)
    coef = struct.unpack_from("<16h", raw, 0x18)
    return rate, np.frombuffer(decode(raw[0x78:0x78 + size], coef, count).tobytes(), dtype="<i2")


def write_wav(path, pcm, sample_rate):
    with wave.open(str(path), "wb") as wav:
        wav.setparams((pcm.shape[1] if pcm.ndim == 2 else 1, 2, sample_rate, len(pcm), "NONE", ""))
        wav.writeframes(pcm.astype("<i2").tobytes())


def loudness(path):
    process = subprocess.run(
        ["ffmpeg", "-hide_banner", "-nostats", "-i", str(path), "-af",
         "ebur128=metadata=1,ametadata=print:key=lavfi.r128.M",
         "-f", "null", "-"], capture_output=True, check=True, text=True,
    )
    return max(float(match) for match in re.findall(r"lavfi\.r128\.M=(-?\d+(?:\.\d+)?)", process.stderr))


def native_wave(template, dsp):
    samples, nibbles, rate, loop, fmt = struct.unpack_from(">3I2H", dsp)
    if (loop, fmt) != (0, 0):
        raise ValueError("Expected a one-shot GU sound")
    num_bytes = (nibbles + 1) // 2
    body = dsp[0x60:0x60 + num_bytes]
    assert len(body) == num_bytes
    head = bytearray(template[:0x78])
    struct.pack_into("<If", head, 8, num_bytes, samples / rate)
    struct.pack_into("<16h", head, 0x18, *struct.unpack_from(">16h", dsp, 0x1C))
    struct.pack_into("<6I", head, 0x60, samples, rate, 0, 0, samples - 1, 0)
    return bytes(head) + body + bytes(-num_bytes % 256)


def stage_audio(raw, bank, work):
    catalog = entries(raw)
    request = catalog[SRQR][1]
    magic, version, count = struct.unpack_from("<4s2I", request)
    if (magic, version) != (b"SRQR", 5):
        raise ValueError("Expected a version 5 GU request table")
    expected = {3: 64, 5: 66}
    uses = {i: request[HEADER_SIZE + ROW_SIZE * i + 2] for i in range(count)}
    if {i: key for i, key in uses.items() if key in expected.values()} != expected:
        raise ValueError("The verified media slots must belong only to the yellow/red second streak")
    sound_bank = catalog[SBKR][1]
    for (path, kind), slot in zip(YELLOW_RED_WAVES, expected.values()):
        prefix = path.replace("/", "\\").encode() + b"\0" + struct.pack("<I", kind)
        offset = sound_bank.find(prefix)
        params = offset + len(prefix)
        if offset < 0 or sound_bank[params + 71:params + 74] != bytes([slot] * 3):
            raise ValueError(f"Sound bank slot {slot} must point to {path}")
    old = [catalog[key][1] for key in YELLOW_RED_WAVES]

    wem = work / "streak_733890926.wem"
    source = work / "streak_source.wav"
    wem.write_bytes(extract_wem(bank, 733890926))
    tools = ROOT / ".cache/mhw_audio_tools"
    subprocess.run([str(tools / "vgmstream-r2168/vgmstream-cli.exe"), "-i", "-o",
                    str(source), str(wem)], capture_output=True, check=True)
    with wave.open(str(source), "rb") as wav:
        rate = wav.getframerate()
        if (rate, wav.getsampwidth(), wav.getnchannels()) != (48000, 2, 2):
            raise ValueError("The verified streak sample must be 48 kHz stereo")
        channels = np.frombuffer(wav.readframes(wav.getnframes()), dtype="<i2").reshape(-1, 2)

    # Both channels lead the existing confirmed waveform by 896 samples at
    # 12 kHz. Align the transient without modifying the runtime delay.
    channels = np.pad(channels, ((3584, 0), (0, 0)))
    original_pcm = [gu_samples(data) for data in old]
    assert all(hz == rate for hz, _ in original_pcm)
    length = max(len(pcm) for _, pcm in original_pcm)
    reference = np.column_stack([np.pad(pcm, (0, length - len(pcm))) for _, pcm in original_pcm])
    ref_path, src_path = work / "streak_reference.wav", work / "streak_aligned.wav"
    write_wav(ref_path, reference, rate)
    write_wav(src_path, channels, rate)
    gain_db = loudness(ref_path) - loudness(src_path)
    pcm = np.rint(channels * 10 ** (gain_db / 20))
    if np.max(np.abs(pcm)) >= 32768:
        raise ValueError("Loudness matching would clip the provided sound")

    decoded = []
    for channel, key, template in zip(range(2), YELLOW_RED_WAVES, old):
        wav = work / f"streak_channel_{channel}.wav"
        dsp = wav.with_suffix(".dsp")
        write_wav(wav, pcm[:, channel], rate)
        subprocess.run([str(tools / "VGAudioCli-2.2.1.exe"), str(wav), str(dsp)],
                       capture_output=True, check=True)
        converted = native_wave(template, dsp.read_bytes())
        read_rate, samples = gu_samples(converted)
        assert read_rate == rate and len(samples) == len(pcm)
        decoded.append(samples)
        flags = catalog[key][0]
        catalog[key] = (flags & 0xE0000000) | len(converted), converted
    check = work / "streak_gu_decoded.wav"
    write_wav(check, np.column_stack(decoded), rate)
    difference = loudness(check) - loudness(ref_path)
    if abs(difference) > .15:
        raise ValueError(f"Encoded loudness differs by {difference:.2f} LU")
    print(f"WEM 733890926, two channels, PCM gain {gain_db:.2f} dB, GU loudness delta {difference:+.2f} LU")
    return repack(raw, catalog)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("base", type=Path, help="Baseline romfs/nativeNX/arc/forge directory")
    parser.add_argument("output", type=Path, help="Candidate romfs/nativeNX/arc/forge directory")
    parser.add_argument("bank", type=Path, help="User-supplied Wp03_Cmn_m soundbank")
    parser.add_argument("work", type=Path, help="Existing scratch directory for conversion intermediates")
    args = parser.parse_args()
    if args.base.resolve() == args.output.resolve():
        raise ValueError("Stage assets to a separate directory")
    (args.output / "world_audio.arc").write_bytes(
        stage_audio((args.base / "world_audio.arc").read_bytes(), args.bank.read_bytes(), args.work))
    (args.output / "world_simple_fx.arc").write_bytes(
        stage_effect((args.base / "world_simple_fx.arc").read_bytes()))
