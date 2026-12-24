"""Private native GU effects. Share masks across timing, mount and colour variants."""
import struct
import numpy as np
from build_wire_fx import (EFX, EAN, TEX, PEL, WIRE_PEL, entries, pack, pel_groups,
                           dependency_closure, encode_tex, glow_effect, ROOT)
from build_wire_line import line_atlas, line_effect, REQUESTS
from gu_capacitor import native_masks
from sunbreak_phial import phial_masks, lifetime, layers
from build_pin_fx import SOURCE_PHIAL_SPRITES
import sys
sys.path.insert(0,str(ROOT/'01_plugins'))
from rise_shared_wire.bank import build_shared_wire, stationary_card

DIR = 'effect/rise_cb/'
# Attached to the current equipment, the scroll or the shell. No swing history.
BRUSHES = (
    ('BLADE', 15., 2.35, 'ff1027ed', 'seam'),
    ('EMBER', 5.6, 2.65, 'ffac69ff', 'fine'),
    ('WAVE', 34., 2.62, 'ffc044ff', 'electric'),
    ('CHILL', 13., 2.2, '6feaffff', 'wave'),
    ('SEAL', 10., 2.45, 'ff0c22ff', 'seam'),
    ('CHARGE', 12., 2.55, 'ff241dff', 'seam'),
    ('BURST', 32., 2.6, 'fffab6ff', 'electric'),
    ('FORK', 34., 2.74, 'ffe05aff', 'electric'),
    ('SPINE', 96., 1.76, 'ffe69aff', 'bolt_a'),
    ('BRANCH', 72., 1.32, 'ffa536ff', 'bolt_arm'),
    ('BOOK_RED', 12., 2.65, 'ff3045ff', 'seam'),
    ('BOOK_BLUE', 12., 2.65, '20c6ffff', 'seam'),
    ('VIOLET', 7., 2.6, '9041ffff', 'seam'),
    ('MIST', 10., 2.3, '85eeffff', 'seam'),
    ('ROTOR_HOT', 23., 3.0, 'ff882bff', 'rotor'),
    ('ROTOR_RED', 16., 2.65, 'ff1e0bff', 'rotor'),
    ('RESTRIKE', 55., 1.86, 'ffe99fff', 'bolt_tail'),
    ('DRAGON', 12., 2.3, 'e80b24fa', 'seam'),
    ('SPINE_ALT', 86., 1.76, 'ffe69aff', 'bolt_b'),
    ('BOLT_TIP', 56., 1.17, 'ffbd58ff', 'bolt_tip'),
)


def withdraw(members,bank,names):
    data=members[bank,PEL][1]
    a,b,rows=pel_groups(data)
    kept=[r['raw'] for r in rows if r['raw'][1:r['payload']-2].decode()[len(DIR):] not in names]
    if len(kept)+len(names)!=len(rows):
        raise ValueError('Unexpected request bank '+bank)
    offset=8+sum(4+sum(len(r['raw']) for r in g) for g in (a,b))
    put(members,bank,PEL,data[:offset]+struct.pack('<I',len(kept))+b''.join(kept))
    for name in names:
        del members[DIR+name,EFX]


# A group-2 PEL holds only descriptors. Keep the sprite and line request namespaces apart.
def extend(members, bank, rows):
    blob = bytearray(members[bank, PEL][1])
    groups = pel_groups(blob)
    num_at = 8 + sum(4 + sum(len(e['raw']) for e in g) for g in groups[:2])
    taken = {e['uid'] for e in groups[2]}
    template = groups[2][0]
    payload = bytearray(template['raw'][template['payload']:])
    for name, uid, data in rows:
        if uid in taken or (DIR+name, EFX) in members:
            raise ValueError('Duplicate FX '+name)
        taken.add(uid)
        put(members, DIR+name, EFX, data)
        struct.pack_into('<H', payload, 48, uid)
        path = (DIR+name).encode('ascii')
        blob.extend(bytes([len(path)]) + path + b'\x01\0' + payload)
    struct.pack_into('<I', blob, num_at, len(taken))
    put(members, bank, PEL, bytes(blob))


def put(members, name, kind, data):
    members[name,kind] = (0x40000000 | len(data), data)


def finish(members, bank, out):
    wanted, _, missing = dependency_closure(members, [(bank,PEL)], pel_groups)
    if missing:
        raise ValueError(missing)
    # GU resolves atlas references while loading each emitter. Assets must
    # precede EFX, and the group-2 request bank must come last.
    order = sorted((k for k in members if k in wanted),key=lambda k: {EFX:1,PEL:2}.get(k[1],0))
    data = pack({k:members[k] for k in order})
    out.write_bytes(data)
    print(out.name, len(wanted), 'members', len(data), 'bytes')


def rgba(code):
    return int.from_bytes(bytes.fromhex(code),'little')


def tex(pixels):
    return encode_tex(np.ascontiguousarray(np.clip(pixels*255+.5,0,255),dtype=np.uint8),
                      fmt='DXT5',mip_count=1)


def stroke(mask):
    v,u = np.mgrid[0:64,0:64].astype(float)
    v=(v+.5)/64
    u=(u+.5)/32-1
    crest = np.sin(np.pi*v)
    def bell(x, width):
        return np.exp(-(x/width)**2)
    if mask=='rotor':
        a=(.76*bell(u,.21)+.36*bell(u,.55))*(.08+.92*v**1.55)
    elif mask=='electric':
        a = (.91*bell(u,.15)+.42*bell(u,.42)+.13*bell(u,.65))*crest**.32
    elif mask=='wave':
        a = (.83*bell(u,.20)+.32*bell(u,.55)+.31*bell(u-.56,.085))*(.62+.38*crest)
    elif mask in ('gust','wake'):
        # Three broken air streaks share a tapered, translucent dust veil.
        # Offset the highlight on each one so they never read as a solid hoop.
        phase=1.8 if mask=='wake' else 0.
        d=(u-.08*np.sin(7*v+phase))/(.16+.84*crest**.64)
        a=.39*bell(d,.63)*crest**1.25
        for i,(x,w,t) in enumerate(((-.46,.10,.36),(-.12,.15,.56),(.34,.075,.67))):
            y=d-x-.11*np.sin((5+2*i)*v+phase+i)
            grain=.81+.14*np.sin(34*y+5*v)+.05*np.sin(71*y-9*v)
            a+=.46*bell(y,w)*bell(v-t,.29)*grain
        a*=crest**.72*np.clip((1-abs(u))*5,0,1)
    elif mask=='seam':
        a = (.35*bell(u,.64)+.88*bell(u,.21))*crest**.45
    elif mask in ('veil_lip','veil_sword','veil_axe'):
        # v runs from the oldest pose to the current blade. Use the same
        # moving crest on both cards so the lip stays inside the veil.
        axe = mask=='veil_axe'
        taper = crest**.65
        if mask=='veil_lip':
            a = (.73*bell(u,.23)+.24*bell(u,.57))*crest**.68
        else:
            width = (.10+.9*taper)*(.67 if axe else 1.)
            d = u/width
            silk = .85+.10*np.cos(21*d+2*v)+.05*np.cos(35*d-4*v)
            a = (.79*bell(d-.19,.52)+.24*bell(d-.50,.32))*silk
            a *= crest**(.86 if axe else .56)*np.clip((1-abs(u))*6,0,1)
    else:
        a = bell(u,.48)*crest**.36
    a = np.clip(a,0,1)
    return tex(np.stack((a,a,a,np.sqrt(a)),axis=-1))


def bolt_atlases():
    """GU common lightning strips and Boltreaver's two horizontal discharges.
    V spans a complete flash. Register the foot and branch joint on the
    ribbon axis, leaving the broken edges and faint side channels intact.
    """
    from rebuild_gu_vfx import NATIVE_ARC, decode_tex, parse_tex
    src=entries((NATIVE_ARC/'enemy/em081_04.arc').read_bytes())
    def alpha(name):
        raw=src['effect/base/'+name+'_HQ_NOMIP',TEX][1]
        mask=decode_tex(parse_tex(raw)).getchannel('A')
        if mask.size!=(512,512):
            raise ValueError(name)
        return np.asarray(mask,dtype=float)/255.
    common=alpha('cm100_012')
    thunder=alpha('em081_04_000')
    frames={
        'bolt_a':common[22:493,256:384],
        'bolt_b':common[27:490,128:256],
        'bolt_tail':common[30:482,384:],
        'bolt_arm':thunder[:128,19:329].T,
        'bolt_tip':thunder[128:256,18:328].T,
    }
    result={}
    for key,frame in frames.items():
        # Shift only low frequency drift. The fine lightning comes from
        # the native art, not the bends in the camera-facing mesh.
        v=np.linspace(0.,1.,512)
        x=np.arange(128)
        joints=[0.,5/12,7/12,1.] if key in ('bolt_a','bolt_b') else [0.,1.]
        centers=[float(frame[round(u*(len(frame)-1))].argmax()) for u in joints]
        offset=np.interp(v,joints,centers)-63.5
        rows=v*(len(frame)-1)
        lo=np.floor(rows).astype(int)
        mix=(rows-lo)[:,None]
        samples=(1-mix)*frame[lo]+mix*frame[np.minimum(lo+1,len(frame)-1)]
        light=np.array([np.interp(x+d,x,row,left=0.,right=0.) for d,row in zip(offset,samples)])
        edge=np.clip(np.minimum(x,127-x)/8.,0.,1.)
        end=np.clip(np.minimum(v,1.-v)*14.,0.,1.)
        # Suppress broad baked halos under GU additive blending. Retain
        # sharp dim filaments where they stand out from the local glow.
        from PIL import Image, ImageFilter
        glow=Image.fromarray(np.uint8(light*255.)).filter(ImageFilter.GaussianBlur(5))
        ridge=np.maximum(0.,light-np.asarray(glow)/255.)
        arm=key in ('bolt_arm','bolt_tip')
        a=np.clip((.50 if arm else .65)*light**1.32+1.04*ridge,0.,1.)
        a*=edge*end[:,None]
        result[key]=tex(np.stack((a,a,a,a**.67),axis=-1))
    return result


def lines(members, flash, template, folder, out):
    _, ean = line_atlas()
    bolts=bolt_atlases()
    def make(mask, width, intensity, color, vertices=13, life=180, key=None):
        atlas = DIR+'brush_'+mask
        if (atlas,TEX) not in members:
            if mask in bolts:
                size=128 | (512<<16)
                page=bytearray(ean)
                struct.pack_into('<2I',page,24,64,256)
                for at in (44,52):
                    struct.pack_into('<I',page,at,size)
                put(members,atlas,TEX,bolts[mask])
                put(members,atlas,EAN,bytes(page))
            else:
                put(members,atlas,TEX,stroke(mask))
                put(members,atlas,EAN,ean)
        data=bytearray(line_effect(flash,template,life,atlas,vertices,width,intensity,rgba(color)))
        if mask in bolts:
            struct.pack_into('<2I',data,272+96,128,512)
        if mask=='electric' or mask in bolts:
            data[275]=0
            # A separate envelope for the floor, the 4+4 upward snap,
            # and the narrow return stroke left on older contacts.
            hold,fade={'SPINE':(4,4),'SPINE_ALT':(4,4),'BRANCH':(4,4),'BOLT_TIP':(3,3),
                       'RESTRIKE':(10,17)}.get(key,(16,32))
            struct.pack_into('<4I',data,848,0,hold,fade,0)
        return bytes(data)
    withdraw(members,REQUESTS,('silk_line','silk_line_hang','silk_line_flight','silk_line_hold',
        'ready_line_flight','ready_line_hold','counter_anchor','counter_ring_4','counter_ring_3','counter_ring_2'))
    for name,n,w,c in (('aiki_ribbon',5,4.7,'6237ffff'),('saw_spark_ribbon',13,10.3,'ff1d18ff')):
        if (DIR+name,EFX) in members:
            put(members,DIR+name,EFX,make('seam',w,2.65,c,n,240))
    rows, header = [], []
    for i,(key,w,gain,c,mask) in enumerate(BRUSHES):
        uid=0x3f20+i
        name='charge_'+key.lower()
        rows.append((name,uid,make(mask,w,gain,c,key=key)))
        header.append(f'CB_BRUSH({key}, "{DIR}{name}", {uid})')
    extend(members, REQUESTS, rows)
    (folder/'brushes.h').write_text('\n'.join(header)+'\n','ascii')
    finish(members,REQUESTS,out)


def discharge_silk(folder, out, shared_path):
    """Keep the common LS bank intact. Bind two wider copies of its existing
    emitters to the private CB line PEL. Atlas keys stay identical so GU can
    share the loaded textures with LS, CPP and the other Silkbinds."""
    members = entries(out.read_bytes())
    shared = entries(shared_path.read_bytes())
    rows, header = [], []
    for key, src, uid, width, gain, color in (
        ('DISCHARGE_CORE', 'flight', 0x3f50, 49., 2.85, 'c4fbffff'),
        ('DISCHARGE_AURA', 'retract_glow', 0x3f51, 86., 0.74, '193bff86'),
    ):
        donor = ('effect/rise_sw/'+src, EFX)
        deps, _, missing = dependency_closure(shared,[donor],pel_groups)
        if missing:
            raise ValueError(missing)
        for dep in sorted(deps-{donor}):
            if dep[1] not in (TEX, EAN):
                raise ValueError(dep)
            members[dep] = shared[dep]
        data = bytearray(shared[donor][1])
        if len(data)!=1168 or data[52]!=1 or data[641] not in (5,9):
            raise ValueError('Unexpected LS silk layout')
        data[641] = 13
        data[344:352] = data[648:656] = bytes.fromhex(color)*2
        struct.pack_into('<f', data, 304, gain)
        struct.pack_into('<f', data, 656, width)
        struct.pack_into('<4I', data, 848, 0, 380, 0, 0)
        name=key.lower()
        rows.append((name,uid,bytes(data)))
        header.append(f'CB_BRUSH({key}, "{DIR}{name}", {uid})')
    extend(members,REQUESTS,rows)
    finish(members,REQUESTS,out)
    with (folder/'brushes.h').open('a',encoding='ascii') as f:
        f.write('\n'.join(header)+'\n')


def masks():
    y,x = np.mgrid[0:256,0:256].astype(float)
    y=(y-127.5)/128
    x=(x-127.5)/128
    r=np.hypot(x,y)
    t=np.arctan2(y,x)
    def g(q,w):
        return np.exp(-(q/w)**2)
    def ray(theta,l,w):
        return g(x*np.cos(theta)+y*np.sin(theta),l)*g(y*np.cos(theta)-x*np.sin(theta),w)
    def ring(radius,w,angle,turns):
        return g(r-radius,w)*(.5+.5*np.cos(turns*t+angle))**1.3
    def envelope(a,hot=.5):
        a=np.clip(a,0,1)*np.clip((1-r)*9,0,1)
        return tex(np.stack((np.ones_like(x),.80+.2*a,hot+(1-hot)*a,a),axis=-1))
    sun = g(r,.13)+.53*g(r,.38)+.22*g(r,.68)
    flare = .6*ray(.08,.64,.016)+.5*ray(1.67,.42,.026)+.3*ray(-.71,.34,.012)
    # Each fork is a single coherent electric filament. No independent debris emitters.
    forks = 0.
    for i in range(6):
        angle=i*np.pi/3+.19*np.sin(i*7)
        u=x*np.cos(angle)+y*np.sin(angle)
        v=y*np.cos(angle)-x*np.sin(angle)
        k=np.interp(u,[0,.21,.30,.42,.49,.68,.79,1],
                    [0,.053,-.01,.12,.076,.20,.155,.26])*(-1 if i%2 else 1)
        f=(u>.05)*np.clip((.94-u)*2,0,1)
        forks += f*(g(v-k,.013)+.37*g(v-k,.048))
    return {
        'spark':envelope(sun*.7+flare+ray(.08,.7,.05)*.29,.68),
        'pulse':envelope(.33*sun+.44*flare+.77*ring(.48,.018,0,3)+.45*ring(.58,.033,2,2),.81),
        'lock':envelope(.82*ring(.39,.027,0,4)+.57*ring(.56,.018,2,4)+.51*sun,.71),
        'bolt':envelope(.96*forks+.17*flare+.29*ring(.42,.014,0,3),.45),
        'arc':envelope(.78*ring(.62,.015,1,2)+.32*ring(.57,.035,.7,2)+.42*ring(.76,.01,-1.2,3),.9),
        'sweep':envelope(ray(-.21,.57,.016)+.55*ray(-.21,.6,.051)+.4*sun,.94),
        'jet':envelope(.52*g(r,.58)*(.75+.25*np.sin(20*r+4*t+1.3*np.cos(t*5)))+.3*g(r,.19),.98),
        'sign':envelope(.75*ring(.40,.035,1,2)+ring(.53,.016,.2,2)*.85+.53*ray(-.32,.6,.015),.9),
    }


# Mask, size in GU world units and native RGBA multiplier.
# Keep the original emitter lifetimes for synchronized player and phial events.
STYLES = {
    'pin_impact':('lock',96,'ff3729ff'), 'pin_element':('lock',96,'8deeffff'),
    'shield_spark':('gu_spark',87,'ffffffdc'), 'red_sword':('gu_edge',67,'ffffffa8'),
    'saw_rim':('gu_gear',195,'ffffffca'), 'red_shield':('lock',115,'ff433dff'),
    'saed_gu_core':('sb_burst',141,'ffffffff'), 'saed_gu_electric':('sb_split',156,'ffffffe8'),
    'saed_impact':('sb_core',107,'ffffffff'), 'saed_impact_electric':('sb_cage',174,'ffffffff'),
    'pin_phial_burst':('sb_cage',91,'ffffffeb'), 'aed_phial_buildup':('gu_red',106,'ffffffff'),
    'aed_element_buildup':('lock',106,'80f8ffff'),
    'airdash_phial_impact':('sb_core',92,'ffffffff'), 'airdash_phial_ring':('arc',138,'ff9f35b8'),
    'airdash_phial_flash':('sb_cage',131,'ffffffff'),
    'phial_casing_flash':('gu_spark',90,'ffffffdb'), 'weapon_spark_flash':('gu_spark',84,'ffffffd8'),
    'swap_red':('sign',280,'ff2c41ff'), 'swap_blue':('sign',280,'29aeffff'),
    'redirection':('pulse',173,'bbacffff'), 'swap_flash':('pulse',179,'f8f7ffed'),
    'redirection_flash':('sweep',213,'7fefffff'), 'swap_arc':('arc',204,'8c56ffe6'),
    'swap_wake':('sign',194,'2f8fffd8'), 'switch_sign':('sign',182,'865bffbe'),
    'switch_line':('sweep',204,'75ddffbb'), 'switch_core':('spark',142,'f8ffffdb'),
    'aiki_ready':('arc',230,'8149ffcd'), 'aiki_line':('sweep',238,'4bcdffff'),
    'aiki_core':('pulse',215,'eddaffff'),
    'vent_steam':('jet',90,'dbf1ff72'), 'vent_steam_core':('spark',80,'e5ffffff'),
}
EXTRA = (
    # One fixed contact and one small fork per impact, never parented
    # to the next shell. Two widths make short air spacing legible.
    ('saed_residual',0x3ed6,'sb_remnant',90,'ffffffff',0,24,23),
    ('saed_air_contact',0x3edc,'sb_remnant',71,'ffffffff',0,23,24),
    ('saed_fork',0x3edd,'sb_leader',128,'ffffffff',0,11,24),
    ('saed_return',0x3ede,'sb_return',117,'ffffffff',0,10,24),
    ('rotor_hot',0x3eda,'gu_rotor',80,'ffffffff',0,90,4),
    ('rotor_red',0x3edb,'gu_rotor',61,'ffad7dff',0,90,4),
    ('saed_slam',0x3ed7,'sb_slam',358,'ffffffe0',0,2,5),
    ('saed_slam_rim',0x3ed8,'sb_cage',401,'ffffffbb',0,2,7),
    ('saed_ignition',0x3ed9,'gu_contact',92,'fff7baff',0,2,5),
    ('sword_charge_spark',0x3ec2,'gu_spark',95,'ffffffff',0,78,5),
    ('red_sword_start',0x3ec3,'gu_red',152,'fff0ddf0',0,6,16),
    ('scroll_evade_motes',0x3ec4,'arc',218,'633cffff',0,4,19),
    ('torso_charge',0x3ec5,'gu_red',160,'ffffffbe',0,3,16),
    ('discharge_throat',0x3eca,'gu_spark',70,'ffffffff',0,1,8),
    ('equipment_spark',0x3ecb,'gu_spark',88,'ffffffd8',0,1,5),
    ('discharge_plume',0x3e71,'jet',92,'ff542663',0,1,25),
    ('shield_power',0x3ed4,'gu_hub',102,'ffffffce',0,82,4),
    ('lock_flash',0x3ed5,'gu_spark',126,'ffe5bfe8',0,3,9),
)


def sprites(members, flash, out):
    ean = members[DIR+'wirebug_glow_atlas',EAN]
    # The small build omits the source counter layers. Both builds use
    # the same common request bank for their replacement.
    optional=('cpp_charge_ring','cpp_charge_halo','cpp_charge_flash')
    withdraw(members,WIRE_PEL,('wirebug','wirebug_hang','wirebug_glow','wirebug_hang_glow',
        'wirebug_arrive','wirebug_motes','ready_flash','ready_light',
        *(k for k in optional if (DIR+k,EFX) in members)))
    textures=masks()
    native=native_masks()
    textures.update(phial_masks(members,native))
    textures.update({'gu_'+k:v for k,v in native.items()})
    for name, pixels in textures.items():
        path=DIR+'mask_'+name
        put(members,path,TEX,pixels)
        members[path,EAN]=ean
    for (path,kind), (_,data) in list(members.items()):
        if not path.startswith(DIR) or kind!=EFX or data[52]!=0:
            continue
        name=path[len(DIR):]
        if name.startswith('saed_element_'):
            # Keep the branch-specific elemental plume and water's original main refraction.
            continue
        if name.startswith(('shield_phial_', 'sword_phial_', 'discharge_phial_')):
            tint=['ff9d41ff','ff5434ff','44d4ffff','fff27bff','ec548cff','9ffaffff'][int(name[-1])]
            style=('sb_cage', 88 if name.startswith('discharge') else 63,'ffb992c0') if name.endswith('_0') else (
                'sb_cage', 88 if name.startswith('discharge') else 63,tint[:6]+'c0')
        else:
            style=STYLES[name]
        if name=='red_shield':
            # This unused request slot is the red exhaust in the current runtime.
            del members[path,kind]
            continue
        mask,size,tint=style
        life=48+(struct.unpack_from('<I',data,56)[0]>>8)
        appear,hold,fade=struct.unpack_from('<3I',data,life)
        if name in ('red_sword','saw_rim'):
            appear,hold,fade=0,82,4
        timing=lifetime(name)
        if timing:
            appear,hold,fade=timing
        if name=='saed_gu_core':
            # Leave a distinct trough between the five impacts. Preserve
            # the total source duration, including the short fade.
            fade+=max(0,hold-3)
            hold=min(hold,3)
        put(members,path,kind,stationary_card(glow_effect(flash,hold,fade,rgba(tint),1.,DIR+'mask_'+mask,appear),size))
    rows = []
    # Start the GU contact on the physical hit and hold through the
    # eight-frame emitter delay. The original column supplies the crest.
    sources=layers()['20_0030']
    feet=[]
    for kind,source in SOURCE_PHIAL_SPRITES:
        attrs=sources[source]
        life=attrs['Life']
        delay=attrs['Spawn']['EmitterDelayFrame'][0]
        hold=delay+life['KeepFrame'][0]
        fade=life['VanishFrame'][0]
        feet.append((f'saed_foot_{kind}',0x3ee0+kind,f'foot_{kind}',168,'ffffffff',0,hold,fade))
    for name,uid,mask,size,tint,appear,hold,fade in (*EXTRA,*feet):
        data=stationary_card(glow_effect(flash,hold,fade,rgba(tint),1.,DIR+'mask_'+mask,appear),size)
        if uid==0x3e71:
            # Both path lengths must be reflected in the serialized PEL row.
            bank=members[WIRE_PEL,PEL][1]
            orig=DIR+'red_shield'
            needle=bytes([len(orig)])+orig.encode()+b'\x01\0'
            assert bank.count(needle)==1
            put(members,WIRE_PEL,PEL,bank.replace(needle,bytes([len(DIR+name)])+(DIR+name).encode()+b'\x01\0'))
            put(members,DIR+name,EFX,data)
        else:
            rows.append((name,uid,data))
    extend(members,WIRE_PEL,rows)
    finish(members,WIRE_PEL,out)


def reforge(folder, output=None):
    src=folder/'romfs/nativeNX/arc/forge'
    dest=(output or folder)/'romfs/nativeNX/arc/forge'
    dest.mkdir(parents=True,exist_ok=True)
    gu=ROOT/'04_assets/MHGU_romfs/romfs/nativeNX/arc/shell/pl'
    flash=entries((gu/'com.arc').read_bytes())['effect/cm/cm139_000',EFX][1]
    template=entries((gu/'w07.arc').read_bytes())['effect/cm/cm120_070',EFX][1]
    wire='rise_cb_wire.arc'
    line='rise_cb_line.arc'
    build_shared_wire(folder,dest)
    sprites(entries((src/wire).read_bytes()),flash,dest/wire)
    lines(entries((src/line).read_bytes()),flash,template,folder,dest/line)
    discharge_silk(folder,dest/line,dest/'rise_shared_wire.arc')


if __name__=='__main__':
    from pathlib import Path
    import sys
    reforge(Path(sys.argv[1]),Path(sys.argv[2]))
