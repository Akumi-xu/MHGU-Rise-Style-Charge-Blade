"""Convert only the expansion's own embedded cues and GU-compatible main lights."""
import struct
import wave
from pathlib import Path
from tempfile import TemporaryDirectory

from build_local_rise_audio import GU, bank_media, write_audio
from stage_cb_audio_balance import (BANK_TYPE, REQUEST_TYPE, WAVE_TYPE, entries,
    native_loop_wave, peak, repack, request_rows, samples, short_rms)
from stage_cb_source_audio import loop_bounds
from calibrate_gu_sound import append_requests

RESOURCE = r"sound\se\forge\rise_cb_exp\snd_exp"
# Each source event is either one layer or a random container. Target levels
# are peak 80 ms RMS and individual peak ceilings in dBFS before GU panning.
AXE = "pl_wp_c_axe_com.bnk.2.x64"
COMMON = "pl_com.bnk.2.x64"
CUES = [
    ("BOTTLE", (933483773,2269063705,2516133754,3114089517,1110394095), -16., -6.),
    ("CHARGE", (869738269,), -25., -13.),
    ("FLAME", (2921478598,), -27., -14.),
    ("PULSE", (3024355313,), -23., -11.),
    ("PRIME", (3467450569,1041870756,1305627840), -20., -9.),
    ("LATCH", (2671540388,), -22., -10.),
    ("DRAW", (2892871668,), -22., -11.),
    ("LOCK", (1818297593,), -23., -12.),
    ("STRIKE", (4064515530,3327198178), -19., -9.),
    ("QUICK", (427086342,1763553292), -19., -9.),
    ("QUICK_CORE", (713159457,), -21., -11.),
    ("RELEASE", (454291617,1298796589), -18., -9.),
    ("IMPACT", (2528843608,), -17., -8.),
    ("FOLLOW", (972915535,), -16., -7.),
    ("FOLLOW_END", (3078681435,584393463), -20., -10.),
    ("CLASH", (3749948456,77745582), -18., -9.),
    ("FULL_START", (1006247758,3826173355), -19., -10.),
    ("FULL_EDGE", (499706151,4075199489), -19., -10.),
    ("FULL_CORE", (1274873083,), -22., -12.),
    ("FULL_LOAD", (2344168682,), -19., -9.),
    ("FULL_CHARGE", (500083991,), -19., -9.),
    ("FULL_FALL", (649523108,), -20., -10.),
    ("FULL_SLAM", (3029128396,1903996674), -15.5, -7.5),
    ("FULL_CRACK", (963947467,2660550347), -18., -10.),
]


def audio(source, output):
    banks = {file:bank_media((source/file).read_bytes()) for file in (AXE,COMMON)}
    media, names = {}, {}
    for name, ids, _, _ in CUES:
        names[name] = len(media)
        for wid in ids:
            if wid in media:
                raise ValueError(f"Duplicate expansion media {wid}")
            media[wid] = banks[COMMON if name == "CLASH" else AXE][wid]
    events = {n:[(wid,0.)] for n,wid in enumerate(media)}
    folder = RESOURCE.replace("\\","/").rsplit("/",1)[0]
    out = output / "romfs/nativeNX/arc/forge/rise_cb_expansion_audio.arc"
    out.parent.mkdir(parents=True, exist_ok=True)
    loops = ("CHARGE","FLAME")
    with TemporaryDirectory(prefix="cb-exp-",dir=output) as tmp:
        work = Path(tmp)
        path = work/'exp.arc'
        ranges = write_audio(path,media,GU,work,events=events,resource=RESOURCE,downmix_channels=1)
        if any(ranges[i][0]!=i for i in events):
            raise ValueError("Unexpected expansion audio layout")
        raw = append_requests(path.read_bytes(),[(names[k],0.) for k in loops],RESOURCE)
        catalog = entries(raw)
        for n,kind in enumerate(loops):
            names[kind+"_STOP"] = len(events)+n
            wid = list(media)[names[kind]]
            key = f"{folder}/wav/w{wid}",WAVE_TYPE
            flags, template = catalog[key]
            wav = work/f"{wid}.wav"
            with wave.open(str(wav)) as clip:
                bounds = loop_bounds(media[wid]) if kind == "CHARGE" else (0,clip.getnframes())
            loop,_ = native_loop_wave(template,wav,bounds)
            catalog[key] = (flags & 0xe0000000) | len(loop),loop
    key = RESOURCE.replace("\\","/"),BANK_TYPE
    flags,bank = catalog[key]
    bank = bytearray(bank)
    pos = 32
    for i in events:
        params = bank.index(0,pos)+5
        if i in (names[k] for k in loops):
            bank[params+1] |= 4
        pos = params+76
    catalog[key] = flags,bytes(bank)
    key = RESOURCE.replace("\\","/"),REQUEST_TYPE
    flags,table = catalog[key]
    table = bytearray(table)
    rows = request_rows(table)
    report = ["name\trequest\twem\tgain_db\tpeak_dbfs\trms80_dbfs"]
    for name,ids,target,ceiling in CUES:
        for i,wid in enumerate(ids):
            index = names[name]+i
            signal = samples(catalog[f"{folder}/wav/w{wid}",WAVE_TYPE][1])
            level,high = short_rms(signal),peak(signal)
            gain = min(target-level,ceiling-high,15.)
            struct.pack_into("<2f",table,rows[index]+36,gain,gain)
            report.append(f"{name}\t{index}\t{wid}\t{gain:.2f}\t{high+gain:.2f}\t{level+gain:.2f}")
    for name in loops:
        table[rows[names[name+"_STOP"]]+8] = 2
    catalog[key] = flags,table
    out.write_bytes(repack(raw,catalog))
    (output/"expansion_mix.tsv").write_text("\n".join(report)+"\n",encoding="utf8")
    names['COUNT'] = len(rows)
    values = ",\n    ".join(f"EX_SOUND_{k} = {v}" for k,v in names.items())
    (output/"expansion_sound.h").write_text("enum {\n    "+values+"\n};\n",encoding="ascii")
    print(f"{out.name}: {len(media)} voices, two scoped stops")


def expansion_masks():
    # Premultiply the tint into each GU card. The stock capacitor textures
    # are already crimson and cannot be recoloured with a blue multiplier.
    import numpy as np
    from polish_fx import tex
    y,x = (np.mgrid[0:256,0:256].astype(float)-127.5)/128.
    r = np.hypot(x,y)
    def g(t,width):
        return np.exp(-(t/width)**2)
    def mask(a,cold):
        a = np.clip(a,0,1)*np.clip((1-r)*9,0,1)
        hot = np.clip((a-.16)*1.43,0,1)
        rgb = [v+(1.-v)*hot for v in cold]
        return tex(np.stack((*rgb,a),axis=-1))
    glow = 1.25*g(r,.17)+.64*g(r,.37)+.23*g(r,.63)
    rays = g(x-y*.27,.02)*g(y,.54)+g(y+x*.27,.02)*g(x,.54)
    yield "exp_violet",mask(glow+.32*rays,(.66,.23,1.))
    yield "exp_hot",mask(glow+.46*rays,(1.,.35,.07))
    # A single elongated golden line at the guarded contact in the clip.
    stroke = g(y+.25*x,.015)*g(x,.85)+.62*g(y+.25*x,.058)*g(x,.61)
    yield "exp_parry",mask(stroke+.43*g(r,.21),(1.,.64,.21))
    # A tapered pressure front on either side of the slam. Give each
    # crest a broad inward wake and break the silhouette at the crown.
    theta = np.arctan2(y,x)
    def gust(angle, span, radius, drift, width):
        delta = theta-angle
        t = np.arctan2(np.sin(delta),np.cos(delta))/span
        weight = np.maximum(0.,1.-t*t)**2
        offset = r-(radius+drift*t-.105*t*t+.026*np.sin(5*t))
        band = width*(.24+.76*weight)
        return weight*(.56*g(offset,band)+.44*g(offset+.95*band,2.05*band))
    outer = (gust(-2.64,1.17,.78,-.22,.086)+gust(-.46,1.1,.74,.24,.098)
             +.68*gust(-1.78,.94,.71,-.16,.077))
    inner = gust(-2.93,1.24,.63,.19,.14)+gust(-.22,1.32,.67,-.22,.122)
    yield "exp_ring",mask(.59*outer,(1.,.78,.75))
    yield "exp_wave",mask(.52*inner+.14*g(r,.33),(1.,.68,.64))
    # BinRate 0..5 and the separate three-phial release. Vary the hot
    # spokes, corona, bloom and colour independently of card scale.
    for k,name in enumerate(("4740","4741","4742","4731","4743","4739","4733")):
        power = k / 5 if k < 6 else .82
        n = (2,3,4,5,6,8,3)[k]
        axis = np.sin(theta*n/2 + .42*k)
        spikes = g(axis*r,.016+.004*power)*g(r,.28+.34*power)
        corona = g(r-.22-.13*power-.032*np.cos(theta*n),.023+.012*power)
        core = g(r,.106+.084*power) + .53*g(r,.28+.18*power)
        light = core + (.49+.34*power)*spikes + (.11+.38*power)*corona
        if k==6: light += .6*g(r-.495,.027)
        yield "stage_"+name,mask(light,(.56+.22*power,.16+.24*power,1.))
    ignition = g(r-.45,.036)+.7*g(r-.40,.09)+.58*g(r,.31)
    yield "exp_switch",mask(ignition+g(x,.012)*g(y,.57),(1.,.33,.04))
    yield "exp_release",mask(1.35*g(r,.29)+.5*g(r,.52)+g(x,.036)*g(y,.73),(1.,.08,.04))
    yield "exp_arc",mask(1.28*g(r,.15)+.58*g(r,.33)+.25*g(r,.62)+.35*rays,(.06,.93,1.))
    yield "exp_floor",mask(.85*g(r-.48,.04)+.48*g(r-.47,.14)+.42*g(r,.28),(.08,.98,1.))


def lights(original, dest):
    from polish_fx import (ROOT,DIR,EFX,WIRE_PEL,entries,extend,finish,
                           stationary_card,glow_effect,rgba,put,TEX,EAN)
    members = entries(original.read_bytes())
    flash = entries((ROOT/"04_assets/MHGU_romfs/romfs/nativeNX/arc/shell/pl/com.arc").read_bytes())["effect/cm/cm139_000",EFX][1]
    for name,mask in expansion_masks():
        path=DIR+"mask_"+name
        put(members,path,TEX,mask)
        members[path,EAN]=members[DIR+"mask_gu_red",EAN]
    # Independent resources let the existing drawer distinguish hot metal,
    # the blade, the current phial tier and a new burst on each actual debit.
    effects = (
        ("ex_flame","gu_red",120,"ffb582ca",88,5),
        ("ex_ember","exp_hot",78,"ffffffe8",88,5),
        ("ex_core","exp_violet",114,"ffffffff",88,5),
        ("ex_charge","exp_violet",114,"ffffffff",88,5),
        ("ex_jet","exp_hot",174,"ffffffff",4,8),
        ("ex_pulse","exp_violet",189,"ffffffff",4,8),
        ("ex_clash","exp_parry",486,"ffffffff",3,8),
        ("ex_ring","exp_ring",449,"ffffffe6",5,10),
        ("ex_wave","exp_wave",342,"ffffffef",3,10),
        ("ex_switch","exp_switch",218,"ffffffff",3,8),
        ("ex_release","exp_release",133,"ffffffea",60,5),
        *(("ex_"+name,"stage_"+name,140,"ffffffff",88,4)
          for name in ("4740","4741","4742","4731","4743","4739","4733")),
        ("ex_arc","exp_arc",285,"ffffffff",3,10),
        ("ex_floor","exp_floor",212,"ffffffd2",3,13),
    )
    rows = []
    for i,(name,mask,size,tint,hold,fade) in enumerate(effects):
        data = stationary_card(glow_effect(flash,hold,fade,rgba(tint),1.,DIR+"mask_"+mask,0),size)
        rows.append((name,0x3f20+i,data))
    extend(members,WIRE_PEL,rows)
    finish(members,WIRE_PEL,dest)


def trails(original,dest,output):
    from polish_fx import (ROOT,DIR,EFX,REQUESTS,entries,extend,finish,
                           line_effect,rgba,put,stroke,TEX,EAN,line_atlas)
    members=entries(original.read_bytes())
    gu=ROOT/'04_assets/MHGU_romfs/romfs/nativeNX/arc/shell/pl'
    flash=entries((gu/'com.arc').read_bytes())['effect/cm/cm139_000',EFX][1]
    template=entries((gu/'w07.arc').read_bytes())['effect/cm/cm120_070',EFX][1]
    # Champagne silk on swings only. Discharges retain their own seam.
    styles=(
        ('EDGE',15.,1.57,'fff5dfe0','veil_lip'), ('ARC',76.,1.54,'ffead5af','veil_sword'),
        ('AXE',19.,1.57,'fff5dfe0','veil_lip'), ('AXE_HALO',132.,1.47,'ffead5a5','veil_axe'),
        ('STRIKE',121.,2.35,'98ffffff','bolt_a'), ('AGAIN',98.,2.22,'63ffffff','bolt_b'),
        ('RETURN',74.,1.76,'59efffff','bolt_tail'),('ARM',79.,1.76,'58ebffff','bolt_arm'),
        ('TIP',61.,1.58,'4adeffff','bolt_tip'), ('GEAR',39.,2.85,'70ffffff','electric'),
        ('BLOOM',101.,1.10,'00e7ffa5','seam'), ('LEADER',26.,2.96,'aeffffff','seam'),
    )
    rows,header=[],[]
    for i,(key,width,gain,color,mask) in enumerate(styles):
        atlas=DIR+'brush_'+mask
        if (atlas,TEX) not in members:
            if mask.startswith('bolt_'): raise ValueError('Missing lightning atlas '+mask)
            put(members,atlas,TEX,stroke(mask))
            put(members,atlas,EAN,line_atlas()[1])
        data=bytearray(line_effect(flash,template,180,atlas,13,width,gain,rgba(color)))
        if mask.startswith('bolt_'):
            struct.pack_into('<2I',data,272+96,128,512)
            data[275]=0
            hold,fade=(10,17) if key=='RETURN' else (4,4)
            struct.pack_into('<4I',data,848,0,hold,fade,0)
        uid=0x3f60+i
        name='ex_'+key.lower()+'_line'
        rows.append((name,uid,bytes(data)))
        header.append(f'CB_BRUSH(EX_{key}, "{DIR}{name}", {uid})')
    extend(members,REQUESTS,rows)
    finish(members,REQUESTS,dest)
    (output/'expansion_brushes.h').write_text('\n'.join(header)+'\n','ascii')


def heated_trails(line,output):
    from polish_fx import ROOT,DIR,EFX,REQUESTS,entries,extend,finish,line_effect,rgba
    members=entries(line.read_bytes())
    gu=ROOT/'04_assets/MHGU_romfs/romfs/nativeNX/arc/shell/pl'
    flash=entries((gu/'com.arc').read_bytes())['effect/cm/cm139_000',EFX][1]
    template=entries((gu/'w07.arc').read_bytes())['effect/cm/cm120_070',EFX][1]
    rows,header=[],[]
    for i,(name,width,mask,color) in enumerate((
            ('hot_sword',63.,'veil_sword','ff5a28b8'),('hot_axe',112.,'veil_axe','ff5928bd'),
            ('twin_first',73.,'veil_sword','ff5c27c2'),('twin_second',68.,'veil_sword','ffad43d0'),
            ('edge_warm',18.,'veil_lip','ff4b23a8'),('edge_ready',15.,'veil_lip','ffe7aedd'),
            ('twin_hot_first',79.,'veil_sword','ff3e19de'),('twin_hot_second',74.,'veil_sword','ff892be0'))):
        uid=0x3f6c+i
        fx=line_effect(flash,template,180,DIR+'brush_'+mask,13,width,1.4,rgba(color))
        rows.append((name,uid,bytes(fx)))
        header.append(f'CB_BRUSH({name.upper()}, "{DIR}{name}", {uid})')
    extend(members,REQUESTS,rows)
    finish(members,REQUESTS,line)
    with (output/'expansion_brushes.h').open('a',encoding='ascii') as f:
        f.write('\n'.join(header)+'\n')


def build(source, output):
    audio(source,output)
    wire = output / "romfs/nativeNX/arc/forge/rise_cb_wire.arc"
    lights(wire,wire)
    from build_native_charge import merge
    merge(wire)
    line=wire.with_name('rise_cb_line.arc')
    trails(line,line,output)
    heated_trails(line,output)
    storm_core(line,output)


def storm_core(line,output):
    from polish_fx import ROOT,DIR,EFX,REQUESTS,entries,extend,finish,line_effect,rgba
    members=entries(line.read_bytes())
    gu=ROOT/'04_assets/MHGU_romfs/romfs/nativeNX/arc/shell/pl'
    flash=entries((gu/'com.arc').read_bytes())['effect/cm/cm139_000',EFX][1]
    template=entries((gu/'w07.arc').read_bytes())['effect/cm/cm120_070',EFX][1]
    fx=line_effect(flash,template,180,DIR+'brush_seam',13,48.,3.05,rgba('deffffff'))
    extend(members,REQUESTS,[('storm_core',0x3f74,bytes(fx))])
    finish(members,REQUESTS,line)
    with (output/'expansion_brushes.h').open('a',encoding='ascii') as f:
        f.write(f'CB_BRUSH(STORM_CORE, "{DIR}storm_core", {0x3f74})\n')
    storm_layers(line,output)


def storm_layers(line,output):
    from polish_fx import ROOT,DIR,EFX,REQUESTS,entries,extend,finish,line_effect,rgba
    members=entries(line.read_bytes())
    gu=ROOT/'04_assets/MHGU_romfs/romfs/nativeNX/arc/shell/pl'
    flash=entries((gu/'com.arc').read_bytes())['effect/cm/cm139_000',EFX][1]
    template=entries((gu/'w07.arc').read_bytes())['effect/cm/cm120_070',EFX][1]
    from polish_fx import put,TEX,EAN,stroke,line_atlas
    for mask in ('gust','wake'):
        put(members,DIR+'brush_'+mask,TEX,stroke(mask))
        put(members,DIR+'brush_'+mask,EAN,line_atlas()[1])
    rows=[]
    for uid,(name,width,gain,tint,mask) in enumerate((
            ('storm_wind',243.,1.36,'fff8efcf','gust'),('storm_rim',173.,1.32,'f4f9ffca','wake'),
            ('storm_glow',211.,1.43,'00edffbb','seam'),('storm_thread',18.,2.2,'9aeaffdf','seam')),0x3f75):
        fx=line_effect(flash,template,180,DIR+'brush_'+mask,13,width,gain,rgba(tint))
        rows.append((name,uid,bytes(fx)))
    extend(members,REQUESTS,rows)
    finish(members,REQUESTS,line)
    with (output/'expansion_brushes.h').open('a',encoding='ascii') as f:
        for name,uid,_ in rows:
            f.write(f'CB_BRUSH({name.upper()}, "{DIR}{name}", {uid})\n')
