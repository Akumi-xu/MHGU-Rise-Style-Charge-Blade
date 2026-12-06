"""Read the powered axe's motion gates and the two visible shield ribbons."""
from build_counter_bursts import document_data, read_efx
from build_draw_mounts import MHR_MOTION_FORMAT_CODEC
from build_motions import EXTENDED_MOTIONS, MOTIONS, Pak, RISE_PAK
from rise_hud_inputs import read_dump


def build_saw_trails(output, local_source_feedback=False):
    source = Pak(RISE_PAK)
    try:
        document = MHR_MOTION_FORMAT_CODEC.parse(source.data(87161), label="Charge Axe")
    finally:
        source.f.close()
    slots = dict(MOTIONS + EXTENDED_MOTIONS)
    gates = {}
    ranges = {"50-510": {}, "50-502": {}, "50-503": {}}
    phial_windows = {}
    for clip in document.slots:
        if clip.motion_id not in slots or not clip.payload:
            continue
        for sequence in clip.payload.value.sequences:
            for index, track in enumerate(sequence.clip.root.children):
                if track.name != "via.effect.script.VFXRangeTrack":
                    continue
                keys = next(prop.keys for prop in track.properties if prop.name == "EffectId")
                if not keys:
                    continue
                bank, effect = map(int, keys[0].value.split("-"))
                if bank != 50 or not any(base <= effect < base + 6 for base in (10, 20, 30)):
                    continue
                family, element = divmod(effect, 10)
                meta = sequence.tracks[index]
                mask = meta.filter_page1
                if mask not in (1 << element, 64 << element) or any(
                        getattr(meta, f"filter_page{page}") for page in (0, 2, 3, 4, 5)):
                    raise ValueError(f"Changed Charge Axe sequence filter on MOT {clip.motion_id}")
                # Single keys launch an effect with its own life. The GU
                # lightning sample uses the donor's eight keep + eight fade.
                end = keys[-1].frame if len(keys) > 1 else keys[0].frame + 16
                window = (slots[clip.motion_id], int(keys[0].frame), int(end), family, mask >= 64)
                phial_windows.setdefault(window, set()).add(element)
            children = [sequence.clip.root]
            while children:
                track = children.pop()
                children.extend(track.children)
                if track.name == "via.effect.script.VFXRangeTrack":
                    for prop in track.properties:
                        if prop.name != "EffectId" or not prop.keys or prop.keys[0].value not in ranges:
                            continue
                        first, last = prop.keys
                        if last.value != first.value or not (first.frame.is_integer() and last.frame.is_integer()):
                            raise ValueError(f"Unexpected shield effect range on MOT {clip.motion_id}")
                        ranges[first.value][clip.motion_id] = int(first.frame), int(last.frame)
                if not track.name.endswith(".ChargeAxeChainsawRunTrack"):
                    continue
                keys, = [prop.keys for prop in track.properties if prop.name == "_Flag"]
                opened = None
                for key in keys:
                    if key.value and opened is None:
                        opened = key.frame
                    if not key.value and opened is not None:
                        if clip.motion_id in gates or not (opened.is_integer() and key.frame.is_integer()):
                            raise ValueError(f"Unexpected saw window on MOT {clip.motion_id}")
                        gates[clip.motion_id] = int(opened), int(key.frame)
                        opened = None
                if opened is not None:
                    raise ValueError(f"Unclosed saw window on MOT {clip.motion_id}")
    if gates.get(356) != (20, 55) or gates.get(157) != (0, 68):
        raise ValueError("Changed source saw gates")
    efx = "vfx/editor/efd_pl/efd_c-axe/efd_0004_c-axe_30_0000.efx.2818730"
    entries = document_data(read_efx(read_dump(RISE_PAK.parent, [efx])[efx], efx))["entries"]
    sparks = []
    for entry in entries:
        fields = {a["type"]: a["fields"] for a in entry["attributes"]}
        if fields.get("UVSequence", {}).get("UVSPath") == "vfx/mtu/tex_0004_cm_01_0110.uvs":
            if fields["ParentOptions"]["BoneName"] != "_j003" or fields["Life"]["KeepFrame"] != [20, 20]:
                raise ValueError("Changed saw ribbon mount or timing")
            sparks.append((fields["Transform3D"]["LocalPosition"][0], fields["TypeRibbonFollow"]["Color"]))
    if len(sparks) != 2 or sparks[0][1] != sparks[1][1]:
        raise ValueError("Changed saw ribbon pair")
    lines = ["/* Source motion ranges, with exclusive end frames. */",
             f"enum {{ SOURCE_SWORD_CHARGE_SPARK = {int(local_source_feedback)} }};",
             "struct ShieldFxWindow { unsigned char first, end; };"]
    for name, windows in (("saw_run_windows", gates), ("saw_ribbon_windows", ranges["50-510"]),
                          ("shield_spark_windows", ranges["50-502"]),
                          ("sword_charge_spark_windows", ranges["50-503"])):
        lines.append(f"static const struct ShieldFxWindow {name}[] = {{")
        for motion, (start, end) in sorted(windows.items(), key=lambda item: slots[item[0]]):
            lines.append(f"    [{slots[motion]}] = {{{start}, {end}}}, /* MOT {motion} */")
        lines += ["};", ""]
    lines.append("static const struct { unsigned short slot; unsigned char first, end, family, needs_bottle; }"
                 " shield_phial_windows[] = {")
    for (slot, start, end, family, bottle), elements in sorted(phial_windows.items()):
        if elements != set(range(6)):
            raise ValueError(f"Incomplete phial filter variants in slot {slot}")
        lines.append(f"    {{{slot}, {start}, {end}, {family - 1}, {int(bottle)}}}, /* 50:{10*family}-{10*family+5} */")
    lines += ["};", ""]
    output.write_text("\n".join(lines), encoding="ascii")
    return sparks[0][1]
