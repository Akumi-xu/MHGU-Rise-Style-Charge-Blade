"""Build the two Sunbreak wall contact events for shared GU wall materials."""
import csv
from pathlib import Path
from tempfile import TemporaryDirectory

from feedback_sounds import WALL_CLIMB_EVENT, WALL_STEP_EVENT
from stage_cb_ground_audio import (DUMP, SHARED_MATERIALS, SWITCH_TABLE, WWISER, bank_media, encode_terrain_bank,
                                   fields, hierarchy, material_switches, parse_bank, playable_nodes, read_dump,
                                   terrain_branches, wwise_name_hash)


RESOURCE = r"sound\se\forge\rise_cb_wall\snd_wall"
WALL_SWITCH = "attribute_type_pl_wall"
WALL_EVENTS = (WALL_STEP_EVENT, WALL_CLIMB_EVENT)


def stage_wall_audio(output, source_mix, header, report):
    attribute = "sound/wwise/pl_attribute.bnk.2.nsw"
    init_bank = "sound/wwise/init.bnk.2.nsw"
    switches = material_switches(read_dump(DUMP, (SWITCH_TABLE,))[SWITCH_TABLE], WALL_SWITCH)
    material = {fs: switches[enum] for fs, (_, enum) in SHARED_MATERIALS.items()}
    media_paths = {name: f"sound/wwise/pl_attribute_{name}_media.bnk.2.nsw"
                   for name in sorted(set(material.values()))}
    raw = read_dump(DUMP, (attribute, init_bank, *media_paths.values()))
    banks = {name: bank_media(raw[path]) for name, path in media_paths.items()}
    with source_mix.open(newline="", encoding="utf-8") as stream:
        reference = next(csv.DictReader(stream, delimiter="\t"))
    offset = float(reference["gu_gain_db"]) - float(reference["nominal_db"])

    voices, media, routes = [], {}, {}
    with TemporaryDirectory(prefix="rise_cb_wall_") as folder:
        scratch = Path(folder)
        graph = parse_bank(raw[attribute], "attribute", scratch, WWISER)
        init = parse_bank(raw[init_bank], "init", scratch, WWISER)
        for event in WALL_EVENTS:
            branches = terrain_branches(graph, event, wwise_name_hash(WALL_SWITCH))
            for name, bank in banks.items():
                branch, = branches[wwise_name_hash(name)]
                start = len(voices)
                for leaf in playable_nodes(graph, branch):
                    wem, = fields(graph[leaf], "sourceID")
                    data = bank[wem]
                    if media.setdefault(wem, data) != data:
                        raise ValueError(f"Conflicting wall WEM {wem}")
                    voices.append((wem, hierarchy(graph, init, leaf)))
                routes[event, name] = start, len(voices) - start
        # Decode the surround layout to stereo before the existing mono emitter fold.
        converted, gains = encode_terrain_bank(output, RESOURCE, media, voices, offset, scratch, downmix_channels=2)
        output.write_bytes(converted)

    lines = ["/* Generated from local Sunbreak wall contact events. */",
             f"enum {{ WALL_SOUND_COUNT = {len(voices)} }};",
             "static const struct TerrainRequestRange wall_sound_requests[2][50] = {"]
    for event in WALL_EVENTS:
        lines.append(f"    {{ /* {event} */")
        for fs, name in material.items():
            start, count = routes[event, name]
            lines.append(f"        [{fs}] = {{{start}, {count}}},")
        lines.append("    },")
    header.write_text("\n".join((*lines, "};", "")), encoding="ascii")

    with report.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("native_fs", "material", "event", "request", "wem", "gu_gain_db", "original_aux_db",
                         "variant", "source_material", "source_switch"))
        for event in WALL_EVENTS:
            for fs, name in material.items():
                stock, enum = SHARED_MATERIALS[fs]
                start, count = routes[event, name]
                for index in range(start, start + count):
                    wem, mix = voices[index]
                    writer.writerow((fs, stock, event, index, wem, gains[index], mix["game_aux_db"], "source", enum, name))
