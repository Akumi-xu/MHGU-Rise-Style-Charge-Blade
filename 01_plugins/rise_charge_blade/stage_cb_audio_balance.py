"""Match the local Sunbreak blade cues to the corresponding GU one-shots."""
import argparse
from collections import defaultdict
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile

import numpy as np

from build_local_rise_audio import EVENTS, GU, RESOURCE, gu_samples, read_entries, unpack_one
from build_weapon_audio import RISE_SOUND_REQUESTS, SOUNDS, WEAPON, legacy_feedback_timeline
from import_rise_longsword_audio import limit_wave
from stage_rise_audio import AUDIO_TOOLS, BANK_TYPE, REQUEST_TYPE, WAVE_TYPE
from stage_world_counter_loudness import RATE, dry_mix, momentary
from stage_world_iai_streak import entries, repack


def native_loop_wave(template, pcm, bounds):
    start, end = bounds
    dsp = pcm.with_suffix(".loop.dsp")
    subprocess.run([str(AUDIO_TOOLS / "VGAudioCli-2.2.1.exe"), "-l", f"{start}-{end}", str(pcm), str(dsp)],
                   check=True, capture_output=True)
    encoded = dsp.read_bytes()
    count, nibbles, rate, loop, kind = struct.unpack_from(">3I2H", encoded)
    expected = tuple(sample + 2 * (sample // 14 + 1) for sample in bounds)
    actual = struct.unpack_from(">2I", encoded, 0x10)
    if (rate, loop, kind) != (48000, 1, 0) or count < end or actual != expected:
        raise ValueError(f"DSP loop mismatch in {pcm.name}: {count=}, {rate=}, {loop=}, {kind=}, {actual=}, {expected=}")
    size = (nibbles + 1) // 2
    waveform = bytearray(template[:0x78])
    struct.pack_into("<If", waveform, 8, size, count / rate)
    struct.pack_into("<16h", waveform, 0x18, *struct.unpack_from(">16h", encoded, 0x1c))
    # The second buffer needs the DSP predictor and sample history at its loop boundary.
    struct.pack_into("<3h", waveform, 0x58, *struct.unpack_from(">3h", encoded, 0x44))
    struct.pack_into("<6I", waveform, 0x60, count, rate, 1, start, end, 0)
    body = encoded[0x60:0x60 + size]
    if len(body) != size:
        raise ValueError(f"Incomplete DSP loop in {pcm.name}")
    return bytes(waveform) + body + bytes(-size % 256), count


NATIVE_BANK = r"sound\se\pl\wp\gaxe\com\snd_wp_gaxe_com"
NATIVE_VOICES = {65: "gaxe_whoosh", 69: "gaxe_prop", 74: "gaxe_charge02", 76: "gaxe_spark", 79: "gaxe_air"}
ROW_START = 52
ROW_BYTES = 132
# Recurring clicks and pre-charge details sit behind the attack foreground.
TARGET_MARGIN = {65: 0.0, 69: 2.5, 74: 3.0, 76: 1.5, 79: 1.5}
# Keep peaks close to the native role. Mechanisms often overlap a sweep,
# so they reserve extra headroom even when their source average is low.
VOICE_PEAK = {65: -4.5, 69: -9.0, 74: -7.0, 76: -8.0, 79: -10.0}
# Leave room for the sweep over these underlying layers where the air dash
# and quick axe finish trigger several waves within the same few frames.
STACKED_TRIM = {3077569812: -3.5, 3834141367: -3.0}
COMPOSITE_PEAK = -1.0
# Event targets for the loudest 80 ms of the local Sunbreak weapon cues.
# Preserve sword/axe weight and give overlapping mechanisms their own headroom.
RISE_WEAPON_LEVELS = {
    3077569812: (-22.0, -10.0),  # mechanism
    1458032781: (-16.5, -6.5),   # sword sweep
    3116360214: (-20.5, -10.0),  # mechanism return
    1181398706: (-22.0, -10.0),  # latch
    1127642649: (-20.5, -9.0),   # latch completion
    3834141367: (-20.5, -9.0),   # discharge preparation
    3895443711: (-20.5, -10.0),  # handling
    2315474392: (-15.2, -6.0),   # axe sweep
    4104473445: (-22.0, -10.0),  # axe preparation
    464210792: (-17.5, -8.0),    # charge
}
WIRE_GAIN_DB = 1.5


def linear(db):
    return 10 ** (db / 20)


def decibels(level):
    return 20 * math.log10(level)


def peak(signal):
    return decibels(np.max(np.abs(signal)))


def short_rms(signal):
    count = RATE * 80 // 1000
    energy = np.cumsum(np.pad(signal * signal, (count, count)))
    return decibels(math.sqrt(np.max(energy[count:] - energy[:-count]) / count))


def samples(wave):
    rate, pcm = gu_samples(wave)
    if rate != RATE:
        raise ValueError(f"Expected a {RATE} Hz blade cue")
    return pcm.astype(np.float64) / 32768


def request_rows(raw):
    magic, version, count = struct.unpack_from("<4s2I", raw)
    if (magic, version) != (b"SRQR", 5):
        raise ValueError("Expected a version 5 GU request table")
    return {struct.unpack_from("<H", raw, offset)[0]: offset
            for offset in range(ROW_START, ROW_START + count * ROW_BYTES, ROW_BYTES)}


def gu_reference_waves(romfs, voices):
    raw, _, directory = read_entries(romfs / "nativeNX/arc/weapon/w14/snd/mat.arc")
    catalog = {(row["name"], row["hash"]): unpack_one(raw, row)[0] for row in directory}
    bank, request = catalog[NATIVE_BANK, BANK_TYPE], catalog[NATIVE_BANK, REQUEST_TYPE]
    offsets = request_rows(request)
    group, = struct.unpack_from("<f", bank, len(bank) - 8)
    if bank[-4] != 0 or not 0.88 < group < 0.90:
        raise ValueError("Unexpected GU blade volume group")
    references = {}
    for ident, name in voices.items():
        path = rf"sound\se\pl\wp\gaxe\com\wav\{name}"
        prefix = path.encode("ascii") + b"\0" + struct.pack("<I", WAVE_TYPE)
        offset = bank.index(prefix) + len(prefix)
        voice = bank[offset:offset + 76]
        row = offsets[ident]
        if voice[71:74] != bytes([request[row + 2]] * 3) or voice[6:8] != b"\x7f\x7f" or voice[23] != 127:
            raise ValueError(f"Unexpected GU voice parameters for {name}")
        dry, aux = struct.unpack_from("<2f", request, row + 36)
        if dry != aux:
            raise ValueError(f"GU dry and auxiliary levels differ for {name}")
        native_gain = group * voice[5] / 127
        signal = samples(catalog[path, WAVE_TYPE]) * native_gain * linear(dry)
        references[ident] = (signal, dry, native_gain)
    return references


def gu_references(romfs):
    waves = gu_reference_waves(romfs, NATIVE_VOICES)
    return {ident: dict(name=NATIVE_VOICES[ident], dry_db=dry, bank_gain=gain,
                        lufs_m=momentary(dry_mix([signal])), rms_80_db=short_rms(signal),
                        peak_dbfs=peak(signal)) for ident, (signal, dry, gain) in waves.items()}


def cue_slots():
    groups = defaultdict(set)
    available = sum(len(variants) for _, _, _, variants in EVENTS)
    for slot, frame, kind, _, _, _, event, _ in legacy_feedback_timeline():
        if kind == WEAPON and event != "-" and int(event) in RISE_SOUND_REQUESTS:
            first, count = RISE_SOUND_REQUESTS[int(event)]
            if first + count <= available:
                groups[slot].add((round(frame * RATE / 60), first, count))
    return groups


def composite_peak(voices, slots):
    """Bound every authored slot across the alternatives and simultaneous cues."""
    peaks = []
    for slot, cues in slots.items():
        length = max(offset + max(len(voice) for voice in voices[first:first + count])
                     for offset, first, count in cues)
        positive, negative = np.zeros(length), np.zeros(length)
        for offset, first, count in cues:
            variants = voices[first:first + count]
            tails = np.zeros((count, max(map(len, variants))))
            for row, voice in zip(tails, variants, strict=True):
                row[:len(voice)] = voice
            end = offset + tails.shape[1]
            positive[offset:end] += tails.max(axis=0)
            negative[offset:end] += tails.min(axis=0)
        peaks.append((max(peak(positive), peak(negative)), slot))
    return max(peaks)


def calibrate(raw, romfs, scratch):
    catalog = entries(raw)
    key = RESOURCE.replace("\\", "/"), REQUEST_TYPE
    flags, baseline = catalog[key]
    offsets = request_rows(baseline)
    media = [(event, ident, gain) for event, _, gain, variants in EVENTS for ident in variants]
    if set(offsets) != set(range(len(media))):
        raise ValueError("Expected the complete, original eighteen-sample bank")
    native = gu_references(romfs)
    gu_roles = {event: gu for event, gu in SOUNDS.values()}
    before, after, report = [], [], []
    updated = bytearray(baseline)
    for ident, (event, wem, source_gain) in enumerate(media):
        wave_key = f"sound/se/forge/rise_cb/wav/w{wem}", WAVE_TYPE
        wave_flags, wave = catalog[wave_key]
        offset = offsets[ident] + 36
        dry, aux = struct.unpack_from("<2f", baseline, offset)
        if (dry, aux) != (source_gain, source_gain):
            raise ValueError(f"Request {ident} is not at the original source gain")
        pcm = samples(wave)
        before.append(pcm * linear(dry))
        role = gu_roles[event]
        reference = native[role]
        initial = momentary(dry_mix([before[-1]]))
        initial_rms = short_rms(before[-1])
        target = reference["lufs_m"] - TARGET_MARGIN[role]
        burst_room = reference["rms_80_db"] + 1 - initial_rms
        increase = target - initial
        if role == 65:
            # A short, matched transient can still sound weak at equal
            # 400 ms loudness. Match the body of quick sword and axe sweeps.
            increase = max(increase, reference["rms_80_db"] - initial_rms)
        increase = max(0.0, min(increase, burst_room))
        boosted = before[-1] * linear(increase)
        ceiling = VOICE_PEAK[role]
        limited = peak(boosted) > ceiling
        correlation = 1.0
        if limited:
            # The shared limiter caps its output at 0.87. Leave headroom in
            # the SRQR level and account for the encoded DSP sample peaks.
            wave = limit_wave(wave, boosted * (.87 / linear(ceiling)), scratch)
            catalog[wave_key] = (wave_flags & 0xe0000000) | len(wave), wave
            encoded = samples(wave)
            if len(encoded) != len(pcm):
                raise ValueError(f"Limiter changed request {ident}'s duration")
            correlation = float(np.corrcoef(pcm, encoded)[0, 1])
            if not correlation >= .94:
                raise ValueError(f"Limiter altered request {ident}'s waveform excessively: {correlation:.3f}")
            pcm = encoded
            new_dry = min(decibels(linear(ceiling) / .87), ceiling - peak(pcm))
        else:
            new_dry = dry + increase
        new_dry += STACKED_TRIM.get(event, 0.0)
        after.append(pcm * linear(new_dry))
        struct.pack_into("<2f", updated, offset, new_dry, new_dry + aux - dry)
        report.append(dict(request=ident, wem=wem, gu_request=role, target_lufs_m=target,
                           old_dry_db=dry, new_dry_db=new_dry, limited=limited,
                           waveform_correlation=correlation, before_lufs_m=initial,
                           before_peak_dbfs=peak(before[-1]), before_rms_80_db=initial_rms))
    slots = cue_slots()
    old_peak, old_slot = composite_peak(before, slots)
    max_peak, max_slot = composite_peak(after, slots)
    trim = min(0.0, COMPOSITE_PEAK - max_peak)
    for index, item in enumerate(report):
        offset = offsets[index] + 36
        dry, aux = struct.unpack_from("<2f", updated, offset)
        struct.pack_into("<2f", updated, offset, dry + trim, aux + trim)
        rendered = after[index] * linear(trim)
        item.update(final_dry_db=dry + trim, after_lufs_m=momentary(dry_mix([rendered])),
                    after_peak_dbfs=peak(rendered), after_rms_80_db=short_rms(rendered))
    catalog[key] = flags, bytes(updated)
    return repack(raw, catalog), dict(references=native, requests=report, authored_slots=len(slots),
                                     before_composite_dbfs=old_peak, before_composite_slot=old_slot,
                                     after_composite_dbfs=max_peak + trim, after_composite_slot=max_slot,
                                     composite_trim_db=trim)


def boost_calibrated(raw, scratch):
    """Bring an existing local mix forward while checking every cue overlap."""
    catalog = entries(raw)
    key = RESOURCE.replace("\\", "/"), REQUEST_TYPE
    flags, baseline = catalog[key]
    offsets = request_rows(baseline)
    roles = {event: role for event, role in SOUNDS.values()}
    media = [(event, wem) for event, _, _, variants in EVENTS for wem in variants]
    if set(offsets) != set(range(len(media))):
        raise ValueError("Expected the full local Charge Blade sound bank")
    updated = bytearray(baseline)
    before, after, report = [], [], []
    for ident, (event, wem) in enumerate(media):
        wave_key = f"sound/se/forge/rise_cb/wav/w{wem}", WAVE_TYPE
        wave_flags, wave = catalog[wave_key]
        offset = offsets[ident] + 36
        dry, aux = struct.unpack_from("<2f", baseline, offset)
        role = roles[event]
        # Sweep and Wirebug cues are foreground effects. Mechanisms and
        # charge detail overlap the strikes, so use a gentler lift.
        increase = {65: 8.0, 69: 2.0, 74: 4.0, 76: 5.0, 79: 5.0}[role]
        ceiling = {65: -4.0, 69: -10.0, 74: -8.0, 76: -7.0, 79: -8.0}[role]
        pcm = samples(wave)
        old = pcm * linear(dry)
        before.append(old)
        desired = old * linear(increase)
        gain = dry + increase
        limited = peak(desired) > ceiling
        if limited:
            wave = limit_wave(wave, desired * (.87 / linear(ceiling)), scratch, release_ms=5)
            catalog[wave_key] = (wave_flags & 0xe0000000) | len(wave), wave
            encoded = samples(wave)
            if len(encoded) != len(pcm):
                raise ValueError(f"Limiter changed request {ident}'s duration")
            gain = min(decibels(linear(ceiling) / .87), ceiling - peak(encoded))
            pcm = encoded
        after.append(pcm * linear(gain))
        struct.pack_into("<2f", updated, offset, gain, gain + aux - dry)
        report.append(dict(request=ident, before_lufs_m=momentary(dry_mix([old])), limited=limited))
    slots = cue_slots()
    max_before, old_slot = composite_peak(before, slots)
    max_after, max_slot = composite_peak(after, slots)
    trim = min(0.0, COMPOSITE_PEAK - max_after)
    for index, info in enumerate(report):
        offset = offsets[index] + 36
        dry, aux = struct.unpack_from("<2f", updated, offset)
        struct.pack_into("<2f", updated, offset, dry + trim, aux + trim)
        signal = after[index] * linear(trim)
        info.update(after_lufs_m=momentary(dry_mix([signal])), after_peak_dbfs=peak(signal),
                    before_rms_80_db=short_rms(before[index]), after_rms_80_db=short_rms(signal))
    catalog[key] = flags, bytes(updated)
    return repack(raw, catalog), dict(requests=report, authored_slots=len(slots),
                                     before_composite_dbfs=max_before, before_composite_slot=old_slot,
                                     after_composite_dbfs=max_after + trim, after_composite_slot=max_slot)


def rebalance_rise(raw, prior, scratch):
    """Re-mix the default weapon media, retaining the last two Wirebug voices."""
    catalog, previous = entries(raw), entries(prior)
    key = RESOURCE.replace("\\", "/"), REQUEST_TYPE
    flags, request = catalog[key]
    old_request = previous[key][1]
    offsets, old_offsets = request_rows(request), request_rows(old_request)
    updated = bytearray(request)
    before, after, report = [], [], []
    for event, _, source_gain, variants in EVENTS:
        waves = [f"sound/se/forge/rise_cb/wav/w{wem}" for wem in variants]
        source_rms = [short_rms(samples(catalog[path, WAVE_TYPE][1]) * linear(source_gain)) for path in waves]
        middle = float(np.median(source_rms))
        for wem, path, stock_rms in zip(variants, waves, source_rms, strict=True):
            ident = len(report)
            wave_key = path, WAVE_TYPE
            wave_flags, wave = catalog[wave_key]
            offset = offsets[ident] + 36
            dry, aux = struct.unpack_from("<2f", request, offset)
            old_dry, old_aux = struct.unpack_from("<2f", old_request, old_offsets[ident] + 36)
            if dry != source_gain:
                raise ValueError(f"Expected the original Sunbreak gain for request {ident}")
            old_wave = previous[wave_key][1]
            old_signal = samples(old_wave) * linear(old_dry)
            before.append(old_signal)
            pcm = samples(wave)
            limited = False
            if event in RISE_WEAPON_LEVELS:
                target, ceiling = RISE_WEAPON_LEVELS[event]
                target += .25 * (stock_rms - middle)
                gain = dry + target - stock_rms
                desired = pcm * linear(gain)
                limited = peak(desired) > ceiling
                if limited:
                    wave = limit_wave(wave, desired * (.87 / linear(ceiling)), scratch, release_ms=12)
                    encoded = samples(wave)
                    if len(encoded) != len(pcm) or np.corrcoef(pcm, encoded)[0, 1] < .94:
                        raise ValueError(f"Limiter altered the default wave for request {ident}")
                    pcm = encoded
                    gain = min(ceiling - decibels(.87), ceiling - peak(pcm))
                new_aux = gain + aux - dry
            else:
                # The existing cast and release waves each receive the same small boost.
                wave = old_wave
                pcm = samples(wave)
                gain, new_aux = old_dry + WIRE_GAIN_DB, old_aux + WIRE_GAIN_DB
            catalog[wave_key] = (wave_flags & 0xe0000000) | len(wave), wave
            struct.pack_into("<2f", updated, offset, gain, new_aux)
            signal = pcm * linear(gain)
            after.append(signal)
            report.append(dict(request=ident, event=event, wem=wem, source_rms_80_db=stock_rms, limited=limited,
                               before_lufs_m=momentary(dry_mix([old_signal])), after_lufs_m=momentary(dry_mix([signal])),
                               before_rms_80_db=short_rms(old_signal), after_rms_80_db=short_rms(signal),
                               after_peak_dbfs=peak(signal), dry_db=gain))
    slots = cue_slots()
    old_peak, old_slot = composite_peak(before, slots)
    new_peak, new_slot = composite_peak(after, slots)
    if new_peak > COMPOSITE_PEAK:
        raise ValueError(f"Composite peak {new_peak:.2f} dBFS exceeds the mix ceiling in slot {new_slot}")
    catalog[key] = flags, bytes(updated)
    return repack(raw, catalog), dict(requests=report, authored_slots=len(slots),
                                     before_composite_dbfs=old_peak, before_composite_slot=old_slot,
                                     after_composite_dbfs=new_peak, after_composite_slot=new_slot)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source_arc", type=Path, help="original, uncalibrated eighteen-sample bank")
    parser.add_argument("output_arc", type=Path)
    parser.add_argument("--gu", type=Path, default=GU)
    parser.add_argument("--report", type=Path)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--boost-calibrated", action="store_true", help="boost the already calibrated local bank")
    modes.add_argument("--rebalance-rise", type=Path, metavar="PRIOR_ARC",
                       help="re-mix the original local media against the previous test bank")
    args = parser.parse_args()
    if args.source_arc.resolve() == args.output_arc.resolve():
        parser.error("Use a separate output archive")
    args.output_arc.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cb_balance_", dir=args.output_arc.parent) as work:
        raw = args.source_arc.read_bytes()
        if args.boost_calibrated:
            balanced, report = boost_calibrated(raw, Path(work))
        elif args.rebalance_rise:
            balanced, report = rebalance_rise(raw, args.rebalance_rise.read_bytes(), Path(work))
        else:
            balanced, report = calibrate(raw, args.gu, Path(work))
    args.output_arc.write_bytes(balanced)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    for cue in report["requests"]:
        print(f"{cue['request']:2}  {cue['before_lufs_m']:6.2f} -> {cue['after_lufs_m']:6.2f} LUFS-M, "
              f"peak {cue['after_peak_dbfs']:6.2f} dBFS" + ("  limited" if cue["limited"] else ""))
    print(f"{report['authored_slots']} slots, loudest composite {report['after_composite_dbfs']:.2f} dBFS")
