"""Build the private Charge Blade EFX supplement from the local Sunbreak Switch dump.

Preserve the P7 files byte-for-byte. Keep the authored EFX records understood
by re_efx and lower the remaining weapon-specific materials to typed records.
"""
from pathlib import Path
import argparse, contextlib, io, struct
import numpy as np
from PIL import Image
from build_pin_fx import PIN_EFX, source_epv_rows, instance_records, RszFile, TypeRegistry
from build_counter_bursts import ROOT, read_efx
from re_efx.assets import key, material, mesh_maps, MAX_FILE_BYTES
from sunbreak_fx import DUMP, load, read_dump
from sunbreak_fx.textures import astc_decoder, unpack_effect_texture

# Order shared with standalone/weapon_effects.inc. 20_0020 is already in P7.
SOURCES=('20_0000','20_0030','20_0040','40_0001','50_0001','40_0000',
         '41_0000','30_0000','20_0060','10_0000',
         '00_0200','50_0020','41_0001','50_0010','40_0003','05_0000',
         '00_9007','00_9008','00_9006','00_9009','00_9010',
         '40_0002','50_0000','30_0001')
NODES=(4,23,25,10,3,6,7,6,12,10,9,3,2,5,2,4,2,3,2,2,4,4,6,4)
FILENAME='weapon.cbe'
# GU enumerates dragon before ice.
ORDER=0,1,2,3,5,4
ASSET_VERSION=2818730
def path(tag):
    if tag.startswith('00_') or tag=='05_0000':
        return 'vfx/editor/efd_cm/efd_0004_cm_'+tag+'.efx.2818730'
    return PIN_EFX.replace('20_0051',tag)

def motion_rows(tag='c-axe',kind='mot',bank='00'):
    provider=f'vfx/provider/epv_pl/epv_{tag}/epvs-{kind}_0004_{tag}_{bank}_0000.pfb.17'
    pf=RszFile()
    pf.filepath=provider
    pf.type_registry=TypeRegistry(str(ROOT/'.tools/reasy-8c35b7c/source/resources/data/dumps/rszmhrise.json'))
    pf.read(read_dump(DUMP,[provider])[provider],validate_type_registry=True)
    return {row['instance']:{k:v['value'] for k,v in row['fields'].items()} for row in instance_records(pf,{})}

def event_table(scenes,table):
    """Resolve only the selected group plus ungrouped emitters, per EPV resource."""
    shell=source_epv_rows()
    motion=motion_rows()
    rows=[]
    table.write('provider\tid\tresource\tgroup\tchild\tjoint\trgba\tlayers\n')
    def resolve(base,tag,provider,suffix):
        eid=base+suffix
        ef=path(tag).removesuffix('.2818730')
        items=shell if provider==250 else motion
        entry,=(e for e in items.values() if e.get('ID')==eid and e.get('v0')==[ef])
        assert entry['PlaySpeed']==1 and entry['DelayFrame']==0
        if provider==250:
            # The grounded burst is half a metre above the actual contact.
            # Air Dash uses a world-space hit with no such displacement.
            assert all(q==1 for q in entry['Scale'].values())
            assert all(entry['Offset'][axis]==(.5 if base==230 and axis=='y' else 0) for axis in 'xyz')
        if base in (10,20,30):
            assert all(abs(q-(1.1 if base==10 else 1))<1e-5 for q in entry['Scale'].values())
            assert abs(entry['Offset']['z']-(-.3 if base==30 else 0))<1e-5
        if base in (200,210,220,230,600,10,20,30):
            assert all(x==255 for x in entry['Color'].values())
        doc=scenes[tag].document
        groups={g['name']:set(g['indices']) for g in doc['groups']}
        selected=[items[x] for x in entry['GroupNameParameters'] if items[x]['Enable']]
        wanted={g['GroupNameLv0'] for g in selected}
        layers=set(range(1,len(doc['entries'])))-set().union(*groups.values())
        for g in wanted: layers.update(groups.get(g,()))
        for i in list(layers):
            row=doc['entries'][i]
            if row['name']=='属性_火_水面用' or any(a['type']=='Distortion' for a in row['attributes']):
                layers.remove(i)
        params=[items[i]['Color'] for i in entry['ExternParameters'] if items[i]['Name']=='Color']
        tint=bytes(params[0][k] for k in 'rgba') if params else bytes([255]*4)
        mask=sum(1<<i for i in layers)
        if base in (210,220,230,600) and suffix:
            assert len(wanted.intersection(groups))==1
        if base in (20,30):
            assert len(wanted.intersection(groups))==1
        table.write(f'{provider}\t{eid}\t{tag}\t{",".join(sorted(wanted))}\t{entry["RelationChildId"]}\t'
                    f'{entry["JointName"]}\t{",".join(map(str,tint))}\t{",".join(map(str,sorted(layers)))}\n')
        return struct.pack('<II4s',eid,mask,tint)
    for base,tag in ((200,'20_0000'),(210,'20_0020'),(220,'20_0020'),(230,'20_0030'),
                     (600,'20_0040'),(10,'40_0001'),(20,'40_0001'),(30,'50_0001')):
        for element in ORDER:
            rows.append(resolve(base,tag,250 if base>=200 else 50,int(bool(element)) if base==200 else element))
    for eid,tag in ((0,'40_0000'),(100,'10_0000'),(510,'30_0000'),
                    (500,'41_0000'),(501,'41_0000'),(502,'41_0000'),(503,'41_0000')):
        resolve(eid,tag,50,0)
    # Runtime calls select their own provider. The same numeric effect
    # can mean something else in a motion or a phial's event table.
    providers={50:motion,100:motion_rows('pl-cm','prg'),150:motion_rows('c-axe','prg')}
    providers[160]=motion_rows('pl-cm','prg','64')
    def program(pr,eid,tag,child,joint='',group='',delay=0):
        provider=providers[pr]
        entry,=(r for r in provider.values() if r.get('ID')==eid and
                r.get('v0')==[path(tag).removesuffix('.2818730')])
        assert entry['RelationChildId']==child and entry['JointName']==joint
        assert entry['DelayFrame']==delay and entry['PlaySpeed']==1
        groups=[provider[x]['GroupNameLv0'] for x in entry['GroupNameParameters'] if provider[x]['Enable']]
        assert groups==([group] if group else []),(pr,eid,groups)
        color=next((provider[x]['Color'] for x in entry['ExternParameters'] if provider[x]['Name']=='Color'),entry['Color'])
        tint=bytes(color[k] for k in 'rgba')
        source=scenes[tag].document
        wanted=next(g['indices'] for g in source['groups'] if g['name']==group) if group else range(1,len(source['entries']))
        if tag=='05_0000':assert sorted(wanted)==([2,19,20,21,22] if eid==501 else [0])
        if tag=='00_0200':assert sorted(wanted)==list(range(1,8))
        if tag=='20_0060' and eid==600:assert set(wanted)=={1,2}
        if tag=='30_0001' and eid==300:assert abs(entry['Offset']['z']-.8)<1e-5
        table.write(f'{pr}\t{eid}\t{tag}\t{group}\t{child}\t{joint}\t{",".join(map(str,tint))}\t'
                    f'{",".join(map(str,sorted(wanted)))}\n')
        return struct.pack('<I4s',eid,tint)
    rows.append(program(100,110,'00_0200',-1,'Cog','普通パワーアップ'))
    for eid in (200,210,211,212,214,213):
        rows.append(program(150,eid,'50_0020',90))
    rows.append(program(50,511,'41_0001',91))
    rows.append(program(150,110,'50_0010',90))
    rows.append(program(150,71,'40_0003',-1,'Cog'))
    rows.append(program(150,501,'05_0000',0,'Cog','orange'))
    rows.append(program(150,600,'20_0060',91,'','connect',20))
    rows.append(program(150,601,'20_0060',91,'_j005','suport'))
    # PlayerHunterWireObj is a separate actor from the hunter. Its
    # program table is pl-cm_64, even during a ChargeAxe attack.
    for eid,tag in ((20,'00_9007'),(21,'00_9008'),(13,'00_9006'),(22,'00_9009'),(23,'00_9010')):
        program(160,eid,tag,-1)
    program(150,100,'30_0000',91)
    rows.append(program(150,70,'40_0002',91,'_j210_efc','盾強化'))
    rows.append(program(50,50,'50_0000',90,'','チャージ'))
    rows.append(program(150,300,'30_0001',91))
    program(150,60,'50_0100',91,'_j210_efc')
    program(150,500,'05_0000',0,'Cog','red(弓用)')
    return b''.join(rows)

def rim_bytes(scenes, table):
    """Read the event-selected sub-model, lifetime and the native CLIP keys.
    A TypeNoDraw event has no surface in the EFX atlas. Keep it separate
    from the highly visible charge sprites and from the EPV Color variable.
    """
    from file_handlers.clip.clip_file import ClipFile

    events = ((150, 60, '50_0100', 1, (0, 1, 0, 0)),
              (150, 500, '05_0000', 0, (130, 0, 0, 0)),
              (150, 501, '05_0000', 2, (130, 0, 0, 0)),
              (50, 50, '50_0000', 10, (128, 0, 0, 0)))
    selected = []
    for provider, eid, tag, index, parts in events:
        attr = {item['type']: item['fields'] for item in scenes[tag].document['entries'][index]['attributes']}
        behavior = attr['PtBehavior']
        assert 'TypeNoDraw' in attr and behavior['behaviorString'] == 'snow.MeshMaterialEffectEvent'
        props = {p['behaviorProperty']: p['variable'] for p in behavior['properties']}
        assert set(props) == {'_partsEnable', '_materialChangeClip', '_loopClip'}
        assert tuple(props['_partsEnable']['data']) == parts and props['_loopClip']['value'] == 1
        name = bytes(props['_materialChangeClip']['data']).decode('utf-16le').rstrip('\0') + '.43'
        assert name.startswith('vfx/clip/clip_pl/clip_0004_pl_')
        life = attr['Life']
        span = [life[key][0] for key in ('AppearFrame', 'KeepFrame', 'VanishFrame')]
        assert life['Flags'] == 1
        selected.append((provider, eid, parts, span, name))
    blobs = read_dump(DUMP, sorted({event[-1] for event in selected}))
    body = bytearray()
    for provider, eid, parts, span, name in selected:
        clip = ClipFile()
        clip.read(blobs[name])
        raw = clip.parsed
        assert raw.header.total_frame == 70 and raw.nodes[-1].name == 'PlayerMaterialParts'
        properties = {p.name: p for p in raw.properties}
        assert '_RimEmissive' in properties and '_Color' in properties
        def channel(k, frames):
            keys = properties[k].keys
            assert [x.frame for x in keys] == frames
            assert all(x.interpolation_type == 2 and not x.interpolation_ref for x in keys[:-1])
            return [struct.unpack('<d', struct.pack('<II', x.raw0, x.raw1))[0] for x in keys]
        color = []
        for k in 'xyzw':
            start, end = channel(k, [0, 70])
            assert start == end
            color.append(start)
        times = [0, 3, 15, 70]
        tracks = [times] + [channel(k, times) for k in ('_Blur', '_Intensity', '_Blend')]
        body += struct.pack('<II4B4B4f', provider, eid, *parts, *span, 1, *color)
        for sample in zip(*tracks):
            body += struct.pack('<4f', *sample)
        table.write(f'{provider}\t{eid}\t{name}\t_RimEmissive\t{bytes(parts).hex()}\t{span}\t{color}\t{list(zip(*tracks))}\n')
    assert len(body) == 4 * 96
    return body


# Original provider groups. 40_0002 #1..4 are already in the CPP
# bank. #5 and 50_0000 #7..9 require additional scene refraction.
# Never bake a NoDraw mesh-material instruction into a sprite.
VISIBLE = {'05_0000': range(19,23), '40_0002': range(6,10), '50_0000': range(1,7)}

def scene_bytes(scene,tag,n):
    fx=read_efx(scene.blobs[scene.path],scene.path)
    layers=list(scene.layers())
    if tag in VISIBLE:
        keep=VISIBLE[tag]
        fx.entries[:]=[fx.entries[i] for i in keep]
        fx.groups.clear()
        layers=[layers[i] for i in keep]
    if len(fx.entries)!=n:raise ValueError((scene.path,len(fx.entries),n))
    # Variable shader graphs, GPU particles, follow trails and polygon
    # ribbons have no general evaluator in the shared v17 player. Their
    # timing and transforms stay in EFX. The material below is used by
    # shield, saw and wire geometry only.
    packed=bytearray()
    for index,((name,a),entry) in enumerate(zip(layers,fx.entries,strict=True)):
        fields=next((v for k,v in a.items() if k.startswith('Type') and not k.endswith('Expression')),{})
        shape=fields.get('SizeScalar',[1,1])
        width=fields.get('Width',[1,1])
        width=(shape[0]+shape[1])*max(width)
        color=fields.get('Color',0xffffffff)
        rate=fields.get('ColorRate',1)
        length=fields.get('Length',[0])[0]
        alpha=fields.get('AlphaRate',1)
        skip={14,29,30,54,59,61,94,103,124,160,177,178,221}
        if tag in ('00_9007','00_9008') and index:
            # The same crossed wire profile as 20_0060. A 1035-vertex
            # static mesh cannot follow the two moving sockets. Retain
            # colour, material scroll, physical width and size clip.
            mesh=a['TypeMesh']
            assert mesh['texPaths'][0].lower().endswith('10_2000_alba.tex')
            v=np.asarray(scene.mesh(a).positions).reshape(-1,3)
            assert len(v)==(1035 if index==1 else 20) and np.isclose(v[:,1].max(),1)
            width=float(np.ptp(v[:,0]))*mesh['ScaleX'][0]
            prop=next(p for p in mesh['properties'] if p['mdfPropertyIndex']==4)
            rate=struct.unpack('<4f',bytes(prop['rawValue']))[2]
            if tag=='00_9007':
                f=a['TypeMeshClip']['clipData']['frames']
                assert [key['frameTime'] for key in f]==[0,10]
                length,alpha=[key['value'] for key in f]
            skip.update((26,27))
        if tag=='00_9006':skip.add(4) # spawn_interval is driven by the actor
        if tag=='00_9010':skip.add(213)
        if tag=='30_0000' and index in (1,2,4,5):
            assert 'TypeRibbonFollow' in a
            if index>3:
                assert a['Spawn']['MaxParticles']==4 and a['Velocity3D']['VelocityType']==2
            length,spread=fields['StretchDistance']
            # The two main saw ribbons have a fixed stretch distance.
            # Retain their independent opacity. Flying teeth use both
            # distance bounds, and have no additional opacity multiplier.
            if index<=2:
                assert spread==0 and alpha==1.5 and np.isclose(a['ShaderSettings']['ColorBrightness'],.65)
            else:
                assert alpha==1
                alpha=spread
        if tag=='20_0060' and index==7:
            assert 'TypeGpuBillboard' in a and fields['instanceCount']==64
            assert a['Spawn']['SpawnNum']==[60,60] and a['Velocity3D']['VelocityType']==2
            assert fields['SizeX']==fields['SizeY']==[1,0]
        if (tag=='40_0001' and index in (4,5)) or (tag=='20_0060' and index in (3,4,9)):
            # Blade and stance planes live in the weapon basis. Preserve
            # the longitudinal pivot, dimensions, fade and scale keys.
            if 'TypeRibbonLength' in a:
                assert 'TypeRibbonLength' in a and fields['ShapeDivision']==2
                assert fields['BasingPoint'][0]==.5 and fields['Width']==[0,1]
                pivot=fields['BasingPoint'][1]
            else:
                assert 'TypePolygon' in a and fields['Width']==[1,0]
                length=shape[0]*fields['Height'][0]
                pivot=.5+fields.get('Offset',[0,0])[1] if tag=='20_0060' else .5
            packed+=struct.pack('<I5f',color,pivot,rate,width,length,alpha)
        else:
            packed+=struct.pack('<II4f',color,fields.get('ColorRange',color),rate,width,length,alpha)
        if tag in ('20_0030','20_0040') and index==7:
            binding,=a['TypeMeshExpression']['materialExpressionsList']
            assert [k['type'] for k in binding['components']]==[4,0,1]
            param,scale,combine=[k['data'] for k in binding['components']]
            assert param['parameterHash']==1124845316 and scale['value']==2.0 and combine['value']==1
            assert color==0xff818181
            # The rim expression references EPV Color through the first
            # material parameter, not through a generic mesh-color field.
            assert name=='榴弾_コア' and a['TypeMeshExpression']['matExpressionCount']==1
            skip.add(28)
        if tag=='20_0040' and index in (23,24):
            assert 'TypeBillboard3DExpression' not in a
            assert color==(0xffffffff if index==23 else 0xff313131)
        if tag=='20_0060' and index==1:
            # The 1035-vertex wire is sampled on the weapon path using
            # its actual UV mask. The final 20-vertex strands use it too.
            skip.add(26)
        entry.attributes[:]=[v for v in entry.attributes if v.type_id not in skip]
    # The omitted GPU support emitter referenced a vector field. Its
    # point-sprite replacement has no volume texture or field evaluation.
    if tag=='20_0060':fx.field_parameters.clear()
    raw=fx.write()
    return struct.pack('<II',len(raw),n)+raw+packed

def sparse_grid(path,xyz,uv,c,faces):
    """Sample the original UV grids. Keep every crossed sheet and its edges.
    Five full vent meshes alone would consume 5760 of 6144 vertices.
    """
    grids={
        '10_1106.mesh':(4,4,17,range(4),(0,4,10,15,16)),
        '10_1107.mesh':(4,3,33,range(3),range(0,33,2)),
        '01_2012.mesh':(1,33,9,range(0,33,2),range(0,9,2)),
    }
    key=path[-12:]
    if key not in grids:return xyz,uv,c,faces
    parts,cols,rows,us,vs=grids[key]
    assert len(uv)==cols*rows*parts
    keep=[]
    indices=[]
    for i in range(0,len(uv),cols*rows):
        coords=uv[i:i+cols*rows]
        u=np.unique(coords[:,0]);v=np.unique(coords[:,1])
        assert len(u)==cols and len(v)==rows and len(np.unique(coords,axis=0))==len(coords)
        grid=np.lexsort((coords[:,0],coords[:,1])).reshape(rows,cols)
        top=len(keep)
        for y in vs:
            for x in us:keep.append(i+grid[y,x])
        for j in range(len(vs)-1):
            for k in range(len(us)-1):
                start=top+j*len(us)+k
                tail=start+len(us)
                indices.extend((start,tail,start+1,start+1,tail,tail+1))
    return xyz[keep],uv[keep],c[keep],np.asarray(indices,dtype='<u2')

def typed_mesh(scene,a,path):
    m=scene.mesh(a)
    xyz=np.array(m.positions).reshape(-1,3)
    uv=np.array(m.uv0).reshape(-1,2)
    faces=np.asarray(m.faces,dtype='<u2')
    c=np.asarray(m.colors,dtype=np.uint8).reshape(-1,4)
    if not (0<len(xyz)<=512 and 0<len(faces)<=2048 and len(faces)%3==0 and
            faces.max()<len(xyz) and len(xyz)==len(uv)==len(c)):raise ValueError(path)
    if path.endswith('/acc031.mesh'):
        # Packed item normals, not effect colours. Keep the shell opaque.
        normals=np.asarray(m.normals).reshape(len(xyz),-1)[:,:3]
        if np.max(np.abs(normals))>2:normals=normals/127
        c[:,:3]=np.clip(np.rint(normals*127+128),0,255).astype(np.uint8)
        c[:,3]=255
    xyz,uv,c,faces=sparse_grid(path,xyz,uv,c,faces)
    vtx=b''.join(struct.pack('<5f4B',*p,*t,*k) for p,t,k in zip(xyz,uv,c,strict=True))
    return struct.pack('<96sII',key(path),len(xyz),len(faces))+vtx+faces.tobytes()

def mesh_images(tag,a,maps,decoder):
    mesh=a['TypeMesh']
    name=mesh['MeshPath'].lower()
    if name.endswith('acc031.mesh'):
        # The item material's A channel is not effect transparency.
        im=unpack_effect_texture(maps['item/acc/acc031/mod/acc031_albd.tex.28'],decoder)
        im.putalpha(255)
        return [im]
    if name.endswith('10_1321.mesh'):
        # Material shader uses the same moving strip texture as wire1.
        # Retrieve the missing secondary default from the paired emitter.
        mat=dict(mesh)
        mat['texPaths']=mat['texPaths'][:1]+['vfx/mtu/tex_0004_cm_10_0094_ALBA.tex']
        return mesh_maps({'TypeMesh':mat},decoder,DUMP,maps)
    paths=[s.lower()+'.28' for s in mesh['texPaths']]
    tex=[unpack_effect_texture(maps[s],decoder) for s in paths]
    if not tex:raise ValueError((tag,name))
    if name.endswith('01_2005.mesh'):
        # Original rim and noise maps paired on the opaque core.
        return tex
    return tex[:1]

# CBE5 owns these seven shader results. The same path, sequence and frame
# (07_0002, 0, 0) are used by two incompatible ColorGrading curves.
# Never replace P7's pin masks or another program's ungraded coverage.
PHIAL_GRADES={'属性_火1':51,'属性_雷1':52,'属性_龍1':53,
              '属性_雷3':55,'属性_龍3':56,
              '属性_雷2_重かったら消す':57,'属性_龍2_重かったら消す':58}

def phial_ramp(a):
    uv=a['UVSequence']
    assert uv['SequenceNo'][0]==uv['PatternNo'][0]==0 and uv['PatternNo'][1]==1
    assert a['EffectShader']['shaderPath'].rsplit('/',1)[-1] in (
        'Billboard3DCutoutAcCg.vsdf','Billboard3DCutoutCg.vsdf','RibbonAcCgPd.vsdf')
    c=a['ColorGrading']
    return (uv['UVSPath'].lower(),*(c[k] for k in ('LowBrightnessColor','HighBrightnessColor',
            'LowBrightnessIntensity','HighBrightnessIntensity','LowGradingBorder','HighGradingBorder')),
            a.get('AlphaCorrection'))

def phial_image(tile,a):
    """Bake the two colour stops separately from EPV Color. RGB and alpha
    are straight. This is a bounded SDR approximation, not the RE shader."""
    _,low,high,lo,hi,left,right,ac=phial_ramp(a)
    if not (0<=left<right<=1 and min(lo,hi)>=0):raise ValueError('Unknown phial ramp')
    m=np.asarray(tile,dtype=np.float32)/255
    light=m[:,:,:3].mean(axis=2)
    t=np.clip((light-left)/(right-left),0.,1.)
    coverage=m[:,:,3]
    if ac:
        # Authored cutout endpoints may be descending. Preserve the
        # transition from an empty exterior to the visible interior.
        l,h=sorted((ac['LowPass'],ac['HighPass']))
        assert 0<=l<h<=1 and ac['CurveConst']==0
        coverage=np.clip((coverage-l)/(h-l),0.,1.)
    rgb=lambda c:np.asarray(list(c.to_bytes(4,'little')[:3]),dtype=np.float32)/255
    # First interpolate the two radiance stops. Interpolating the hue
    # and intensity separately would square a ramp that fades to black.
    # Preserve hue when compressing intensity into SDR for this texture.
    low_rgb=rgb(low)*lo
    high_rgb=rgb(high)*hi
    energy=low_rgb+(high_rgb-low_rgb)*t[:,:,None]
    value=energy.max(axis=2)
    peak=float(np.max([low_rgb,high_rgb]))
    if ac and hi==0 and peak>0:
        # Dragon's two cutouts fade *to black* in the most opaque region.
        # Compress covered radiance, not the peak followed by a second
        # attenuation of the small overlap between light and coverage.
        # Normalize by the same source exposure so it contributes no
        # additional multiplier to the draw's material brightness.
        rate=a['TypeBillboard3D']['ColorRate'] if 'TypeBillboard3D' in a else a['TypeLightning3D']['unkn2_0']
        assert rate==100 and not np.any(high_rgb)
        alpha=np.log1p(value*coverage*rate)/np.log1p(peak*rate)
    else:
        alpha=coverage*(np.log1p(value)/np.log1p(peak)) if peak else np.zeros_like(value)
    color=energy/np.maximum(value[:,:,None],1.e-7)
    out=np.dstack((color,alpha))
    return Image.fromarray(np.rint(np.clip(out,0.,1.)*255).astype(np.uint8))

def phial_tiles(scenes,decoder):
    curves={}
    for tag in ('20_0020','20_0030','20_0040'):
        for name,a in scenes[tag].layers():
            if name not in PHIAL_GRADES:continue
            seq=PHIAL_GRADES[name]
            ramp=phial_ramp(a)
            if seq in curves:
                if curves[seq]!=ramp:raise ValueError((name,tag,'different phial ramp'))
                continue
            curves[seq]=ramp
            tile,=scenes[tag].patterns(a,decoder)
            yield (ramp[0],seq,0),phial_image(tile,a)
    assert set(curves)==set(PHIAL_GRADES.values())
    for seq in (52,55,57):
        assert curves[seq][0]==curves[seq+1][0] and curves[seq]!=curves[seq+1]

def lower_masks(scenes,decoder,width,height,present,tiles):
    """Use the blank rows beneath the P7 sheet. The 150:70 and 150:300
    effects need RGBA data instead of P7's white cutout. Short phial
    flashes share this space so the narrow lightning UVs fit on the right.
    All these regions are part of the same GPU texture.
    """
    strip=Image.new('RGBA',(976,130))
    assert strip.width<=width and strip.height+height<=2048
    headers=[]
    def put(p,seq,index,x,y,tile):
        strip.paste(tile,(x,y))
        headers.append(struct.pack('<96s6I',key(p),seq,index,x,y,*tile.size))
    for light,saw,name,x,extent in ((6,3,'04_0051',1,(128,128)),(7,2,'04_0063',131,(64,8))):
        tag=scenes['40_0002']
        a=list(tag.layers())[light][1]
        b=list(scenes['30_0001'].layers())[saw][1]
        path=a['UVSequence']['UVSPath'].lower()
        assert path.endswith(name+'.uvs') and (path,0,0) in present
        for layer in (a,b):
            uv=layer['UVSequence']
            assert uv['UVSPath'].lower()==path and uv['SequenceNo'][0]==0 and uv['PatternNo']==[0,1]
        tile,=tag.patterns(a,decoder)
        assert tile.mode=='RGBA' and tile.size==extent
        put(path,54,0,x,1,tile)
    moved=[k for k in tiles if k[1] in (51,55,56) or (k[0].endswith('01_0108.uvs') and k[2] in (1,2))]
    assert len(moved)==5
    for j,k in enumerate(sorted(moved)):
        tile=tiles.pop(k)
        assert tile.size==(128,128)
        put(*k,197+130*j,1,tile)
    # Fire flecks use an alpha cut at 0.83. The unrelated P7 dust with
    # the same UV has a softer edge, so do not change that sequence.
    source=scenes['20_0020']
    fire=list(source.layers())[11][1]
    for tag in ('20_0030','20_0040'):
        a=list(scenes[tag].layers())[18][1]
        assert a['UVSequence']==fire['UVSequence'] and a['AlphaCorrection']==fire['AlphaCorrection']
    fleck,=source.patterns(fire,decoder)
    assert fleck.size==(16,16)
    powder=list(scenes['00_9006'].layers())[1][1]
    end=list(scenes['00_9009'].layers())[1][1]
    path=fire['UVSequence']['UVSPath'].lower()
    for source in (powder,end):
        uv=source['UVSequence']
        assert uv['UVSPath'].lower()==path and uv['SequenceNo'][0]==0 and uv['PatternNo']==[0,1]
    assert powder['AlphaCorrection']==fire['AlphaCorrection'] and 'AlphaCorrection' not in end
    put(path,59,0,131,11,material(fleck,fire))
    put(path,60,0,149,11,fleck)
    # 160:23 throws a cloud of particles, not the sharp cutout on an
    # axe burst. Apply its high pass on the 256-pixel source first, then
    # average 2x2 texel coverage for the available 128-pixel region.
    finish=scenes['00_9010']
    closing=list(finish.layers())[3][1]
    sheet,=finish.patterns(closing,decoder)
    uv=closing['UVSequence']
    assert sheet.size==(256,256) and uv['UVSPath'].lower().endswith('06_0051.uvs')
    assert uv['SequenceNo'][0]==0 and uv['PatternNo']==[0,1]
    tf=closing['TextureFilter']
    threshold=tf['TexelAlphaHPThreshold']
    assert threshold==.5 and tf['TexelAlphaHPMinValue']==0 and np.isclose(tf['TexelAlphaRate'],.02)
    # Approximation of CutoutTfAc on the SDR host. The original HLSL
    # is not available. Use its saved values, not a new impact colour.
    m=np.asarray(sheet,dtype=np.float32)/255
    alpha=m[:,:,3]
    retain=np.where(alpha>=threshold,1.,tf['TexelAlphaRate'])
    ac=closing['AlphaCorrection']
    lo,hi=ac['LowPass'],ac['HighPass']
    assert np.isclose(lo,.07) and np.isclose(hi,.42) and ac['CurveConst']==0
    coverage=np.clip((alpha-lo)/(hi-lo),0.,1.)*retain
    image=Image.fromarray(np.rint(np.dstack((m[:,:,:3],coverage))*255).astype(np.uint8))
    put(uv['UVSPath'].lower(),61,0,847,1,image.resize((128,128),Image.Resampling.BOX))
    data=struct.pack('<4s4I',b'RXA1',*strip.size,len(headers),0)+b''.join(headers)+strip.tobytes()
    return struct.pack('<I',len(data))+data,len(headers)

def atlas_bytes(run,scenes):
    # RXA1 patch shares the existing scene texture; only missing maps
    # occupy space in the right-hand columns. No second atlas upload.
    with (run/'efx/textures.rxa').open('rb') as fp:
        magic,w,h,n,m=struct.unpack('<4s4I',fp.read(20))
        assert magic==b'RXA1' and 0<w<2048 and n<=96 and m<=8
        present=set()
        for _ in range(n):
            name,seq,x=struct.unpack('<96sII16x',fp.read(120))
            present.add((name.rstrip(b'\0').decode(),seq,x))
    maps=scenes['20_0000'].blobs
    mesh_paths=set()
    for tag,scene in scenes.items():
        if tag=='20_0020':continue
        for _,a in scene.layers('TypeMesh'):
            mesh_paths.update(x.lower()+'.28' for x in a['TypeMesh']['texPaths'])
    mdf='item/acc/acc031/mod/acc031.mdf2.23'
    item='item/acc/acc031/mod/acc031_albd.tex.28'
    maps.update(read_dump(DUMP,sorted(mesh_paths|{mdf,item})))
    if 'item/acc/acc031/mod/acc031_ALBD.tex'.encode('utf-16le') not in maps[mdf]:
        raise ValueError('Unexpected acc031 material')
    tiles={}
    aliases={}
    meshes={}
    with astc_decoder(run) as decoder:
        tiles.update(phial_tiles(scenes,decoder))
        for tag,scene in scenes.items():
            if tag=='20_0020':continue
            for index,(name,a) in enumerate(scene.layers()):
                if tag in VISIBLE and index not in VISIBLE[tag]:continue
                if tag=='00_0200' and index==8:continue
                if 'Distortion' in a:continue
                if 'TypeMesh' in a:
                    p=a['TypeMesh']['MeshPath'].lower()
                    if p in meshes or (p,0,0) in present or p.endswith('10_1300.mesh'):continue
                    meshes[p]=typed_mesh(scene,a,p)
                    for index,tile in enumerate(mesh_images(tag,a,maps,decoder)):
                        # Surface slot 1 signals vertex animation in P7.
                        # Core noise is sampled as a distinct rim material.
                        tiles[p,0,3 if index==1 else index]=tile
                    continue
                uv=a.get('UVSequence')
                if not uv or not uv['UVSPath']:continue
                p=uv['UVSPath'].lower()
                seq=uv['SequenceNo'][0]
                begin,count=uv['PatternNo']
                # Use original coverage for the six charge billboards. Other
                # banks use the same UV path with different alpha correction.
                # The sequence alias keeps their masks physically separate.
                if tag=='50_0000':
                    assert seq==0 and begin==0 and count==1 and 'TypeBillboard3D' in a
                    key50=(p,50,0)
                    if key50 not in tiles:
                        image,=scene.patterns(a,decoder)
                        if image.mode!='RGBA' or key50 in present:raise ValueError(key50)
                        tiles[key50]=image
                    if (p,seq,begin) not in present and (p,seq,begin) not in tiles:
                        # Only the charge sequence references 04_0053. Its
                        # raw alias can serve the generic binder as well.
                        assert p.endswith('04_0053.uvs')
                        aliases[p,seq,begin]=key50
                    continue
                if tag=='41_0000' and index==3:
                    # The red spark, hub and heat spark cycle through patterns 1/2.
                    # Pattern 0 belongs to a different phial material.
                    assert seq==0 and begin==1 and count==2 and p.endswith('01_0108.uvs')
                    assert all((p,seq,j) not in present and (p,seq,j) not in tiles for j in (1,2))
                if all((p,seq,i) in present or (p,seq,i) in tiles for i in range(begin,begin+count)):continue
                for i,tile in enumerate(scene.patterns(a,decoder),begin):
                    if (p,seq,i) in present:continue
                    # Use the authored image for neutral impact dust, the
                    # overheating flame/sparks and the stance aura. P7's
                    # fitted alpha for a different material is never reused.
                    raw=((tag=='20_0040' and index in (23,24)) or (tag=='05_0000' and index==19) or
                         (tag=='41_0000' and index==3) or (tag=='50_0010' and index==2) or
                         (tag=='20_0060' and index==11))
                    tiles[p,seq,i]=tile if raw else material(tile,a)
        flashes,moved=lower_masks(scenes,decoder,w,h,present,tiles)
    if len(meshes)>7 or len(tiles)+len(aliases)+n+moved>192:raise ValueError((len(meshes),len(tiles),n))
    width=2048-w
    # Bottom-left placement reuses space below short tiles in the same row.
    # Retain a one-pixel gutter and all source texels.
    rects=[]
    # The 1px transparent gap between neighbours serves both of them.
    # Centers of the outer texels are the sampling bounds on all hosts.
    heights=[0]*(width-1)
    for k,im in sorted(tiles.items(),key=lambda item:(-item[1].height,-item[1].width,item[0])):
        dx,dy=im.width+1,im.height+1
        if dx>=width:raise ValueError((k,im.size))
        y,x=min((max(heights[i:i+dx]),i) for i in range(width-dx))
        if y+dy>=2048:raise ValueError(f'Cannot place {k} at {x},{y}')
        rects.append((k,im,x+1,y+1))
        heights[x:x+dx]=[y+dy]*dx
    img=Image.new('RGBA',(width,max(heights)+1))
    headers=[]
    for (p,seq,no),tile,x,y in rects:
        img.paste(tile,(x,y))
        headers.append(struct.pack('<96s6I',key(p),seq,no,x,y,*tile.size))
        for (alias,version,frame),target in aliases.items():
            if target==(p,seq,no):
                headers.append(struct.pack('<96s6I',key(alias),version,frame,x,y,*tile.size))
    atlas=struct.pack('<4s4I',b'RXA1',*img.size,len(headers),len(meshes))+b''.join(headers)+b''.join(meshes.values())+img.tobytes()
    return flashes+atlas,(len(headers)+moved,len(meshes),img.width,max(img.height,h+130))

def build(run):
    run=run.resolve(strict=True)
    stamp=(run/'.mhgu-task').read_text('utf-8-sig').splitlines()
    if (run.parent!=ROOT/'02_build/latest/runs' or stamp[0]!='mhgu-run-v1' or Path(stamp[1])!=run or
        (run/'efx').resolve()!=run/'efx'):raise ValueError('Use a marked local task')
    out=run/'efx'/FILENAME
    if out.exists():raise FileExistsError(out)
    table=io.StringIO()
    tags=(*SOURCES,'20_0020','50_0100')
    with contextlib.redirect_stdout(io.StringIO()):
        scenes=dict(zip(tags,load([path(t) for t in tags]),strict=True))
        events=event_table(scenes,table)
        rims=rim_bytes(scenes,table)
        assets=b''.join(scene_bytes(scenes[t],t,n) for t,n in zip(SOURCES,NODES,strict=True))
        atlas,info=atlas_bytes(run,scenes)
    body=struct.pack('<4sI',b'CBE5',len(SOURCES))+events+rims+assets+atlas
    if len(body)>MAX_FILE_BYTES:raise ValueError(len(body))
    with out.open('xb') as f:f.write(body)
    (run/'cb_effects.tsv').write_text(table.getvalue(),'utf-8-sig')
    print('Charge Blade',len(SOURCES),'EFX, tiles/meshes/extent',info,'bytes',len(body))

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('run',type=Path)
    build(p.parse_args().run)
