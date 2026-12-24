"""Private mounted arts (group 1) and bursts (group 2) for native_charge.inc."""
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
    'edge_hit': ('G1639',[4,5],.22),
    'full_wind': ('G0128',[0,1],1.04),
    'full_halo': ('G0306',[3],.82),
    'full_spark': ('G1304',[0,1],.53),
    'full_gold': ('G0717',[0,2,3,4],(.42,.29,.39)),
    'full_fork': ('G1057',[0,2],.58),
    'full_soil': ('G0560',[0,1,5,6,8,11],(.24,.39,.24)),
}
PREFIX = 'effect/cbnative/'

# Native w14_800 attachments. Keep only the blade, cutting rim, air and
# exhaust. In particular, cm122_142 is the green healing cue.
ART = {
    'blade': ('G0169', [22,23,24,25]),
    'wheel': ('G0317', [15,16,19,20]),
    'spin': ('G0316', [11]),
    'steam': ('G0257', [0,1,2]),
    'gather': ('G0168', [6,7,8]),
    'crescent': ('G0142', [1,2,4,5,6]),
    'corona': ('G0295', [0,1]),
    'flare': ('G0216', [0,1,2]),
    # w14_005, masks 2 and 1024. Leave out its detached sparks.
    'temper': ('G1639', [4,5,6,9,10,11,12]),
}

def art_bindings():
    def mounted(name, uid, joint, offset, angles, scale, mask):
        b = bytearray(bind(PREFIX+name,uid,scale,mask,joint=joint,offset=offset,angles=angles))
        # Follow the hunter joint as in PEL 1020 / 822, including rotation.
        struct.pack_into('<II',b,len(b)-160+52,0x04000001,0x10000)
        struct.pack_into('<I4x4I',b,len(b)-160+132,0x10000,*([0xffffffff]*4))
        return b
    for i, length in enumerate((1.,1.3,1.6)):
        width=(.48,.54,.60)[i]
        yield mounted('blade',0x7120+i,8,(21,-3.18,42.84),(90.06,18.84,0),(width,length,width),0x1004 if i==2 else 4)
    # Joint 8 to the rotor is shorter on the two assembly clips.
    for uid, offset, roll in ((0x7123,(8,0,236),0),(0x7128,(8,7,205),0),(0x712a,(8,0,236),90)):
        yield mounted('wheel',uid,8,offset,(0,0,roll),.44,4)
        # Dimmer tier I ring on the same axis while teeth coast to a stop.
        yield mounted('wheel',uid+0x10,8,offset,(0,0,roll),.42,1)
        yield mounted('spin',uid+1,8,offset,(0,0,roll),.30,1)
    for i, scale in enumerate((.50,.69,.40)):
        yield mounted('steam',0x7125+i,11,(0,15,-16),(0,120,0),scale,1<<i)
    # Rotor joint zero moves from ~Z180 to ~Z140 as the haft retracts.
    # Use the middle of the loaded swing, separate from the cutting edge.
    pivot = (68,2,163)
    yield mounted('gather',0x7140,8,pivot,(0,0,0),.48,4)
    yield mounted('wheel',0x7141,8,pivot,(0,0,16),.36,4)
    yield mounted('spin',0x7142,8,pivot,(0,0,16),.25,1)
    for i, factor in enumerate((.7,1.,1.2,1.4)):
        yield mounted('crescent',0x7143+i,8,(106,0,202),(0,0,16),.35*factor,2)
    yield mounted('corona',0x7147,8,(78,3,230),(0,0,16),.64,0xffffffff)
    yield mounted('flare',0x7148,8,pivot,(0,0,0),.68,0xffffffff)
    # First visible pose before GU hands over the live child. Measured
    # at MOT641 F25/51/71/91 and MOT642 F2, 50 units from the grip.
    entry=(((44.03,.78,30.90),(84.13,49.16,0)),
           ((18.75,-4.64,44.73),(91.1,15.27,0)),
           ((19.51,-4.31,44.45),(90.58,16.54,0)),
           ((19.87,-3.04,44.35),(89.21,16.95,0)),
           ((19.96,-2.89,44.33),(89.1,17.02,0)))
    sizes=((.12,.24),(.18,.40),(.23,.58),(.29,.76),(.34,.94),(.39,1.14))
    for i,(width,length) in enumerate(sizes):
        yield mounted('blade',0x7160+i,8,*entry[min(i,4)],(width,length,width),0x1004 if i==5 else 4)
    # Average of the shield plane on joint 12 during the F43-50 spin.
    yield mounted('temper',0x7154,12,(-14,23,32),(38,59,11),.19,1024)

def merge(path):
    full_tints = {
        'full_wind': {0:(213,146,141,160), 1:(184,126,128,159)},
        'full_halo': {3:(255,173,166,72)},
        'full_gold': {0:(255,182,119,74), 3:(255,182,124,207), 4:(255,205,151,198)},
        'full_fork': {0:(234,153,86,218), 2:(248,186,110,222)},
    }
    data = entries(path.read_bytes())
    lib = Library()
    try:
        variants = {PREFIX+name:(code,slots,{1:(165,181,188,159)} if code=='G1642' and 1 in slots else
                    {2:(128,142,151,103)} if name=='vent' else
                    {4:(255,65,41,220),5:(255,238,205,224)} if name=='edge_hit' else full_tints.get(name,{}))
                    for name,(code,slots,scale) in FX.items()}
        variants.update({PREFIX+name:(code,slots,{}) for name,(code,slots) in ART.items()})
        parts = slices(lib,'effect/cbmedia',variants)
    finally:
        lib.db.close()
    if parts.keys() & data.keys():
        raise ValueError('Native FX name collision')
    data.update(parts)
    key = 'effect/pel/pl/rise_cb_wire',PEL
    pel = bytearray(data[key][1])
    groups = pel_groups(pel)
    if groups[0] or groups[1] or any(0x7100 <= r['uid'] < 0x7166 for r in groups[2]):
        raise ValueError('Unexpected CB effect bank')
    for n,(name,(_,_,scale)) in enumerate(FX.items()):
        pel.extend(bind(PREFIX+name,0x7100+n,scale))
    extra=sorted(art_bindings(),key=lambda row:struct.unpack_from('<H',row,len(row)-112)[0])
    struct.pack_into('<II',pel,12,len(extra),len(groups[2])+len(FX))
    pel[16:16]=b''.join(extra)
    ids=[row['uid'] for row in pel_groups(pel)[1]]
    if len(set(ids))!=len(extra):
        raise ValueError('Duplicate Charge Blade art UID')
    data[key] = arc_record(pel)
    path.write_bytes(pack(data))
    print('Native Charge Blade FX',len(data),'members')
