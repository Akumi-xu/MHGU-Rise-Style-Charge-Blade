"""Rebalance the private SRQR with a separate mix for Foresight."""
import argparse
import json
import struct
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PROJECT = ROOT / '01_plugins/mhw_ls_rebuild'
sys.path.insert(0, str(ROOT / '05_reference/fx_test23/source_reference'))
from build_effect_assets import entries, pack

SRQR = 'sound/se/pl/wp/swo/world/snd_world', 0x1bcc4966
HEADER_SIZE = 52
ROW_SIZE = 132
FORESIGHT = 140

# Additional gain over the first balance pass. Main contact transients 44/47
# and the stronger alternating weapon voices keep their previous levels.
COMBAT_GAIN = {
    0: 3, 1: 3, 6: 3, 10: 4, 11: 4, 12: 3, 13: 3,
    18: 2, 19: 2, 22: 2, 24: 4, 25: 2, 26: 4, 27: 3,
    36: 2, 37: 2, 40: 3, 41: 3, 42: 4, 43: 4,
    45: 3, 46: 3, 48: 2, 49: 2, 50: 4, 51: 4,
}
# Target dry levels for the combat cues measured against Guild v11.
# Early thrust and its native impact keep their separate mix paths.
COMBAT_LEVEL_DB = {
    0: 8, 1: 8, 2: 7, 3: 9, 4: 7, 5: 9,
    6: -6, 7: -8, 8: -6, 9: -8, 10: -7, 11: -5,
    12: -4, 13: -6, 14: -8, 15: -5, 16: -5,
    20: -3, 21: -3, 22: -1, 23: -3,
    28: -10, 29: -10, 30: -7, 31: -7,
    34: 6, 36: -3.5, 37: -3.5, 38: 1, 39: 1, 45: 0, 46: 0,
    47: 5, 48: -1, 49: -1, 50: -12, 51: -12,
}
FORESIGHT_LEVEL_DB = {
    9: -10, 10: -14, 11: -12, 15: -7, 16: -7,
    24: -5, 25: -5, 26: -5, 27: -5, 28: -12, 29: -12, 30: -9, 31: -9,
    52: 0, 53: 0,
}

def protected_requests():
    """Find the SRQR rows reachable from Foresight's weapon and effect cues."""
    import re
    bank = json.loads((PROJECT / 'research/world_audio_bank.json').read_text(encoding='utf8'))
    header = (PROJECT / 'c/world_audio_events.h').read_text(encoding='utf8')
    sources = defaultdict(set)
    for motion, request, provider in re.findall(
        r'\{(\d+),[\d.]+f,(\d+),\d+,(WA_WEAPON|WA_EPV),', header
    ):
        sources[provider, int(request)].add(int(motion))
    shared, exclusive = set(), set()
    for group in bank['weapon_groups']:
        users = sources['WA_WEAPON', group['source_request']]
        if FORESIGHT in users:
            (shared if users - {FORESIGHT} else exclusive).update(group['requests'])
    for row in bank['requests']:
        users = sources['WA_EPV', row.get('source_request')]
        if FORESIGHT in users:
            (shared if users - {FORESIGHT} else exclusive).add(row['request_id'])
    assert shared and exclusive
    return sorted(shared), exclusive


def boost_db(dry):
    if dry <= -22:
        return 8.0
    if dry <= -8:
        return 6.0
    return 4.0


def balance_row(row, request_id, target_dry):
    updated = bytearray(row)
    struct.pack_into('<H', updated, 0, request_id)
    dry, aux = struct.unpack_from('<2f', row, 36)
    struct.pack_into('<2f', updated, 36, target_dry, aux + target_dry - dry)
    return bytes(updated)


def stage(raw):
    catalog = entries(raw)
    flags, request = catalog[SRQR]
    magic, version, count = struct.unpack_from('<4sII', request)
    table = HEADER_SIZE + ROW_SIZE * count
    assert (magic, version) == (b'SRQR', 5)
    assert struct.unpack_from('<5I', request, 32) == (table, *(len(request),) * 4)
    assert struct.unpack_from('<I', request, table)[0] == table + 4
    shared, exclusive = protected_requests()
    assert all(i < count for i in shared + list(exclusive))
    header = bytearray(request[:HEADER_SIZE])
    rows = [request[start:start + ROW_SIZE] for start in range(HEADER_SIZE, table, ROW_SIZE)]
    assert [struct.unpack_from('<H', r)[0] for r in rows] == list(range(count))
    aliases = {source: count + i for i, source in enumerate(shared)}
    assert (COMBAT_GAIN.keys() | COMBAT_LEVEL_DB.keys()) <= set(range(count)) - exclusive
    assert FORESIGHT_LEVEL_DB.keys() == set(shared) | exclusive
    native = []
    for i, row in enumerate(rows):
        dry = struct.unpack_from('<f', row, 36)[0]
        target = (FORESIGHT_LEVEL_DB[i] if i in exclusive else
                  COMBAT_LEVEL_DB.get(i, dry + boost_db(dry) + COMBAT_GAIN.get(i, 0)))
        native.append(balance_row(row, i, target))
    for source, alias in aliases.items():
        native.append(balance_row(rows[source], alias, FORESIGHT_LEVEL_DB[source]))
    shift = ROW_SIZE * len(aliases)
    struct.pack_into('<I', header, 8, len(native))
    struct.pack_into('<5I', header, 32, table + shift, *((len(request) + shift,) * 4))
    updated = bytes(header) + b''.join(native) + struct.pack('<I', table + shift + 4) + request[table + 4:]
    catalog[SRQR] = (flags & 0xe0000000) | len(updated), updated
    archive = bytearray(pack(catalog))
    # The native sound bank resolves its media by the exact ARC path spelling.
    # The shared catalog reader normalizes separators for lookup.
    for i in range(len(catalog)):
        start = 12 + 80 * i
        archive[start:start + 64] = raw[start:start + 64]
    assert entries(archive) == catalog
    return bytes(archive), shared, aliases, count


def write_header(path, shared, aliases, count):
    lines = [
        '/* Generated by stage_world_audio_balance.py. */',
        f'#define WORLD_AUDIO_BALANCED_COUNT {count + len(aliases)}u',
        'static const unsigned char world_audio_foresight_alias[WORLD_AUDIO_REQUEST_COUNT]={',
        *(f'    [{source}]={alias},' for source, alias in aliases.items()),
        '};',
        'static const unsigned char world_audio_alias_source[]={',
        '    ' + ','.join(map(str, shared)),
        '};',
    ]
    path.write_text('\n'.join(lines) + '\n', encoding='utf8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('base', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--header', type=Path, default=PROJECT / 'c/world_audio_balance.h')
    args = parser.parse_args()
    archive, shared, aliases, count = stage(args.base.read_bytes())
    args.output.write_bytes(archive)
    write_header(args.header, shared, aliases, count)
    print(f'{count} base requests and {len(aliases)} Foresight aliases')
