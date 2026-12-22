"""Independent group 2 cues. Order matches native_charge.inc."""
from pathlib import Path
import struct
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/'06_tools/gu_effects'))
from native_fx import Library, bind, PEL, arc_record
from layers import slices
from rebuild_gu_vfx import entries, pack, pel_groups

FX = {
    'ember': ('G1638',[1,5],.33),
    'clash': ('G1639',[2,7,8,14,15],.54),
    'grind': ('G0316',[8,9,10],.51),
    'dust': ('G1642',[1,2],(.68,.33,.68)),
    'chip': ('G0667',[0],(.33,.23,.33)),
    'sand': ('G1642',[1,2,3],(.87,.36,.87)),
    'refill': ('G1638',[1,3,5],.39),
    'guard': ('G1641',[4,5,6,7],.56),
    'lock': ('G1639',[2],.32),
    'arc': ('G1643',[0],.54),
    'pulse': ('G0169',[26],.43),
    'heat': ('G1637',[0,1],.82),
    'rim': ('G0317',[15],.33),
    'hit': ('G1639',[7,8,12],.43),
    'vent': ('G1642',[2],(.31,.36,.31)),
    'mist': ('G1642',[2],(.50,.22,.50)),
}
PREFIX = 'effect/cbnative/'

def merge(path):
    data = entries(path.read_bytes())
    lib = Library()
    try:
        variants = {PREFIX+name:(code,slots,{1:(165,181,188,159)} if code=='G1642' and 1 in slots else
                    {2:(128,142,151,103)} if name=='vent' else {})
                    for name,(code,slots,scale) in FX.items()}
        parts = slices(lib,'effect/cbmedia',variants)
    finally:
        lib.db.close()
    if parts.keys() & data.keys():
        raise ValueError('Native FX name collision')
    data.update(parts)
    key = 'effect/pel/pl/rise_cb_wire',PEL
    pel = bytearray(data[key][1])
    groups = pel_groups(pel)
    if groups[0] or groups[1] or any(0x7100 <= r['uid'] < 0x7100+len(FX) for r in groups[2]):
        raise ValueError('Unexpected CB effect bank')
    for n,(name,(_,_,scale)) in enumerate(FX.items()):
        pel.extend(bind(PREFIX+name,0x7100+n,scale))
    struct.pack_into('<I',pel,16,len(groups[2])+len(FX))
    pel_groups(pel)
    data[key] = arc_record(pel)
    path.write_bytes(pack(data))
    print('Native Charge Blade FX',len(data),'members')
