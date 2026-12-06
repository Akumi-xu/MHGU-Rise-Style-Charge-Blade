"""Convert Sunbreak's material-selected impacts and footsteps from the local dump."""
import csv
import struct
from pathlib import Path
from tempfile import TemporaryDirectory
import sys

from build_local_rise_audio import DUMP, GU, ROOT, bank_media, gu_samples, write_audio
from calibrate_gu_sound import append_requests
from feedback_sounds import (FIELD_RIGHT_SLIDE_SLOT, LIGHT_TERRAIN_EVENT, SLIDE_TERRAIN_EVENT,
                             SLIDE_TERRAIN_RIGHT_GAIN_DB)
from stage_cb_audio_balance import BANK_TYPE, REQUEST_TYPE, entries, repack, request_rows
from stage_cb_source_audio import WWISER, fields, hierarchy, parse_bank, playable_nodes, read_dump
from stage_cb_steam_b import sound_voices


RESOURCE = r"sound\se\forge\rise_cb_ground\snd_ground"
GROUND_SWITCH = 1461895317
GROUND_EVENTS = (SLIDE_TERRAIN_EVENT, LIGHT_TERRAIN_EVENT)
SWITCH_TABLE = "sound/asset/pl/pl_attribute/other/pl_switch_attribute_new.wcsw.5"
# GU request-bank suffix and the corresponding MaterialType enum in Sunbreak.
# The WCSW maps that enum to the actual Wwise switch name.
SHARED_MATERIALS = {
    1: ("stone", "Stone"), 2: ("soil", "Soil"), 3: ("grass_short", "GrassShort"),
    4: ("grass_long", "GrassLong"), 5: ("water_deep", "WaterDeep"), 6: ("water", "NormalWater"),
    7: ("bone", "Bone"), 8: ("wood", "Wood"), 9: ("ivy", "Ivy"), 10: ("rock", "Rock"),
    11: ("desert", "Desert"), 12: ("sand", "Sand"), 13: ("carpet", "Carpet"),
    14: ("wet_sand", "WetSand"), 15: ("wet_rock", "WetRock"), 16: ("wet_grass", "WetGrass"),
    17: ("wet_gravel", "WetGravel"), 18: ("bird_nest", "Nest"), 19: ("straw", "Straw"),
    20: ("marble", "Marble"), 21: ("marble_high", "MarbleRich"), 22: ("snow", "Snow"),
    23: ("ice", "Ice"), 24: ("snow_rock", "SnowRock"), 25: ("carcass", "Carcass"),
    26: ("dead_leaf", "DeadLeaf"), 27: ("lava_damage", "Lava"), 28: ("iron_grille", "IronGrille"),
    29: ("mud", "Mud"), 30: ("rock_wall", "RockWall"), 31: ("ice_wall", "IceWall"), 32: ("donou", "Donou"),
    33: ("rope", "Rope"), 34: ("cloth", "Cloth"), 35: ("woodcreak", "WoodCreak"), 36: ("gravel", "Gravel"),
    37: ("iron", "Metal"), 38: ("branch", "Branch"), 39: ("grass_ivy", "GrassIvy"),
    40: ("cobweb", "Cobweb"), 41: ("crystal", "Crystal"), 42: ("water_d_grass_l", "GrassWater"),
    43: ("wood_water", "WoodWater"), 44: ("chain", "Chain"), 45: ("farm", "Farm"),
    46: ("ice_thin", "IceThin"), 47: ("lava", "Magma"), 48: ("wet_kinoko", "Mushroom"),
    49: ("bacteria", "Bacteria"),
}


def wwise_name_hash(name):
    key = 2166136261
    for byte in name.encode("ascii"):
        key = ((key * 16777619) & 0xffffffff) ^ byte
    return key


def material_switches(data, group="attribute_type_pl"):
    reasy = ROOT / ".tools/reasy-8c35b7c"
    sys.path[:0] = [str(reasy / "source"), str(reasy / "python")]
    from file_handlers.rsz.rsz_file import RszFile
    from utils.type_registry import TypeRegistry

    def string(row, field):
        value = getattr(row.get(field), "value", None)
        return value.rstrip("\0") if isinstance(value, str) else ""

    content = RszFile()
    content.type_registry = TypeRegistry(str(reasy / "source/resources/data/dumps/rszmhrise.json"))
    content.game_version = "mhrise"
    content.filepath = SWITCH_TABLE
    content.read_headless(data, validate_type_registry=True)
    ground, = [row for row in content.parsed_elements.values()
               if string(row, "v4") == "_MaterialType" and string(row, "v5") == group]
    return {string(row, "v0"): string(row, "v2")
            for ref in ground["v9"].values for row in (content.parsed_elements[ref.value],)}


def terrain_branches(graph, event, group=GROUND_SWITCH):
    action, = fields(graph[event], "ulActionID")
    selector, = fields(graph[action], "idExt")
    node = graph[selector]
    if (graph[action].get("name") != "CAkActionPlay" or node.get("name") != "CAkSwitchCntr" or
            fields(node, "ulGroupID") != [group]):
        raise ValueError(f"Sunbreak terrain switch changed for {event}")
    return {fields(package, "ulSwitchID")[0]: fields(package, "NodeID")
            for package in node.iter("object") if package.get("name") == "CAkSwitchPackage"}


def encode_terrain_bank(output, resource_name, media, voices, offset, scratch, *, downmix_channels=None):
    if len(voices) > 127:
        raise ValueError("Terrain sound bank exceeds the native note range")
    output.parent.mkdir(parents=True, exist_ok=True)
    gains = [mix["actor_db"] + mix["bus_db"] + mix["random_db_max"] + offset for _, mix in voices]
    write_audio(output, media, GU, scratch, resource=resource_name, first_key=1, downmix_channels=downmix_channels,
                events={i: [(wem, gain)] for i, ((wem, _), gain) in enumerate(zip(voices, gains, strict=True))})
    archive = output.read_bytes()
    catalog = entries(archive)
    resource = resource_name.replace("\\", "/")
    bank_key, table_key = (resource, BANK_TYPE), (resource, REQUEST_TYPE)
    bank_flags, bank = catalog[bank_key]
    table_flags, table = catalog[table_key]
    bank, table = bytearray(bank), bytearray(table)
    rows = request_rows(table)
    at = 32
    for request, ((_, mix), gain) in enumerate(zip(voices, gains, strict=True)):
        low, high = mix["pitch_min"], mix["pitch_max"]
        volume = round(127 * 10 ** ((mix["random_db_min"] - mix["random_db_max"]) / 20))
        at = bank.index(0, at) + 5
        bank[at + 1] = 1 | (4 if low != high else 0) | (2 if volume < 127 else 0)
        bank[at + 6:at + 8] = bytes((volume, 127))
        struct.pack_into("<3h", bank, at + 12, 0 if low != high else low, low, high)
        struct.pack_into("<2fi", table, rows[request] + 36, gain, gain + mix["game_aux_db"], mix["pitch_cents"])
        at += 76
    catalog[bank_key], catalog[table_key] = (bank_flags, bank), (table_flags, table)
    converted = repack(archive, catalog)
    if entries(converted) != catalog or len(rows) != len(voices):
        raise ValueError("Terrain sound archive did not round-trip")
    note_map = sound_voices(bank)
    for request, (wem, _) in enumerate(voices):
        member, _ = note_map[table[rows[request] + 2]]
        if not member[0].endswith(f"/w{wem}") or not len(gu_samples(catalog[member][1])[1]):
            raise ValueError(f"Incorrect DSP binding for terrain request {request}")
    return converted, gains


def stage_ground_audio(output, source_mix, header, report):
    attributes = "sound/wwise/pl_attribute.bnk.2.nsw"
    init_bank = "sound/wwise/init.bnk.2.nsw"
    switches = material_switches(read_dump(DUMP, [SWITCH_TABLE])[SWITCH_TABLE])
    terrain = {fs: switches[enum] for fs, (_, enum) in SHARED_MATERIALS.items()}
    # Sand has an additional source map-dependent switch. These GU surfaces
    # stay pending while the map-dependent branch is traced.
    names = dict.fromkeys(switch for switch in terrain.values() if switch != "sand")
    media_paths = {switch: f"sound/wwise/pl_attribute_{switch}_media.bnk.2.nsw" for switch in names}
    media_paths["icethin"] = "sound/wwise/pl_attribute_icethin_khk_media.bnk.2.nsw"
    raw = read_dump(DUMP, [attributes, init_bank, *media_paths.values()])
    with source_mix.open(newline="", encoding="utf-8") as stream:
        reference = next(csv.DictReader(stream, delimiter="\t"))
    offset = float(reference["gu_gain_db"]) - float(reference["nominal_db"])

    with TemporaryDirectory(prefix="rise_cb_ground_") as folder:
        scratch = Path(folder)
        graph = parse_bank(raw[attributes], "attribute", scratch, WWISER)
        init = parse_bank(raw[init_bank], "init", scratch, WWISER)
        media, voices, routes = {}, [], {}
        for fs, (name, _) in SHARED_MATERIALS.items():
            stock = entries((GU / f"nativeNX/arc/player/com/fs/{fs:02d}.arc").read_bytes())
            if not any(path.lower().endswith(f"/snd_fs{fs:02d}_{name}") and kind == REQUEST_TYPE
                       for path, kind in stock):
                raise ValueError(f"GU material FS{fs:02d} no longer identifies {name}")
        for event in GROUND_EVENTS:
            branches = terrain_branches(graph, event)
            ranges = {}
            for surface, path in media_paths.items():
                branch, = branches[wwise_name_hash(surface)]
                bank = bank_media(raw[path])
                start = len(voices)
                for leaf in playable_nodes(graph, branch):
                    wem, = fields(graph[leaf], "sourceID")
                    data = bank[wem]
                    if media.setdefault(wem, data) != data:
                        raise ValueError(f"Conflicting terrain WEM {wem}")
                    voices.append((wem, hierarchy(graph, init, leaf)))
                count = len(voices) - start
                if not 1 <= count <= 3:
                    raise ValueError(f"Unexpected source terrain voice count for {event} on {surface}")
                ranges[surface] = (start, count)
            routes[event] = {fs: ranges[surface] for fs, surface in terrain.items() if surface in ranges}
        converted, gains = encode_terrain_bank(output, RESOURCE, media, voices, offset, scratch)
        heavy_count = min(first for first, _ in routes[LIGHT_TERRAIN_EVENT].values())
        aliases = [(request, SLIDE_TERRAIN_RIGHT_GAIN_DB) for request in range(heavy_count)]
        output.write_bytes(append_requests(converted, aliases, RESOURCE))

    lines = ["/* Generated from local Sunbreak terrain events. */",
             f"enum {{ GROUND_RIGHT_SLOT = {FIELD_RIGHT_SLIDE_SLOT}, GROUND_RIGHT_ALIAS = {len(voices)} }};",
             "struct TerrainRequestRange { uint8_t first, count; };",
             "static const struct TerrainRequestRange terrain_requests[2][52] = {"]
    for event in GROUND_EVENTS:
        lines.append(f"    {{ /* {event} */")
        lines.extend(f"        [{fs}] = {{{first}, {count}}}," for fs, (first, count) in routes[event].items())
        lines.append("    },")
    header.write_text("\n".join((*lines, "};", "")), encoding="utf-8")
    with report.open("w", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("native_fs", "material", "event", "request", "wem", "gu_gain_db", "original_aux_db",
                         "variant", "source_material", "source_switch"))
        for event in GROUND_EVENTS:
            for fs, (first, count) in routes[event].items():
                stock_name, enum = SHARED_MATERIALS[fs]
                for index in range(first, first + count):
                    wem, mix = voices[index]
                    writer.writerow((fs, stock_name, event, index, wem, gains[index], mix["game_aux_db"],
                                     "source", enum, terrain[fs]))
                    if event == SLIDE_TERRAIN_EVENT:
                        writer.writerow((fs, stock_name, event, index + len(voices), wem,
                                         gains[index] + SLIDE_TERRAIN_RIGHT_GAIN_DB, mix["game_aux_db"],
                                         "right", enum, terrain[fs]))
