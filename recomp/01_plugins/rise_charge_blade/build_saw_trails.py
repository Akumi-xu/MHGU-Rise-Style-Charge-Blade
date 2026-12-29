"""Read the powered axe's motion gates and the two visible shield ribbons."""
import math
from build_counter_bursts import document_data, read_efx
from build_draw_mounts import MHR_MOTION_FORMAT_CODEC
from build_motions import EXTENDED_MOTIONS, MOTIONS, MotionList, Pak, RISE_PAK
from rise_hud_inputs import read_dump
from rise_motion import qmul, qnorm, qrotate


def release_shield_keys(source, sparks, windows, slots):
    """Export the actual sub-weapon angles, not a second spin on the main MOT."""
    from build_saw_weapon import equipment_slot_map
    weapons=equipment_slot_map()
    output = [
        f"enum {{ SAED_AIR_ATTACK_SLOT = {slots[168]}, SAED_AIR_LOOP_SLOT = {slots[169]},",
        f"       SAED_SHIELD_CLIP = {weapons[133]}, SAED_AIR_SHIELD_CLIP = {weapons[168]},",
        f"       SAED_AIR_LOOP_CLIP = {weapons[169]} }};",
        "struct DischargeRotorKey { short phase, y, z; };",
    ]
    for mot in (133,168):
        first,end=windows[mot]
        if (first,end)!=((31,113) if mot==133 else (0,91)):
            raise ValueError(f"Unexpected 50:510 window on {mot}")
        curves=source.curves(mot, {"_j001","_j002","_j003"}, allow_scale=True)
        output.append(f"/* hunter {slots[mot]}, shield {weapons[mot]} */")
        output.append(f"static const struct DischargeRotorKey discharge_{mot}[] = {{")
        for f in range(end+1):
            root=curves["_j001",1].sample(f)
            rotor=curves["_j002",1].sample(f)
            x,y,z=qrotate(qnorm(qmul(root,rotor)), (1.,0.,0.))
            if abs(y)>.002:
                raise ValueError("A tilted rotor requires the full rotation matrix")
            phase=round(math.atan2(z,x)*32768/math.pi)
            phase=(phase+32768)%65536-32768
            scale=curves["_j001",2].sample(f)
            offset=qrotate(root,tuple(a*b for a,b in zip(curves["_j002",0].sample(f),scale)))
            origin=curves["_j001",0].sample(f)
            py,pz=(round((origin[k]+offset[k])*100) for k in (1,2))
            output.append(f"    {{{phase},{py},{pz}}},")
        output.append("};")
        # _j003 is the first wing. Both follow emitters live on that same
        # joint. Its two opposite tip offsets have unequal radii.
        wing = curves["_j003",0]
        offsets = {tuple(sorted(round((wing.sample(f)[0]+p)*100) for p,_ in sparks))
                   for f in range(first, end)}
        if len(offsets) != 1:
            raise ValueError("Moving tip anchors require per-frame offsets")
        tips = offsets.pop()
        if not tips[0]<0<tips[1]:
            raise ValueError("Expected opposite shield tip locations")
        output.append(f"static const int8_t discharge_tips_{mot}[] = {{{tips[0]}, {tips[1]}}};")
    return output


def build_saw_trails(output, local_source_feedback=False):
    source = Pak(RISE_PAK)
    try:
        document = MHR_MOTION_FORMAT_CODEC.parse(source.data(87161), label="Charge Axe")
        # Match the local rotor rotation when chaining into another attack
        # during MOT 702. q and -q describe the same rotation.
        shield = MotionList(source.data(10225))
        special = MotionList(source.data(22236))
        loop, coast = (special.curves(m, {"_j002"}, allow_scale=True)["_j002", 1] for m in (701,702))
        def closest(q):
            return max(range(24), key=lambda f: abs(sum(a*b for a,b in zip(q,loop.sample(f)))))
        restart = [closest(coast.sample(f)) for f in range(46)]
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
             "struct ShieldFxWindow { unsigned char first, end; };",
             "static const unsigned char saw_restart[] = {" + ",".join(map(str,restart)) + "};"]
    lines += release_shield_keys(shield, sparks, ranges["50-510"], slots)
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
