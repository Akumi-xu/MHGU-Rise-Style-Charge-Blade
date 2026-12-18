"""One Rise Wirebug bank for standalone mods and merged Recomp builds.

Use the maintained ordinary Long Sword assets. Keep their model, material,
texture and animation keys so GU can reuse them. Give effect instances their
own keys, since legacy LS render callbacks own the original emitter names.
"""
from pathlib import Path
import struct
import sys
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0,str(ROOT/'05_reference/fx_test23/source_reference'))
from build_effect_assets import entries, pack, pel_groups
from effect_resource_graph import dependency_closure

EFX, PEL = 0x6d5ae854, 0x5a525c16
LS, SHARED = 'effect/rise_ls/', 'effect/rise_sw/'
BANK = 'effect/pel/pl/rise_shared_wire'
DONOR = ROOT/'02_build/成品MOD/崛起风格太刀/v1.35.0-Recomp'
CORE = ('wirebug','wirebug_hang','wirebug_glow','wirebug_hang_glow','silk_line','silk_line_hang')
# Travel and skill attachment geometry differs, but the original two LS
# filaments and their UVs are common. Widths are GU world units.
LINES = (
    ('flight',0,9,6.3,4.1), ('hold',0,5,4.8,3.9),
    ('ring_outer',0,33,31.,2.4), ('ring_middle',32,33,26.,2.25),
    ('ring_inner',0,33,23.,2.1), ('twist',32,9,5.6,4.5),
    ('twist_hold',32,5,4.1,4.4), ('anchor',0,12,26.,2.3),
)
LIGHTS = (
    ('cast', 0,3,1.38,'a0f3ffff'), ('cast_glow', 0,16,1.05,'8439ffff'),
    ('arrival',0,8,1.03,'32e1ffff'), ('afterglow',3,20,1.28,'7135ffae'),
    ('guard',0,25,2.45,'144cffeb'), ('guard_halo',0,18,1.85,'8e35ffea'),
    ('guard_flash',0,13,1.28,'37efffff'),
)


def stationary_card(data, size):
    """Apply the LS EPV card calibration to a 256px GU cm139_000 emitter."""
    d=bytearray(data)
    unit=48+(struct.unpack_from('<I',d,52)[0]>>8)
    if d[52]!=0 or d[60]!=8 or struct.unpack_from('<2I',d,unit+96)!=(128,128):
        raise ValueError('Expected a 256px GU sprite')
    d[60]=0
    struct.pack_into('<f',d,unit+40,size/256.)
    # Disable the donor's scale curve and baked-in roll.
    struct.pack_into('<H',d,unit+0x3a,0)
    struct.pack_into('<4f',d,unit+0x170,0,0,0,0)
    struct.pack_into('<2I',d,unit+0x194,0,0)
    return bytes(d)


def build_shared_wire(folder, dest, donor=None):
    source = {}
    donor=Path(donor) if donor else next(DONOR.glob('*ARC-Trimmed.zip'))
    inputs=['romfs/nativeNX/arc/forge/rise_ls_'+name+'.arc' for name in ('core','vfx_std','vfx_data')]
    if donor.is_dir():
        for path in inputs:
            source.update(entries((donor/path).read_bytes()))
    else:
        with ZipFile(donor) as z:
            for path in inputs:
                source.update(entries(z.read(path)))
    roots = [('effect/pel/pl/rise_ls_wire',PEL), (LS+'btrail00',EFX), (LS+'btrail32',EFX)]
    wanted, _, missing = dependency_closure(source,roots,pel_groups)
    if missing:
        raise ValueError(missing)
    assets = {k:v for k,v in source.items() if k in wanted and k[1] not in (PEL,EFX)}
    original = source[roots[0]][1]
    a,b,rows = pel_groups(original)
    if a or b or len(rows)!=6:
        raise ValueError('Unexpected LS wire bank')
    requests, metadata = [], []
    def add(name, data, row, vertices=0, uid=None):
        if uid is None: uid = 0x4200 + len(requests)
        path = SHARED+name
        assets[path,EFX] = (0x40000000|len(data),bytes(data))
        payload = bytearray(row['raw'][row['payload']:])
        struct.pack_into('<H',payload,48,uid)
        requests.append(bytes([len(path)])+path.encode()+b'\x01\0'+payload)
        metadata.append(f'RISE_WIRE({name.upper()}, "{path}", 0x{uid:04x}, {vertices})')

    for i,name in enumerate(CORE):
        row = rows[i]
        if row['uid']!=0x4200+i or row['raw'][1:row['payload']-2].decode()!=LS+name:
            raise ValueError(name)
        add(name, source[LS+name,EFX][1], row, 2 if i>=4 else 0)
    # The LS fringe has a bright spine, a cyan/violet halo and tapered UVs.
    # Keep its original texture key for co-installation with the standard LS.
    fringe='effect/lsstd/aura_streak00'
    assets[fringe,0x241f5deb]=source[fringe,0x241f5deb]
    for name,variant,n,width,gain in LINES:
        d=bytearray(source[LS+f'btrail{variant:02}',EFX][1])
        if len(d)!=1168 or d[52]!=1 or d[641]!=2 or d[384:448].split(b'\0')[0]!=b'effect/rise_ls/btrail_atlas':
            raise ValueError(name)
        d[641]=n
        struct.pack_into('<f',d,304,gain)
        struct.pack_into('<f',d,656,width)
        struct.pack_into('<4I',d,848,0,240,0,0)
        if name.startswith('ring_') or name=='anchor':
            d[384:448]=fringe.encode().ljust(64,b'\0')
            d[344:352]=d[648:656]=b'\xff'*8
            if name!='anchor':
                struct.pack_into('<4I',d,848,1,2,13,0)
            else:
                anchor=bytearray(d)
        if name in ('flight','hold','twist','twist_hold'):
            # Flight and tension use a single curved axis, drawn twice.
            # Use the LS prism for the centre and its additive veil outside.
            outer=name.startswith('twist')
            path='effect/lsstd/aura_streak' if outer else fringe
            d[384:448]=path.encode().ljust(64,b'\0')
            d[275]=0 if outer else 1
            d[344:352]=d[648:656]=bytes.fromhex('335fffb2' if outer else 'ffffffff')*2
            struct.pack_into('<f',d,304,1.5 if outer else 2.55)
            struct.pack_into('<f',d,656,(64. if outer else 31.) if n==9 else (52. if outer else 26.))
            struct.pack_into('<4I',d,848,0,650,0,0)
            if name=='hold': thread=bytearray(d)
            if name=='twist_hold': haze=bytearray(d)
        add(name,d,rows[4],n)
    for name,hold,fade,scale,rgba in LIGHTS:
        if name in ('guard_halo','guard_flash'):
            # The two LS azure layers are the lock point and its lateral glint.
            # Follow the GU shield instead of spawning a new card each frame.
            path='effect/lsstd/azure'+('6a02' if name=='guard_halo' else '6a25')
            deps,_,missing=dependency_closure(source,[(path+'_p',EFX)],pel_groups)
            if missing: raise ValueError(missing)
            for key in deps:
                if key[1]!=EFX: assets[key]=source[key]
            d=bytearray(source[path+'_p',EFX][1])
            lifetime=48+(struct.unpack_from('<I',d,56)[0]>>8)
            if d[52]!=0 or d[56]!=18 or d[384:448].rstrip(b'\0')!=path.encode():
                raise ValueError(path)
            struct.pack_into('<f',d,312,2.6 if name=='guard_halo' else 1.65)
            struct.pack_into('<4I',d,lifetime,0,3,fade-3,0)
            add(name,d,rows[2])
            continue
        d=bytearray(source[LS+'wirebug_glow',EFX][1])
        emitter=48+(struct.unpack_from('<I',d,52)[0]>>8)
        lifetime=48+(struct.unpack_from('<I',d,56)[0]>>8)
        if d[52]!=0 or d[56]!=18:
            raise ValueError(name)
        d[emitter+72:emitter+80]=bytes.fromhex(rgba)*2
        struct.pack_into('<4I',d,lifetime,0,hold,fade,0)
        add(name,stationary_card(d,scale*104),rows[2])
    struct.pack_into('<4I',anchor,848,0,0,10,0)
    add('anchor_fade',anchor,rows[4],12)
    # Additive LS penumbra outlives the fine filament by two frames.
    glow='effect/lsstd/aura_streak'
    assets[glow,0x241f5deb]=source[glow,0x241f5deb]
    halo=bytearray(anchor)
    halo[384:448]=glow.encode().ljust(64,b'\0')
    halo[275]=0
    halo[641]=33
    halo[344:352]=halo[648:656]=bytes.fromhex('386effb0')*2
    struct.pack_into('<f',halo,304,1.55)
    struct.pack_into('<f',halo,656,68.)
    struct.pack_into('<4I',halo,848,1,2,15,0)
    add('ring_glow',halo,rows[4],33)
    for name,d,life in (('retract',thread,8),('retract_glow',haze,10)):
        struct.pack_into('<4I',d,848,0,0,life,0)
        add(name,d,rows[4],5)
    hint=bytearray(thread)
    hint[641]=2
    struct.pack_into('<f',hint,656,18.)
    struct.pack_into('<4I',hint,848,0,2,8,0)
    add('cast_silk',hint,rows[4],2)
    # Standard LS EPV 100/4500 and Redirection. Copy the actual per-frame
    # emitters and their complete dependencies, retaining the original UIDs.
    # Only the emitter keys change so the LS renderer cannot own our poses.
    _,_,std=pel_groups(source['effect/pel/pl/rise_ls_vfx_std',PEL][1])
    std={row['uid']:row for row in std}
    # Birth/length from scroll_light.timeline. Slot 3 only has three
    # nontransparent keys in the LS bank, the rest deliberately stay blank.
    for prefix,start,count in [('aiki',0x592c,1), ('mist',0x6600,30), ('mist',0x6640,3),
                               ('mist',0x6680,6), ('mist',0x66c0,38),
                               ('prism',0x6b00,22), ('prism',0x6b20,22)]:
        for uid in range(start,start+count):
            row=std[uid]
            name='aiki' if prefix=='aiki' else f'{prefix}{uid:04x}'
            donor='effect/lsstd/'+('v44' if name=='aiki' else name)+'_p'
            if row['raw'][1:row['payload']-2].decode()!=donor:
                raise ValueError(donor)
            deps,_,missing=dependency_closure(source,[(donor,EFX)],pel_groups)
            if missing: raise ValueError(missing)
            for key in deps:
                if key[1]!=EFX: assets[key]=source[key]
            add(name,source[donor,EFX][1],row,uid=uid)
    pel=original[:16]+struct.pack('<I',len(requests))+b''.join(requests)
    assets[BANK,PEL]=(0x40000000|len(pel),pel)
    used,_,missing=dependency_closure(assets,[(BANK,PEL)],pel_groups)
    if missing or set(assets)!=set(used):
        raise ValueError((missing,set(assets)-set(used)))
    (folder/'rise_shared_wire.h').write_text('\n'.join(metadata)+'\n','ascii')
    (dest/'rise_shared_wire.arc').write_bytes(pack(assets))
    print('rise_shared_wire.arc',len(assets),'members',len(requests),'effects')
