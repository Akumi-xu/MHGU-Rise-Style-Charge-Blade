"""Build the local scroll feedback and Kamura charge sound bank."""
import csv
import struct
from tempfile import TemporaryDirectory
from pathlib import Path

from build_local_rise_audio import DUMP, GU, bank_media, write_audio
from calibrate_gu_sound import append_requests
from feedback_sounds import SWORD_READY_EVENT
from stage_cb_audio_balance import (
    BANK_TYPE, REQUEST_TYPE, WAVE_TYPE, entries, linear, peak, repack, request_rows, samples, short_rms,
)
from stage_cb_source_audio import WWISER, fields, hierarchy, loop_bounds, parameters, parse_bank, playable_nodes, read_dump
from stage_cb_kamura_charge import KAMURA_CHARGE_WEM, charge_wem
from stage_cb_ground_audio import SHARED_MATERIALS, SWITCH_TABLE, material_switches, wwise_name_hash

EVENTS = (
    ("buff", "buff_khk", 826545896, (821241584,)),
    ("pl_wire_action", "pl_wire_action_khk", 1546253860, (673535689,)),
    ("buff", "buff_khk", 867282596, (554501145,)),
    ("pl_wire_action", "pl_wire_action", 1992402952, (517678356, 1022838137, 937877979)),
    ("ui_com", "ui_com", 2458617415, (273995900,)),
)
RESOURCE = r"sound\se\forge\rise_cb_scroll\snd_scroll"
FIRST_NOTE = 32
SLIDE_PLAY, SLIDE_STOP = 906145917, 805350083
SLIDE_MEDIA = (259419895, 1004003827, 1019319837, 229734874)


def source_cues(scratch, *, include_slide=True, dump=DUMP):
    definitions = {"init", *(bank for bank, _, _, _ in EVENTS)}
    media = {bank for _, bank, _, _ in EVENTS}
    if include_slide:
        definitions.add("pl_attribute")
        media.add("pl_attribute_com")
    paths = {name: f"sound/wwise/{name}.bnk.2.nsw" for name in sorted(definitions)}
    media_paths = {name: f"sound/wwise/{name}_media.bnk.2.nsw" for name in sorted(media)}
    extra_paths = [SWITCH_TABLE] if include_slide else []
    blobs = read_dump(dump, [*paths.values(), *media_paths.values(), *extra_paths])
    graphs = {name: parse_bank(blobs[path], name, scratch, WWISER) for name, path in paths.items()}
    banks = {name: bank_media(blobs[path]) for name, path in media_paths.items()}
    for definition, media_bank, event, expected in EVENTS:
        graph = graphs[definition]
        leaves = playable_nodes(graph, event)
        actual = tuple(fields(graph[leaf], "sourceID")[0] for leaf in leaves)
        if actual != expected:
            raise ValueError(f"Changed scroll Wwise event {event}: {actual}")
        for leaf, wem in zip(leaves, actual, strict=True):
            yield event, wem, banks[media_bank][wem], hierarchy(graph, graphs["init"], leaf)
    if not include_slide:
        return
    graph = graphs["pl_attribute"]
    start, = fields(graph[SLIDE_PLAY], "ulActionID")
    stop, = fields(graph[SLIDE_STOP], "ulActionID")
    switch, = fields(graph[start], "idExt")
    if (fields(graph[stop], "idExt") != [switch] or parameters(graph[start])[0].get(16) != 300. or
            parameters(graph[stop])[0].get(16) != 700. or
            any(fields(graph[action], "eFadeCurve") != [4] for action in (start, stop))):
        raise ValueError("The slide container's fade actions changed")
    dry, wet = fields(graph[switch], "ulChildID")
    packages = {fields(row, "ulSwitchID")[0]: fields(row, "NodeID")
                for row in graph[switch].iter("object") if row.get("name") == "CAkSwitchPackage"}
    material_names = material_switches(blobs[SWITCH_TABLE])
    surface_routes = {fs: packages.get(wwise_name_hash(material_names[source]))
                      for fs, (_, source) in SHARED_MATERIALS.items()}
    if (any(route not in ([dry], [wet]) for route in surface_routes.values()) or
            {fs for fs, route in surface_routes.items() if route == [wet]} != {5, 6, 16, 42}):
        raise ValueError("The native footstep materials no longer match the source slide sound routes")
    dry_child, = fields(graph[dry], "ulChildID")
    wet_node = graph[wet]
    if (wet_node.get("name") != "CAkRanSeqCntr" or fields(wet_node, "bIsContinuous") != [1] or
            fields(wet_node, "wAvoidRepeatCount") != [1]):
        raise ValueError("The wet surface variant container changed")
    leaves = playable_nodes(graph, dry_child) + fields(wet_node, "ulChildID")
    media = banks["pl_attribute_com"]
    if tuple(fields(graph[leaf], "sourceID")[0] for leaf in leaves) != SLIDE_MEDIA:
        raise ValueError("The surface-conditioned slide branches changed")
    if loop_bounds(media[SLIDE_MEDIA[0]]) != (9900, 181849):
        raise ValueError("The source slide loop points changed")
    for leaf, wem in zip(leaves, SLIDE_MEDIA, strict=True):
        yield SLIDE_PLAY, wem, media[wem], hierarchy(graph, graphs["init"], leaf)


def stage_scroll_audio(archive: Path, source_mix: Path, report: Path):
    path = RESOURCE.replace("\\", "/")
    bank_key, table_key = (path, BANK_TYPE), (path, REQUEST_TYPE)
    with source_mix.open(newline="", encoding="utf-8") as stream:
        reference = next(csv.DictReader(stream, delimiter="\t"))
    offset = float(reference["gu_gain_db"]) - float(reference["nominal_db"])
    audit = []
    with TemporaryDirectory(prefix="rise_cb_scroll_") as directory:
        scratch = Path(directory)
        cues = list(source_cues(scratch))
        charge, charge_mix = charge_wem(scratch, mix=True)
        slide_index = len(cues) - len(SLIDE_MEDIA)
        cues.insert(slide_index, (SWORD_READY_EVENT, KAMURA_CHARGE_WEM, charge, charge_mix))
        slide_index += 1
        unscaled = scratch / "scroll.arc"
        write_audio(unscaled, {wem: blob for _, wem, blob, _ in cues}, GU, scratch,
                    events={ident: [(wem, 0.)] for ident, (_, wem, _, _) in enumerate(cues)},
                    resource=RESOURCE, first_key=FIRST_NOTE)
        charge_index = slide_index - 1
        stops = [(i, 0.) for i in range(slide_index, len(cues))] + [(charge_index, 0.)]
        raw = append_requests(unscaled.read_bytes(), stops, RESOURCE)
        catalog = entries(raw)
        bank_flags, bank_bytes = catalog[bank_key]
        table_flags, table_bytes = catalog[table_key]
        bank, table = bytearray(bank_bytes), bytearray(table_bytes)
        rows = request_rows(table)
        charge_stop = rows[len(cues) + len(SLIDE_MEDIA)]
        table[charge_stop + 8] = 2
        struct.pack_into("<H", table, charge_stop + 14, 0x580 + charge_index)
        voice_at = 32
        for ident, (event, wem, _, mix) in enumerate(cues):
            wave_name = path.rsplit("/", 1)[0] + f"/wav/w{wem}"
            wave = catalog[wave_name, WAVE_TYPE][1]
            name_end = bank.index(0, voice_at)
            if bank[voice_at:name_end].decode("ascii").replace("\\", "/") != wave_name:
                raise ValueError(f"GU scroll voice path differs from wave {wem}")
            voice = name_end + 5
            lo, hi = mix["pitch_min"], mix["pitch_max"]
            level_min = round(127 * linear(mix["random_db_min"] - mix["random_db_max"]))
            bank[voice + 1] = 1 | (4 if lo != hi else 0) | (2 if level_min < 127 else 0)
            bank[voice + 6:voice + 8] = bytes([level_min, 127])
            struct.pack_into("<3h", bank, voice + 12, 0 if lo != hi else lo, lo, hi)
            voice_at = voice + 76

            dry = mix["actor_db"] + mix["bus_db"] + mix["random_db_max"] + offset
            signal = samples(wave)
            if event == SWORD_READY_EVENT:
                dry = min(-21. - short_rms(signal), -10.5 - peak(signal))
            struct.pack_into("<H", table, rows[ident] + 14, 0x580 + ident)
            struct.pack_into("<2fi", table, rows[ident] + 36, dry, dry + mix["game_aux_db"], mix["pitch_cents"])
            if event == SLIDE_PLAY:
                # Each dry or wet variant has a GU-scoped stop with the same note and group.
                end = rows[len(cues) + ident - slide_index]
                table[end + 8] = 2
                struct.pack_into("<H", table, end + 14, 0x580 + ident)
            audit.append(dict(request=ident, event=event, wem=wem, samples=len(signal),
                              dry_db=dry, peak_dbfs=peak(signal) + dry, rms80_dbfs=short_rms(signal) + dry, **mix))

    # All allowed variants and contact offsets fit below full scale even at their coincident peaks.
    mixed_ceiling = sum(linear(item["peak_dbfs"]) for item in audit
                        if item["event"] not in (1992402952, SWORD_READY_EVENT, SLIDE_PLAY))
    mixed_ceiling += max(linear(item["peak_dbfs"]) for item in audit if item["event"] == 1992402952)
    if mixed_ceiling > linear(-1.):
        raise ValueError(f"The local scroll sounds exceed their mix headroom: {mixed_ceiling:.3f}")
    catalog[bank_key] = (bank_flags, bytes(bank))
    catalog[table_key] = (table_flags, bytes(table))
    archive.write_bytes(repack(raw, catalog))
    with report.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, audit[0], delimiter="\t")
        writer.writeheader()
        writer.writerows(audit)
    print(f"Sunbreak scroll audio: {len(audit)} voices, normalized mix ceiling {mixed_ceiling:.3f}")
