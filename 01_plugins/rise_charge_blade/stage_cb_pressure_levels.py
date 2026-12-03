"""Raise the two scoped Charge Blade pressure cues from the 101-request bank."""
import argparse
from math import log10
from pathlib import Path
import struct

from build_local_rise_audio import read_entries, unpack_one
from build_weapon_audio import GP_VENT_SOUND, WEAPON, feedback_timeline, sound_range, timeline
from calibrate_gu_sound import append_requests
from feedback_sounds import STEAM_B_REQUEST
from stage_cb_audio_balance import (
    BANK_TYPE, GU, NATIVE_BANK, RATE, REQUEST_TYPE, RESOURCE, WAVE_TYPE,
    composite_peak, entries, gu_reference_waves, linear, np, peak, request_rows, samples, short_rms,
)
from stage_cb_steam_b import WEM, pressure_mix, sound_voices
from stage_world_style_visuals import pack


GP_MORPH_REQUEST = 101
GAIN = 1.40
GAIN_DB = 20 * log10(GAIN)
# These beats mirror morph_gp_sound_due. The group's guard-window check still
# decides whether the cue plays in game and suppresses the authored shield hiss.
MORPH_BEATS = {17: 2, 18: 22, 71: 7, 72: 2, 208: 48, 225: 28, 227: 15}


def stock_gp():
    raw, _, members = read_entries(GU / "nativeNX/arc/weapon/w14/snd/mat.arc")
    bank_key = NATIVE_BANK, BANK_TYPE
    request_key = NATIVE_BANK, REQUEST_TYPE
    wave_key = r"sound\se\pl\wp\gaxe\com\wav\gaxe_spark", WAVE_TYPE
    keys = bank_key, request_key, wave_key
    data = {(entry["name"], entry["hash"]): unpack_one(raw, entry)[0]
            for entry in members if (entry["name"], entry["hash"]) in keys}
    bank, table, wave = (data[k] for k in keys)
    offset = request_rows(table)[GP_VENT_SOUND]
    row = table[offset:offset + 132]
    prefix = wave_key[0].encode("ascii") + b"\0" + struct.pack("<I", WAVE_TYPE)
    start = bank.index(prefix) + len(prefix)
    voice = bank[start:start + 76]
    if row[8] != 1 or row[3] != 127 or voice[71:74] != bytes([row[2]] * 3):
        raise ValueError("Unexpected stock guard-point request or instrument")
    reference, dry, native_gain = gu_reference_waves(GU, {GP_VENT_SOUND: "gaxe_spark"})[GP_VENT_SOUND]
    # Keep the native wave, instrument volume, pitch and request spatial parameters.
    # The private bank has unity group gain, so carry the stock group gain into SRQR.
    instrument = voice[5] / 127
    new_dry = dry + 20 * log10(native_gain / instrument) + GAIN_DB
    if not np.allclose(samples(wave) * instrument * linear(new_dry), reference * GAIN):
        raise ValueError("The private guard-point cue does not preserve its stock gain chain")
    return wave, voice, row, new_dry, reference


def morph_mix(catalog, bank, table):
    """Check the boosted guard-point cue with the body and equipment variants."""
    rows, voices = request_rows(table), sound_voices(bank)
    signals = [np.zeros(1)] * len(rows)
    slot_events = {slot: set() for slot in MORPH_BEATS}
    def add(slot, frame, first, count):
        if not count:
            return
        slot_events[slot].add((round(frame * RATE / 60), first, count))
        for ident in range(first, first + count):
            if len(signals[ident]) > 1:
                continue
            offset = rows[ident]
            path, params = voices[table[offset + 2]]
            dry, = struct.unpack_from("<f", table, offset + 36)
            signals[ident] = samples(catalog[path][1]) * (params[5] / 127 * linear(dry))

    for slot, frame in MORPH_BEATS.items():
        add(slot, frame, GP_MORPH_REQUEST, 1)
    for slot, frame, kind, gu, _, key, event, _ in feedback_timeline(timeline()):
        if slot in slot_events and kind == WEAPON and event != "-":
            if key == "1170376561" and frame == MORPH_BEATS[slot]:
                continue
            add(slot, frame, *sound_range(slot, int(event)))
    maximum, slot = composite_peak(signals, slot_events)
    if maximum >= 0.:
        raise ValueError(f"Guard point can clip at slot {slot}: {maximum:.2f} dBFS")
    print(f"Guard point nominal dry overlap, slot {slot}: {maximum:.2f} dBFS peak")


def raise_pressure_levels(raw):
    catalog = entries(raw)
    path = RESOURCE.replace("\\", "/")
    bank_key, request_key = (path, BANK_TYPE), (path, REQUEST_TYPE)
    bank_flags, bank = catalog[bank_key]
    _, old_table = catalog[request_key]
    rows = request_rows(old_table)
    if set(rows) != set(range(GP_MORPH_REQUEST)):
        raise ValueError("Expected the 101-request bank with selected Steam B")
    voices = sound_voices(bank)
    steam_row = rows[STEAM_B_REQUEST]
    steam_wave, steam_voice = voices[old_table[steam_row + 2]]
    if not steam_wave[0].endswith(f"/wav/w{WEM}") or steam_voice[5] != 127:
        raise ValueError("Unexpected Steam B instrument")
    if set(voices) != set(range(32, 128)) or struct.unpack_from("<f", bank, len(bank) - 8)[0] != 1.:
        raise ValueError("Expected the private instruments at notes 32–127 and unity bank gain")

    wave, voice, gp_row, new_dry, reference = stock_gp()
    note = min(voices) - 1
    wave_name = path.rsplit("/", 1)[0] + "/wav/gaxe_spark_gp"
    wave_key = wave_name, WAVE_TYPE
    new_voice = bytearray(voice)
    new_voice[71:74] = bytes([note] * 3)
    descriptor = wave_name.replace("/", "\\").encode("ascii") + b"\0" + struct.pack("<I", WAVE_TYPE) + new_voice
    bank_data = bytearray(bank[:32] + descriptor + bank[32:])
    count = len(voices) + 1
    struct.pack_into("<I", bank_data, 12, count)
    struct.pack_into("<H", bank_data, 22, 0x800 + 2 * count)

    append_catalog = entries(append_requests(raw, [(STEAM_B_REQUEST, 0.)]))
    request_flags, appended = append_catalog[request_key]
    request_data = bytearray(appended)
    dry, auxiliary = struct.unpack_from("<2f", old_table, steam_row + 36)
    struct.pack_into("<2f", request_data, steam_row + 36, dry + GAIN_DB, auxiliary + GAIN_DB)
    new_row = request_rows(appended)[GP_MORPH_REQUEST]
    request_data[new_row:new_row + 132] = gp_row
    struct.pack_into("<HB", request_data, new_row, GP_MORPH_REQUEST, note)
    struct.pack_into("<H", request_data, new_row + 14, 0x500 + GP_MORPH_REQUEST)
    struct.pack_into("<2f", request_data, new_row + 36, new_dry, new_dry)
    if (request_data[52:steam_row + 36] != old_table[52:steam_row + 36] or
            request_data[steam_row + 44:new_row] != old_table[steam_row + 44:52 + 132 * len(rows)]):
        raise ValueError("An unrelated Charge Blade sound request changed")

    pressure_mix(catalog, bank_data, request_data, catalog[steam_wave][1])
    old_names = {key: raw[12 + 80 * i:76 + 80 * i] for i, key in enumerate(catalog)}
    wave_flags = catalog[steam_wave][0]
    del catalog[bank_key], catalog[request_key]
    catalog[wave_key] = (wave_flags & 0xe0000000) | len(wave), wave
    catalog[bank_key] = (bank_flags & 0xe0000000) | len(bank_data), bytes(bank_data)
    catalog[request_key] = request_flags, bytes(request_data)
    morph_mix(catalog, bank_data, request_data)

    result = bytearray(pack({(name.replace("/", "\\"), kind): payload for (name, kind), payload in catalog.items()}))
    for i, key in enumerate(catalog):
        if key in old_names:
            at = 12 + 80 * i
            result[at:at + 64] = old_names[key]
    if entries(result) != catalog:
        raise ValueError("Pressure feedback ARC did not round trip")
    steam_signal = samples(catalog[steam_wave][1]) * linear(dry)
    for label, signal in (("Steam B", steam_signal), ("Stock GP", reference)):
        print(f"{label}: {short_rms(signal):.2f} → {short_rms(signal * GAIN):.2f} dBFS RMS80 "
              f"(+{GAIN_DB:.4f} dB, {peak(signal * GAIN):.2f} dBFS peak)")
    return bytes(result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bank", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_bytes(raise_pressure_levels(args.bank.read_bytes()))
