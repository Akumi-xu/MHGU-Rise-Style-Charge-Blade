"""Append missing Sunbreak one-shots to the previously balanced local blade bank."""
import argparse
import json
from pathlib import Path
import struct
import tempfile

from build_local_rise_audio import DUMP, EVENTS, GU, RESOURCE, bank_media, read_dump, write_audio
from build_weapon_audio import READY_FLASH_SOUND, SWAP_ACCENT, WEAPON, legacy_feedback_timeline, sound_range
from feedback_sounds import BASE_COUNT, EXTENSIONS, SWAP_SWEEP
from import_rise_longsword_audio import limit_wave
from stage_cb_audio_balance import (COMPOSITE_PEAK, RATE, REQUEST_TYPE, WAVE_TYPE,
                                   composite_peak, entries, gu_reference_waves, linear, np, peak,
                                   repack, request_rows, samples, short_rms)

FOREGROUND = {SWAP_SWEEP, SWAP_ACCENT, 1689732426, 2622706602}

def build(prior, scratch):
    additional_events = tuple(event for events, _ in EXTENSIONS for event in events)
    paths = {name: f"sound/wwise/{name}_media.bnk.2.nsw"
             for _, name, *_ in (*EVENTS, *additional_events)}
    raw = read_dump(DUMP, paths.values())
    media = {wem: clip for path in paths.values() for wem, clip in bank_media(raw[path]).items()}
    base_wems = [wem for _, _, _, variants in EVENTS for wem in variants]
    events = {event: [(wem, level) for wem in variants] for event, _, level, variants in EVENTS}
    balancing = []
    for added, aliases in EXTENSIONS:
        for event, _, variants, target, ceiling in added:
            events[event] = [(wem, 0.) for wem in variants]
            balancing.extend((ceiling, target, event in FOREGROUND, None) for _ in variants)
        for _, _, sources, trim, ceiling in aliases:
            events[-len(events)] = [(base_wems[source], 0.) for source in sources]
            balancing.extend((ceiling, trim, False, source) for source in sources)
    built = scratch / "extended.arc"
    write_audio(built, media, GU, scratch, events=events, resource=RESOURCE)
    raw = built.read_bytes()
    catalog, before = entries(raw), entries(prior)
    key = RESOURCE.replace("\\", "/"), REQUEST_TYPE
    flags, request = catalog[key]
    original = before[key][1]
    offsets, old_offsets = request_rows(request), request_rows(original)
    if len(old_offsets) != BASE_COUNT:
        raise ValueError("Use the 18-request balanced blade bank")
    updated = bytearray(request)
    for ident, old_at in old_offsets.items():
        at = offsets[ident]
        if request[at:at+3] != original[old_at:old_at+3]:
            raise ValueError(f"Base blade request changed for {ident}")
        updated[at:at+132] = original[old_at:old_at+132]
    catalog.update({key: value for key, value in before.items() if key[1] == WAVE_TYPE})
    wems = [wem for variants in events.values() for wem, _ in variants]
    waves = [samples(catalog[f"sound/se/forge/rise_cb/wav/w{wem}", WAVE_TYPE][1]) for wem in wems]
    gains = [struct.unpack_from("<f", updated, offsets[i] + 36)[0] for i in range(len(waves))]
    for i, (ceiling, target, foreground, source) in enumerate(balancing, BASE_COUNT):
        signal = waves[i]
        desired = target - short_rms(signal) if source is None else gains[source] + target
        allowed = ceiling - peak(signal)
        gains[i] = min(desired, allowed)
        if foreground and desired > allowed:
            path = f"sound/se/forge/rise_cb/wav/w{wems[i]}", WAVE_TYPE
            wave_flags, raw_wave = catalog[path]
            wave = limit_wave(raw_wave, signal * linear(desired - ceiling) * .87, scratch, release_ms=12)
            encoded = samples(wave)
            if len(encoded) != len(signal):
                raise ValueError(f"Limiter changed the sound length of request {i}")
            if np.corrcoef(signal, encoded)[0, 1] >= .92:
                catalog[path] = (wave_flags & 0xe0000000) | len(wave), wave
                waves[i] = encoded
                gains[i] = ceiling - peak(encoded)

    native = gu_reference_waves(GU, {READY_FLASH_SOUND: "gaxe_fx"})
    slots = {}
    for slot, frame, kind, request, _, _, event, _ in legacy_feedback_timeline():
        if kind != WEAPON:
            continue
        if event == "-":
            if request not in native:
                raise ValueError(f"Missing native estimate for blade cue {request}")
            base, count = len(waves), 1
        else:
            base, count = sound_range(slot, int(event))
        if count:
            slots.setdefault(slot, set()).add((round(frame * RATE / 60), base, count))
    # These accents are only dispatched on a confirmed Lv2 contact.
    for slot in (25, 31):
        slots.setdefault(slot, set()).add((0, *sound_range(slot, SWAP_ACCENT)))
    rendered = [signal * linear(gain) for signal, gain in zip(waves, gains, strict=True)]
    for _ in range(32):
        worst, slot = composite_peak([*rendered, native[READY_FLASH_SOUND][0]], slots)
        if worst <= COMPOSITE_PEAK:
            break
        new_requests = {index for _, first, count in slots[slot]
                        for index in range(first, first + count) if BASE_COUNT <= index < len(waves)}
        if not new_requests:
            raise ValueError(f"The previous bank already exceeds the ceiling in slot {slot}")
        for index in new_requests:
            trim = max(.25, worst - COMPOSITE_PEAK)
            gains[index] -= trim
            rendered[index] *= linear(-trim)
    else:
        raise ValueError(f"Supplemental mix did not converge in slot {slot}")

    rows = []
    for i, signal in enumerate(rendered):
        if i >= BASE_COUNT:
            struct.pack_into("<2f", updated, offsets[i] + 36, gains[i], gains[i])
        rows.append(dict(request=i, wem=wems[i], gain_db=gains[i],
                         rms_80_db=short_rms(signal), peak_dbfs=peak(signal)))
    catalog[key] = (flags & 0xe0000000) | len(updated), bytes(updated)
    return repack(raw, catalog), dict(requests=rows, slots=len(slots), peak_dbfs=worst, peak_slot=slot)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prior", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    if args.output.resolve() == args.prior.resolve():
        parser.error("Use a separate target sound archive")
    with tempfile.TemporaryDirectory(prefix="blade_feedback_", dir=args.output.parent) as path:
        sound, report = build(args.prior.read_bytes(), Path(path))
    args.output.write_bytes(sound)
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    print(f"{len(report['requests'])} requests, {report['slots']} authored slots, "
          f"maximum composite {report['peak_dbfs']:.2f} dBFS")
