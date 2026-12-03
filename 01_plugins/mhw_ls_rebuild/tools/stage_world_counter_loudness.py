"""Match the portable World bank's cues to the Big Iai counter confirmation."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
import re
import struct
import subprocess

import numpy as np

from stage_world_audio_balance import HEADER_SIZE, PROJECT, ROW_SIZE, SRQR, balance_row
from stage_world_iai_streak import SBKR, WAVE_KIND, entries, gu_samples, repack


REFERENCE = (38, 39)
RATE = 48000


def momentary(pcm):
    # Include the full attack of short clips and retain the original tail.
    signal = np.pad(pcm, ((RATE // 10, RATE * 2 // 5), (0, 0))).astype('<f4')
    result = subprocess.run(
        ['ffmpeg', '-hide_banner', '-nostats', '-f', 'f32le', '-ar', str(RATE), '-ac', '2', '-i', 'pipe:0',
         '-af', 'ebur128=metadata=1,ametadata=print:key=lavfi.r128.M', '-f', 'null', '-'],
        input=signal.tobytes(), capture_output=True, check=True,
    )
    return max(map(float, re.findall(rb'lavfi\.r128\.M=(-?\d+(?:\.\d+)?)', result.stderr)))


def grouped_requests(metadata):
    stems = defaultdict(list)
    for row in metadata['requests']:
        if row['provider'] == 2:
            stems[row['source_request']].append(row['request_id'])
    # Random weapon variants play one at a time. EPV stems play as a group.
    return [tuple(ids) for ids in stems.values()] + [
        (ident,) for group in metadata['weapon_groups'] for ident in group['requests']
    ]


def dry_pcm(catalog, row, expected_media):
    slot = row[2]
    path = f'sound/se/pl/wp/swo/world/wav/w{expected_media}'
    kind = WAVE_KIND
    bank = catalog[SBKR][1]
    prefix = path.replace('/', '\\').encode() + b'\0' + struct.pack('<I', kind)
    at = bank.find(prefix)
    field = at + len(prefix) + 71
    if at < 0 or bank[field:field+3] != bytes([slot] * 3):
        raise ValueError(f'Unexpected voice slot for {path}')
    dry, = struct.unpack_from('<f',row,36)
    rate, pcm = gu_samples(catalog[path, kind][1])
    if rate != RATE:
        raise ValueError(f'Unexpected sample rate in {path}')
    return pcm.astype(np.float64) * (10 ** (dry / 20) / 32768)


def dry_mix(stems):
    length = max(map(len, stems))
    voices = [np.pad(pcm,(0,length-len(pcm))) for pcm in stems]
    if len(voices) == 1:
        return np.repeat(voices[0][:,None],2,axis=1) / np.sqrt(2)
    if len(voices) == 2:
        return np.column_stack(voices)
    # Special Sheathe's three stems have one center and a left/right pair.
    if len(voices) == 3:
        return np.column_stack(voices[1:]) + voices[0][:,None] / np.sqrt(2)
    raise ValueError('Unsupported cue layout')


def stage(raw, metadata):
    catalog = entries(raw)
    flags, request = catalog[SRQR]
    magic, version, count = struct.unpack_from('<4sII',request)
    if (magic,version,count) != (b'SRQR',5,len(metadata['requests'])):
        raise ValueError('Expected the enhanced World bank')
    rows = [request[at:at+ROW_SIZE] for at in range(HEADER_SIZE,HEADER_SIZE+ROW_SIZE*count,ROW_SIZE)]
    voices = []
    for ident,(row,meta) in enumerate(zip(rows,metadata['requests'])):
        assert struct.unpack_from('<H',row)[0] == meta['request_id'] == ident
        voices.append(dry_pcm(catalog,row,meta['media']))
    groups = grouped_requests(metadata)
    assert REFERENCE in groups and sorted(ident for group in groups for ident in group) == list(range(count))
    target = momentary(dry_mix([voices[ident] for ident in REFERENCE]))
    metrics = []
    updated = bytearray(request)
    for group in groups:
        signal = dry_mix([voices[ident] for ident in group])
        level = momentary(signal)
        delta = target-level
        after = momentary(signal*10**(delta/20))
        if abs(after-target) > .05:
            raise ValueError(f'Request {group} readout differs from target by {after-target:.2f} LU')
        metrics.append(dict(requests=group,before=level,after=after,gain=round(delta,3)))
        if group == REFERENCE:
            continue
        for ident in group:
            row = rows[ident]
            dry, = struct.unpack_from('<f',row,36)
            at = HEADER_SIZE+ROW_SIZE*ident
            updated[at:at+ROW_SIZE] = balance_row(row,ident,dry+delta)
    catalog[SRQR] = flags,bytes(updated)
    return repack(raw,catalog),dict(counter_lufs=target,cues=metrics)


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline',type=Path)
    parser.add_argument('output',type=Path)
    parser.add_argument('report',type=Path)
    args=parser.parse_args()
    if args.baseline.resolve() == args.output.resolve():
        parser.error('Provide a separate staged archive')
    metadata=json.loads((PROJECT/'research/world_audio_bank.json').read_text(encoding='utf-8'))
    result,report=stage(args.baseline.read_bytes(),metadata)
    args.output.write_bytes(result)
    args.report.write_text(json.dumps(report,indent=2)+'\n',encoding='utf-8')
    print(f"{len(report['cues'])} cues matched to {report['counter_lufs']:.2f} LUFS-M")
