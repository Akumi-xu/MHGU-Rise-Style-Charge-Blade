"""Calibrate the installed 84-request Charge Blade bank against GU weapon sounds."""
import argparse
from collections import defaultdict
import csv
from math import log10
from pathlib import Path
import struct
import tempfile

from build_weapon_audio import (READY_FLASH_SOUND, SOUNDS, SWAP_ACCENT, SWAP_SWEEP, VENT_EVENTS, VENT_SOUND, WEAPON,
                                feedback_timeline, sound_range, timeline)
from feedback_sounds import GROUND_IMPACT_EVENT, SWORD_READY_EVENT, SWORD_READY_LOUD
from shield_sound import SHIELD_EVENTS, LOOP_TRIGGER, shield_sound_keys
from stage_cb_audio_balance import (
    BANK_TYPE, GU, NATIVE_VOICES, RATE, REQUEST_TYPE, RESOURCE, WAVE_TYPE, composite_peak, entries,
    gu_reference_waves, limit_wave, linear, np, peak, repack, request_rows, samples, short_rms,
)
from stage_cb_source_audio import FIRST_NOTE, requests
from stage_world_style_visuals import pack


# Scope the new voices to discharge/timeout steam, CPP success, swap and
# Redirection. The surrounding weapon moves keep their source media.
FOREGROUND = {85: (81, 7., -7.), 86: (17, 4.5, -4.),
              **{i: (i - 43, 9., -3.4) for i in range(87, 91)},
              **{i: (i - 43, 14., -8.5) for i in range(91, 94)},
              **{i: (i - 46, 9., -4.) for i in range(94, 97)}}

# The c-axe WEL ground cue is shared by seven authored impact motions. Its
# original request is private to those cues and can be calibrated in place.
GROUND_IMPACT_REQUEST = 33
UPDATED_LEVELS = {85: (-15.06, -4.0), 86: (-12.10, -4.25), GROUND_IMPACT_REQUEST: (-17.50, -8.3)}


def match_scoped_level(wave, previous, desired, ceiling, scratch):
    # A short attack and release retain the body of the impact and wire cue.
    # Recheck after GU DSP encoding, which can move their tallest transients.
    dry = ceiling - .25 - 20 * np.log10(.87)
    low, high = 0., 34.
    for _ in range(12):
        drive = (low + high) / 2
        tuned = limit_wave(wave, previous * linear(drive - dry), scratch, attack_ms=.1, release_ms=1)
        decoded = samples(tuned) * linear(dry)
        level = short_rms(decoded)
        if abs(level - desired) <= .035 and len(decoded) == len(previous):
            return tuned, decoded, dry
        if level < desired:
            low = drive
        else:
            high = drive
    raise ValueError(f"Unable to match isolated cue to {desired:.2f} dBFS RMS80")


def update_requested_levels(raw, scratch, *, installed=False):
    catalog = entries(raw)
    path = RESOURCE.replace("\\", "/")
    bank = catalog[path, BANK_TYPE][1]
    request_key = path, REQUEST_TYPE
    flags, table = catalog[request_key]
    rows = request_rows(table)
    if set(rows) != set(range(97)):
        raise ValueError("Expected the 97-request pre-adjustment shield axe bank")
    voices = {}
    cursor = 32
    count, = struct.unpack_from("<I", bank, 12)
    for _ in range(count):
        end = bank.index(b"\0", cursor)
        name = bank[cursor:end].decode("ascii").replace("\\", "/")
        cursor = end + 5
        kind, = struct.unpack_from("<I", bank, end + 1)
        key = bank[cursor + 71]
        if kind != WAVE_TYPE or key in voices:
            raise ValueError("Unexpected Charge Blade waveform mapping")
        voices[key] = name, kind
        cursor += 76
    if len(bank) != cursor + 8:
        raise ValueError("Unexpected Charge Blade volume-group tail")
    waves = {ident: voices[table[offset + 2]] for ident, offset in rows.items()}
    signals = []
    for ident, offset in rows.items():
        dry, = struct.unpack_from("<f", table, offset + 36)
        signal = samples(catalog[waves[ident]][1]) * linear(dry) if table[offset + 8] == 1 else np.zeros(1)
        signals.append(signal)
    reference_sweep = (short_rms(signals[10]) + short_rms(signals[11])) / 2
    updated = bytearray(table)
    for ident, (baseline, ceiling) in UPDATED_LEVELS.items():
        offset = rows[ident]
        previous = signals[ident]
        actual = short_rms(previous)
        if (installed and abs(actual - baseline) > .12) or list(waves.values()).count(waves[ident]) != 1:
            raise ValueError(f"Unexpected prior level or shared waveform for request {ident}")
        desired = reference_sweep if ident == GROUND_IMPACT_REQUEST else (actual if installed else baseline) + 5.
        wave_flags, wave = catalog[waves[ident]]
        tuned, decoded, dry = match_scoped_level(wave, previous, desired, ceiling, scratch)
        before, aux = struct.unpack_from("<2f", table, offset + 36)
        struct.pack_into("<2f", updated, offset + 36, dry, aux + dry - before)
        catalog[waves[ident]] = (wave_flags & 0xe0000000) | len(tuned), tuned
        signals[ident] = decoded
        after = short_rms(decoded)
        print(f"Request {ident}: {actual:.2f} → {after:.2f} dBFS RMS80 ({after-actual:+.2f} dB), "
              f"{peak(decoded):.2f} dBFS peak")

    timeline_rows = tuple(feedback_timeline(timeline()))
    slots = {87: set(), 245: set(), 246: set()}
    slots.update({slot: set() for slot, _, kind, _, _, _, event, _ in timeline_rows
                  if kind == WEAPON and event == str(GROUND_IMPACT_EVENT)})
    for slot, frame, kind, fallback, _, _, event, _ in timeline_rows:
        if slot not in slots or kind != WEAPON or event == "-":
            continue
        first, variants = sound_range(slot, int(event))
        if fallback == VENT_SOUND and first in (80, 81):
            first += 4
        elif slot == 246 and first == 17:
            first = 86
        slots[slot].add((round(frame * RATE / 60), first, variants))
    slots[246].add((10 * RATE // 60, len(signals), 1))
    signals.append(gu_reference_waves(GU, {63: "gaxe_relord"})[63][0])
    maximum, slot = composite_peak(signals, slots)
    if maximum > -.5:
        raise ValueError(f"Scoped feedback would exceed the dry overlap limit in slot {slot}: {maximum:.2f} dBFS")
    print(f"Maximum updated nominal-pitch overlap: {maximum:.2f} dBFS in slot {slot}")
    catalog[request_key] = flags, bytes(updated)
    return repack(raw, catalog)


def focus_feedback(raw, scratch, timeline_rows=None):
    raw = append_requests(raw, [(91, 0.), (92, 0.), (93, 0.)])
    path = RESOURCE.replace("\\", "/")
    catalog = entries(raw)
    bank_key, request_key = (path, BANK_TYPE), (path, REQUEST_TYPE)
    old_names = {key: raw[12 + 80 * i:76 + 80 * i] for i, key in enumerate(catalog)}
    bflags, bank = catalog[bank_key]
    rflags, original_table = catalog[request_key]
    table = bytearray(original_table)
    rows = request_rows(table)
    layout = requests()
    count = len(layout)
    if (set(rows) != set(range(97)) or
            struct.unpack_from("<4s4IHHII", bank) !=
            (b"SBKR", 4, 1, count, 1, 0, 0x800 + 2 * count, 0, 0)):
        raise ValueError("Expected the 94-request bank with its original Wwise source voices")
    wave_folder = path.rsplit("/", 1)[0] + "/wav/"
    voices = []
    cursor = 32
    for i, (_, _, wem) in enumerate(layout):
        wave_key = wave_folder + f"w{wem}", WAVE_TYPE
        prefix = wave_key[0].replace("/", "\\").encode("ascii") + b"\0" + struct.pack("<I", WAVE_TYPE)
        if not bank.startswith(prefix, cursor):
            raise ValueError(f"Unexpected source wave for request {i}")
        cursor += len(prefix)
        voice = bank[cursor:cursor + 76]
        note = FIRST_NOTE + i
        if voice[71:74] != bytes([note] * 3) or table[rows[i] + 2] != note:
            raise ValueError(f"Unexpected source note for request {i}")
        voices.append((wave_key, voice))
        cursor += 76
    if cursor + 8 != len(bank) or FIRST_NOTE + count + len(FOREGROUND) > 128:
        raise ValueError("Unexpected SBKR volume group or insufficient free notes")

    aliases = {**{i: i for i in range(count)}, 84: 80, **{i: spec[0] for i, spec in FOREGROUND.items()}}
    signals = [np.zeros(1)] * len(rows)
    for i, source in aliases.items():
        wave_key, _ = voices[source]
        dry, = struct.unpack_from("<f", table, rows[i] + 36)
        signals[i] = samples(catalog[wave_key][1]) * linear(dry)
    original = list(signals)
    instruments = bytearray()
    for i, (request, (source, boost, ceiling)) in enumerate(FOREGROUND.items()):
        wave_key, original_voice = voices[source]
        flags, wave = catalog[wave_key]
        offset = rows[request]
        if table[offset + 2] != FIRST_NOTE + source or table[offset + 8] != 1:
            raise ValueError(f"Unexpected use of scoped request {request}")
        note = FIRST_NOTE + count + i
        name = wave_folder + f"feedback{request}"
        if (name, WAVE_TYPE) in catalog:
            raise ValueError(f"Duplicate scoped wave {name}")
        dry, aux = struct.unpack_from("<2f", table, offset + 36)
        # limit_wave uses a 0.87 ceiling. Leave room for DSP quantization and
        # retain the original difference between the dry and auxiliary paths.
        new_dry = ceiling - .3 - 20 * np.log10(.87)
        tuned = limit_wave(wave, original[request] * linear(boost - new_dry), scratch, release_ms=5)
        decoded = samples(tuned) * linear(new_dry)
        delta = short_rms(decoded) - short_rms(original[request])
        minimum_gain = 1. if 91 <= request < 94 else 2.5
        if len(decoded) != len(original[request]) or peak(decoded) > ceiling or delta < minimum_gain:
            raise ValueError(f"Scoped wave {request} failed decoded duration, level or peak checks")
        signals[request] = decoded
        voice = bytearray(original_voice)
        voice[71:74] = bytes([note] * 3)
        instruments.extend(name.replace("/", "\\").encode("ascii") + b"\0" + struct.pack("<I", WAVE_TYPE) + voice)
        catalog[name, WAVE_TYPE] = (flags & 0xe0000000) | len(tuned), tuned
        table[offset + 2] = note
        struct.pack_into("<2f", table, offset + 36, new_dry, new_dry + aux - dry)
        print(f"Scoped request {request}: RMS80 {delta:+.2f} dB, peak {peak(decoded):.2f} dBFS")

    if timeline_rows is None:
        timeline_rows = tuple(feedback_timeline(timeline()))
    slots = {slot: set() for slot in (87, 245, 246, 27, 28, 37, 38)}
    for slot, frame, kind, fallback, _, _, event, _ in timeline_rows:
        if slot not in slots or kind != WEAPON or event == "-":
            continue
        first, variants = sound_range(slot, int(event))
        if first in (80, 81) and fallback == VENT_SOUND:
            first += 4
        elif slot == 246 and first == 17:
            first = 86
        elif 44 <= first <= 50:
            first += 43
        slots[slot].add((round(frame * RATE / 60), first, variants))
    native = gu_reference_waves(GU, {63: "gaxe_relord", 69: "gaxe_prop"})
    reload, swap = len(signals), len(signals) + 1
    signals.extend(native[ident][0] for ident in (63, 69))
    slots[246].add((10 * RATE // 60, reload, 1))
    for slot in (27, 28, 37, 38):
        slots[slot].add((0, swap, 1))
    for frame in range(17):
        slots[1000 + frame] = {(0, swap, 1), (frame * RATE // 60, 94, 3)}
    maximum, worst_slot = composite_peak(signals, slots)
    if maximum > -.5:
        raise ValueError(f"Scoped feedback overlap exceeds dry headroom in slot {worst_slot}: {maximum:.2f} dBFS")
    print(f"Scoped nominal-pitch overlap: {maximum:.2f} dBFS in slot {worst_slot}")

    updated = bytearray(bank[:cursor] + instruments + bank[cursor:])
    new_count = count + len(FOREGROUND)
    struct.pack_into("<I", updated, 12, new_count)
    struct.pack_into("<H", updated, 22, 0x800 + 2 * new_count)
    # The original ARC loads all wave dependencies before their bank and requests.
    del catalog[bank_key], catalog[request_key]
    catalog[bank_key] = (bflags & 0xe0000000) | len(updated), bytes(updated)
    catalog[request_key] = rflags, bytes(table)
    result = bytearray(pack({(name.replace("/", "\\"), kind): data for (name, kind), data in catalog.items()}))
    for i, key in enumerate(catalog):
        if key in old_names:
            at = 12 + 80 * i
            result[at:at + 64] = old_names[key]
    if entries(result) != catalog:
        raise ValueError("Scoped feedback bank did not round trip")
    return bytes(result)


def append_requests(raw, aliases, resource=RESOURCE):
    catalog = entries(raw)
    key = resource.replace("\\", "/"), REQUEST_TYPE
    flags, table = catalog[key]
    rows = request_rows(table)
    count = len(rows)
    directory = 52 + 132 * count
    if set(rows) != set(range(count)) or struct.unpack_from("<I", table, 32)[0] != directory:
        raise ValueError("Unexpected Charge Blade request directory")
    payload = bytearray(table[:directory])
    for source, gain in aliases:
        offset = rows[source]
        row = bytearray(table[offset:offset + 132])
        dry, aux = struct.unpack_from("<2f", row, 36)
        struct.pack_into("<H", row, 0, (len(payload) - 52) // 132)
        struct.pack_into("<2f", row, 36, dry + gain, aux + gain)
        payload.extend(row)
    new_dir = len(payload)
    payload.extend(struct.pack("<I", new_dir + 4))
    payload.extend(resource.encode("ascii") + b"\0")
    payload.extend(bytes(-len(payload) % 16))
    struct.pack_into("<I", payload, 8, count + len(aliases))
    struct.pack_into("<5I", payload, 32, new_dir, *([len(payload)] * 4))
    catalog[key] = ((flags & ~0x1fffffff) | len(payload), bytes(payload))
    return repack(raw, catalog)


def add_sword_ready_requests(raw):
    """Reuse both original charge samples at a level reserved for long A."""
    catalog = entries(raw)
    path = RESOURCE.replace("\\", "/")
    table = catalog[path, REQUEST_TYPE][1]
    rows = request_rows(table)
    if set(rows) != set(range(SWORD_READY_LOUD)):
        raise ValueError("Expected the calibrated 97-request Charge Blade bank")
    first, variants = sound_range(0, SWORD_READY_EVENT)
    layout = requests()
    aliases = []
    for source in range(first, first + variants):
        event, _, wem = layout[source]
        offset = rows[source]
        if event != SWORD_READY_EVENT or table[offset + 2] != FIRST_NOTE + source or table[offset + 8] != 1:
            raise ValueError(f"Unexpected sword charge request {source}")
        wave = samples(catalog[f"{path.rsplit('/', 1)[0]}/wav/w{wem}", WAVE_TYPE][1])
        dry, = struct.unpack_from("<f", table, offset + 36)
        before = short_rms(wave) + dry
        gain = max(0., min(-18. - before, -4.5 - peak(wave) - dry))
        aliases.append((source, gain))
        print(f"Sword charge WEM {wem}: {before:.2f} → {before + gain:.2f} dBFS RMS80 ({gain:+.2f} dB)")
    return append_requests(raw, aliases)


def add_saw_rotation_request(raw):
    """Reserve a louder play request for the existing chainsaw loop only."""
    catalog = entries(raw)
    path = RESOURCE.replace("\\", "/")
    table = catalog[path, REQUEST_TYPE][1]
    rows = request_rows(table)
    if set(rows) != set(range(99)):
        raise ValueError("Expected the 99-request Charge Blade bank before adding chainsaw gain")
    event = SHIELD_EVENTS[LOOP_TRIGGER]
    play, count = sound_range(0, event)
    start, stop = rows[play], rows[play + 1]
    start_row, stop_row = table[start:start+132], table[stop:stop+132]
    source_event, _, wem = requests()[play]
    if (count != 1 or source_event != event or start_row[2] != FIRST_NOTE + play or
            (start_row[8], stop_row[8]) != (1, 2) or
            [i for i, (a, b) in enumerate(zip(start_row, stop_row, strict=True)) if a != b] != [0, 8]):
        raise ValueError("The shield rotation play/stop pair no longer has a shared voice and group")
    clip = samples(catalog[f"{path.rsplit('/', 1)[0]}/wav/w{wem}", WAVE_TYPE][1])
    dry, auxiliary = struct.unpack_from("<2f", start_row, 36)
    gain = 20 * log10(1.30)
    if peak(clip) + max(dry, auxiliary) + gain > -.5:
        raise ValueError("Chainsaw gain exceeds the shield loop's peak headroom")
    result = append_requests(raw, [(play, gain)])
    print(f"Chainsaw rotation request 99: {short_rms(clip) + dry:.2f} → "
          f"{short_rms(clip) + dry + gain:.2f} dBFS RMS80 ({gain:+.2f} dB), "
          f"{peak(clip) + dry + gain:.2f} dBFS peak")
    return result


def add_confirmation_requests(raw):
    """Boost only the successful CPP response and the scroll feedback."""
    path = RESOURCE.replace("\\", "/")
    catalog = entries(raw)
    table = catalog[path, REQUEST_TYPE][1]
    rows = request_rows(table)
    if set(rows) != set(range(86)):
        raise ValueError("Expected the 86-request Charge Blade bank before feedback aliases")
    sweep, sweep_count = sound_range(0, SWAP_SWEEP)
    accent, accent_count = sound_range(0, SWAP_ACCENT)
    if (sweep, sweep_count, accent, accent_count) != (44, 4, 48, 3):
        raise ValueError("The scroll feedback variant layout changed")
    native = gu_reference_waves(GU, {69: "gaxe_prop"})[69][0]
    layout = requests()
    wave_path = path.rsplit("/", 1)[0] + "/wav/w"

    def signal(i):
        dry, = struct.unpack_from("<f", table, rows[i] + 36)
        return samples(catalog[wave_path + str(layout[i][2]), WAVE_TYPE][1]) * linear(dry)

    sweeps = [signal(i) for i in range(sweep, sweep + sweep_count)]
    accents = [signal(i) for i in range(accent, accent + accent_count)]
    # Only the native entry sound plays before the Redirection window closes.
    # Bound both that overlap and the sweep/return pair on a regular swap.
    sweep_gain, accent_gain = 1., 3.5
    for _ in range(8):
        audio = [native, *(wave * linear(sweep_gain) for wave in sweeps),
                 *(wave * linear(accent_gain) for wave in accents)]
        cue_cases = {contact: {(0, 0, 1), (contact * RATE // 60, 1 + sweep_count, accent_count)}
                     for contact in range(17)}
        for finish in (40, 42):
            cue_cases[finish] = {(0, 0, 1), (17 * RATE // 60, 1, sweep_count),
                                 (finish * RATE // 60, 1 + sweep_count, accent_count)}
        if composite_peak(audio, cue_cases)[0] <= -.5:
            break
        accent_gain -= .5
    else:
        raise ValueError("Scroll cue overlap exceeds the dry peak ceiling")
    print(f"Scoped feedback: CPP +2.0 dB, scroll sweep +{sweep_gain:g} dB, accent +{accent_gain:g} dB")
    return append_requests(raw, [(17, 2.), *((i, sweep_gain) for i in range(sweep, sweep + sweep_count)),
                                 *((i, accent_gain) for i in range(accent, accent + accent_count))])


def add_vent_requests(raw, timeline_rows=None):
    """Give the selected pressure beat its own gain while reusing the shield WEM."""
    catalog = entries(raw)
    path = RESOURCE.replace("\\", "/")
    key = path, REQUEST_TYPE
    flags, table = catalog[key]
    rows = request_rows(table)
    layout = requests()
    count = len(layout) + 1
    directory = 52 + 132 * count
    if set(rows) != set(range(count)) or struct.unpack_from("<I", table, 32)[0] != directory:
        raise ValueError("Expected the calibrated source bank ending in the shield stop command")
    stock = gu_reference_waves(GU, {VENT_SOUND: "gaxe_air", 63: "gaxe_relord"})
    native_rms = short_rms(stock[VENT_SOUND][0])
    signals = []
    wave_path = path.rsplit("/", 1)[0] + "/wav/w"
    for i, (_, _, wem) in enumerate(layout):
        dry, = struct.unpack_from("<f", table, rows[i] + 36)
        signals.append(samples(catalog[wave_path + str(wem), WAVE_TYPE][1]) * linear(dry))
    first = [sound_range(0, event)[0] for event in VENT_EVENTS]
    gains = [max(0., min(native_rms - .5 - short_rms(signals[i]), -8. - peak(signals[i]))) for i in first]
    all_cues, vent_cues = defaultdict(set), defaultdict(set)
    if timeline_rows is None:
        timeline_rows = tuple(feedback_timeline(timeline()))
    for slot, frame, kind, fallback, _, _, event, _ in timeline_rows:
        if kind != WEAPON or event == "-":
            continue
        start, variants = sound_range(slot, int(event))
        offset = round(frame * RATE / 60)
        all_cues[slot].add((offset, start, variants))
        if fallback == VENT_SOUND and start in first:
            vent_cues[slot].add((offset, start, variants))
    shipped = [*signals, np.zeros(1), *(signals[i] for i in first), stock[63][0]]
    all_cues[246].add((round(10 * RATE / 60), count + len(first), 1))
    # Compare each affected slot independently with the unboosted cue mix.
    # Keep the existing transient if a particular slot already peaks above the ceiling.
    remapped = {
        slot: (all_cues[slot] - cues) |
        {(offset, count + first.index(start), length) for offset, start, length in cues}
        for slot, cues in vent_cues.items()
    }
    ceilings = {slot: max(-.5, composite_peak(shipped, {slot: all_cues[slot]})[0]) for slot in remapped}
    low, high = 0., 1.
    for _ in range(12):
        ratio = (low + high) / 2
        candidate = [*shipped]
        for index, original in enumerate(first):
            candidate[count + index] = signals[original] * linear(gains[index] * ratio)
        if all(composite_peak(candidate, {slot: cues})[0] <= ceilings[slot] + .0001
               for slot, cues in remapped.items()):
            low = ratio
        else:
            high = ratio
    report = []
    aliases = []
    for index, original in enumerate(first):
        alias = count + index
        gain = gains[index] * low
        aliases.append((original, gain))
        event, _, wem = layout[original]
        before = short_rms(signals[original])
        report.append((alias, event, wem, "gaxe_air", native_rms, before, gain, before + gain,
                       peak(signals[original]) + gain))
    return append_requests(raw, aliases), report


def calibrate(raw):
    catalog = entries(raw)
    path = RESOURCE.replace("\\", "/")
    key = path, REQUEST_TYPE
    flags, table = catalog[key]
    layout = requests()
    first_stop = len(layout)
    rows = request_rows(table)
    if set(rows) != set(range(first_stop + 1)) or table[rows[first_stop] + 8] != 2:
        raise ValueError("Expected the complete source bank and its scoped stop command")

    references = gu_reference_waves(GU, {**NATIVE_VOICES, READY_FLASH_SOUND: "gaxe_fx"})
    roles = {event: gu for event, gu in SOUNDS.values()}
    roles.update({SHIELD_EVENTS[1854049278]: 69, SHIELD_EVENTS[1170376561]: 69, SHIELD_EVENTS[LOOP_TRIGGER]: 69})
    roles.update({SWAP_SWEEP: 65, SWAP_ACCENT: 76})
    body_margin = {65: 0.5, 69: 2.0, 74: 1.0, 76: 1.0, 79: 2.5}
    event_rows = defaultdict(list)
    signals = []
    for request, (event, _, wem) in enumerate(layout):
        row = rows[request]
        gain, = struct.unpack_from("<f", table, row + 36)
        signals.append(samples(catalog[f"{path.rsplit('/', 1)[0]}/wav/w{wem}", WAVE_TYPE][1]) * linear(gain))
        event_rows[event].append(request)

    boosts = [0.] * first_stop
    priorities = []
    for event, _, _ in layout:
        role = roles.get(event, 79)
        priorities.append(role)
    for event, indices in event_rows.items():
        role = priorities[indices[0]]
        stock = references[role][0]
        body = sorted(short_rms(signals[i]) for i in indices)
        center = (body[(len(body)-1)//2] + body[len(body)//2]) / 2
        desired = short_rms(stock) - body_margin[role] - center
        peak_limit = -2.5 if role == 65 else peak(stock) + 1.5
        for i in indices:
            peak_room = peak_limit - peak(signals[i])
            boosts[i] = max(0., min(desired, peak_room))

    slots = defaultdict(set)
    timeline_rows = tuple(feedback_timeline(timeline(include_slam=False, include_sword_ready=False)))
    for slot, frame, kind, fallback, _, _, event, _ in timeline_rows:
        if kind != WEAPON:
            continue
        first, count = sound_range(slot, int(event)) if event != "-" else (first_stop, 1)
        if not count or (event == "-" and fallback != READY_FLASH_SOUND):
            raise ValueError(f"Missing measured voice in slot {slot}")
        slots[slot].add((round(frame * RATE / 60), first, count))
    for slot in (25, 31):
        slots[slot].add((0, *sound_range(slot, SWAP_ACCENT)))
    loop_index, _ = sound_range(0, SHIELD_EVENTS[LOOP_TRIGGER])
    loop_spans = []
    for slot, start, _, _, end in shield_sound_keys():
        if end is not None:
            slots[slot].add((round(start * RATE / 60), first_stop + 1 + len(loop_spans), 1))
            loop_spans.append(round((end - start) * RATE / 60))

    def scaled():
        waves = [wave * linear(gain) for wave, gain in zip(signals, boosts, strict=True)]
        return [*waves, references[READY_FLASH_SOUND][0], *(waves[loop_index][:span] for span in loop_spans)]

    # A rare overlap in one action should not lower every unrelated request.
    # Trim only the extra gain of voices in the offending action.
    ceiling = -0.5
    for _ in range(len(slots)):
        waves = scaled()
        loudest, slot = composite_peak(waves, slots)
        if loudest <= ceiling + 0.0001:
            break
        cues = sorted(slots[slot])
        length = max(start + max(map(len, waves[first:first+count])) for start, first, count in cues)
        envelopes = np.zeros((2, length))
        contributions = []
        for start, first, count in cues:
            alternatives = waves[first:first+count]
            variants = np.zeros((count, max(map(len, alternatives))))
            for i, voice in enumerate(alternatives):
                variants[i, :len(voice)] = voice
            envelope = np.stack((variants.max(axis=0), -variants.min(axis=0)))
            envelopes[:, start:start+envelope.shape[1]] += envelope
            contributions.append((start, first, variants))
        side, frame = np.unravel_index(envelopes.argmax(), envelopes.shape)
        reduction = envelopes[side, frame] - linear(ceiling)
        present = defaultdict(float)
        for start, first, variants in contributions:
            if first == first_stop or not 0 <= frame-start < variants.shape[1]:
                continue
            values = variants[:, frame-start] if side == 0 else -variants[:, frame-start]
            variant = int(values.argmax())
            if values[variant] > 0.:
                present[first + variant if first < first_stop else loop_index] += values[variant]
        # Lower background transients at the actual overlapping sample first.
        priority = {69: 0, 79: 0, 74: 1, 76: 1, 65: 2}
        for i, amplitude in sorted(present.items(), key=lambda item: (priority[priorities[item[0]]], -item[1])):
            if boosts[i] <= 0.:
                continue
            trim = -20 * np.log10(max(.01, 1. - reduction/amplitude))
            boosts[i] = max(0., boosts[i] - max(.1, trim))
            break
        else:
            raise ValueError(f"No adjustable voice at the mix peak in slot {slot}")
    else:
        raise ValueError("Unable to bound the authored cue overlaps")

    updated = bytearray(table)
    report = []
    for request, ((event, _, wem), signal) in enumerate(zip(layout, signals, strict=True)):
        gain = boosts[request]
        offset = rows[request] + 36
        dry, auxiliary = struct.unpack_from("<2f", table, offset)
        struct.pack_into("<2f", updated, offset, dry + gain, auxiliary + gain)
        if request == loop_index:
            struct.pack_into("<2f", updated, rows[first_stop] + 36, dry + gain, auxiliary + gain)
        role = priorities[request]
        report.append((request, event, wem, NATIVE_VOICES[role], short_rms(references[role][0]),
                       short_rms(signal), gain, short_rms(signal) + gain, peak(signal) + gain))
    catalog[key] = (flags, updated)
    result = repack(raw, catalog)
    rebuilt = entries(result)
    if set(rebuilt) != set(catalog) or any(rebuilt[k][1] != v[1] for k, v in catalog.items()):
        raise ValueError("Calibrated ARC does not match the original members and new request table")
    print(f"{len(slots)} sounding slots; maximum nominal-pitch overlap {loudest:.2f} dBFS in slot {slot}")
    result, vents = add_vent_requests(result, timeline_rows)
    # Retain the two vent-alias gains from the mix used to build v0.9.
    scoped = entries(result)
    request_flags, raw_table = scoped[key]
    table = bytearray(raw_table)
    alias_rows = request_rows(table)
    for ident, dry in ((84, 2.537137508392334), (85, 3.412339687347412)):
        struct.pack_into("<2f", table, alias_rows[ident] + 36, dry, dry - 6.)
    scoped[key] = request_flags, bytes(table)
    result = repack(result, scoped)
    with tempfile.TemporaryDirectory(prefix="rise_cb_feedback_") as scratch:
        result = focus_feedback(add_confirmation_requests(result), Path(scratch), timeline_rows)
        result = update_requested_levels(result, Path(scratch), installed=True)
    return add_saw_rotation_request(add_sword_ready_requests(result)), report + vents


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bank", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--report", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--feedback-only", action="store_true", help="tune an existing 94-request calibrated bank")
    mode.add_argument("--installed-cues", action="store_true", help="apply the three latest cue levels to the original 97-request bank")
    mode.add_argument("--sword-ready", action="store_true", help="append long-A charge gains to an updated 97-request bank")
    mode.add_argument("--saw-gain", action="store_true", help="add the scoped +30%% chainsaw loop request to the 99-request bank")
    args = parser.parse_args()
    if args.saw_gain:
        args.output.write_bytes(add_saw_rotation_request(args.bank.read_bytes()))
        return
    if args.sword_ready:
        args.output.write_bytes(add_sword_ready_requests(args.bank.read_bytes()))
        return
    if args.feedback_only or args.installed_cues:
        with tempfile.TemporaryDirectory(prefix="rise_cb_feedback_") as scratch:
            raw = args.bank.read_bytes()
            if args.feedback_only:
                raw = focus_feedback(raw, Path(scratch))
            raw = update_requested_levels(raw, Path(scratch), installed=args.installed_cues)
            args.output.write_bytes(add_saw_rotation_request(add_sword_ready_requests(raw)))
        return
    if args.report is None:
        parser.error("--report is required when performing a full calibration")
    raw, report = calibrate(args.bank.read_bytes())
    args.output.write_bytes(raw)
    with args.report.open("w", encoding="utf-8-sig", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("request", "Wwise_event", "WEM", "GU_reference", "GU_RMS80_dBFS", "before_RMS80_dBFS",
                         "added_gain_dB", "after_RMS80_dBFS", "after_peak_dBFS"))
        writer.writerows(tuple(f"{x:.2f}" if isinstance(x, float) else x for x in row) for row in report)


if __name__ == "__main__":
    main()
