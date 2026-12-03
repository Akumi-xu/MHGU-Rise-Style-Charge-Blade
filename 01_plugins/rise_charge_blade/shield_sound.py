"""Read the separate Sunbreak shield equipment track, synchronized by WeaponMotionType.Auto."""
from functools import lru_cache

from build_draw_mounts import MHR_MOTION_FORMAT_CODEC
from build_motions import EXTENDED_MOTIONS, MOTIONS, Pak, RISE_PAK

SHIELD_EVENTS = {1854049278: 3965925914, 1170376561: 2534204683, 1218285078: 3459115293}
LOOP_TRIGGER = 1218285078


@lru_cache(maxsize=1)
def shield_sound_keys():
    """(body slot, start frame, trigger, event, exclusive loop end or None)."""
    slots = dict(MOTIONS + EXTENDED_MOTIONS)
    pak = Pak(RISE_PAK)
    rows = []
    try:
        for entry in (10225, 69064):
            doc = MHR_MOTION_FORMAT_CODEC.parse(pak.data(entry), label="Charge Axe Sub equipment")
            for clip in doc.slots:
                if clip.motion_id not in slots or not clip.payload:
                    continue
                for seq in clip.payload.value.sequences:
                    for node in seq.clip.root.children:
                        props = {p.name: p.keys for p in node.properties}
                        keys = props.get("_TriggerId", ())
                        if node.name == "snow.wwise.SoundLoopTriggerTracks":
                            if (len(keys) != 2 or not all(k.value == LOOP_TRIGGER for k in keys)
                                    or not all(k.value == 0xffffffff for k in props["_StopTriggerId"])
                                    or keys[1].frame <= keys[0].frame):
                                raise ValueError(f"Changed shield loop in MOT {clip.motion_id}")
                            start, end = keys
                            rows.append((slots[clip.motion_id], start.frame, start.value,
                                         SHIELD_EVENTS[start.value], end.frame))
                        elif node.name == "snow.wwise.SoundTriggerTracks":
                            rows.extend((slots[clip.motion_id], k.frame, k.value, SHIELD_EVENTS[k.value], None)
                                        for k in keys)
    finally:
        pak.f.close()
    return tuple(sorted(rows))
