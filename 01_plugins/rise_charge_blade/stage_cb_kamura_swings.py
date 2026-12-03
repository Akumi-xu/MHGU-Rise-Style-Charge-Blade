"""Swap only the authored weapon swishes to the Kamura C. Blade I media."""
import argparse
from pathlib import Path
import struct
import tempfile

from build_local_rise_audio import DUMP, bank_media
from calibrate_gu_sound import match_scoped_level
from stage_cb_audio_balance import (
    BANK_TYPE, REQUEST_TYPE, RESOURCE, WAVE_TYPE, entries, peak, request_rows, samples, short_rms,
)
from stage_cb_source_audio import read_dump, requests
from stage_cb_steam_b import sound_voices
from stage_rise_audio import encode
from stage_world_style_visuals import pack


MEDIA = "sound/wwise/pl_wp_c_axe_oneoff_101_media.bnk.2.nsw"
# Wwise event, ordered pairs of Ricebane and Kamura WEM variants.
# The ordinary sword swish already uses the common bank on both weapons.
SWINGS = {
    2315474392: ((738008840, 332238133), (513158626, 889183661)),
    3899135103: ((712465974, 775643954),),
    2622706602: ((346016152, 1043955421), (300428332, 373909544)),
    1186626749: ((361489896, 598735396),),
}
# These events overlap other attacks and mechanisms. Limit only their peaks
# to preserve the original mix headroom at the same short-term loudness.
DRY_PEAK = {2315474392: -5.50, 2622706602: -12.0}


def replace_swings(raw, scratch):
    catalog = entries(raw)
    resource = RESOURCE.replace("\\", "/")
    bank_key, request_key = (resource, BANK_TYPE), (resource, REQUEST_TYPE)
    bank_flags, bank = catalog[bank_key]
    table_flags, table = catalog[request_key]
    updated_table = bytearray(table)
    rows = request_rows(table)
    voices = sound_voices(bank)
    routes = {ident: voices[table[row + 2]][0]
              for ident, row in rows.items() if table[row + 8] == 1}
    media = bank_media(read_dump(DUMP, (MEDIA,))[MEDIA])
    changes = {}
    for ident, (event, _, old_media) in enumerate(requests()):
        variants = dict(SWINGS.get(event, ()))
        if old_media not in variants:
            continue
        new_media = variants[old_media]
        prefix = resource.rsplit("/", 1)[0] + "/wav/w"
        old_key = (prefix + str(old_media), WAVE_TYPE)
        new_key = (prefix + str(new_media), WAVE_TYPE)
        if routes.get(ident) != old_key or list(routes.values()).count(old_key) != 1 or new_key in catalog:
            raise ValueError(f"Unexpected or shared swing route for request {ident}")
        flags, previous = catalog[old_key]
        dry, auxiliary = struct.unpack_from("<2f", table, rows[ident] + 36)
        target = short_rms(samples(previous)) + dry
        source = encode(media[new_media], previous[:0x78], 0., scratch, new_media)
        signal = samples(source)
        replacement = encode(media[new_media], previous[:0x78],
                             target - dry - short_rms(signal), scratch, new_media)
        decoded = samples(replacement)
        ceiling = DRY_PEAK.get(event)
        if ceiling is not None and peak(decoded) + dry > ceiling:
            replacement, decoded, new_dry = match_scoped_level(source, signal, target, ceiling - .35, scratch)
            struct.pack_into("<2f", updated_table, rows[ident] + 36, new_dry, auxiliary + new_dry - dry)
            level = short_rms(decoded)
            if peak(decoded) > ceiling:
                raise ValueError(f"Swing request {ident} exceeds its mix ceiling")
        else:
            level = short_rms(decoded) + dry
        if abs(level - target) > .05 or len(decoded) != len(signal):
            raise ValueError(f"Swing request {ident} did not preserve its level or source duration")
        old_name, new_name = (key[0].replace("/", "\\").encode("ascii") for key in (old_key, new_key))
        if bank.count(old_name + b"\0") != 1:
            raise ValueError(f"Unexpected SBKR wave descriptor for request {ident}")
        bank = bank.replace(old_name + b"\0", new_name + b"\0")
        changes[old_key] = (new_key, ((flags & 0xe0000000) | len(replacement), replacement), new_name)
        print(f"Event {event}, request {ident}: {old_media} -> {new_media}, "
              f"{target:.2f} -> {level:.2f} dBFS RMS80")

    if len(changes) != sum(map(len, SWINGS.values())):
        raise ValueError("Missing a Kamura swing variant")
    catalog[bank_key] = (bank_flags & 0xe0000000) | len(bank), bank
    catalog[request_key] = table_flags, bytes(updated_table)
    staged = {changes[key][0] if key in changes else key: changes[key][1] if key in changes else value
              for key, value in catalog.items()}
    # Keep the previous ARC ordering and all unrelated name fields verbatim.
    result = bytearray(pack(staged))
    for index, key in enumerate(catalog):
        start = 12 + 80 * index
        name = changes[key][2].ljust(64, b"\0") if key in changes else raw[start:start + 64]
        result[start:start + 64] = name
    if entries(result) != staged:
        raise ValueError("The updated swing bank did not round trip")
    return bytes(result)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bank", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="rise_cb_kamura_encode_") as directory:
        candidate = replace_swings(args.bank.read_bytes(), Path(directory))
        args.output.write_bytes(candidate)
