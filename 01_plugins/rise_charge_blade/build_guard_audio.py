"""The buff sound linked to 100:110, independent of weapon action banks."""
from pathlib import Path
import struct
from tempfile import TemporaryDirectory

from build_local_rise_audio import BANK_TYPE, DUMP, GU, bank_media, read_dump, write_audio
from stage_cb_audio_balance import entries, repack
from stage_cb_source_audio import WWISER, fields, hierarchy, parse_bank, playable_nodes
from file_handlers.wel.wel_file import WELFile

# PlayerQuestBase.setSkill_036 -> EPV 100:110. get_soundPlayTrigger derives
# EFF_START_CEDECBCCB2E04651B0CEDAF781543640 from the provider element GUID.
TRIGGER, EVENT, WEM = 3267116856, 806767037, 971117647
WEL = 'sound/asset/vfx/buff/eventlist/buff.wel.11'
BANK, MEDIA, INIT = ('sound/wwise/' + name + '.bnk.2.nsw' for name in ('buff', 'buff_media', 'init'))
RESOURCE = r'sound\se\forge\rise_cb_guard\snd_guard'


def build_guard_audio(output: Path):
    blobs = read_dump(DUMP, [WEL, BANK, MEDIA, INIT])
    wel = WELFile()
    if not wel.read(blobs[WEL]) or [row.mEventId for row in wel.events if row.mTriggerId == TRIGGER] != [EVENT]:
        raise ValueError('Offensive Guard WEL route changed')
    with TemporaryDirectory(prefix='rise_cb_guard_') as scratch:
        work = Path(scratch)
        graph = parse_bank(blobs[BANK], 'buff', work, WWISER)
        buses = parse_bank(blobs[INIT], 'init', work, WWISER)
        leaf, = playable_nodes(graph, EVENT)
        mix = hierarchy(graph, buses, leaf)
        if fields(graph[leaf], 'sourceID') != [WEM] or any(
                mix[key] for key in ('random_db_min', 'random_db_max', 'game_aux_db')):
            raise ValueError('Unexpected Offensive Guard sound or mix')
        gain = mix['actor_db'] + mix['bus_db']
        draft = work / 'cue.arc'
        write_audio(draft, {WEM: bank_media(blobs[MEDIA])[WEM]}, GU, work,
                    events={EVENT: [(WEM, gain)]}, resource=RESOURCE, pitch_by_wem={WEM: mix['pitch_cents']})
        # Preserve the source random pitch range using GU's per-voice controls.
        raw = draft.read_bytes()
        catalog = entries(raw)
        key = RESOURCE.replace('\\', '/'), BANK_TYPE
        flags, data = catalog[key]
        bank = bytearray(data)
        params = bank.index(0, 32) + 5
        bank[params + 1] |= 4
        struct.pack_into('<3h', bank, params + 12, 0, mix['pitch_min'], mix['pitch_max'])
        catalog[key] = flags, bank
        output.parent.mkdir(exist_ok=True, parents=True)
        output.write_bytes(repack(raw, catalog))
        print(f'Offensive Guard {TRIGGER} -> {EVENT} -> {WEM}, {gain:+g} dB, '
              f"pitch {mix['pitch_min']}..{mix['pitch_max']} cents")
