"""Add the Kamura charge cue from the owner's Switch dump."""
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

from build_local_rise_audio import DUMP, bank_media
from build_weapon_audio import sound_range
from calibrate_gu_sound import append_requests
from feedback_sounds import KAMURA_CHARGE_REQUEST, SWORD_READY_EVENT
from shield_sound import SHIELD_EVENTS
from stage_cb_audio_balance import (
    BANK_TYPE, REQUEST_TYPE, RESOURCE, WAVE_TYPE, entries, peak, request_rows, samples, short_rms,
)
from stage_cb_kamura_swings import MEDIA
from stage_cb_source_audio import WWISER, fields, hierarchy, parse_bank, playable_nodes, read_dump
from stage_cb_steam_b import pressure_mix, sound_voices
from stage_rise_audio import encode
from stage_world_style_visuals import pack

EVENTS = "sound/wwise/pl_wp_c_axe_com.bnk.2.nsw"
INIT = "sound/wwise/init.bnk.2.nsw"
KAMURA_BRANCH = 2033159194
KAMURA_CHARGE_WEM = 452256566


def charge_wem(scratch, *, mix=False):
    assets = read_dump(DUMP, (EVENTS, MEDIA, INIT) if mix else (EVENTS, MEDIA))
    graph = parse_bank(assets[EVENTS], "kamura_charge", scratch, WWISER)
    action, = fields(graph[SWORD_READY_EVENT], "ulActionID")
    switch, = fields(graph[action], "idExt")
    package, = (
        node for node in graph[switch].iter("object")
        if node.get("name") == "CAkSwitchPackage" and fields(node, "ulSwitchID") == [KAMURA_BRANCH]
    )
    sound, = fields(package, "NodeID")
    leaf, = playable_nodes(graph, sound)
    source, = fields(graph[leaf], "sourceID")
    if source != KAMURA_CHARGE_WEM:
        raise ValueError("The Kamura charge leaf changed")
    wem = bank_media(assets[MEDIA])[source]
    if mix:
        init = parse_bank(assets[INIT], "kamura_init", scratch, WWISER)
        return wem, hierarchy(graph, init, leaf)
    return wem


def stage_kamura_charge(archive: Path):
    raw = archive.read_bytes()
    path = RESOURCE.replace("\\", "/")
    bank_key, table_key = (path, BANK_TYPE), (path, REQUEST_TYPE)
    catalog = entries(raw)
    bank_flags, bank = catalog[bank_key]
    old_table = catalog[table_key][1]
    rows = request_rows(old_table)
    if set(rows) != set(range(KAMURA_CHARGE_REQUEST)):
        raise ValueError("Expected the 102-request Charge Blade bank")
    voices = sound_voices(bank)
    source_request, _ = sound_range(0, SWORD_READY_EVENT)
    old_key, parameters = voices[old_table[rows[source_request] + 2]]
    wave_flags, template = catalog[old_key]
    with TemporaryDirectory(prefix="rise_cb_kamura_charge_") as directory:
        scratch = Path(directory)
        wem = charge_wem(scratch)
        first_pass = encode(wem, template[:0x78], 0., scratch, KAMURA_CHARGE_WEM)
        signal = samples(first_pass)
        gain = min(-21. - short_rms(signal), -10.5 - peak(signal))
        wave = encode(wem, template[:0x78], gain, scratch, KAMURA_CHARGE_WEM)
        decoded = samples(wave)
        if len(decoded) != len(signal) or peak(decoded) > -10.:
            raise ValueError("Kamura charge changed duration or exceeded its peak ceiling")

    # The original bank's playable range ends at 127. Note 31 is the
    # existing GP voice, so place the new charge voice just below it.
    note = 30
    if note in voices:
        raise ValueError("Kamura charge note is already reserved in the base bank")
    wave_name = path.rsplit("/", 1)[0] + f"/wav/w{KAMURA_CHARGE_WEM}"
    voice = bytearray(parameters)
    voice[71:74] = bytes([note] * 3)
    descriptor = wave_name.replace("/", "\\").encode("ascii") + b"\0" + struct.pack("<I", WAVE_TYPE) + voice
    bank = bytearray(bank[:32] + descriptor + bank[32:])
    struct.pack_into("<I", bank, 12, len(voices) + 1)
    struct.pack_into("<H", bank, 22, 0x800 + 2 * (len(voices) + 1))

    appended = entries(append_requests(raw, [(source_request, 0.)]))
    table_flags, table = appended[table_key]
    table = bytearray(table)
    row = request_rows(table)[KAMURA_CHARGE_REQUEST]
    table[row + 2] = note
    struct.pack_into("<H", table, row + 14, 0x500 + KAMURA_CHARGE_REQUEST)
    struct.pack_into("<2f", table, row + 36, 0., -6.)
    catalog[bank_key] = ((bank_flags & 0xe0000000) | len(bank), bytes(bank))
    catalog[table_key] = (table_flags, bytes(table))
    catalog[wave_name, WAVE_TYPE] = ((wave_flags & 0xe0000000) | len(wave), wave)

    pressure_request, _ = sound_range(0, SHIELD_EVENTS[1170376561])
    pressure_wave, _ = voices[table[rows[pressure_request] + 2]]
    pressure_mix(catalog, bank, table, catalog[pressure_wave][1], pressure_request)
    result = bytearray(pack(catalog))
    for index in range(len(catalog) - 1):
        start = 12 + 80 * index
        result[start:start + 64] = raw[start:start + 64]
    start = 12 + 80 * (len(catalog) - 1)
    result[start:start + 64] = wave_name.replace("/", "\\").encode("ascii").ljust(64, b"\0")
    if entries(result) != catalog:
        raise ValueError("The local Kamura bank did not round trip")
    archive.write_bytes(result)
    print(f"Kamura charge {KAMURA_CHARGE_WEM}: {len(decoded)} samples, {short_rms(decoded):.2f} dBFS RMS80")
