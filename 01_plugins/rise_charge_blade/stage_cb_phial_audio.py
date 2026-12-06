"""Convert the original SAED, attached phial and Firing Pin sounds for GU."""
import csv
import struct
from pathlib import Path
from tempfile import TemporaryDirectory

from build_local_rise_audio import DUMP, GU, bank_media, write_audio
from calibrate_gu_sound import append_requests
from stage_cb_audio_balance import (
    BANK_TYPE, REQUEST_TYPE, WAVE_TYPE, entries, native_loop_wave, peak, repack, request_rows, samples, short_rms,
)
from stage_cb_source_audio import WWISER, fields, hierarchy, loop_bounds, parameters, parse_bank, playable_nodes, read_dump
from stage_cb_steam_b import sound_voices
from file_handlers.wel.wel_file import WELFile

TRIGGER = 367248407
AIRDASH_TRIGGER = 73165291
PIN_BURST_TRIGGER = 2500588595
PRESSURE_BURST_TRIGGER = 1529715446
EVENT = 1334393133
WEM = 104656470
RESOURCE = r"sound\se\forge\rise_cb_phial\snd_phial"
WEL = "sound/asset/pl/pl_wp/c_axe/eventlist/pl_wp_c_axe_epvsp.wel.11"
DEFINITION = "sound/wwise/pl_wp_c_axe_com.bnk.2.nsw"
MEDIA = "sound/wwise/pl_wp_c_axe_epv_madia.bnk.2.nsw"
INIT = "sound/wwise/init.bnk.2.nsw"
PIN_MEDIA = "sound/wwise/pl_wp_c_axe_epv_khk_media.bnk.2.nsw"
PIN_PLAY, PIN_STOP, PIN_WEM = 2347044534, 4030095008, 812083287
PIN_TRIGGERS = {3951727903: PIN_PLAY, 888212040: PIN_PLAY, 4284927892: PIN_STOP, 2541752427: PIN_STOP}
PIN_LOOP = (52080, 124240)
ATTACHED_PHIAL_RESOURCE = r"sound\se\forge\rise_cb_attached_phial\snd_phial"
ATTACHED_PHIAL_EVENTS = {
    398720999: ((4114799792,), (1073469225, 624037985, 184835361, 804354443)),
    3721944579: ((2403298993, PIN_BURST_TRIGGER, PRESSURE_BURST_TRIGGER), (655787764, 235584296)),
}


def stage_attached_phial_audio(output, report, work, graph, init, media, offset):
    by_event, records = {}, []
    for event, (triggers, expected) in ATTACHED_PHIAL_EVENTS.items():
        action, = fields(graph[event], "ulActionID")
        root, = fields(graph[action], "idExt")
        group = graph[root]
        if (graph[action].get("name") != "CAkActionPlay" or group.get("name") != "CAkRanSeqCntr" or
                any(fields(group, key) != [value] for key, value in (
                    ("eMode", 0), ("eRandomMode", 0), ("bIsContinuous", 0),
                    ("wAvoidRepeatCount", 1), ("_bIsUsingWeight", 0),
                ))):
            raise ValueError(f"Unexpected attached phial voice selector for {event}")
        variants = []
        for leaf in playable_nodes(graph, root):
            wem, = fields(graph[leaf], "sourceID")
            mix = hierarchy(graph, init, leaf)
            if any(mix[name] for name in ("random_db_min", "random_db_max", "pitch_cents", "pitch_min", "pitch_max")):
                raise ValueError(f"Unsupported attached phial modulation for {wem}")
            gain = mix["actor_db"] + mix["bus_db"] + offset
            variants.append((wem, gain))
            records.append(dict(trigger="/".join(map(str, triggers)), event=event, wem=wem, dry_db=gain, **mix))
        if tuple(wem for wem, _ in variants) != expected:
            raise ValueError(f"Attached phial WEM variants changed for {event}")
        by_event[event] = variants

    bindings = write_audio(output, media, GU, work, events=by_event, resource=ATTACHED_PHIAL_RESOURCE, first_key=32)
    if bindings != {398720999: (0, 4), 3721944579: (4, 2)}:
        raise ValueError("Attached phial request layout changed")
    archive = output.read_bytes()
    catalog = entries(archive)
    resource = ATTACHED_PHIAL_RESOURCE.replace("\\", "/")
    table_key = resource, REQUEST_TYPE
    flags, data = catalog[table_key]
    table = bytearray(data)
    notes = sound_voices(catalog[resource, BANK_TYPE][1])
    for (index, at), row in zip(request_rows(table).items(), records, strict=True):
        wave, _ = notes[table[at + 2]]
        if not wave[0].endswith(f"/w{row['wem']}"):
            raise ValueError(f"Attached phial DSP note is misbound for request {index}")
        pcm = samples(catalog[wave][1])
        row.update(request=index, samples=len(pcm), peak_dbfs=peak(pcm)+row["dry_db"])
        struct.pack_into("<f", table, at + 40, row["dry_db"] + row["game_aux_db"])
    catalog[table_key] = flags, table
    output.write_bytes(repack(archive, catalog))
    with report.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, records[0], delimiter="\t")
        writer.writeheader()
        writer.writerows(records)

def stage_phial_audio(output: Path, source_mix: Path, report: Path):
    blobs = read_dump(DUMP, [WEL, DEFINITION, MEDIA, INIT, PIN_MEDIA])
    wel = WELFile()
    routes = {TRIGGER: EVENT, AIRDASH_TRIGGER: EVENT, **PIN_TRIGGERS,
              **{trigger: event for event, (triggers, _) in ATTACHED_PHIAL_EVENTS.items() for trigger in triggers}}
    if not wel.read(blobs[WEL]) or {r.mTriggerId: r.mEventId for r in wel.events if r.mTriggerId in routes} != routes:
        raise ValueError("The phial WEL route changed")
    with source_mix.open(newline="", encoding="utf-8") as stream:
        reference = next(csv.DictReader(stream, delimiter="\t"))
    offset = float(reference["gu_gain_db"]) - float(reference["nominal_db"])
    with TemporaryDirectory(prefix="rise_cb_phial_") as directory:
        work = Path(directory)
        graph = parse_bank(blobs[DEFINITION], "phial", work, WWISER)
        init = parse_bank(blobs[INIT], "init", work, WWISER)
        leaf, = playable_nodes(graph, EVENT)
        if fields(graph[leaf], "sourceID") != [WEM]:
            raise ValueError("The impact SAED WEM route changed")
        mix = hierarchy(graph, init, leaf)
        if any(mix[key] for key in ("random_db_min", "random_db_max", "pitch_min", "pitch_max", "game_aux_db")):
            raise ValueError("The impact SAED mix needs additional parameters")
        gain = mix["actor_db"] + mix["bus_db"] + offset
        media = bank_media(blobs[MEDIA])
        pin_media = bank_media(blobs[PIN_MEDIA])[PIN_WEM]
        pin_start, = fields(graph[PIN_PLAY], "ulActionID")
        pin_stop, = fields(graph[PIN_STOP], "ulActionID")
        pin_sequence, = fields(graph[pin_start], "idExt")
        sequence = graph[pin_sequence]
        pin_leaf, = fields(sequence, "ulChildID")
        if (graph[pin_start].get("name") != "CAkActionPlay" or sequence.get("name") != "CAkRanSeqCntr" or
                fields(sequence, "bIsContinuous") != [1] or fields(sequence, "sLoopCount") != [1] or
                fields(graph[pin_leaf], "sourceID") != [PIN_WEM] or parameters(graph[pin_leaf])[0].get(58) != 0. or
                graph[pin_stop].get("name") != "CAkActionStop" or parameters(graph[pin_stop]) != ({}, {}) or
                fields(graph[pin_stop], "idExt") != [pin_sequence] or
                loop_bounds(pin_media) != PIN_LOOP):
            raise ValueError("The Firing Pin mark loop or stop action changed")
        pin_mix = hierarchy(graph, init, pin_leaf)
        if any(pin_mix[key] for key in ("random_db_min", "random_db_max", "pitch_cents", "pitch_min",
                                       "pitch_max", "game_aux_db")):
            raise ValueError("The Firing Pin mark mix needs additional parameters")
        pin_gain = pin_mix["actor_db"] + pin_mix["bus_db"] + offset
        initial = work / "phial.arc"
        bindings = write_audio(initial, {WEM: media[WEM], PIN_WEM: pin_media}, GU, work,
                               events={EVENT: [(WEM, gain)], PIN_PLAY: [(PIN_WEM, pin_gain)]},
                               resource=RESOURCE, first_key=32,
                               pitch_by_wem={WEM: mix["pitch_cents"]})
        assert bindings[PIN_PLAY] == (1, 1)
        archive = append_requests(initial.read_bytes(), [(1, 0.)], RESOURCE)
        catalog = entries(archive)
        resource = RESOURCE.replace("\\", "/")
        wave_folder = resource.rsplit("/", 1)[0]
        wave_key = f"{wave_folder}/wav/w{PIN_WEM}", WAVE_TYPE
        flags, template = catalog[wave_key]
        loop_wave, pin_samples = native_loop_wave(template, work / f"{PIN_WEM}.wav", PIN_LOOP)
        catalog[wave_key] = (flags & 0xe0000000) | len(loop_wave), loop_wave
        flags, bank = catalog[resource, BANK_TYPE]
        bank = bytearray(bank)
        second = bank.index(0, 32) + 5 + 76
        bank[bank.index(0, second) + 6] |= 4
        catalog[resource, BANK_TYPE] = flags, bank
        flags, table = catalog[resource, REQUEST_TYPE]
        table = bytearray(table)
        table[request_rows(table)[2] + 8] = 2
        catalog[resource, REQUEST_TYPE] = flags, table
        output.write_bytes(repack(archive, catalog))
        signal = samples(catalog[f"{wave_folder}/wav/w{WEM}", WAVE_TYPE][1])
        pin_signal = samples(loop_wave)
        stage_attached_phial_audio(output.parent / "rise_cb_attached_phial_audio.arc",
                                   report.with_name("attached-phial-source-mix.tsv"),
                                   work, graph, init, media, offset)
    request, count = bindings[EVENT]
    assert (request, count) == (0, 1)
    row = dict(trigger=f"{TRIGGER}/{AIRDASH_TRIGGER}", event=EVENT, wem=WEM, samples=len(signal), request=request,
               dry_db=gain, peak_dbfs=peak(signal) + gain, rms80_dbfs=short_rms(signal) + gain,
               stop_event="", loop_start="", loop_end="", **mix)
    pin_row = dict(trigger="888212040/3951727903", event=PIN_PLAY, wem=PIN_WEM, samples=pin_samples, request=1,
                   dry_db=pin_gain, peak_dbfs=peak(pin_signal) + pin_gain, rms80_dbfs=short_rms(pin_signal) + pin_gain,
                   stop_event=PIN_STOP, loop_start=PIN_LOOP[0], loop_end=PIN_LOOP[1], **pin_mix)
    with report.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, row, delimiter="\t")
        writer.writeheader()
        writer.writerows((row, pin_row))
