"""Convert the Charge Blade's twelve mapped Sunbreak events from local game dumps."""
import argparse
from pathlib import Path
import struct
import sys
import tempfile
import wave

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "01_plugins/mhw_ls_rebuild/tools"))
from import_rise_longsword_audio import gu_samples, write_audio
from stage_rise_audio import BANK_TYPE, DUMP, GU, REQUEST_TYPE, WAVE_TYPE, bank_media
from arc_tool import read_entries, unpack_one
from rise_toadversary import read_dump

RESOURCE = r"sound\se\forge\rise_cb\snd_cb"
COMMON = "pl_wp_c_axe_com"
AXE = "pl_wp_c_axe_oneoff_110"
WIRE = "pl_wire_action"
# Event, media bank, static branch gain in dB, ordered WEM variants.
# Like the earlier ten requests, retain the branch gain before the common
# actor mixer. Leave spatial mixing to GU and play at nominal source pitch.
EVENTS = (
    (3077569812, COMMON,  2, (281938837,)),
    (1458032781, COMMON, -1, (1042102766, 593678282)),
    (3116360214, COMMON,  5, (525491566, 671878910, 112034602)),
    (1181398706, COMMON, -8, (954984620,)),
    (1127642649, COMMON, -5, (476695687,)),
    (3834141367, COMMON,  0, (299605789,)),
    (3895443711, COMMON,  4, (623293602,)),
    (2315474392, AXE,    -2, (738008840, 513158626)),
    (4104473445, AXE,    -1, (292416900, 88870376, 1047109209)),
    (464210792, COMMON,  -2, (815678647,)),
    (1581932623, WIRE,  -16, (660621337,)),
    (1132506516, WIRE,  -17, (550284609,)),
)


def verify(output, scratch, media_ids):
    raw, version, entries = read_entries(output)
    resources = {(e["name"], e["hash"]): unpack_one(raw, e)[0] for e in entries}
    bank = resources[RESOURCE, BANK_TYPE]
    requests = resources[RESOURCE, REQUEST_TYPE]
    count = len(media_ids)
    if (version != 17 or len(resources) != count + 2 or
        struct.unpack_from("<4s3I", bank) != (b"SBKR", 4, 1, count) or
        struct.unpack_from("<4s2I", requests) != (b"SRQR", 5, count)):
        raise ValueError("Incomplete GU sound bank")
    waves = {}
    for request, media in enumerate(media_ids):
        name = rf"sound\se\forge\rise_cb\wav\w{media}"
        prefix = name.encode("ascii") + b"\0" + struct.pack("<I", WAVE_TYPE)
        slot = 61 + request
        offset = bank.index(prefix) + len(prefix) + 71
        if (bank[offset:offset + 3] != bytes([slot] * 3) or
            struct.unpack_from("<HB", requests, 52 + request * 132) != (request, slot)):
            raise ValueError(f"GU request {request} does not select WEM {media}")
        data = resources[name, WAVE_TYPE]
        rate, decoded = gu_samples(data)
        with wave.open(str(scratch / f"{media}.wav"), "rb") as source:
            reference = np.frombuffer(source.readframes(source.getnframes()), dtype="<i2")
            if (source.getnchannels(), source.getframerate(), source.getnframes()) != (1, rate, len(decoded)):
                raise ValueError(f"Source format mismatch for WEM {media}")
        correlation = np.corrcoef(reference, decoded)[0, 1]
        if not correlation >= 0.99:
            raise ValueError(f"GU decoding diverged for WEM {media}: {correlation}")
        print(f"{request:02d}  {media:10}  {rate} Hz  {len(decoded):6} samples  r={correlation:.6f}")
        waves[request, media] = data
    return waves


def build(dump, gu, output, waves_dir=None):
    bank_names = {name: f"sound/wwise/{name}_media.bnk.2.nsw" for _, name, _, _ in EVENTS}
    sources = read_dump(dump, bank_names.values())
    banks = {name: bank_media(sources[path]) for name, path in bank_names.items()}
    events = {event: [(media, gain) for media in ids] for event, _, gain, ids in EVENTS}
    media = {ident: banks[name][ident] for _, name, _, ids in EVENTS for ident in ids}

    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="rise_cb_audio_", dir=output.parent) as temp:
        scratch = Path(temp)
        staged = scratch / output.name
        write_audio(staged, media, gu, scratch, events=events, resource=RESOURCE)
        waves = verify(staged, scratch, media)
        if waves_dir is not None:
            waves_dir.mkdir(parents=True, exist_ok=True)
            for (request, ident), blob in waves.items():
                if request >= 10:
                    (waves_dir / f"{request:02d}_w{ident}.adpcm").write_bytes(blob)
        staged.replace(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output_arc", type=Path)
    parser.add_argument("--dump", type=Path, default=DUMP)
    parser.add_argument("--gu", type=Path, default=GU)
    parser.add_argument("--waves", type=Path, help="also export the eight newly mapped GU wave resources")
    args = parser.parse_args()
    build(args.dump, args.gu, args.output_arc, args.waves)
