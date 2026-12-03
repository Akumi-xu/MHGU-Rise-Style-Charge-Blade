"""Rebuild local CB media from Switch Wwise events, actor mixers and output buses."""
import argparse
import csv
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from xml.etree import ElementTree

from build_local_rise_audio import (AXE, BANK_TYPE, COMMON, EVENTS, GU, RESOURCE, bank_media,
                                    read_entries, unpack_one, write_audio)
from build_weapon_audio import (READY_FLASH_SOUND, RISE_PAK, RISE_SOUND_REQUESTS, ROOT,
                                WEAPON, feedback_timeline, read_dump, sound_range, timeline)
from feedback_sounds import EXTENSIONS, SOURCE_EVENTS, SWAP_ACCENT
from shield_sound import shield_sound_keys
from stage_cb_audio_balance import (RATE, REQUEST_TYPE, WAVE_TYPE, composite_peak, entries,
                                    gu_reference_waves, linear, np, peak, repack, samples, short_rms)

WWISER = ROOT / ".cache/mhw_audio_tools/wwiser-master/wwiser.py"
ONEOFF_110 = 2016381608
FIRST_NOTE = 32
SHIELD_LOOP_EVENT = 3459115293
# Recomp recordings put the sword sweep alone around -35/-36 dBFS in
# combat, against -23/-24 in the previous local mix. Only compensate the
# primary sword/axe sweeps. Keep the source balance within each event.
SWEEP_EVENTS = (1458032781, 2315474392)
SWEEP_BODY_REFERENCE = -19.0
SWEEP_MAX_BOOST = 8.5


def fields(obj, name):
    return [int(node.get("value")) for node in obj.iter("field") if node.get("name") == name]


def parameters(obj):
    fixed, ranged = {}, {}
    for bundle in obj.iter("object"):
        if bundle.get("name") != "AkPropBundle":
            continue
        row = {f.get("name"): f.get("value") for f in bundle.findall("field")}
        if "pID" in row:
            key = int(row["pID"])
            if "pValue" in row:
                fixed[key] = float(row["pValue"])
            else:
                ranged[key] = (float(row["min"]), float(row["max"]))
    return fixed, ranged


def parse_bank(raw, name, work, tool):
    bnk = work / (name + ".bnk")
    bnk.write_bytes(raw)
    subprocess.run([sys.executable, str(tool.resolve()), bnk.name, "-d", "xml", "-dn", name],
                   cwd=work, check=True, capture_output=True)
    root = ElementTree.parse(work / (name + ".xml"))
    if next(root.iter("error"), None) is not None:
        raise ValueError(f"wwiser reported a parse error in {name}")
    return {int(field.get("value")): obj for obj in root.iter("object")
            for field in obj.findall("field") if field.get("name") == "ulID"}


def playable_nodes(db, ident, parents=()):
    if ident in parents:
        raise ValueError(f"Loop in Wwise play graph {ident}")
    obj = db[ident]
    kind = obj.get("name")
    if kind == "CAkSound":
        return [ident]
    if kind == "CAkEvent":
        refs = fields(obj, "ulActionID")
    elif kind == "CAkActionPlay":
        refs = fields(obj, "idExt")
    elif kind == "CAkRanSeqCntr":
        # These are non-continuous, unweighted, normal random containers.
        for key, expected in (("eMode", 0), ("eRandomMode", 0), ("wAvoidRepeatCount", 1),
                              ("_bIsUsingWeight", 0), ("bIsContinuous", 0)):
            if fields(obj, key) != [expected]:
                raise ValueError(f"Unsupported {kind} {ident} {key}")
        refs = fields(obj, "ulChildID")
    elif kind == "CAkSwitchCntr" and fields(obj, "ulGroupID") == [1356166406]:
        package, = [p for p in obj.iter("object") if p.get("name") == "CAkSwitchPackage"
                    and fields(p, "ulSwitchID") == [ONEOFF_110]]
        refs = fields(package, "NodeID")
    else:
        raise ValueError(f"Unexpected Wwise node {kind} {ident}")
    if kind != "CAkRanSeqCntr" and len(refs) != 1:
        raise ValueError(f"Layered event {ident} needs explicit scheduling")
    return [leaf for ref in refs for leaf in playable_nodes(db, ref, (*parents, ident))]


def hierarchy(db, init, leaf):
    gain = bus_gain = pitch = aux = 0.
    vol_low = vol_high = pitch_low = pitch_high = 0.
    bus = 0
    actor_path, bus_path = [], []
    ident = leaf
    while ident:
        if ident in actor_path:
            raise ValueError(f"Cyclic actor mixer {ident}")
        actor_path.append(ident)
        obj = db[ident]
        fixed, ranges = parameters(obj)
        gain += fixed.get(0, 0)
        aux += fixed.get(23, 0)
        pitch += fixed.get(2, 0)
        lo, hi = ranges.get(0, (0, 0))
        vol_low += lo
        vol_high += hi
        lo, hi = ranges.get(2, (0, 0))
        pitch_low += lo
        pitch_high += hi
        bus = bus or fields(obj, "OverrideBusId")[0]
        ident, = fields(obj, "DirectParentID")
    while bus:
        if bus in bus_path:
            raise ValueError(f"Cyclic bus {bus}")
        bus_path.append(bus)
        obj = init[bus]
        fixed, _ = parameters(obj)
        bus_gain += fixed.get(5, 0) + fixed.get(0, 0)
        bus = (fields(obj, "OverrideBusId") or [0])[0]
    return dict(actor_db=gain, bus_db=bus_gain, game_aux_db=aux, random_db_min=vol_low, random_db_max=vol_high,
                pitch_cents=round(pitch), pitch_min=round(pitch_low), pitch_max=round(pitch_high),
                actor_chain=">".join(map(str, actor_path)), bus_chain=">".join(map(str, bus_path)))


def requests():
    rows = []
    def append(event, bank, variants):
        first, count = RISE_SOUND_REQUESTS[event]
        if first != len(rows) or count != len(variants):
            raise ValueError(f"Request table drift at event {event}")
        rows.extend((event, bank, wem) for wem in variants)
    for event, bank, _, variants in EVENTS:
        append(event, bank, variants)
    for extras, aliases in EXTENSIONS:
        for event, bank, variants, _, _ in extras:
            append(event, bank, variants)
        for _, event, originals, _, _ in aliases:
            for source in originals:
                if rows[source][0] != event:
                    raise ValueError(f"Alias event mismatch for request {source}")
                rows.append(rows[source])
    for event, bank, variants in SOURCE_EVENTS:
        append(event, bank, variants)
    return rows


def loop_bounds(wem):
    if wem[:4] != b"RIFF" or wem[8:12] != b"WAVE":
        raise ValueError("Expected a Wwise RIFF wave")
    pos = 12
    while pos + 8 <= len(wem):
        name, size = struct.unpack_from("<4sI", wem, pos)
        start = pos + 8
        if start + size > len(wem):
            raise ValueError("Truncated Wwise wave chunk")
        if name == b"smpl":
            if size != 60 or struct.unpack_from("<I", wem, start+28)[0] != 1:
                raise ValueError("Expected one authored source loop")
            begin, inclusive_end = struct.unpack_from("<II", wem, start+44)
            return begin, inclusive_end + 1
        pos = start + size + (size & 1)
    raise ValueError("Missing authored loop range")


def add_shield_stop(req):
    # GU gaxe_com rows 0x4A/0x56 are the native matched play/stop pair:
    # same key, actor scope and voice group. Only the ID and type differ.
    raw, _, stock = read_entries(GU / "nativeNX/arc/weapon/w14/snd/mat.arc")
    source = unpack_one(raw, next(e for e in stock if e["hash"] == REQUEST_TYPE and
                                  e["name"].endswith("snd_wp_gaxe_com")))[0]
    rows = {struct.unpack_from("<H", source, at)[0]: source[at:at+132]
            for at in range(52, 52 + 132*struct.unpack_from("<I", source, 8)[0], 132)}
    start, stop = rows[0x4A], rows[0x56]
    if [i for i in range(132) if start[i] != stop[i]] != [0, 8] or (start[8], stop[8]) != (1, 2):
        raise ValueError("Unexpected native scoped stop command")
    play, variants = RISE_SOUND_REQUESTS[SHIELD_LOOP_EVENT]
    count = struct.unpack_from("<I", req, 8)[0]
    directory = 52 + 132*count
    if play != count-1 or variants != 1 or struct.unpack_from("<I", req, 32)[0] != directory:
        raise ValueError("Expected the shield loop at the end of the sound bank")
    command = bytearray(req[52 + 132*play:directory])
    struct.pack_into("<H", command, 0, count)
    command[8] = stop[8]
    new_dir = directory + len(command)
    name = RESOURCE.encode("ascii") + b"\0"
    end = (new_dir+4+len(name)+15) & ~15
    result = req[:directory] + command + struct.pack("<I", new_dir+4) + name
    struct.pack_into("<I", result, 8, count+1)
    struct.pack_into("<5I", result, 32, new_dir, end, end, end, end)
    return result.ljust(end, b"\0")


def build(output, report, tool, work):
    layout = requests()
    names = {bank for _, bank, _ in layout}
    events = {bank: COMMON if bank == AXE else bank for bank in names}
    def bank_path(name):
        return f"sound/wwise/{name}.bnk.2.nsw"
    blobs = read_dump(RISE_PAK.parent, [bank_path(x) for x in sorted({"init", *events.values()})] +
                      [bank_path(x + "_media") for x in sorted(names)])
    graphs = {name: parse_bank(blobs[bank_path(name)], name, work, tool)
              for name in {"init", *events.values()}}
    media = {name: bank_media(blobs[bank_path(name + "_media")]) for name in names}
    sources, clips, curves = {}, {}, []
    for index, (event, name, wem) in enumerate(layout):
        key = events[name], event
        graph = graphs[key[0]]
        if key not in sources:
            sources[key] = {fields(graph[leaf], "sourceID")[0]: leaf for leaf in playable_nodes(graph, event)}
            expected = {w for e, n, w in layout if (events[n], e) == key}
            if expected != set(sources[key]):
                raise ValueError(f"Incomplete event branch for {event}")
        clips[wem] = media[name][wem]
        leaf = sources[key][wem]
        if event == SHIELD_LOOP_EVENT:
            if parameters(graph[leaf])[0].get(58) != 0 or loop_bounds(clips[wem]) != (36258, 244458):
                raise ValueError("Changed source shield loop or RIFF bounds")
        curves.append(dict(request=index, event=event, definition=key[0], media_bank=name, wem=wem,
                           **hierarchy(graph, graphs["init"], leaf)))
    raw_file = work / "bank.arc"
    write_audio(raw_file, clips, GU, work, events={i: [(row["wem"], 0)] for i, row in enumerate(curves)},
                resource=RESOURCE, first_key=FIRST_NOTE)
    raw = raw_file.read_bytes()
    catalog = entries(raw)
    path = RESOURCE.replace("\\", "/")
    bflags, sbkr = catalog[path, BANK_TYPE]
    rflags, srqr = catalog[path, REQUEST_TYPE]
    bank, req = bytearray(sbkr), bytearray(srqr)
    voice_at, stems = 32, []
    for i, row in enumerate(curves):
        wave_name = f"sound/se/forge/rise_cb/wav/w{row['wem']}"
        wav = samples(catalog[wave_name, WAVE_TYPE][1])
        row["raw_rms80_dbfs"] = short_rms(wav)
        row["raw_peak_dbfs"] = peak(wav)
        gain = row["actor_db"] + row["bus_db"] + row["random_db_max"]
        row["nominal_db"] = gain
        stems.append(wav * linear(gain))
        name, sep, _ = bank[voice_at:].partition(b"\x00")
        params = voice_at + len(name) + len(sep) + 4
        if (name.decode("ascii").replace("\\", "/") != wave_name or
                bank[params+71:params+74] != bytes([FIRST_NOTE+i]*3)):
            raise ValueError(f"Unexpected GU instrument for request {i}")
        lo, hi = row["pitch_min"], row["pitch_max"]
        # GU volume randomization at BE5A8C multiplies the voice by a
        # linear fraction in [byte6/127, byte7/127]. Keep its upper end in
        # SRQR so a Wwise range with a positive maximum fits in the bank.
        level_min = round(127 * linear(row["random_db_min"] - row["random_db_max"]))
        bank[params+6:params+8] = bytes((level_min, 127))
        bank[params + 1] = 1 | (4 if lo != hi else 0) | (2 if level_min < 127 else 0)
        row["gu_level_min_127"] = level_min
        struct.pack_into("<3h", bank, params + 12, 0 if lo != hi else lo, lo, hi)
        voice_at = params + 76
        struct.pack_into("<i", req, 52 + 132*i + 44, row["pitch_cents"])
    if len(bank) != voice_at + 8:
        raise ValueError("Unexpected GU volume-group tail")
    native, slots = gu_reference_waves(GU, {READY_FLASH_SOUND: "gaxe_fx", 65: "gaxe_whoosh"}), {}
    # Reproduce the source-to-GU levels of the older bank. The separate
    # confirmation/impact pass protects the mix including the newly routed slam.
    for slot, frame, kind, fallback, _, _, event, _ in feedback_timeline(timeline(include_slam=False)):
        if kind != WEAPON:
            continue
        if event == "-":
            if fallback != READY_FLASH_SOUND:
                raise ValueError(f"Unmeasured native sound in slot {slot}")
            rng = len(stems), 1
        else:
            rng = sound_range(slot, int(event))
        slots.setdefault(slot, set()).add((round(frame * RATE/60), *rng))
    for slot in (25, 31):
        slots.setdefault(slot, set()).add((0, *sound_range(slot, SWAP_ACCENT)))
    loop_windows = []
    for slot, start, _, event, end in shield_sound_keys():
        if end is None:
            continue
        if event != SHIELD_LOOP_EVENT:
            raise ValueError(f"Unrecognized shield loop in slot {slot}")
        signal = stems[RISE_SOUND_REQUESTS[event][0]]
        span = round((end - start) * RATE / 60)
        if span >= 244458:
            raise ValueError(f"Shield loop in slot {slot} reaches the authored repeat point")
        index = len(stems) + 1 + len(loop_windows)
        loop_windows.append(signal[:span])
        slots.setdefault(slot, set()).add((round(start * RATE / 60), index, 1))
    # One overall scale preserves the relative source gains. Use GU's own sword
    # sweep as the absolute reference, then reserve room for overlapping cues.
    source_swings = [short_rms(stems[i]) for i, row in enumerate(curves)
                     if row["event"] == 1458032781 and i in (1, 2)]
    offset = short_rms(native[65][0]) - float(np.median(source_swings))
    for _ in range(8):
        highest, worst_slot = composite_peak([*(stem*linear(offset) for stem in stems),
                                              native[READY_FLASH_SOUND][0],
                                              *(stem*linear(offset) for stem in loop_windows)], slots)
        if highest <= -3.0 + 1e-5:
            break
        offset -= max(.05, highest + 3.)
    else:
        raise ValueError("Unable to reserve the dry-mix headroom")
    # Compress the difference in the two sweeps' short-body levels at 3:1,
    # as a GU calibration. This is static gain, not the Rise master DSP.
    boosts = {}
    for event in SWEEP_EVENTS:
        first, count = RISE_SOUND_REQUESTS[event]
        body = float(np.median([short_rms(stem) for stem in stems[first:first+count]])) + offset
        boosts[event] = min(SWEEP_MAX_BOOST, max(0., (SWEEP_BODY_REFERENCE-body) * (1.-1./3.)))
    compensated = [stem * linear(offset + boosts.get(row["event"], 0.))
                   for stem, row in zip(stems, curves, strict=True)]
    highest, worst_slot = composite_peak([*compensated, native[READY_FLASH_SOUND][0],
                                          *(stem*linear(offset) for stem in loop_windows)], slots)
    if highest > -3.0 + 1e-5:
        raise ValueError(f"Foreground sweep compensation exceeds the mix ceiling in slot {worst_slot}")
    for i, row in enumerate(curves):
        row["sweep_compensation_db"] = boosts.get(row["event"], 0.)
        gain = row["nominal_db"] + offset + row["sweep_compensation_db"]
        row.update(gu_gain_db=gain, gu_rms80_dbfs=row["raw_rms80_dbfs"] + gain,
                   gu_peak_dbfs=row["raw_peak_dbfs"] + gain)
        struct.pack_into("<ff", req, 52 + 132*i + 36, gain, gain + row["game_aux_db"])
    req = add_shield_stop(req)
    catalog[path, BANK_TYPE] = bflags, bank
    catalog[path, REQUEST_TYPE] = (rflags & 0xe0000000) | len(req), req
    result = repack(raw, catalog)
    if entries(result)[path, REQUEST_TYPE][1] != req or entries(result)[path, BANK_TYPE][1] != bank:
        raise ValueError("GU sound-bank round trip failed")
    output.write_bytes(result)
    with report.open("w", encoding="utf8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=curves[0], delimiter="\t", lineterminator="\n")
        writer.writeheader()
        writer.writerows({k: f"{v:.3f}" if isinstance(v, float) else v for k, v in row.items()}
                         for row in curves)
    print(f"{len(curves)} playable requests + 1 scoped stop, {len(clips)} WEMs, {len(slots)} sounding slots, "
          f"source-to-GU {offset:+.2f} dB, maximum-gain/nominal-pitch overlap "
          f"{highest:.2f} dBFS in slot {worst_slot}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--report", required=True, type=Path)
    parser.add_argument("--wwiser", type=Path, default=WWISER)
    args = parser.parse_args()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cb_source_mix_", dir=args.output.parent) as tmp:
        build(args.output, args.report, args.wwiser, Path(tmp).resolve())
