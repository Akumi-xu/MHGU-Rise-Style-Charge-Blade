"""Build just the two approved distortion passes in a marked CB task.

The old filenames deliberately stay in the overlay so merging from v3.3
also replaces the original 427/107-member PEL banks.
"""
from pathlib import Path
import argparse
import re
import struct

from build_wire_line import entries, pack, pel_groups, dependency_closure, EFX, PEL, TEX, EAN
from package_expansion import ROOT, PRIVATE

LENSES = (('wire', 0x3e75, 'saed_element_2', 'saed_element_2_atlas'),
          ('line', 16503, 'sb_refract', 'sb_lens'))


def weapon_timeline(run):
    """Keep EPV mount impulses, floor events, all sounds and voice rows."""
    timeline = run / 'headers' / 'weapon_audio_data.h'
    if timeline.resolve(strict=True) != timeline or timeline.stat().st_nlink != 1:
        raise ValueError(timeline)
    lines = timeline.read_text('utf8').splitlines()
    enum, = [s for s in lines if 'CB_SOUND = 1,' in s]
    names = [s.strip().split()[0] for s in enum.split('{', 1)[1].split('}', 1)[0].split(',')]
    drop = {names.index(x) + 1 for x in ('CB_BLADE_FX', 'CB_SHIELD_FX', 'CB_CHARGE_START', 'CB_CHARGE_END')}
    first, = [i + 1 for i, s in enumerate(lines) if ' cb_cues[] = {' in s]
    entries, = [i + 1 for i, s in enumerate(lines) if ' cb_audio_ranges[] = {' in s]
    tail = lines.index('};', entries)
    if lines[entries-2] != '};':
        raise ValueError('unexpected timeline')
    source = lines[first:entries-2]
    cues, ranges, index = [], [], 0
    for row in lines[entries:tail]:
        slot, begin, size = map(int, re.fullmatch(r'    \[(\d+)\] = \{(\d+), (\d+)\},', row).groups())
        if begin != index or begin + size > len(source):
            raise ValueError(row)
        base = len(cues)
        for cue in source[begin:begin + size]:
            kind = int(cue.rsplit(', ', 2)[1])
            if kind not in drop:
                cues.append(cue)
        index += size
        ranges.append(f'    [{slot}] = {{{base}, {len(cues) - base}}},')
    if index != len(source) or index - len(cues) != 24:
        raise ValueError('expected the unfiltered private Rise timeline')
    print('timeline events', index, '->', len(cues), 'legacy descriptors removed', index - len(cues))
    return timeline, '\n'.join(lines[:first] + cues + lines[entries-2:entries] + ranges + lines[tail:]) + '\n'


def require_inputs(run):
    marker = (run / 'cb34-lenses').read_text('ascii')
    expected = {'wire': 7486, 'line': 189482}
    if marker != ''.join(f'{k} {n}\n' for k, n in expected.items()):
        raise ValueError('Use the two lens-only banks from build_weapon_banks.py')
    for tag, size in expected.items():
        p = run / 'ship' / PRIVATE / f'rise_cb_{tag}.arc'
        if p.resolve(strict=True) != p or p.stat().st_size != size:
            raise ValueError(p)
    with (run / 'efx/weapon.cbe').open('rb') as src:
        if src.read(8) != struct.pack('<4sI', b'CBE5', 24):
            raise ValueError('Use the matching local CBE5 weapon effects')
    with (run / 'efx/ascendance.cbl').open('rb') as src:
        if src.read(28)!=struct.pack('<4s6I',b'CBL1',2048,2038,168,460,6,2930):
            raise ValueError('Regenerate the local it09 bank with build_ascendance.py')


def build(task):
    run = task.resolve(strict=True)
    if (run.parent != ROOT / '02_build/latest/runs' or
            Path((run / '.mhgu-task').read_text('utf-8-sig').splitlines()[1]) != run):
        raise ValueError('Work in a project task')
    marker = run / 'cb34-lenses'
    if marker.exists():
        raise FileExistsError(marker)
    targets = {tag: run / 'ship' / PRIVATE / f'rise_cb_{tag}.arc' for tag, *_ in LENSES}
    for p in targets.values():
        if p.resolve(strict=True) != p or not p.is_file() or p.stat().st_nlink != 1:
            raise ValueError(p)
    members = entries(targets['wire'].read_bytes())
    pel = ('effect/pel/pl/rise_cb_wire', PEL)
    header = members[pel][1][:8]
    rows = pel_groups(members[pel][1])[2]
    if len(members) != 427 or len(rows) != 158:
        raise ValueError('Use the private source banks from stage.py')
    outputs = {}
    for tag, uid, effect, atlas in LENSES:
        row, = [r for r in rows if r['uid'] == uid]
        data = header + struct.pack('<III', 0, 0, 1) + row['raw']
        key = (f'effect/pel/pl/rise_cb_{tag}', PEL)
        pool = {**members, key: (0x40000000 | len(data), data)}
        selected, _, missing = dependency_closure(pool, [key], pel_groups)
        expected = {key, ('effect/rise_cb/' + effect, EFX),
                    ('effect/rise_cb/' + atlas, TEX), ('effect/rise_cb/' + atlas, EAN)}
        if missing or selected != expected:
            raise ValueError((tag, selected, missing))
        outputs[tag] = pack({k: pool[k] for k in pool if k in selected})
    timeline, cues = weapon_timeline(run)
    timeline.write_text(cues, encoding='utf8', newline='\n')
    for tag, data in outputs.items():
        targets[tag].write_bytes(data)
        print(tag, 'lens only, 4 members, bytes', len(data))
    marker.write_text(''.join(f'{tag} {len(data)}\n' for tag, data in outputs.items()), 'ascii')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('task', type=Path)
    build(parser.parse_args().task)
