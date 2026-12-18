"""Stage the Steam media identified in the December 6 and 18 training recordings."""
from math import log10
from pathlib import Path
import struct
import sys
from tempfile import TemporaryDirectory
from typing import NamedTuple

NUMBERED_GAIN_DB = 20 * log10(3)
CHARGE_GAIN_DB = 20 * log10(1.7)


class RecordedCue(NamedTuple):
    slot: int
    frame: int
    bank: str
    wems: tuple[int, ...]
    default_db: float
    numbered: bool = False
    pitch_range: int = 0
    additional_gain_db: float = 0.


# Local defaults retain the source balance within each pair. High-peak
# shield thrust, ground contact and guard clips reserve GU mix headroom.
AXE = "pl_wp_c_axe_"
EPV = AXE + "epv_madia"
KHK = AXE + "epv_khk_media"
RECORDED_CUES = (
    RecordedCue(87, 8, AXE + "com_media", (766523265,), -2., True),  # 21
    RecordedCue(87, 9, EPV, (186261892,), -10., True),  # 22
    RecordedCue(199, 25, EPV, (422711805,), 2., additional_gain_db=CHARGE_GAIN_DB),
    RecordedCue(193, 36, EPV, (49919590,), 2., additional_gain_db=CHARGE_GAIN_DB),
    RecordedCue(167, 0, EPV, (247779843,), 1.),
    RecordedCue(132, 2, AXE + "com_media", (31910394,), 2.),
    RecordedCue(132, 3, AXE + "com_media", (1006603356,), 1.),
    RecordedCue(132, 5, AXE + "com_media", (1042102766, 593678282), 5.),
    RecordedCue(132, 19, AXE + "oneoff_101_media", (1043955421, 373909544), 3.),
    RecordedCue(132, 61, AXE + "com_media", (308062980, 693195023), 0.),
    RecordedCue(206, 23, EPV, (398367885,), -5., True, additional_gain_db=2.5),  # 19
    RecordedCue(206, 23, EPV, (197788084,), -15., True),  # 20
    RecordedCue(245, 44, AXE + "oneoff_101_media", (220987728, 950882635), -11., True, 50),  # 26–27
    RecordedCue(245, 140, AXE + "com_media", (766523265,), -2., True),  # 21, timeout
    RecordedCue(245, 142, EPV, (186261892,), -10., True),  # 22, timeout
    RecordedCue(246, 0, "pl_prop_media", (87012466,), -13., True),  # 23
    # Separate requests and concurrency groups for the two F11 voices.
    RecordedCue(246, 11, EPV, (197669500,), -3., True, additional_gain_db=20 * log10(1.4)),  # 24
    RecordedCue(246, 11, EPV, (1026500888,), -7.5, True),  # 25
    RecordedCue(244, 20, "pl_wire_action_media", (719547909,), -6., True),  # 30
    RecordedCue(245, 20, "pl_wire_action_media", (719547909,), -6., True),  # 30
)
# Runtime triggers, not ordinary MOT keys. Durations and conditions are
# handled in weapon_audio.inc. Keep the older indices intact for upgrades.
SAW_WEM = 31986136
LIVE_CUES = {
    "SHIELD_BEGIN": RecordedCue(79, 5, EPV, (868350135,), -10., True),   # 3145578567
    # Without GU headroom the finish transient peaks at +1.68 dBFS.
    "SHIELD_READY": RecordedCue(208, 43, EPV, (440732737,), -2., True, additional_gain_db=-4.5),  # 2166538319
    "STANCE_CAST": RecordedCue(78, 0, KHK, (624143262,), -5., True),     # 2887015062
    "STANCE_FLASH": RecordedCue(78, 19, KHK, (532906513,), -7., True),  # 2355752193
    "SAW_LOOP": RecordedCue(40, 0, EPV, (SAW_WEM,), -21., True, additional_gain_db=9.),        # 4001709644
}
RESOURCE = r"sound\se\forge\rise_cb_recorded\snd_recorded"


def stage_recorded_audio(output, steam):
    from build_local_rise_audio import GU, ROOT, bank_media, write_audio
    from stage_cb_audio_balance import (BANK_TYPE, REQUEST_TYPE, WAVE_TYPE, entries, native_loop_wave,
                                        peak, repack, request_rows, samples, short_rms)
    from calibrate_gu_sound import append_requests
    from stage_cb_source_audio import loop_bounds

    reasy = ROOT / ".tools/reasy-8c35b7c"
    sys.path[:0] = [str(reasy / "source"), str(reasy / "python")]
    from file_handlers.pak.reader import CachedPakReader

    cues = (*RECORDED_CUES, *LIVE_CUES.values())
    paths = {cue.bank: f"natives/stm/sound/wwise/{cue.bank}.bnk.2.x64" for cue in cues}
    paks = sorted(str(path) for path in steam.glob("re_chunk_000.pak*") if path.is_file())
    if not paks:
        raise FileNotFoundError(f"No Rise Steam archives in {steam}")
    reader = CachedPakReader.from_paks(paks, game="mhrise")
    reader.prepare(paths.values())
    banks = {}
    for bank, path in paths.items():
        stream = reader.get_file(path)
        if stream is None:
            raise FileNotFoundError(path)
        banks[bank] = bank_media(stream.read())
    waves = {wem: banks[cue.bank][wem] for cue in cues for wem in cue.wems}
    gains = [cue.default_db + (NUMBERED_GAIN_DB if cue.numbered else 0.) + cue.additional_gain_db
             for cue in cues]
    events = {index: [(wem, gains[index]) for wem in cue.wems] for index, cue in enumerate(cues)}
    output.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="rise_cb_recorded_") as directory:
        work = Path(directory)
        ranges = write_audio(output, waves, GU, work, events=events, resource=RESOURCE)
        play, = [ranges[i][0] for i, cue in enumerate(cues) if cue.wems == (SAW_WEM,)]
        raw = append_requests(output.read_bytes(), [(play, 0.)], RESOURCE)
        catalog = entries(raw)
        folder = RESOURCE.replace("\\", "/").rsplit("/", 1)[0]
        key = f"{folder}/wav/w{SAW_WEM}", WAVE_TYPE
        flags, template = catalog[key]
        loop, _ = native_loop_wave(template, work / f"{SAW_WEM}.wav", loop_bounds(waves[SAW_WEM]))
        catalog[key] = (flags & 0xe0000000) | len(loop), loop
    key = RESOURCE.replace("\\", "/"), REQUEST_TYPE
    flags, table = catalog[key]
    table = bytearray(table)
    rows = request_rows(table)
    table[rows[len(rows) - 1] + 8] = 2  # scoped stop for the spinning axe only
    catalog[key] = flags, table
    bank_key = RESOURCE.replace("\\", "/"), BANK_TYPE
    flags, bank_data = catalog[bank_key]
    bank = bytearray(bank_data)
    voice_at = 32
    for cue in cues:
        for _ in cue.wems:
            params = bank.index(0, voice_at) + 5
            if cue.wems == (SAW_WEM,):
                bank[params + 1] |= 4
            if cue.pitch_range:
                bank[params + 1] |= 4
                struct.pack_into("<3h", bank, params + 12, 0, -cue.pitch_range, cue.pitch_range)
            voice_at = params + 76
    catalog[bank_key] = flags, bytes(bank)
    output.write_bytes(repack(raw, catalog))
    print("slot\tframe\trequest\twem\tsamples\tdefault_db\tfinal_db\tpeak_dbfs\trms80_dbfs")
    for index, cue in enumerate(cues):
        gain = gains[index]
        for offset, wem in enumerate(cue.wems):
            signal = samples(catalog[f"{folder}/wav/w{wem}", WAVE_TYPE][1])
            print(f"{cue.slot}\t{cue.frame}\t{ranges[index][0] + offset}\t{wem}\t{len(signal)}\t"
                  f"{cue.default_db:.2f}\t{gain:.4f}\t"
                  f"{peak(signal) + gain:.2f}\t{short_rms(signal) + gain:.2f}")
