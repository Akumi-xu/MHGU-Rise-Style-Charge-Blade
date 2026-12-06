"""Build the field-movement contact cues from the local dump."""
import csv
import struct
from pathlib import Path
from tempfile import TemporaryDirectory

from build_local_rise_audio import DUMP, GU, bank_media, write_audio
from calibrate_gu_sound import append_requests
from file_handlers.wel.wel_file import WELFile
from feedback_sounds import (FIELD_PROP_TRIGGERS, FIELD_RIGHT_SLIDE_FIRST, FIELD_RIGHT_SLIDE_GAIN_DB,
                             FIELD_SILENT_EVENT, FIELD_SILENT_TRIGGER, FIELD_SOUND_FIRST, FIELD_SOUND_MEDIA,
                             SLIDE_MATERIAL_EVENT, SLIDE_MATERIAL_FIRST, SLIDE_MATERIAL_TRIGGER,
                             SLIDE_MATERIAL_RIGHT_FIRST, SLIDE_MATERIAL_WEL, SLIDE_MATERIAL_WEMS)
from stage_cb_audio_balance import BANK_TYPE, REQUEST_TYPE, entries, repack, request_rows
from stage_cb_source_audio import WWISER, fields, hierarchy, parse_bank, playable_nodes, read_dump


RESOURCE = r"sound\se\forge\rise_cb_field\snd_field"
WEL = "sound/asset/pl/pl_com/eventlist/pl_prop.wel.11"
WEL_ROUTES = {
    WEL: {(FIELD_SILENT_TRIGGER, FIELD_SILENT_EVENT), *FIELD_PROP_TRIGGERS.items()},
    SLIDE_MATERIAL_WEL: {(SLIDE_MATERIAL_TRIGGER, SLIDE_MATERIAL_EVENT)},
}


def field_leaves(graph, event, expected_wems):
    action_id, = fields(graph[event], "ulActionID")
    action = graph[action_id]
    container, = fields(action, "idExt")
    if action.get("name") != "CAkActionPlay":
        raise ValueError(f"Expected a play action for movement cue {event}")
    node = graph[container]
    if node.get("name") == "CAkSwitchCntr":
        child, = fields(node, "ulChildID")
        choices = fields(node, "NodeID")
        if fields(node, "ulGroupID") != [1461895317] or not choices or set(choices) != {child}:
            raise ValueError(f"Movement cue {event} now needs separate surface routes")
        container = child
    leaves = {fields(graph[leaf], "sourceID")[0]: leaf for leaf in playable_nodes(graph, container)}
    if leaves.keys() != set(expected_wems):
        raise ValueError(f"The movement cue {event} WEMs changed")
    return [leaves[wem] for wem in expected_wems]


def stage_field_audio(output: Path, source_mix: Path, report: Path):
    paths = {name: f"sound/wwise/{name}.bnk.2.nsw" for name in
             ("pl_prop", "pl_prop_media",
              "pl_attribute", "pl_attribute_com_media", "init")}
    raw = read_dump(DUMP, [*WEL_ROUTES, *paths.values()])
    for path, expected in WEL_ROUTES.items():
        wel = WELFile()
        triggers = {trigger for trigger, _ in expected}
        if not wel.read(raw[path]) or {
                (row.mTriggerId, row.mEventId) for row in wel.events if row.mTriggerId in triggers} != expected:
            raise ValueError(f"The source movement WEL route changed in {path}")
    prop_media = bank_media(raw[paths["pl_prop_media"]])
    field_wems = tuple(wem for _, wems in FIELD_SOUND_MEDIA for wem in wems)
    ids = (*field_wems, *SLIDE_MATERIAL_WEMS)
    events = (*(event for event, wems in FIELD_SOUND_MEDIA for _ in wems),
              *(SLIDE_MATERIAL_EVENT for _ in SLIDE_MATERIAL_WEMS))
    media = {wem: prop_media[wem] for wem in field_wems}
    attribute_media = bank_media(raw[paths["pl_attribute_com_media"]])
    media.update({wem: attribute_media[wem] for wem in SLIDE_MATERIAL_WEMS})

    with source_mix.open(newline="", encoding="utf-8") as stream:
        reference = next(csv.DictReader(stream, delimiter="\t"))
    offset = float(reference["gu_gain_db"]) - float(reference["nominal_db"])
    resource = RESOURCE.replace("\\", "/")
    with TemporaryDirectory(prefix="rise_cb_field_") as directory:
        scratch = Path(directory)
        init = parse_bank(raw[paths["init"]], "init", scratch, WWISER)
        travel = parse_bank(raw[paths["pl_prop"]], "pl_prop", scratch, WWISER)
        gains = []
        for event, wems in FIELD_SOUND_MEDIA:
            gains.extend(hierarchy(travel, init, leaf) for leaf in field_leaves(travel, event, wems))
        attributes = parse_bank(raw[paths["pl_attribute"]], "pl_attribute", scratch, WWISER)
        gains.extend(hierarchy(attributes, init, leaf)
                     for leaf in field_leaves(attributes, SLIDE_MATERIAL_EVENT, SLIDE_MATERIAL_WEMS))
        silence, = playable_nodes(travel, FIELD_SILENT_EVENT)
        if (fields(travel[silence], "ulPluginID") != [0x650002] or
                fields(travel[silence], "uInMemoryMediaSize") != [0] or
                fields(travel[silence], "bHasSource") != [0]):
            raise ValueError("The first heavy-landing request is no longer Wwise Silence")
        dry = [mix["actor_db"] + mix["bus_db"] + offset for mix in gains]
        for mix in gains:
            if mix["random_db_min"] or mix["random_db_max"]:
                raise ValueError("The field movement gain route changed")
        temp = scratch / "field.arc"
        write_audio(temp, media, GU, scratch, resource=RESOURCE, first_key=32,
                    events={i: [(wem, gain)] for i, (wem, gain) in enumerate(zip(ids, dry, strict=True))})
        original_play_count = len(ids) - len(SLIDE_MATERIAL_WEMS)
        impact_count = len(FIELD_SOUND_MEDIA[0][1])
        impact_aliases = [(i, FIELD_RIGHT_SLIDE_GAIN_DB) for i in range(impact_count)]
        material_aliases = [(i, FIELD_RIGHT_SLIDE_GAIN_DB) for i in range(original_play_count, len(ids))]
        archive = append_requests(temp.read_bytes(), [*impact_aliases, *material_aliases], RESOURCE)
        catalog = entries(archive)

    key = resource, BANK_TYPE
    flags, content = catalog[key]
    bank = bytearray(content)
    at = 32
    for mix in gains:
        voice = bank.index(0, at) + 5
        bank[voice + 1] |= 4
        struct.pack_into("<3h", bank, voice + 12, 0, mix["pitch_min"], mix["pitch_max"])
        at = voice + 76
    catalog[key] = flags, bank
    key = resource, REQUEST_TYPE
    flags, content = catalog[key]
    table = bytearray(content)
    rows = request_rows(table)
    if set(rows) != set(range(len(ids) + len(impact_aliases) + len(material_aliases))):
        raise ValueError("Unexpected field movement request layout")
    impact_alias_end = len(ids) + len(impact_aliases)
    order = [*range(original_play_count), *range(len(ids), impact_alias_end),
             *range(original_play_count, len(ids)), *range(impact_alias_end, len(rows))]
    for request, original in enumerate(order):
        row = bytearray(content[rows[original]:rows[original] + 132])
        struct.pack_into("<H", row, 0, request)
        table[rows[request]:rows[request] + 132] = row
    playable = (*range(FIELD_SOUND_FIRST, FIELD_RIGHT_SLIDE_FIRST),
                *range(SLIDE_MATERIAL_FIRST, SLIDE_MATERIAL_RIGHT_FIRST))
    for request, gain, mix in zip(playable, dry, gains, strict=True):
        struct.pack_into("<2fi", table, rows[request] + 36, gain, gain + mix["game_aux_db"], mix["pitch_cents"])
    alias_rows = [*enumerate(impact_aliases, FIELD_RIGHT_SLIDE_FIRST),
                  *enumerate(material_aliases, SLIDE_MATERIAL_RIGHT_FIRST)]
    for request, (original, delta) in alias_rows:
        mix = gains[original]
        gain = dry[original] + delta
        struct.pack_into("<2fi", table, rows[request] + 36, gain, gain + mix["game_aux_db"], mix["pitch_cents"])
    catalog[key] = flags, table
    output.write_bytes(repack(archive, catalog))

    with report.open("w", newline="", encoding="ascii") as stream:
        writer = csv.writer(stream, delimiter="\t")
        writer.writerow(("request", "event", "wem", "dry_db"))
        for request, event, wem, gain in zip(playable, events, ids, dry, strict=True):
            writer.writerow((request, event, wem, f"{gain:.3f}"))
        for request, (index, gain_delta) in alias_rows:
            writer.writerow((request, events[index], ids[index], f"{dry[index] + gain_delta:.3f}"))
