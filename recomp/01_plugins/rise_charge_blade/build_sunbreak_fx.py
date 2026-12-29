"""Compile Counter Peak Performance & Firing Pin into two private GU soundless FX banks."""
import argparse
from pathlib import Path
import re
from tempfile import TemporaryDirectory

import numpy as np
from PIL import Image, ImageFilter, ImageChops
from build_counter_bursts import EFFECT, ROOT, f, tuple_c
from build_pin_fx import PIN_EFX, source_epv_rows
from build_wire_line import line_atlas
from cpp_fx import compile_cpp
from sunbreak_fx import load
from sunbreak_fx.nodes import compile_nodes, particle_tile
from sunbreak_fx.materials import bloom, prism
from sunbreak_fx.textures import astc_decoder
from sunbreak_fx.gu import Bank, coverage, soft_lens

HERE = Path(__file__).resolve().parent
FORGE = Path('romfs/nativeNX/arc/forge')
SPRITE = 'effect/rise_cb/pin_impact'
LINE = 'effect/rise_cb/charge_fork'
LINES = {key:(path,int(uid),int(vertices)) for key,path,uid,vertices in re.findall(
    r'CB_LINE\((\w+), "([^"]+)", (\d+), (\d+)\)', (HERE/'sunbreak_lines.inc').read_text())}


def colors():
    rows = source_epv_rows()
    for eid in (500,501):
        entry, = (row for row in rows.values() if row.get('ID')==eid and
                  row.get('v0') == [PIN_EFX.removesuffix('.2818730')])
        params = {rows[i]['Name']:rows[i] for i in entry['ExternParameters']}
        yield [tuple(params[key]['Color'][c] for c in 'rgba') for key in ('Color','Color0')]


def strip(bank, key, atlas, rgba, gain, width, life, blend="add"):
    name,uid,n = LINES[key]
    bank.effect(LINE,name,uid,atlas,rgba,gain,width,life,points=n,blend=blend)


def counter(cpp, success, anchor, charge, lines, sprites, decoder, headers):
    opacity,tint = compile_cpp(cpp.document,cpp.blobs,headers/'counter_burst_data.h',success.document)
    ring = 'effect/rise_cb/sb_ribbon'
    # Alpha blend needs straight RGB at the edges. Multiplying RGB by alpha
    # here would leave a dark rim over sand and other bright backgrounds.
    y,x = np.indices((64,64))
    u = (x+.5)/32-1
    mask = np.interp(y/63,np.linspace(0,1,len(opacity)),opacity)
    white = Image.new('RGBA',(64,64),'white')
    white.putalpha(Image.fromarray(np.rint(mask*(1-u*u)**2).astype('uint8')))
    lines.atlas(ring,white)
    for key,width in [('OUTER',4.6),('MIDDLE',4.0),('INNER',3.4)]:
        # Map the RE 1.25 cm mesh strip to a GU line and a separate diffusion pass.
        strip(lines,'CPP_'+key,ring,(123,231,255,255),1.01,width,(1,9,8),'alpha')
    veil = 'effect/rise_cb/sb_veil'
    white.putalpha(Image.fromarray(np.rint(mask*np.exp(-4.7*u*u)).astype('uint8')))
    lines.atlas(veil,white)
    strip(lines,'CPP_GLOW',veil,(62,202,255,134),1.03,23,(1,8,9),"alpha")
    strand = next(anchor.layers('TypeStrainRibbon'))[1]
    if strand['Spawn']['EmitterDelayFrame'] != [8,8]:
        raise ValueError('Unexpected 9100 tether timing')
    texture = next(anchor.patterns(strand,decoder)).resize((64,64),Image.Resampling.LANCZOS)
    silk = 'effect/rise_cb/sb_anchor'
    core = texture.getchannel('A')
    scatter = core.filter(ImageFilter.GaussianBlur(3.3))
    lines.atlas(silk,Image.merge('RGBA',[Image.new('L',texture.size,255)]*3+
                [ImageChops.add(core,scatter.point(lambda x: x*.65))]))
    strip(lines,'CPP_TETHER',silk,(212,230,255,252),1.03,15,(1,246,4),'alpha')
    strip(lines,'CPP_RELEASE',silk,(197,221,255,252),1.03,15,(0,2,8),'alpha')
    atlas = 'effect/rise_cb/sb_success'
    lines.encoded(atlas,(64,64),*line_atlas([0,165,255,255,235,172,80,0]))
    strip(lines,'CPP_SPARK',atlas,(155,187,255,249),1.43,4.2,(0,156,2),'alpha')
    effects = dict(success.layers('TypeBillboard3D'))
    for label,key,uid,scale in [('halo','Emitter0',16025,1.01), ('flash','Emitter3',16026,.51)]:
        a = effects[key]
        img = next(success.patterns(a,decoder))
        atlas = 'effect/rise_cb/sb_charge_'+label
        mask=coverage(img,gamma=.69).getchannel('A')
        sprites.atlas(atlas,bloom(mask,exposure=.54 if label=='halo' else .49,strengths=(.31,.57)))
        rgb = a['TypeBillboard3D']['Color'].to_bytes(4,'little')[:3]
        rgba = [round(255*(c/max(rgb))**.61) for c in rgb]+[202]
        life = tuple(round(a['Life'][k][0]/.9) for k in ('AppearFrame','KeepFrame','VanishFrame'))
        sprites.effect(SPRITE,'effect/rise_cb/cpp_charge_'+label,uid,atlas,rgba,1.,scale,life)
    sprites.effect(SPRITE,'effect/rise_cb/sb_cast',16505,'effect/rise_cb/sb_charge_flash',
                   (82,222,255,214),1.1,.32,(1,3,12))
    extras(charge,success,sprites,decoder,headers)
    print('CPP 9102 / 9130', tint.to_bytes(4,'little').hex(), '16 rings, 6 streaks, 2 quads')


def extras(charge, success, sprites, decoder, headers):
    layers = dict(charge.layers())
    halo = layers['チャージ虹']
    uv = next(charge.patterns(halo,decoder)).resize((256,256),Image.Resampling.LANCZOS)
    sprites.atlas('effect/rise_cb/sb_rainbow',prism(uv,saturation=.88,gain=.88,alpha=True,
                                                    angle=halo['TypeBillboard3D']['Rotation'][1]))
    duration = round(halo['Life']['VanishFrame'][0]/.9)
    sprites.effect(SPRITE,'effect/rise_cb/sb_prism',16502,'effect/rise_cb/sb_rainbow',
                   (149,225,255,103),1.,1.30,(0,0,duration),blend='alpha')
    blur = dict(success.layers())['ブラー']
    warp = next(success.patterns(blur,decoder))
    sprites.atlas('effect/rise_cb/sb_lens',soft_lens(warp,strength=1.24,taper=.45))
    duration_warp = round(blur['Life']['VanishFrame'][0]/.9)
    sprites.effect(SPRITE,'effect/rise_cb/sb_refract',16503,'effect/rise_cb/sb_lens',
                   (255,255,255,round(255*blur['Distortion']['Influence'])),1,1.22,
                   (0,0,duration_warp),blend='distort')
    boost = dict(success.layers())['ブラー補強']
    # The displacement vectors are neutral at 128. Use the coverage of the
    # supporting blue lobe independently so it is visible on sunlit ground.
    support = next(success.patterns(boost,decoder))
    soft = soft_lens(support).getchannel('A').filter(ImageFilter.GaussianBlur(support.width*.04))
    white = Image.new('L',soft.size,255)
    sprites.atlas('effect/rise_cb/sb_diffusion',Image.merge('RGBA',[white]*3+[soft]))
    tint = boost['TypeBillboard3D']['Color'].to_bytes(4,'little')[:3]
    color = [round(255*(v/max(tint))**.46) for v in tint]+[148]
    sprites.effect(SPRITE,'effect/rise_cb/sb_soft',16504,'effect/rise_cb/sb_diffusion',
                   color,1.,1.50,(0,0,duration_warp),blend='alpha')
    specs = [('effect/rise_cb/sb_'+k,16502+i,0,d) for i,(k,d) in enumerate(
             [('prism',duration),('refract',duration_warp),('soft',duration_warp)])]
    # 40_0002 also contains a separate shield-relative shimmer texture.
    # It has independent transform/UV data, not a TypeNodeBillboard layer.
    glint = layers['チャージ粒3']
    if not glint['ParentOptions']['ParticleUseLocal'] or glint['Spawn']['SpawnNum']!=[3,3]:
        raise ValueError('Unexpected charge shimmer')
    from sunbreak_fx.detail import fleck_field
    gleam = next(charge.patterns(glint,decoder))
    glint_rate = .84
    glint_life = round(glint['Life']['VanishFrame'][0]/glint_rate)
    for i in range(3):
        key = 'effect/rise_cb/sb_gleam'+str(i)
        rot, spread = glint['TypeBillboard3D']['Rotation']
        frame = gleam.rotate((rot+(i-1)*spread)*180/np.pi,Image.Resampling.BICUBIC)
        speckle = coverage(frame,gamma=.61).getchannel('A')
        sprites.atlas(key+'_uv',fleck_field(speckle,fill=.50))
        sprites.effect(SPRITE,key,16506+i,key+'_uv',(132,225,237,174),1.,1.,(0,0,glint_life),blend='alpha')
        specs.append((key,16506+i,0,glint_life))
    source = [(charge,layers['チャージ粒'+str(i)]) for i in (1,2)]
    source += [(success,dict(success.layers())['小爆発線'+str(i)]) for i in (0,1)]
    counts = [a['Spawn']['SpawnNum'][0] for _,a in source]
    if counts != [64,128,12,12]:
        raise ValueError('Unexpected source node count')
    # A single frame of the local Switch capture has >60 separate blue
    # highlights. Use the inner capacity for these two layers only. Their
    # combined 11 authored ticks span about 0.4 s from flash to last sparks.
    observed = counts[:2]+[a['TypeNodeBillboard']['MaxParticles'] for _,a in source[2:]]
    if observed[2:] != [64,64]:
        raise ValueError('Unexpected 9130 blue population')
    # The previous 32 samples per sparse pattern left gaps behind the
    # shield. Use 40 per UV. Keep the outer count and de-clump it in 3D.
    observed[1] = 160
    # Source 40_0002 and the 9130 blue perimeter overlap during the fade.
    # Time, centre, outer and afterglow width in normalized layer time.
    charge_track = [
        (0.,1.,1.,1.),
        (.18,.98,.83,.98),
        (.354,.93,.86,.91),
        (.52,.76,1.045,.76),
        (.63,.79,1.01,.72),
        (.763,.9,.69,.71),
        (.857,1.,.69,1.46),
        (1.,1.,.69,1.18)]

    specs += compile_nodes(sprites,SPRITE,source,decoder,headers/'sunbreak_nodes.h',
                           'effect/rise_cb/sb_',16510,rate=.9*30/60,counts=observed,
                           radius_scales=[.90,.77,.84,.84],coverage_floors=[0.,.16,0.,0.],
                           pinpoints=[.50,.62,0.,0.],relative_sizes=[False,True,False,False],
                           fade_windows=[None,(.426,1.,.14),None,None],fade_powers=[3,6,3,3],
                           afterglows=[None,dict(range=(.39,.79),fraction=.135,end=(.985,1.),height_bias=1.),None,None],
                           tail_times=[None,(.61,4.),(.66,2.3),(.66,2.3)],
                           size_tracks=[None,charge_track,None,None],
                           outer_bands=[None,dict(range=(.665,.925),radius=(1.55,1.49,1.30,1.19),
                                                  width=(1.12,1.09,1.15,.82)),None,None],
                           tint_edges=[.64,.80,0.,0.],
                           width_curves=[(1.,)*4,(.965,.99,1.065,1.11),(1.,)*4,(1.,)*4],
                           separation=[.16,.14,.16,.16],width_scales=[.96,.815,1.,1.],
                           offsets_cm=[(0.,19.,0.)]*2+[(0.,0.,0.)]*2)
    # Contact is earlier than 50:70. Sample the same spark UV. Count,
    # travel and warm tint are fitted to the local training recording.
    uv_contact = next(success.patterns(source[2][1],decoder))
    sparks, ttl, uid = 44, 31, 16520
    sprites.atlas('effect/rise_cb/sb_ember',particle_tile(uv_contact,[255,90,46]))
    sprites.effect(SPRITE,'effect/rise_cb/sb_contact',uid,'effect/rise_cb/sb_ember',
                   (255,)*4,1.,.25,(0,ttl,0),burst=sparks,blend='alpha')
    out = ['/* 50:70, 40_0002 and 9130. */',
           f'enum {{ CPP_EMBERS={sparks}, CPP_EMBER_TTL={ttl}, CPP_EMBER_UID={uid} }};']
    out.append(f'static const float cpp_glint_rate={f(glint_rate)};')
    for key,layer in [('prism',halo), ('lens',blur), ('glint',glint)]:
        anim = layer['ScaleAnim']
        out.append(f"static const float cpp_{key}_anim[2] = "+tuple_c(
            anim[k][0] for k in ('SizeScalarAdd','SizeScalarCoef'))+';')
    out += [
           'static const struct {const char *path; unsigned uid, delay, life;} cpp_extra[] = {']
    for name,uid,delay,life in specs:
        out.append(f'    {{"{name}",{uid},{delay},{life}}},')
    end = max(delay+life for _,_,delay,life in specs)
    out += ['};', 'enum { CPP_EXTRA = sizeof cpp_extra / sizeof *cpp_extra, CPP_EXTRA_END = %d };' % end]
    (headers/'sunbreak_cpp.h').write_text('\n'.join(out)+'\n',encoding='ascii')
    print('Charge extras:',len(specs),'GU layers, SpawnNum',counts,'GU particles',observed)


def firing_pin(scene, lines, sprites, decoder, headers):
    from pin_fx2 import core_tile, mesh_paths
    from sunbreak_fx.detail import color_binding, strip_profile
    core = dict(scene.layers())['core']
    _,lightning = next(scene.layers('TypeLightning3D'))
    _,sphere = next(scene.layers('TypeMesh'))
    profiles = list(colors())
    bindings = [color_binding(scene, layer, kind+'Expression', field) for layer,kind,field in (
        (core,'TypeBillboard3D','color'),(lightning,'TypeLightning3D','color'),(sphere,'TypeMesh','color1'))]
    if bindings!=['Color0','Color','Color']:
        raise ValueError(f'Unexpected core, lightning and mesh bindings: {bindings}')
    blur = dict(scene.layers())['ブラー']
    warp = next(scene.patterns(blur,decoder))
    sprites.atlas('effect/rise_cb/sb_pin_lens',soft_lens(warp,strength=1.16,taper=.48))
    sprites.effect(SPRITE,'effect/rise_cb/sb_pin_distort',16501,'effect/rise_cb/sb_pin_lens',
                   (255,255,255,round(92*blur['Distortion']['Influence'])),1,.43,(blur['Life']['AppearFrame'][0],1540,1),blend='distort')
    art = list(scene.patterns(core,decoder))
    if len(art)!=6:
        raise ValueError('Unexpected Firing Pin core patterns')
    bolt_source = next(scene.patterns(lightning,decoder))
    profile_v = strip_profile(bolt_source)
    bolt = bolt_source.resize((64,64),Image.Resampling.LANCZOS)
    atlas = 'effect/rise_cb/sb_bolt'
    spark = coverage(bolt,64,.68,additive=True).getchannel('A')
    lines.atlas(atlas,bloom(spark,near=.036,wide=.112,strengths=(.47,1.61)))
    for i,(key,name) in enumerate([('PIN_LIGHT','PIN_ARC'),('PIN_GREEN','PIN_LEAF')]):
        primary,_ = profiles[i]
        # Both arc emitters use Color. Only the core binds Color0.
        def grade(rgba,white):
            return tuple(round(255*(white+(1-white)*(c/255)**(.36 if j==1 and i==0 else .52)))
                         for j,c in enumerate(rgba))
        for label,layer,color,gain,width in [(key,lightning,grade(primary,.19),2.13,4.72),
                                             (name,sphere,grade(primary,.10),1.72,3.84)]:
            life = layer['Life']
            strip(lines,label,atlas,color,gain,width,
                  (life['AppearFrame'][0],life['KeepFrame'][1],life['VanishFrame'][0]))
        fork = 'PIN_TWIG' if i else 'PIN_FORK'
        life = lightning['Life']
        strip(lines,fork,atlas,grade(primary,.14),1.88,3.28,
              (life['AppearFrame'][0],life['KeepFrame'][1],life['VanishFrame'][0]))
    for key,(_,_,vertices) in LINES.items():
        expected = 13 if key in ('PIN_TWIG','PIN_FORK') else 25
        if key.startswith('PIN_') and vertices!=expected:
            raise ValueError(f'{key} expects {expected} vertices')
    paths = list(mesh_paths(scene.mesh(sphere),sphere,decoder))
    out = ['/* Generated from 20_0051 and 2004.mesh, in GU centimetres. */',
           f'enum {{ SB_PIN_PATHS = {len(paths)} }};',
           'static const float pin_mesh_paths[SB_PIN_PATHS][13][3] = {']
    for path in paths:
        out += ['    {', *('        '+tuple_c(v)+',' for v in path), '    },']
    scroll = lightning['UVScroll']
    if scroll['vScrollAdd'][1] or scroll['vScrollAddCoef'][1]:
        raise ValueError('Expected fixed lightning V acceleration')
    params = [*scroll['vScrollOffset'],scroll['vScrollAdd'][0],scroll['vScrollAddCoef'][0]]
    blink = sphere['Blink']
    mesh = sphere['TypeMesh']
    if blink['MinRate']!=0 or blink['MaxRate']!=1 or mesh['RotationY']!=[0,0]:
        raise ValueError('Unsupported arc blink or rotation')
    out += ['};', 'static const float pin_streak[64][2] = {',
            *('    '+tuple_c(v)+',' for v in profile_v), '};',
            'static const float pin_uv_scroll[4] = '+tuple_c(params)+';',
            'static const float pin_spin[2] = '+tuple_c(core['TypeBillboard3D']['Rotation'])+';',
            'static const float pin_blink[4][2] = {',
            *('    '+tuple_c(blink[key])+',' for key in
               ('LowFrequency','HighFrequency','LowFrequencyWidth','HighFrequencyWidth')), '};',
            'static const float pin_mesh_transform[6][2] = {',
            *('    '+tuple_c(mesh[key])+',' for key in
               ('RotationX','RotationZ','ScaleX','ScaleY','ScaleZ','ScaleMultiplier'))]
    limits = [100*core['EmitterShape3D']['Range'+a][1] for a in 'XYZ']
    out += ['};','static const float pin_spread[3] = '+tuple_c(limits)+';']
    for key,a in [('CORE',core),('BOLT',lightning),('MESH',sphere)]:
        if a['Spawn']['MaxParticles']!=2:
            raise ValueError('Unexpected simultaneous particle count')
        lo,hi = a['Spawn']['IntervalFrame']
        start,keep,end = [a['Life'][k] for k in ('AppearFrame','KeepFrame','VanishFrame')]
        if not 0<lo<=hi or start[0]!=start[1] or end[0]!=end[1]:
            raise ValueError('Unexpected timing')
        out.append('enum { '+', '.join(f'SB_{key}_{t} = {v}' for t,v in zip(
            ('MIN','MAX','IN','HOLD','RAND','OUT'),(lo,hi,start[0],keep[0],keep[1]-keep[0],end[0])))+' };')
    size = core['TypeBillboard3D']['SizeScalar'][0]
    add,coef = [core['ScaleAnim'][k][0] for k in ('SizeScalarAdd','SizeScalarCoef')]
    out += [f'static const float pin_size = {f(size)}, pin_add = {f(add)}, pin_decay = {f(coef)};',
            'static const struct { const char *path; unsigned uid; } pin_frames[] = {']
    for i,img in enumerate(art):
        for j,profile in enumerate(profiles):
            atlas = f'effect/rise_cb/sb_cloud{i}' + ('_e' if j else '')
            sprites.atlas(atlas,core_tile(img,core,profile))
            name = f'effect/rise_cb/sb_pin{i}_{j}'
            uid = 16480+2*i+j
            life = tuple(core['Life'][k][0] for k in ('AppearFrame','KeepFrame','VanishFrame'))
            sprites.effect(SPRITE,name,uid,atlas,(255,255,255,214),1.24,.85,life)
            out.append(f'    {{"{name}", {uid}}},')
    out.append('};')
    (headers/'sunbreak_pin.h').write_text('\n'.join(out)+'\n',encoding='ascii')
    print('Firing Pin 20_0051: 6 UV patterns, EPV 500/501', profiles)


def compile_banks(run,base):
    run = run.resolve(strict=True)
    if not (run/'.mhgu-task').is_file() or run.parent!=(ROOT/'02_build/latest/runs').resolve():
        raise ValueError('Use 00_env/work.ps1 -New for the output')
    source = (base/FORGE).resolve(strict=True)
    dest = (run/'ship'/FORGE).resolve()
    headers = (run/'headers').resolve()
    if source==dest or not all(p.is_relative_to(run) for p in (dest,headers)):
        raise ValueError('Use a separate source directory and isolated outputs')
    dest.mkdir(parents=True,exist_ok=True)
    headers.mkdir(exist_ok=True)
    files = ['rise_cb_line.arc','rise_cb_wire.arc']
    lines,sprites = [Bank(source/name) for name in files]
    cpp,success,pin,anchor,charge = load([EFFECT,EFFECT.replace('9102','9130'),PIN_EFX,
        EFFECT.replace('9102','9100'),PIN_EFX.replace('20_0051','40_0002')])
    with TemporaryDirectory(dir=run) as tmp,astc_decoder(run) as decoder:
        tmp = Path(tmp)
        counter(cpp,success,anchor,charge,lines,sprites,decoder,tmp)
        firing_pin(pin,lines,sprites,decoder,tmp)
        for name,bank in zip(files,(lines,sprites)):
            (tmp/name).write_bytes(bank.emit())
        for item in tmp.iterdir():
            item.replace((dest if item.suffix=='.arc' else headers)/item.name)


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('run',type=Path)
    p.add_argument('base',type=Path,help='Existing RadiantCB directory including romfs')
    args = p.parse_args()
    compile_banks(args.run,args.base)
