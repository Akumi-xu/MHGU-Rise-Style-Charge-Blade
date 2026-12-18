"""Resolve Sunbreak weapon timeline keys to the installed GU Charge Blade sound/effect banks."""
import argparse
import csv
from pathlib import Path
import struct
import sys

from build_draw_mounts import MHR_MOTION_FORMAT_CODEC
from shield_sound import LOOP_TRIGGER, SHIELD_EVENTS, shield_sound_keys
from stage_cb_recorded_audio import LIVE_CUES, RECORDED_CUES
from build_motions import (EXTENDED_MOTIONS, FIELD_DIRECTIONAL_STARTS, MEDICINE_POSE_SLOT, MOTIONS,
                           Pak, RISE_PAK, ROOT, WIRE_MOTIONS, motion_sources)
from feedback_sounds import (FIELD_RIGHT_SLIDE_FIRST, FIELD_IMPACT_TRIGGERS,
                             FIELD_SOUND_FIRST, FIELD_SOUND_TRIGGERS,
                             GROUND_GUARD, GROUND_IMPACT_TRIGGER, GROUND_LANDING, GROUND_ROLL, GROUND_STOP, KAMURA_CHARGE_REQUEST,
                             LIGHT_TERRAIN_EVENT, PROP_TRIGGERS, ROLL_TERRAIN_SLOTS, TERRAIN_TRACKS,
                             ROLL_TERRAIN_TRIGGER, SCROLL_FOOTSTEP_TRIGGER, SLIDE_BRUSH, SLIDE_BRUSH_TRIGGER,
                             SLIDE_MATERIAL_FIRST, SLIDE_MATERIAL_RIGHT_FIRST, SLIDE_MATERIAL_WEL,
                             SLIDE_TERRAIN_EVENT, SLIDE_TERRAIN_SLOTS, SLIDE_TERRAIN_TRIGGER,
                             STOP_TERRAIN_EVENT, STOP_TERRAIN_SLOTS, STOP_TERRAIN_TRIGGERS,
                             STEAM_B_REQUEST, SWORD_READY_EVENT, SWORD_READY_TRIGGER, SWAP_ACCENT, SWAP_SWEEP,
                             WALL_CLIMB_EVENT, WALL_CLIMB_TRIGGER, WALL_STEP_EVENT, WALL_STEP_SLOTS, WALL_STEP_TRIGGERS,
                             WEAPON_TRIGGERS, WIND_SOUND_KEYS, field_sound_range, request_layout)

sys.path.insert(0, str(ROOT / "01_plugins/sharpness_hud"))
from rise_hud_inputs import read_dump

WEL = "sound/asset/pl/pl_wp/c_axe/eventlist/pl_wp_c_axe_"
VOICE_WEL = "sound/asset/pl/pl_voice/eventlist/"
PROP_WEL = "sound/asset/pl/pl_com/eventlist/pl_prop.wel.11"
# Unconditional pl_prop events on the local hunter's Movement culling track.
# Material footsteps and armor-dependent rustle use separate Wwise switches.
CULLING_PROPS = {1129427997, 3818782016, 2370186077, 2329945277}
READY_FLASH_SOUND = 64  # GU gaxe_fx, the native metallic shield flash.
VENT_SOUND = 79  # Historical gaxe_air role used to rebuild the earlier bank.
# The shield's Sub MOT plays this pressure sound three frames before 50:100.
VENT_BEATS = {(87, 6, 1170376561), (245, 140, 1170376561)}
VENT_EVENTS = (SHIELD_EVENTS[1854049278], SHIELD_EVENTS[1170376561])
STEAM_BEATS = {(55, 24), (87, 9), (245, 143)}
GP_VENT_SOUND = 76  # GU gaxe_spark on both stock guard-point morphs.
SWORD_READY_RANGE = (25., 50.)
SWORD_READY_NATIVE = 81  # GU gaxe_festa_tame. Hold/release uses the native sequence.
COUNTER_WIRE_CONFIRM_EVENT = 1132506516
# These WEL events also occur as redundant layers at the start of a
# swing, in movement clips and on landing. Keep only the actual attack
# beats. In particular MOT 106 has two 757822644 keys, but only the second
# cut has no main sweep of its own. The two air entries are alternatives.
ADDITIONAL_SWORD_SWEEPS = (3899135103, 2622706602, 1186626749)
ATTACK_SWEEPS = {
    # (Bank 100 MOT, source frame): WEL trigger
    (106, 27): 757822644,  # charged double slash, second strike
    (108, 28): 757822644,  # roundslash, also axe-to-sword and shield boost
    (112, 71): 757822644, (113, 47): 757822644,  # forward/back sliding slash
    (114, 69): 757822644, (115, 68): 757822644,  # left/right sliding slash
    (118, 57): 757822644,  # condensed element slash
    (153, 106): 757822644, (154, 80): 3840723867,  # counter morph slash
    (163, 78): 757822644,  # axe hopper slam
    (120, 5): 3840723867, (136, 14): 3840723867,  # jumping sword slash
    (103, 24): 3840723867,  # forward slash, after its approach
}
# TriggerId: (Wwise event, GU common request). Collision, phial explosions,
# footsteps and persistent loops are routed separately by GU.
SOUNDS = {
    1367067280: (3077569812, 69),   # weapon mechanism
    3044143141: (3116360214, 69),   # mechanism return
    2337544714: (1458032781, 65),   # weapon sweep
    3116064345: (2315474392, 65),   # axe sweep
    3097991280: (4104473445, 69),   # axe preparation
    2250052962: (3834141367, 74),   # discharge preparation
    895985115: (3895443711, 69),    # weapon handling
    2407696486: (1181398706, 69),   # latch
    1264369235: (1127642649, 76),   # latch completion
    3174895132: (464210792, 74),    # charge
    1054982560: (1581932623, 79),   # pl_wire_action cast
    3980404286: (1132506516, 76),   # pl_wire_action second cue
    SLIDE_BRUSH_TRIGGER: (SLIDE_BRUSH, 79),  # pl_prop cloth/air brush
    **WEAPON_TRIGGERS,
    **PROP_TRIGGERS,
}
# First request and variant count in the optional local Sunbreak bank.
# Requests 0–9 are also present in the original ten-sample bank.
RISE_SOUND_REQUESTS = {
    3077569812: (0, 1),
    1458032781: (1, 2),
    3116360214: (3, 3),
    1181398706: (6, 1),
    1127642649: (7, 1),
    3834141367: (8, 1),
    3895443711: (9, 1),
    2315474392: (10, 2),
    4104473445: (12, 3),
    464210792: (15, 1),
    1581932623: (16, 1),
    1132506516: (17, 1),
}
extra_requests, cue_aliases = request_layout()
RISE_SOUND_REQUESTS.update(extra_requests)


def sound_range(slot, event):
    return cue_aliases.get((slot, event), RISE_SOUND_REQUESTS.get(event, (0, 0)))
# These triggers are in pl_vo's WEL. Use a matching kind of exertion from
# the selected GU hunter, including for contextual Rise lines without GU dialogue.
VOICES = {
    4054735570: (4008448121, 1),  # 0x61, short release
    1014635066: (451867066, 1),   # 0x62, short exertion
    129547668: (3574193782, 1),   # 0x62, alternate short exertion
    1463743138: (3492000509, 2),  # 0x63, lift, launch and guard exertion
    169030182: (1818491039, 3),   # 0x64, heavy strike or discharge
    3244232355: (185256723, 3),   # 0x64, alternate heavy exertion
    3895781327: (3753887106, 3),  # 0x64, alternate heavy exertion
    880100153: (2923906209, 3),   # 0x64, alternate heavy exertion
    2122293626: (2403101153, 2),  # contextual finish or landing
    2333930317: (2403101153, 2),  # alternate trigger for the same line
    1775878619: (360073383, 2),   # contextual late hang exertion
}
# EffectId selects a GU effect and its route. Slash flashes use group 2.
# The sword charge uses GU's mounted group 1 cue and both ends of the range.
WEAPON, BLADE, SHIELD, VOICE, CHARGE_START, CHARGE_END, GROUND, STEAM, STEAM_SOUND, CASING, SPARK, FIELD_SOUND, TERRAIN_SOUND, SCROLL_FOOTSTEP, LIGHT_TERRAIN, WALL_SOUND = range(1, 17)
RECORDED_SOUND = 17
EFFECTS = {
    "50-0": (0, CASING),
    "50-502": (650, SHIELD),
    "50-503": (500, CHARGE_START),
    "50-70": (622, SHIELD),
}
GROUND_DUST_MOTIONS = {118, 119, 125, 127, 133}
GROUND_STEP_EFFECTS = {"0-11", "0-20"}
SCROLL_EVADE_MOTIONS = {615, 616, 617, 618, 625, 626, 627, 628}


# GU uses a short attack grunt (1), lifting/launch exertion (2), and a
# forceful strike (3). Keep one performance at the committed action beat,
# with no voice assigned to ordinary movement, recovery or guard holds.
VOICE_BEATS = {
    100: {
        101: (13, 1),          # sword weak slash
        103: (17, 1),          # sword follow-up
        106: (26, 2),          # second strike of the charged slash
        112: (59, 1), 113: (47, 1), 114: (63, 1), 115: (56, 1),  # sliding slashes
        116: (43, 3),          # counter morph follow-through
        118: (53, 3), 119: (66, 3),  # axe slams
        125: (63, 3), 126: (37, 2),  # rushing axe and upswing
        128: (37, 2), 129: (71, 3),  # elemental rounds
        131: (40, 3), 133: (106, 3), # AED / SAED
        154: (73, 3), 157: (19, 2),  # charged sword / airborne attack
        162: (9, 2),           # successful Counter Peak Performance
        163: (71, 3), 165: (14, 2), 166: (18, 3), 168: (47, 3),  # Axe Hopper attacks
        175: (19, 2), 178: (20, 3), 356: (19, 2),  # Air Dash
        347: (66, 3), 348: (66, 3), # axe draw attacks
    },
    4: {130: (7, 1), 131: (34, 2)},  # emergency Wirefall only
}

# Switch Skill Swap's common motion cues from the existing LS port.
# The axe uses the same stance accents as the drawn sword variant.
SWAP_BEATS = ((4, 250, 27, 17, 42), (4, 251, 28, 17, None),
              (100, 619, 38, 17, 40), (100, 629, 37, 17, 40))


def feedback_timeline(rows):
    matched_voice_beats = set()
    previous_effect = {}
    for slot, frame, kind, value, motion, key, event, bank in rows:
        if kind == WEAPON and key.isdigit() and int(key) in WIND_SOUND_KEYS:
            continue
        if kind == VOICE:
            voice = VOICE_BEATS.get(bank, {}).get(motion)
            if voice is None or abs(voice[0] - frame) > .01:
                continue
            matched_voice_beats.add((bank, motion))
            value = voice[1]
        elif kind in (BLADE, SHIELD, SPARK):
            target = (slot, kind, value)
            if frame - previous_effect.get(target, -10.0) <= 1.1:
                continue
            previous_effect[target] = frame
        yield slot, frame, kind, value, motion, key, event, bank
    if matched_voice_beats != {(bank, mot) for bank, beats in VOICE_BEATS.items() for mot in beats}:
        raise ValueError("Missing an authored hunter voice beat")
    for bank, motion, slot, sweep, accent in SWAP_BEATS:
        yield slot, sweep, WEAPON, 65, motion, "shared_swap_sweep", str(SWAP_SWEEP), bank
        if accent is not None:
            yield slot, accent, WEAPON, 76, motion, "shared_swap_accent", str(SWAP_ACCENT), bank
    # A cast snap follows the wire line's F20 start. The confirmation
    # belongs to the success motion so a missed guard cannot play it.
    for slot, motion in ((244,160), (245,161)):
        yield slot, 20, WEAPON, 79, motion, "counter_silk_cast", "1581932623", 100
    yield 246, 0, WEAPON, 76, 162, "counter_contact", "1689732426", 100
    # The success branch has a delayed charge effect and no second wire key.
    # Reuse the shared wire confirmation sample at the charge beat.
    yield 246, 10, WEAPON, 76, 162, "counter_silk_confirmation", str(COUNTER_WIRE_CONFIRM_EVENT), 100
    # Pair the native shield flash sound with the first Ready Stance flash.
    # An axe entry crosses F10 in 173 and enters 170 at F14; a sword starts in 170.
    for slot, motion in ((77, 173), (78, 170)):
        yield slot, 10, WEAPON, READY_FLASH_SOUND, motion, "ready_shield_flash", "-", 100
    # FSM 4054 calls the ready-success effect on entry to the charged double slash.
    yield 167, 0, BLADE, 650, 106, "ready_slash_success", "-", 100


def nodes(node):
    yield node
    for child in node.children:
        yield from nodes(child)


def timeline(unmapped=None, *, banks=None, culling_props=True, include_slam=True, include_sword_ready=True,
             local_source_feedback=False):
    names = [WEL + name + ".wel.11" for name in ("com", "epvsp")]
    names.append("sound/asset/pl/pl_com/eventlist/pl_wire_action.wel.11")
    names.append(PROP_WEL)
    if local_source_feedback:
        names.append(SLIDE_MATERIAL_WEL)
    names.extend(VOICE_WEL + name + ".wel.11" for name in ("pl_vo", "pl_vo_event"))
    sources = {WEAPON: {}, VOICE: {}}
    for name, data in read_dump(RISE_PAK.parent, names).items():
        route = VOICE if name.startswith(VOICE_WEL) else WEAPON
        triggers = sources[route]
        expected = VOICES if route == VOICE else SOUNDS
        count, = struct.unpack_from("<I", data, 512)
        if len(data) != 516 + 62 * count:
            raise ValueError(f"Unrecognized WEL record table in {name}")
        for offset in range(516, len(data), 62):
            trigger, event = struct.unpack_from("<II", data, offset)
            if trigger == 0xffffffff:
                continue
            if trigger in expected and trigger in triggers and triggers[trigger] != event:
                raise ValueError(f"Ambiguous Wwise trigger {trigger}")
            triggers[trigger] = event
    for route, mapping in ((WEAPON, SOUNDS), (VOICE, VOICES)):
        for trigger, (event, _) in mapping.items():
            if sources[route].get(trigger) != event:
                raise ValueError(f"WEL changed for trigger {trigger}")
    default_banks = banks is None
    if default_banks:
        slots = {0: {}, 4: {}, 100: {}}
        for bank, motion, slot in motion_sources(100, 0, 4):
            # Blended field locomotion and the medicine pose use GU movement
            # and item routing. Neither has a unique Rise playback timeline.
            if slot in FIELD_DIRECTIONAL_STARTS or slot == MEDICINE_POSE_SLOT:
                continue
            if motion in slots[bank]:
                raise ValueError(f"Ambiguous sound donor for {bank}/{motion}")
            slots[bank][motion] = slot
        banks = [(bank, entry, slots[bank]) for bank, entry in ((100, 87161), (4, 9001), (0, 33641))]
    rows = set()
    steam_seen = set()
    slam_seen = False
    sword_ready_seen = False
    pak = Pak(RISE_PAK)
    try:
        documents = [(bank, MHR_MOTION_FORMAT_CODEC.parse(pak.data(entry), label=f"Charge Axe bank {bank}"), slots)
                     for bank, entry, slots in banks]
    finally:
        pak.f.close()
    for bank, doc, slots in documents:
        for motion in doc.slots:
            if motion.motion_id not in slots or not motion.payload:
                continue
            for seq_index, seq in enumerate(motion.payload.value.sequences):
                for track_index, node in enumerate(nodes(seq.clip.root)):
                    if (include_sword_ready and default_banks and bank == 100 and motion.motion_id == 104 and
                            node.name == "snow.wwise.SoundLoopTriggerTracks"):
                        keys = {prop.name: [(key.frame, key.value) for key in prop.keys]
                                for prop in node.properties}
                        if (sword_ready_seen or keys.get("_TriggerId") != [(f, SWORD_READY_TRIGGER) for f in SWORD_READY_RANGE] or
                                keys.get("_StopTriggerId") != [(f, 0xffffffff) for f in SWORD_READY_RANGE]):
                            raise ValueError("Unexpected sword charge sound range")
                        rows.add((slots[104], SWORD_READY_RANGE[0], WEAPON, SWORD_READY_NATIVE, 104,
                                  str(SWORD_READY_TRIGGER), str(SWORD_READY_EVENT), bank))
                        sword_ready_seen = True
                    if (include_slam and default_banks and bank == 100 and motion.motion_id == 133 and
                            node.name == "snow.wwise.SoundLoopTriggerTracks"):
                        trigger_keys = [(key.frame, key.value) for prop in node.properties
                                        if prop.name == "_TriggerId" for key in prop.keys]
                        if trigger_keys == [(109., GROUND_IMPACT_TRIGGER), (134., GROUND_IMPACT_TRIGGER)]:
                            stop_keys = [(key.frame, key.value) for prop in node.properties
                                         if prop.name == "_StopTriggerId" for key in prop.keys]
                            if stop_keys != [(109., 0xffffffff), (134., 0xffffffff)] or slam_seen:
                                raise ValueError("Unexpected SAED ground impact range")
                            event, request = SOUNDS[GROUND_IMPACT_TRIGGER]
                            # The Wwise event plays a one-shot. F134 ends its authored range.
                            rows.add((slots[133], 109., WEAPON, request, 133,
                                      str(GROUND_IMPACT_TRIGGER), str(event), bank))
                            slam_seen = True
                    is_sound = node.name in ("snow.wwise.SoundTriggerTracks", "snow.wwise.SoundBakeTriggerTracks")
                    is_dialogue = node.name == "snow.wwise.SoundSituationVoiceTriggerTracks"
                    is_culling = node.name == "snow.wwise.SoundCullingTriggerTracks"
                    movement_frames = {key.frame for prop in node.properties if prop.name == "_Type"
                                       for key in prop.keys if key.value == "Movement"} if is_culling else set()
                    impact_frames = {key.frame for prop in node.properties if prop.name == "_Type"
                                     for key in prop.keys if key.value == "Impact"} if is_culling else set()
                    footstep_frames = {key.frame for prop in node.properties if prop.name == "_Type"
                                       for key in prop.keys if key.value == "FootStep"} if is_culling else set()
                    for prop in node.properties:
                        if (is_sound or is_dialogue or is_culling) and prop.name == "_TriggerId":
                            for key in prop.keys:
                                slot = slots[motion.motion_id]
                                if key.value in VOICES:
                                    event, request = VOICES[key.value]
                                    rows.add((slots[motion.motion_id], key.frame, VOICE, request, motion.motion_id, str(key.value), str(event), bank))
                                elif ((is_sound or (culling_props and key.value in CULLING_PROPS and key.frame in movement_frames))
                                      and key.value in SOUNDS):
                                    event, request = SOUNDS[key.value]
                                    rows.add((slots[motion.motion_id], key.frame, WEAPON, request, motion.motion_id, str(key.value), str(event), bank))
                                elif (local_source_feedback and key.value in FIELD_SOUND_TRIGGERS and
                                      (is_sound or key.value in FIELD_IMPACT_TRIGGERS and key.frame in impact_frames)):
                                    event = FIELD_SOUND_TRIGGERS[key.value]
                                    if sources[WEAPON].get(key.value) != event:
                                        raise ValueError(f"Field sound WEL changed for {key.value}")
                                    rows.add((slots[motion.motion_id], key.frame, FIELD_SOUND, 0, motion.motion_id,
                                              str(key.value), str(event), bank))
                                elif (local_source_feedback and key.value == SLIDE_TERRAIN_TRIGGER and
                                      key.frame in impact_frames and slots[motion.motion_id] in SLIDE_TERRAIN_SLOTS):
                                    if sources[WEAPON].get(key.value) != SLIDE_TERRAIN_EVENT:
                                        raise ValueError(f"Terrain sound WEL changed for {key.value}")
                                    rows.add((slots[motion.motion_id], key.frame, TERRAIN_SOUND, 0, motion.motion_id,
                                              str(key.value), str(SLIDE_TERRAIN_EVENT), bank))
                                elif (local_source_feedback and bank == 100 and motion.motion_id in SCROLL_EVADE_MOTIONS and
                                      key.value == SCROLL_FOOTSTEP_TRIGGER and key.frame in footstep_frames):
                                    if sources[WEAPON].get(key.value) != LIGHT_TERRAIN_EVENT:
                                        raise ValueError(f"Scroll footstep WEL changed for {key.value}")
                                    rows.add((slots[motion.motion_id], key.frame, SCROLL_FOOTSTEP, 0, motion.motion_id,
                                              str(key.value), str(LIGHT_TERRAIN_EVENT), bank))
                                elif (local_source_feedback and slot in TERRAIN_TRACKS and
                                      key.value == TERRAIN_TRACKS[slot][0] and
                                      (is_sound or key.frame in impact_frames)):
                                    _, event, context = TERRAIN_TRACKS[slot]
                                    if sources[WEAPON].get(key.value) != event:
                                        raise ValueError(f"Terrain sound WEL changed for slot {slot}, key {key.value}")
                                    kind = LIGHT_TERRAIN if event == LIGHT_TERRAIN_EVENT else TERRAIN_SOUND
                                    rows.add((slot, key.frame, kind, context, motion.motion_id,
                                              str(key.value), str(event), bank))
                                elif (local_source_feedback and slot in ROLL_TERRAIN_SLOTS and
                                      key.value == ROLL_TERRAIN_TRIGGER and key.frame in impact_frames):
                                    if sources[WEAPON].get(key.value) != LIGHT_TERRAIN_EVENT:
                                        raise ValueError(f"Roll terrain sound WEL changed for {key.value}")
                                    rows.add((slot, key.frame, LIGHT_TERRAIN, GROUND_ROLL, motion.motion_id,
                                              str(key.value), str(LIGHT_TERRAIN_EVENT), bank))
                                elif (local_source_feedback and slot in STOP_TERRAIN_SLOTS and
                                      key.value in STOP_TERRAIN_TRIGGERS and key.frame in footstep_frames):
                                    if sources[WEAPON].get(key.value) != STOP_TERRAIN_EVENT:
                                        raise ValueError(f"Stop terrain sound WEL changed for {key.value}")
                                    rows.add((slot, key.frame, LIGHT_TERRAIN, GROUND_STOP, motion.motion_id,
                                              str(key.value), str(STOP_TERRAIN_EVENT), bank))
                                elif (local_source_feedback and slot in WALL_STEP_SLOTS and
                                      key.value in WALL_STEP_TRIGGERS and (is_sound or key.frame in footstep_frames)):
                                    if sources[WEAPON].get(key.value) != WALL_STEP_EVENT:
                                        raise ValueError(f"Wall contact sound WEL changed for slot {slot}")
                                    rows.add((slot, key.frame, WALL_SOUND, 0, motion.motion_id,
                                              str(key.value), str(WALL_STEP_EVENT), bank))
                                elif (local_source_feedback and slot == 428 and is_sound and
                                      key.value == WALL_CLIMB_TRIGGER):
                                    if sources[WEAPON].get(key.value) != WALL_CLIMB_EVENT:
                                        raise ValueError("Wall crest sound WEL changed")
                                    rows.add((slot, key.frame, WALL_SOUND, 1, motion.motion_id,
                                              str(key.value), str(WALL_CLIMB_EVENT), bank))
                                elif unmapped is not None:
                                    event = sources[WEAPON].get(key.value, sources[VOICE].get(key.value, "-"))
                                    unmapped.append((bank, motion.motion_id, slots[motion.motion_id], seq_index, track_index,
                                                     node.name, prop.name, f"{key.frame:g}={key.value}", event))
                        elif node.name == "via.effect.script.VFXRangeTrack" and prop.name == "EffectId" and prop.keys:
                            key = prop.keys[0]
                            slot = slots[motion.motion_id]
                            if bank == 100 and key.value == "50-100" and (slot, key.frame) in STEAM_BEATS:
                                rows.add((slot, key.frame, STEAM, 0, motion.motion_id, key.value, "-", bank))
                                steam_seen.add((slot, key.frame))
                                continue
                            # Rise's two foot-contact emitters use terrain variants. GU's
                            # common floor puff gives them a grounded equivalent.
                            if (key.value in GROUND_STEP_EFFECTS or
                                (bank == 100 and key.value == "0-0" and motion.motion_id in GROUND_DUST_MOTIONS)):
                                rows.add((slots[motion.motion_id], key.frame, GROUND, 1000, motion.motion_id,
                                          key.value, "-", bank))
                                continue
                            if bank == 100 and key.value in ("50-500", "50-501"):
                                rows.add((slot, key.frame, SPARK, int(key.value == "50-501"),
                                          motion.motion_id, key.value, "-", bank))
                                continue
                            if bank == 100 and key.value in EFFECTS:
                                uid, mount = EFFECTS[key.value]
                                rows.add((slots[motion.motion_id], key.frame, mount, uid, motion.motion_id, key.value, "-", bank))
                                if mount == CHARGE_START:
                                    last = prop.keys[-1]
                                    if last.frame <= key.frame or last.value != key.value:
                                        raise ValueError(f"Missing charge effect endpoint in motion {motion.motion_id}")
                                    rows.add((slots[motion.motion_id], last.frame, CHARGE_END, uid, motion.motion_id, key.value, "-", bank))
                            elif unmapped is not None:
                                keys = " | ".join(f"{item.frame:g}={item.value}" for item in prop.keys)
                                unmapped.append((bank, motion.motion_id, slots[motion.motion_id], seq_index, track_index,
                                                 node.name, prop.name, keys, "-"))
    if default_banks:
        if include_slam and not slam_seen:
            raise ValueError("The authored SAED ground impact range has changed")
        if include_sword_ready and not sword_ready_seen:
            raise ValueError("The authored sword charge sound range has changed")
        if steam_seen != STEAM_BEATS:
            raise ValueError("The authored Charge Blade steam effect beats have changed")
        body_motions = {slot: motion for bank, motion, slot in motion_sources(100, 0, 4) if bank == 100}
        vent_seen = set()
        for slot, frame, trigger, event, end in shield_sound_keys():
            if sources[WEAPON].get(trigger) != event:
                raise ValueError(f"Shield WEL changed for {trigger}")
            if end is None:
                beat = (slot, frame, trigger)
                use_vent = beat in VENT_BEATS
                if use_vent:
                    vent_seen.add(beat)
                rows.add((slot, frame, WEAPON, VENT_SOUND if use_vent else 69,
                          body_motions[slot], str(trigger), str(event), 100))
        if vent_seen != VENT_BEATS:
            raise ValueError("The authored Charge Blade steam sound beats have changed")
    return sorted(rows)


def legacy_feedback_timeline():
    """Reproduce the authored cues used to balance the previous 18/59-request banks."""
    banks = [(100, 87161, dict(MOTIONS + EXTENDED_MOTIONS)), (4, 9001, dict(WIRE_MOTIONS))]
    for row in feedback_timeline(timeline(banks=banks, culling_props=False)):
        _, _, kind, gu, mot, key, _, bank = row
        if kind == WEAPON and key.isdigit():
            trigger = int(key)
            if (trigger in PROP_TRIGGERS or (bank == 4 and trigger not in (1054982560, 3980404286))
                    or (bank == 100 and mot in (175, 356) and gu == 69)):
                continue
        yield row


def runtime_cues(rows):
    cues = set()
    for slot, frame, kind, request, _, _, event, _ in rows:
        ident = int(event) if kind == WEAPON and event != "-" else None
        first, variants = field_sound_range(int(event), slot) if kind == FIELD_SOUND else sound_range(slot, ident)
        fallback, fallback_variants = RISE_SOUND_REQUESTS[ident] if (slot, ident) in cue_aliases else (0, 0)
        cues.add((slot, frame, kind, request, first, variants, fallback, fallback_variants))
    return cues


def build_weapon_audio(output, local_source_feedback=False, recorded_audio=False):
    rows = tuple(feedback_timeline(timeline(local_source_feedback=local_source_feedback)))
    ready, = [row for row in rows if row[5] == str(SWORD_READY_TRIGGER) and row[4] == 104 and row[7] == 100]
    cues = runtime_cues(row for row in rows if row != ready)
    legacy = runtime_cues(legacy_feedback_timeline())
    if not legacy <= cues:
        raise ValueError("The expanded timeline dropped a legacy cue")
    # Kamura branch of Wwise 1689732426, shared by the latch, charge
    # and counter. Use the recorded bank index, never a second sound key.
    latch, = [c for c in RECORDED_CUES if c.wems == (220987728, 950882635)]
    latch_first = sum(len(c.wems) for c in RECORDED_CUES[:RECORDED_CUES.index(latch)])
    if recorded_audio:
        beats = {(row[4], row[1]) for row in rows if row[7] == 100 and row[2] == WEAPON and
                 row[5:7] == ("2416077121", "1689732426")}
        if not {(110,36), (116,84), (155,39)} <= beats:
            raise ValueError("Missing Sunbreak charge latch key")
    recorded_count = 0
    for cue in RECORDED_CUES:
        if recorded_audio:
            # MOT 130 triggers the exhaust even before a shield cancel (43 captures at F8).
            frame = 8 if cue.slot == 87 and cue.wems == (186261892,) else cue.frame
            cues.add((cue.slot, frame, RECORDED_SOUND, 0, recorded_count, len(cue.wems), 0, 0))
        recorded_count += len(cue.wems)
    # Dynamic cues use state transitions or resources that are not in the MOT.
    # Reuse the exact Steam media already bound in the recorded weapon bank.
    runtime = {}
    for name, wem in (("EXHAUST", 186261892), ("SWORD_CHARGED", 398367885), ("BOTTLE", 197788084)):
        pos = next(i for i, c in enumerate(RECORDED_CUES) if c.wems == (wem,))
        runtime[name] = sum(len(c.wems) for c in RECORDED_CUES[:pos])
    for i, (name, cue) in enumerate(LIVE_CUES.items()):
        if len(cue.wems) != 1:
            raise ValueError("Runtime cues require a single voice per request")
        runtime[name] = recorded_count + i
    runtime['SAW_STOP'] = recorded_count + len(LIVE_CUES)
    runtime['COUNT'] = runtime['SAW_STOP'] + 1
    groups, states = {}, []
    vent_requests = tuple(RISE_SOUND_REQUESTS[event][0] for event in VENT_EVENTS)
    additional_sword_requests = {RISE_SOUND_REQUESTS[event][0] for event in ADDITIONAL_SWORD_SWEEPS}
    attack_sweeps = set()
    if local_source_feedback:
        # Validate the original keys before reducing them to GU requests.
        matched = set()
        for slot, frame, kind, _, motion, trigger, event, bank in rows:
            beat = motion, frame
            if (bank == 100 and kind == WEAPON and beat in ATTACK_SWEEPS and
                    trigger == str(ATTACK_SWEEPS[beat])):
                matched.add(beat)
                attack_sweeps.add((slot, frame, sound_range(slot, int(event))[0]))
        if matched != ATTACK_SWEEPS.keys():
            raise ValueError(f"Missing original attack sounds: {ATTACK_SWEEPS.keys() - matched}")
    for cue in sorted(cues):
        slot, frame, kind, request, rise_request, variants, fallback, fallback_variants = cue
        if (local_source_feedback and kind == WEAPON and rise_request in additional_sword_requests
                and (slot, frame, rise_request) not in attack_sweeps):
            continue
        start, count = groups.get(slot, (len(states), 0))
        groups[slot] = (start, count + 1)
        # The added layers were balanced as part of the complete 84-request
        # bank. Generic GU air/prop sounds would duplicate native feedback.
        pressure_cue = kind == WEAPON and request == VENT_SOUND and rise_request in vent_requests
        requires_full_bank = kind == WEAPON and cue not in legacy and not pressure_cue
        if requires_full_bank and not variants:
            raise ValueError(f"Expanded cue in slot {slot} has no source playback")
        if pressure_cue:
            kind, request = STEAM_SOUND, GP_VENT_SOUND
            rise_request = variants = fallback = fallback_variants = 0
        states.append(f"    {{{frame:.4f}f, {request}, {rise_request}, {variants}, {fallback}, "
                      f"{fallback_variants}, {kind}, {int(requires_full_bank)}}},")
    lines = ["/* Generated from the local Rise weapon timeline. */",
             "enum { CB_SOUND = 1, CB_BLADE_FX, CB_SHIELD_FX, CB_VOICE, CB_CHARGE_START, CB_CHARGE_END, "
             "CB_GROUND_FX, CB_STEAM_FX, CB_STEAM_SOUND, CB_CASING_FX, CB_SPARK_FX, CB_FIELD_SOUND, CB_TERRAIN_SOUND, "
             "CB_SCROLL_FOOTSTEP, CB_LIGHT_TERRAIN, CB_WALL_SOUND, CB_RECORDED_SOUND };",
             f"enum {{ CB_KAMURA_LATCH = {latch_first}, CB_RECORDED_REQUESTS = {recorded_count}, CB_HAS_RECORDED_SOUND = {int(recorded_audio)} }};",
             "enum { " + ", ".join(f"CB_LIVE_{k} = {n}" for k, n in runtime.items()) + " };",
             f"enum {{ CB_GROUND_LANDING = {GROUND_LANDING}, CB_GROUND_ROLL = {GROUND_ROLL}, "
             f"CB_GROUND_GUARD = {GROUND_GUARD}, CB_GROUND_STOP = {GROUND_STOP} }};",
             f"enum {{ WIRE_FIELD_IMPACT_FIRST = {FIELD_SOUND_FIRST}, WIRE_FIELD_SLIDE_FIRST = {FIELD_RIGHT_SLIDE_FIRST} }};",
             f"enum {{ WIRE_FIELD_MATERIAL_FIRST = {SLIDE_MATERIAL_FIRST}, "
             f"WIRE_FIELD_RIGHT_MATERIAL_FIRST = {SLIDE_MATERIAL_RIGHT_FIRST} }};",
             f"enum {{ CB_SWAP_ACCENT_REQUEST = {extra_requests[SWAP_ACCENT][0]}, "
             f"CB_SWAP_ACCENT_VARIANTS = {extra_requests[SWAP_ACCENT][1]} }};",
             "static const struct {float frame; uint16_t gu_request; "
             "uint8_t rise_request, variants, fallback, fallback_variants, kind, requires_full_bank;} cb_cues[] = {",
             *states, "};", "static const struct {unsigned short first, count;} cb_audio_ranges[] = {"]
    lines += [f"    [{slot}] = {{{start}, {count}}}," for slot, (start, count) in groups.items()]
    lines.extend(["};", "static const struct {float begin, end;} shield_loop_ranges[] = {"])
    for slot, frame, _, _, end in shield_sound_keys():
        if end is not None:
            lines.append(f"    [{slot}] = {{{frame:.4f}f, {end:.4f}f}},")
    loop_event = SHIELD_EVENTS[LOOP_TRIGGER]
    loop_request, variants = sound_range(0, loop_event)
    if variants != 1:
        raise ValueError("The shield loop requires one sound and its paired stop request")
    lines.extend(["};", f"enum {{ SHIELD_LOOP_PLAY = {loop_request}, SHIELD_LOOP_STOP = {loop_request + 1}, "
                  f"SHIELD_PRESSURE_REQUEST = {RISE_SOUND_REQUESTS[SHIELD_EVENTS[1170376561]][0]}, "
                  f"GU_GP_SOUND = {GP_VENT_SOUND}, STEAM_B_REQUEST = {STEAM_B_REQUEST}, "
                  f"KAMURA_CHARGE_REQUEST = {KAMURA_CHARGE_REQUEST}, KAMURA_CHARGE_FRAME = {int(SWORD_READY_RANGE[0])}, "
                  f"CHARGE_SOURCE_FIRST = {sound_range(0, SWORD_READY_EVENT)[0]}, "
                  f"CHARGE_SOURCE_VARIANTS = {sound_range(0, SWORD_READY_EVENT)[1]}, "
                  f"CPP_CONFIRM_REQUEST = {RISE_SOUND_REQUESTS[COUNTER_WIRE_CONFIRM_EVENT][0]}, "
                  f"CPP_OLD_CAST_REQUEST = {sound_range(244, 1581932623)[0]}, "
                  f"CPP_OLD_CONTACT_REQUEST = {RISE_SOUND_REQUESTS[1689732426][0]}, "
                  f"CPP_CONFIRM_LOUD = {loop_request + 4} }};", ""])
    (output / "weapon_audio_data.h").write_text("\n".join(lines), encoding="ascii")
    voices = sum(cue[2] == VOICE for cue in cues)
    sounds = sum(cue[2] in (WEAPON, FIELD_SOUND, TERRAIN_SOUND, SCROLL_FOOTSTEP, LIGHT_TERRAIN,
                           WALL_SOUND, RECORDED_SOUND) for cue in cues)
    print(f"Charge Blade: {sounds + 1} sounds, {voices} voice cues, {len(cues) - sounds - voices} native effect cues")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--list", type=Path, required=True, metavar="TSV",
                        help="export source IDs, 60 Hz frames and GU replacement references")
    parser.add_argument("--unmapped", type=Path, metavar="TSV",
                        help="also export unassigned motion keys and original VFX range endpoints")
    args = parser.parse_args()
    unmapped = [] if args.unmapped else None
    rows = timeline(unmapped)
    legacy = set(legacy_feedback_timeline())
    with args.list.open("w", encoding="utf-8", newline="") as stream:
        stream.write("Rise_bank\tRise_MOT\tGU_slot\tRise_frame\tSource_key\tWwise_event\tGU_target\tGU_request_or_UID\tRequires_full_sound_bank\n")
        for row in sorted(feedback_timeline(rows)):
            slot, frame, kind, value, motion, key, event, bank = row
            target = {WEAPON: "gaxe_com", BLADE: "w14_000/group2/blade", SHIELD: "w14_000/group2/shield",
                      VOICE: "hunter_voice", CHARGE_START: "w14_000/group1/charge/start",
                      CHARGE_END: "w14_000/group1/charge/end", GROUND: "cm001_000/group2/ground",
                      STEAM: "rise_cb_wire/steam", CASING: "rise_cb_wire/phial_casing_flash",
                      SPARK: "rise_cb_wire/weapon_spark_flash"}[kind]
            pressure_cue = kind == WEAPON and value == VENT_SOUND and event in map(str, VENT_EVENTS)
            requires_full_bank = kind == WEAPON and row not in legacy and not pressure_cue
            if pressure_cue:
                target, value = "rise_cb_audio/steam_B", f"{STEAM_B_REQUEST}/GU{GP_VENT_SOUND}"
            elif row[4] == 104 and row[7] == 100 and key == str(SWORD_READY_TRIGGER):
                target, value, requires_full_bank = "gaxe_com/charge_state", "81/82/83/84", False
            elif requires_full_bank:
                target = "rise_cb_audio"
                first, count = sound_range(slot, int(event))
                value = first if count == 1 else f"{first}–{first + count - 1}"
            stream.write(f"{bank}\t{motion}\t{slot}\t{frame:g}\t{key}\t{event}\t{target}\t{value}\t{int(requires_full_bank)}\n")
    if args.unmapped:
        with args.unmapped.open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
            writer.writerow(("Rise_bank", "Rise_MOT", "GU_slot", "Sequence", "Track", "Track_class",
                             "Property", "Rise_frame=Source_key", "Wwise_event"))
            writer.writerows(sorted(unmapped))
