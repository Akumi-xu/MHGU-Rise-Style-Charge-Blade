"""Convert the three locally recorded Sunbreak Charge Blade contact events."""
import argparse
import csv
from pathlib import Path
from tempfile import TemporaryDirectory

from build_local_rise_audio import DUMP, bank_media
from stage_cb_ground_audio import encode_terrain_bank, terrain_branches
from stage_cb_source_audio import WWISER, fields, hierarchy, parse_bank, playable_nodes, read_dump
from file_handlers.wel.wel_file import WELFile

RESOURCE = r"sound\se\forge\rise_cb_contact_audio\snd_contact"
WEL = "sound/asset/hit/evntlist/hit_pl.wel.11"
HIT_BANK = "sound/wwise/hit_pl.bnk.2.nsw"
INIT = "sound/wwise/init.bnk.2.nsw"
MEDIA = ("sound/wwise/hit_pl_media.bnk.2.nsw", "sound/wwise/hit_pl_khk_media.bnk.2.nsw")
CONTACTS = (
    (1161585580, 920709018, (56216859, 92149300, 109067651)),
    (2452501716, 678846367, (109067651, 92149300, 56216859)),
    (3732185576, 2396419129, (42625207, 17482468, 50573187)),
)
LAYERS = ("fixed", "variants", "variants", "variants")


def select(graph, root, group, value):
    node = graph[root]
    if node.get("name") != "CAkSwitchCntr" or fields(node, "ulGroupID") != [group]:
        raise ValueError(f"Unexpected hit selector {root} in switch group {group}")
    package, = [entry for entry in node.iter("object")
                if entry.get("name") == "CAkSwitchPackage" and fields(entry, "ulSwitchID") == [value]]
    child, = fields(package, "NodeID")
    return child


def contact_voices(graph, init, event, variants):
    perspective, = terrain_branches(graph, event, group=3805839008)[1804647490]
    material = select(graph, perspective, 2207689817, 1598067397)
    normal = select(graph, material, 3914809010, 1342253266)
    if graph[normal].get("name") != "CAkLayerCntr":
        raise ValueError(f"Expected a fixed and a random hit layer for {event}")
    children = fields(graph[normal], "ulChildID")
    fixed, = [child for child in children if graph[child].get("name") == "CAkSound"]
    random, = [child for child in children if graph[child].get("name") == "CAkRanSeqCntr"]
    if len(children) != 2:
        raise ValueError(f"Unexpected number of hit layers for {event}")
    leaves = (fixed, *playable_nodes(graph, random))
    voices = [(fields(graph[leaf], "sourceID")[0], hierarchy(graph, init, leaf)) for leaf in leaves]
    if tuple(wem for wem, _ in voices) != (422544591, *variants):
        raise ValueError(f"Unexpected WEMs for hit event {event}")
    return voices


def stage_contact_audio(output, source_mix, report):
    blobs = read_dump(DUMP, [WEL, HIT_BANK, INIT, *MEDIA])
    wel = WELFile()
    routes = {trigger: event for trigger, event, _ in CONTACTS}
    if not wel.read(blobs[WEL]) or {row.mTriggerId: row.mEventId for row in wel.events
                                    if row.mTriggerId in routes} != routes:
        raise ValueError("The original hit WEL routes changed")
    with source_mix.open(newline="", encoding="utf-8") as stream:
        ref = next(csv.DictReader(stream, delimiter="\t"))
    offset = float(ref["gu_gain_db"]) - float(ref["nominal_db"])
    with TemporaryDirectory(prefix="rise_cb_contact_") as directory:
        work = Path(directory)
        graph = parse_bank(blobs[HIT_BANK], "hit", work, WWISER)
        init = parse_bank(blobs[INIT], "init", work, WWISER)
        media = {}
        for name in MEDIA:
            for wem, wave in bank_media(blobs[name]).items():
                if wem in media and media[wem] != wave:
                    raise ValueError(f"Original media banks disagree on WEM {wem}")
                media[wem] = wave
        voices = [voice for _, event, variants in CONTACTS for voice in contact_voices(graph, init, event, variants)]
        _, gains = encode_terrain_bank(output, RESOURCE, media, voices, offset, work)
    with report.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream, delimiter="\t")
        writer.writerow(("trigger", "event", "layer", "request", "wem", "pitch_min", "pitch_max", "gain_db"))
        for request, ((wem, mix), gain) in enumerate(zip(voices, gains, strict=True)):
            contact, voice = divmod(request, len(LAYERS))
            trigger, event, _ = CONTACTS[contact]
            layer = LAYERS[voice]
            writer.writerow((trigger, event, layer, request, wem, mix["pitch_min"], mix["pitch_max"], gain))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--source-mix", type=Path, required=True)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    stage_contact_audio(args.output, args.source_mix, args.report)
