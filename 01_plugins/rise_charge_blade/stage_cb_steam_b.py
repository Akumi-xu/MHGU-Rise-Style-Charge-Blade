"""Append the selected Sunbreak shield hiss to the local Charge Blade bank."""
import argparse
from pathlib import Path
import struct
import tempfile

from build_local_rise_audio import bank_media
from build_weapon_audio import GP_VENT_SOUND, VENT_BEATS, WEAPON, feedback_timeline, sound_range, timeline
from calibrate_gu_sound import append_requests, match_scoped_level
from feedback_sounds import STEAM_B_REQUEST
from stage_cb_audio_balance import (
    BANK_TYPE, GU, RATE, REQUEST_TYPE, RESOURCE, WAVE_TYPE, composite_peak, entries,
    gu_reference_waves, linear, np, peak, request_rows, samples, short_rms,
)
from stage_cb_source_audio import RISE_PAK, read_dump
from stage_rise_audio import encode, gu_templates
from stage_world_style_visuals import pack


MEDIA = "sound/wwise/pl_wp_c_axe_epv_madia.bnk.2.nsw"
WEM = 398367885
OLD_STEAM_REQUEST = 85
PEAK_CEILING = -5.


def sound_voices(bank):
    _, _, _, count, _ = struct.unpack_from("<4s4I", bank)
    if struct.unpack_from("<4s4IHHII", bank) != (b"SBKR", 4, 1, count, 1, 0, 0x800 + 2 * count, 0, 0):
        raise ValueError("Unexpected Charge Blade sound bank header")
    voices = {}
    offset = 32
    for _ in range(count):
        end = bank.index(b"\0", offset)
        path = bank[offset:end].decode("ascii").replace("\\", "/")
        kind, = struct.unpack_from("<I", bank, end + 1)
        params = bank[end + 5:end + 81]
        note = params[71]
        if kind != WAVE_TYPE or note in voices or params[71:74] != bytes([note] * 3):
            raise ValueError("Unexpected assigned Charge Blade voice")
        voices[note] = (path, kind), params
        offset = end + 81
    if len(bank) != offset + 8:
        raise ValueError("Unexpected Charge Blade sound bank tail")
    return voices


def pressure_mix(catalog, bank, table, new_wave, pressure_request=STEAM_B_REQUEST):
    """Check the two affected dry mixes across their authored sound variants."""
    rows = request_rows(table)
    voices = sound_voices(bank)
    gain, = struct.unpack_from("<f", bank, len(bank) - 8)
    signals = [np.zeros(1)] * len(rows)
    slots = {slot: set() for slot, _, _ in VENT_BEATS}
    pressure_seen = set()
    for slot, frame, kind, _, _, key, event, _ in feedback_timeline(timeline()):
        if slot not in slots or kind != WEAPON:
            continue
        beat = slot, frame, int(key) if key.isdigit() else None
        if beat in VENT_BEATS:
            pressure_seen.add(beat)
            first, count = pressure_request, 1
        else:
            first, count = sound_range(slot, int(event)) if event != "-" else (0, 0)
        if not count:
            continue
        slots[slot].add((round(frame * RATE / 60), first, count))
        for ident in range(first, first + count):
            offset = rows[ident]
            path, params = voices[table[offset + 2]]
            dry, = struct.unpack_from("<f", table, offset + 36)
            wave = new_wave if ident == pressure_request else catalog[path][1]
            signals[ident] = samples(wave) * (gain * params[5] / 127 * linear(dry))
    if pressure_seen != VENT_BEATS:
        raise ValueError("Expected both scoped discharge/timeout steam cues")
    for slot, cues in slots.items():
        maximum, _ = composite_peak(signals, {slot: cues})
        if maximum > -.5:
            raise ValueError(f"Steam B exceeds the dry mix ceiling at slot {slot}: {maximum:.2f} dBFS")
        print(f"Pressure request {pressure_request} nominal dry overlap, slot {slot}: {maximum:.2f} dBFS peak")


def add_steam_b_request(raw):
    catalog = entries(raw)
    path = RESOURCE.replace("\\", "/")
    bank_key, request_key = (path, BANK_TYPE), (path, REQUEST_TYPE)
    bank_flags, bank = catalog[bank_key]
    _, table = catalog[request_key]
    rows = request_rows(table)
    if set(rows) != set(range(STEAM_B_REQUEST)):
        raise ValueError("Steam B needs the 100-request bank with the chainsaw adjustment")
    voices = sound_voices(bank)
    source = rows[OLD_STEAM_REQUEST]
    old_wave, params = voices[table[source + 2]]
    if table[source + 8] != 1 or not old_wave[0].endswith("/wav/feedback85"):
        raise ValueError("Unexpected existing steam sample")
    note = max(voices) + 1
    bank_gain, = struct.unpack_from("<f", bank, len(bank) - 8)
    if note > 127 or bank_gain != 1. or params[5] != 127:
        raise ValueError("Expected a free note and unity gain on the private steam voice")
    wave_path = path.rsplit("/", 1)[0] + f"/wav/w{WEM}"
    wave_key = wave_path, WAVE_TYPE
    if wave_key in catalog:
        raise ValueError("Steam B already exists in this bank")
    blobs = read_dump(RISE_PAK.parent, (MEDIA,))
    wem = bank_media(blobs[MEDIA])[WEM]
    reference, _, _ = gu_reference_waves(GU, {GP_VENT_SOUND: "gaxe_spark"})[GP_VENT_SOUND]
    target = short_rms(reference)
    header, _, _, _ = gu_templates(GU)
    with tempfile.TemporaryDirectory(prefix="rise_cb_steam_b_") as directory:
        scratch = Path(directory)
        original = encode(wem, header, 0, scratch, WEM)
        previous = samples(original)
        wave, decoded, dry = match_scoped_level(original, previous, target, PEAK_CEILING, scratch)
    if abs(short_rms(decoded) - target) > .05 or peak(decoded) > PEAK_CEILING:
        raise ValueError("Steam B failed its calibrated loudness or peak")
    print(f"Steam B WEM {WEM}: {short_rms(previous):.2f} → {short_rms(decoded):.2f} dBFS RMS80 "
          f"(GU reference {target:.2f}), {peak(decoded):.2f} dBFS peak, {len(decoded)} samples")

    # Keep all existing instrument descriptors and request records verbatim.
    voice = bytearray(params)
    voice[71:74] = bytes([note] * 3)
    wave_name = wave_path.replace("/", "\\").encode("ascii")
    bank_data = bytearray(bank[:-8] + wave_name + b"\0" + struct.pack("<I", WAVE_TYPE) + voice + bank[-8:])
    struct.pack_into("<I", bank_data, 12, len(voices) + 1)
    struct.pack_into("<H", bank_data, 22, 0x800 + 2 * (len(voices) + 1))
    previous_dry, auxiliary = struct.unpack_from("<2f", table, source + 36)
    with_new_row = entries(append_requests(raw, [(OLD_STEAM_REQUEST, dry - previous_dry)]))
    request_flags, new_table = with_new_row[request_key]
    request_data = bytearray(new_table)
    new_row = request_rows(new_table)[STEAM_B_REQUEST]
    request_data[new_row + 2] = note
    # The new sample owns its concurrency group. Preserve the old dry/aux difference.
    struct.pack_into("<h", request_data, new_row + 14, 0x500 + STEAM_B_REQUEST)
    struct.pack_into("<2f", request_data, new_row + 36, dry, dry + auxiliary - previous_dry)
    if request_data[52:new_row] != table[52:52 + 132 * len(rows)]:
        raise ValueError("A pre-existing Charge Blade sound request changed")
    pressure_mix(catalog, bank_data, request_data, wave)

    # ARC registers wave dependencies ahead of the bank and request table.
    old_names = {key: raw[12 + 80 * i:76 + 80 * i] for i, key in enumerate(catalog)}
    bank_data, request_data = bytes(bank_data), bytes(request_data)
    wave_flags = catalog[old_wave][0]
    del catalog[bank_key], catalog[request_key]
    catalog[wave_key] = (wave_flags & 0xe0000000) | len(wave), wave
    catalog[bank_key] = (bank_flags & 0xe0000000) | len(bank_data), bank_data
    catalog[request_key] = request_flags, request_data
    result = bytearray(pack({(name.replace("/", "\\"), kind): value for (name, kind), value in catalog.items()}))
    for i, key in enumerate(catalog):
        if key in old_names:
            at = 12 + 80 * i
            result[at:at + 64] = old_names[key]
    if entries(result) != catalog:
        raise ValueError("Steam B ARC did not round trip")
    return bytes(result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bank", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(add_steam_b_request(args.bank.read_bytes()))
