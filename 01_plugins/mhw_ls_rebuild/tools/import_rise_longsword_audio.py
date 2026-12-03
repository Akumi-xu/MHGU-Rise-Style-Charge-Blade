"""Build enhanced GU SE cues from Switch LongSword MOT495 and WEL11."""

import argparse
import json
import math
from pathlib import Path
from statistics import median
import struct
import subprocess
import sys
import tempfile
import zlib

import numpy as np

from import_rise_scroll import (DIVIDING_BODY, DIVIDING_JOIN, DIVIDING_STARTS,
                                DRAW_DOUBLE_MOTION)
from import_rise_sacred import BODY_ENTRY, FOLLOWUP_SLOTS, MotionList, Pak, ROOT
from import_rise_sheathe330 import SOURCE_MOTION
from stage_world_counter_loudness import (
    HEADER_SIZE, PROJECT, RATE, ROW_SIZE, SRQR, balance_row, dry_mix, dry_pcm,
    entries, momentary, repack,
)
from stage_world_iai_streak import gu_samples, native_wave, write_wav

sys.path.insert(0, str(ROOT / "01_plugins/arena_training/tools"))
sys.path.insert(0, str(ROOT / "01_plugins/rathian_ride/tools"))
from rise_toadversary import read_dump
from stage_rise_audio import AUDIO_TOOLS, BANK_TYPE, REQUEST_TYPE, WAVE_TYPE, bank_media, encode, gu_templates


WEL = "sound/asset/pl/pl_wp/l_swd/eventlist/pl_wp_l_swd_com.wel.11"
MEDIA_BANKS = ("pl_wp_l_swd_com_media", "pl_wp_l_swd_oneoff_110_media")
RESOURCE = r"sound\se\forge\rise_ls\snd_rise_ls"
REQUEST_KEY = RESOURCE.replace("\\", "/"), REQUEST_TYPE

# WEL11 event -> Wwise HIRC playable media alternatives, preserving order.
# Weapon-specific branches select switch 1356166406=2016381608 (oneoff_110).
# Other alternatives are in the common LongSword media bank.
EVENTS = {
    1748312891: ((681300378, -2.0), (574718852, 0.0)),
    2673006335: ((498068038, 0.0),),
    1593208330: ((189637210, 0.0),),
    884736170: ((3256937, 0.0), (307815413, 0.0)),
    1352490888: ((794051002, 0.0),),
    3117991536: ((775278533, 0.0), (1010760538, 0.0), (746841848, 0.0)),
    1907693162: ((195910777, 0.0), (799323063, 0.0)),
    3252258451: ((270185004, 0.0), (169677864, 0.0)),
    1422435439: ((26685911, 0.0), (619291442, 0.0), (503901305, 0.0), (1141096, 0.0)),
    3638640327: ((984013208, 0.0), (185775811, 0.0)),
    2743954195: ((731657097, 0.0),),
    2047298194: ((681300378, -2.0), (574718852, 0.0)),
    69849301: ((1050564530, 0.0),),
    651073565: ((66093232, 0.0), (492321984, 0.0), (365143845, 0.0)),
    2781155902: ((635753111, 0.0),),
    3541356195: ((955022184, 0.0),),
}
SACRED_MOTIONS = (161, 162, 163, 164, 170, 171, 172, 173)
SACRED_STEP_MOTIONS = (165, 166, 167, 168)
# Foreground World cues: Iai draw/counter, Foresight start and retreat,
# Special Sheathe, and Helm Breaker impact and tail.
WORLD_REFERENCE_CUES = ((0, 1), (38, 39), (36, 37), (52, 53),
                        (47, 48, 49), (34,), (45, 46))


def motion_cues(motion, mid, triggers, *, mapped=EVENTS):
    data = motion.data
    base = motion.motions[mid]["offset"]
    end = min(offset for offset in [v["offset"] for v in motion.motions.values()] + [len(data)]
              if offset > base)
    last_frame = motion.motions[mid]["frames"]
    rows = []
    for trigger, event in triggers.items():
        token = struct.pack("<I", trigger)
        pos = data.find(token, base + 16, end)
        while pos >= 0:
            # MOT495's CLIP43 SoundTriggerTrack scalar key, TriggerID at +16.
            frame, zero, flags, reserved = struct.unpack_from("<f3I", data, pos - 16)
            if 0 <= frame <= last_frame and not zero and flags == 3 and not reserved:
                if event not in mapped:
                    raise ValueError(f"Unmapped Wwise play event {event} in MOT {mid} F{frame:g}")
                rows.append((frame, pos, event))
            pos = data.find(token, pos + 4, end)
    return [(frame, event) for frame, _, event in sorted(rows)]


def scroll_cues(motion, triggers):
    def stitched(start, body, join):
        shift = motion.motions[start]["frames"] - join
        return (motion_cues(motion, start, triggers) +
                [(frame + shift, event) for frame, event in motion_cues(motion, body, triggers)
                 if frame > join])
    return [motion_cues(motion, mid, triggers) for mid in SACRED_MOTIONS] + [
        *(stitched(mid, DIVIDING_BODY, DIVIDING_JOIN) for mid in DIVIDING_STARTS),
        motion_cues(motion, DRAW_DOUBLE_MOTION, triggers),
        *(motion_cues(motion, mid, triggers) for mid in SACRED_STEP_MOTIONS),
        motion_cues(motion, SOURCE_MOTION, triggers),
        *(motion_cues(motion, mid, triggers) for mid in FOLLOWUP_SLOTS),
    ]


def write_audio(output, media, gu, scratch, *, events=EVENTS, resource=RESOURCE, pitch_by_wem=None,
                first_key=61):
    header, voice, volume_group, row_template = gu_templates(gu)
    resources, voices, requests, ranges = {}, [], [], {}
    folder = resource.rsplit("\\", 1)[0]
    for event, variants in events.items():
        first = len(requests)
        for wem, gain in variants:
            request = len(requests)
            path = rf"{folder}\wav\w{wem}"
            if (path, WAVE_TYPE) not in resources:
                resources[path, WAVE_TYPE] = encode(media[wem], header, 0, scratch, wem)
            key = first_key + request
            if not 0 <= key <= 127:
                raise ValueError("Too many Sunbreak SE variants")
            params = bytearray(voice)
            params[1], params[5] = 1, 127
            struct.pack_into("<3hH", params, 12, 0, 0, 0, 0)
            params[71:74] = bytes([key] * 3)
            voices.append(path.encode("ascii") + b"\0" + struct.pack("<I", WAVE_TYPE) + params)
            row = bytearray(row_template)
            struct.pack_into("<HB", row, 0, request, key)
            struct.pack_into("<h", row, 14, 0x500 + request)
            struct.pack_into("<2f2i", row, 36, gain, gain, (pitch_by_wem or {}).get(wem, 0), 0)
            requests.append(row)
        ranges[event] = (first, len(variants))
    count = len(requests)
    resources[resource, BANK_TYPE] = (
        struct.pack("<4s4IHHII", b"SBKR", 4, 1, count, 1, 0, 0x800 + 2 * count, 0, 0)
        + b"".join(voices) + volume_group)
    name = resource.encode("ascii") + b"\0"
    directory = 52 + 132 * count
    end = (directory + 4 + len(name) + 15) & ~15
    requests = (struct.pack("<4s7I5I", b"SRQR", 5, count, 0, 0, 0, 0, 0x0291DF77,
                            directory, end, end, end, end)
                + b"".join(requests) + struct.pack("<I", directory + 4) + name)
    resources[resource, REQUEST_TYPE] = requests.ljust(end, b"\0")
    offset = 12 + 80 * len(resources)
    records, payload = [], []
    for (path, kind), data in resources.items():
        blob = zlib.compress(data, 9)
        records.append(struct.pack("<64s4I", path.encode("ascii"), kind, len(blob),
                                   len(data) | 0x40000000, offset))
        payload.append(blob)
        offset += len(blob)
    output.write_bytes(struct.pack("<4sHHI", b"ARC\0", 17, len(records), 0) +
                       b"".join(records) + b"".join(payload))
    return ranges


def write_header(target, ranges, cues, prefix="rise_sound", *, append=False):
    lines = ["/* Generated from local Sunbreak MOT, WEL and Wwise media banks. */",
             "#pragma once", f"static const RiseSoundCue {prefix}_cues[]={{"]
    offsets = [0]
    for clip in cues:
        for frame, event in clip:
            first, count = ranges[event]
            lines.append(f" {{{frame:.6f}f,{first},{count},{event}u}},")
        offsets.append(len(lines) - 3)
    lines.extend(("};", f"static const unsigned short {prefix}_offsets[]={{",
                  " " + ",".join(map(str, offsets)) + ",", "};", ""))
    with target.open("a" if append else "w", encoding="ascii", newline="\n") as output:
        output.write("\n".join(lines[2:] if append else lines))


def limit_wave(wave, boosted, scratch, *, attack_ms=1, release_ms=20):
    # Short gain reduction on peaks keeps the original swish and sheath
    # envelopes. Encode only the voices that would otherwise overload.
    limited = subprocess.run(
        ["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "f32le", "-ar", str(RATE),
         "-ac", "1", "-i", "pipe:0", "-af",
         f"alimiter=limit=0.87:attack={attack_ms}:release={release_ms}:level=false:latency=true", "-f", "f32le", "pipe:1"],
        input=boosted.astype("<f4").tobytes(), capture_output=True, check=True,
    )
    pcm = np.frombuffer(limited.stdout, dtype="<f4")
    if len(pcm) != len(boosted):
        raise ValueError("Peak limiting changed a sound's duration")
    source, dsp = scratch / "limit.wav", scratch / "limit.dsp"
    write_wav(source, np.rint(pcm * 32767), RATE)
    dsp.unlink(missing_ok=True)
    subprocess.run([str(AUDIO_TOOLS / "VGAudioCli-2.2.1.exe"), str(source), str(dsp)],
                   check=True, capture_output=True)
    return native_wave(wave, dsp.read_bytes())


def match_world_mix(raw, world, ranges, cues, scratch):
    world_bank = entries(world)
    table = world_bank[SRQR][1]
    metadata = json.loads((PROJECT / "research/world_audio_bank.json").read_text(encoding="utf-8"))

    def world_voice(ident):
        at = HEADER_SIZE + ROW_SIZE * ident
        return dry_pcm(world_bank, table[at:at + ROW_SIZE], metadata["requests"][ident]["media"])

    target = median(momentary(dry_mix([world_voice(i) for i in group]))
                    for group in WORLD_REFERENCE_CUES)
    catalog = entries(raw)
    flags, request = catalog[REQUEST_KEY]
    waves, voices = [], []
    for variants in EVENTS.values():
        for wem, gain in variants:
            key = f"sound/se/forge/rise_ls/wav/w{wem}", WAVE_TYPE
            rate, pcm = gu_samples(catalog[key][1])
            if rate != RATE:
                raise ValueError(f"Unexpected LongSword wave sample rate: {wem}")
            waves.append(key)
            voices.append(pcm.astype(np.float64) * (10 ** (gain / 20) / 32768))

    def motion_level(clip, mix_voices):
        # Use the first playable Wwise alternative at each original key.
        # Request gains below are applied to every alternative.
        stems = []
        for frame, event in clip:
            index, _ = ranges[event]
            stems.append((round(frame * RATE / 60), mix_voices[index]))
        mix = np.zeros(max(start + len(stem) for start, stem in stems))
        for start, stem in stems:
            mix[start:start + len(stem)] += stem
        return momentary(dry_mix([mix]))

    # Keep the established mix calibration when reusing an existing bank.
    sheathe = len(cues) - len(FOLLOWUP_SLOTS) - 1
    base_cues = cues[:sheathe - len(SACRED_STEP_MOTIONS)] + [cues[sheathe]]
    before = median(motion_level(clip, voices) for clip in base_cues if clip)
    gain = max(0.0, target - before)
    updated = bytearray(request)
    mixed, limited = [], {}
    for index, (key, voice) in enumerate(zip(waves, voices)):
        at = HEADER_SIZE + ROW_SIZE * index
        row = request[at:at + ROW_SIZE]
        dry, = struct.unpack_from("<f", row, 36)
        boosted = voice * 10 ** (gain / 20)
        level = dry + gain
        if np.max(np.abs(boosted)) > 10 ** (-1 / 20):
            if key not in limited:
                wave_flags, wave = catalog[key]
                wave = limit_wave(wave, boosted, scratch)
                catalog[key] = (wave_flags & 0xe0000000) | len(wave), wave
                limited[key] = dry, gu_samples(wave)[1].astype(np.float64) / 32768
            original_gain, boosted = limited[key]
            if original_gain != dry:
                raise ValueError(f"Shared wave has different source gains: {key}")
            level = min(0.0, -1.0 - 20 * math.log10(np.max(np.abs(boosted))))
            boosted = boosted * 10 ** (level / 20)
        mixed.append(boosted)
        updated[at:at + ROW_SIZE] = balance_row(row, index, level)
    after = median(motion_level(clip, mixed) for clip in base_cues if clip)
    catalog[REQUEST_KEY] = flags, bytes(updated)
    print(f"World foreground {target:.2f} LUFS-M; Sunbreak {before:.2f} -> {after:.2f} LUFS-M "
          f"(nominal +{gain:.2f} dB, {len(limited)} peak-limited waves)")
    return repack(raw, catalog)


def scale_mix(raw, volume):
    if not 0 < volume <= 1:
        raise ValueError("Expected a volume between 0 and 1")
    catalog = entries(raw)
    flags, request = catalog[REQUEST_KEY]
    magic, revision, count = struct.unpack_from("<4sII", request)
    if (magic, revision, count) != (b"SRQR", 5, sum(map(len, EVENTS.values()))):
        raise ValueError("Expected the enhanced Sunbreak request bank")
    updated = bytearray(request)
    gain = 20 * math.log10(volume)
    for index in range(count):
        at = HEADER_SIZE + ROW_SIZE * index
        row = request[at:at + ROW_SIZE]
        dry, = struct.unpack_from("<f", row, 36)
        updated[at:at + ROW_SIZE] = balance_row(row, index, dry + gain)
    catalog[REQUEST_KEY] = flags, bytes(updated)
    return repack(raw, catalog)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("dump", "gu", "output_arc", "output_header", "scratch"):
        parser.add_argument(name, type=Path)
    parser.add_argument("--world-reference", type=Path, help="Match the installed enhanced World audio mix")
    parser.add_argument("--volume", type=float, default=1.0, help="Playback gain after matching (1.0 keeps the level)")
    args = parser.parse_args()
    paths = [f"sound/wwise/{bank}.bnk.2.nsw" for bank in MEDIA_BANKS]
    source = read_dump(args.dump, [WEL, *paths])
    wel = source[WEL]
    count, = struct.unpack_from("<I", wel, 512)
    if len(wel) != 516 + 62 * count:
        raise ValueError("Unexpected Switch WEL11 layout")
    triggers = dict(struct.unpack_from("<II", wel, 516 + 62 * i) for i in range(count))
    media = {k: v for path in paths for k, v in bank_media(source[path]).items()}
    pak = Pak(next(args.dump.glob("*.patch_001.pak")))
    try:
        motion = MotionList(pak.data(BODY_ENTRY))
    finally:
        pak.f.close()
    cues = scroll_cues(motion, triggers)
    args.scratch.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(prefix="rise_longsword_", dir=args.scratch) as scratch:
        ranges = write_audio(args.output_arc, media, args.gu, Path(scratch))
        if args.world_reference:
            mixed = match_world_mix(args.output_arc.read_bytes(), args.world_reference.read_bytes(),
                                   ranges, cues, Path(scratch))
            args.output_arc.write_bytes(mixed)
    if args.volume != 1.0:
        args.output_arc.write_bytes(scale_mix(args.output_arc.read_bytes(), args.volume))
    write_header(args.output_header, ranges, cues)
    print(f"Converted {sum(map(len, cues))} source keys across {len(cues)} enhanced slots")
