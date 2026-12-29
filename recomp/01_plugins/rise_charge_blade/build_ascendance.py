"""Compile local 11_it09 EFX, selected UV sequences and original mesh groups.
No ROM or donor files are modified. Usage: python -B build_ascendance.py RUN
"""
import base64
import csv
import math
import sys
import struct
from pathlib import Path
from ascendance_decode import ARM_COLORS, FILES, check_run, decode, read_decoded, sources
from ascendance_assets import SFC, CASE, LOOP, art, subrects, free_rects, fit, WIDTH, HEIGHT
from PIL import Image
import numpy as np

FILENAME='ascendance.cbl'
KINDS={'TypeBillboard3D':1,'TypeGpuBillboard':2,'TypeRibbonLength':3,
       'TypeGpuRibbonLength':4,'TypeRibbonParticle':5,'TypeLightningExpensive':6,
       'TypePolygonTrail':7,'TypePolygon':8,'TypeGpuRibbonFollow':9,'TypeMesh':10}

def rgba(c):
    return np.array(list(c.to_bytes(4,'little')),dtype=np.float32)/255

def cell(im,p):
    box=tuple(round(l*v) for l,v in zip(im.size*2,(p.left,p.top,p.right,p.bottom)))
    return im.crop(box)

def tint_tile(tile,grade):
    if not grade:return tile
    # ALBA stores a grading coordinate separately from the coverage. Use
    # the two effect-specific endpoints, never the literal packed colours.
    a=np.asarray(tile,dtype=np.float32)/255.
    low,high,rate,rate_end,power,border0,border1=grade
    t=np.clip((a[:,:,0]-border0)/max(.001,border1-border0),0.,1.)**max(.01,power)
    ca,cb=rgba(low),rgba(high)
    col=ca[:3]*rate+(cb[:3]*rate_end-ca[:3]*rate)*t[:,:,None]
    weight=a[:,:,3]*(ca[3]+(cb[3]-ca[3])*t)
    magnitude=col.max(axis=2)
    # Preserve relative radiance between samples when fitting HDR to SDR.
    col/=np.maximum(magnitude,1e-6)[:,:,None]
    peak=max(1.,rate,rate_end)
    coverage=weight*np.log1p(magnitude)/math.log1p(peak)
    out=np.dstack((col,coverage))
    return Image.fromarray(np.clip(out*255+.5,0,255).astype('uint8'))

def grade_for(o):
    g=o.get('RgbCommon')
    if not g:return ()
    c=[g['color1']['rgba'],g['color3']['rgba']]
    if o['n']>=700 and 'RgbCommonExpression'in o:
        expr=o['RgbCommonExpression']['expressions']['expressions']
        for k,param in enumerate(expr[:2]):
            xs=param['components']
            h=xs[0]['data'].get('parameterHash')
            if len(xs)==1 and h in ARM_COLORS:c[k]=ARM_COLORS[h]
    return (*c,g['unkn3'],g['unkn8'],g['unkn5'],g['unkn9'],g['unkn10'])

class Atlas:
    def __init__(self,seq,textures,materials):
        self.seq=seq
        self.textures=textures
        self.materials=materials
        self.entries=[]
        self.sets={}
        self.wanted=[]
    def push(self,im,n):
        size=max(im.size)
        self.wanted.append(tuple(max(4,round(v*min(1,n/size))) for v in im.size))
        self.entries.append(im)
    def meshes(self,key,p):
        start=len(self.entries)
        src=self.materials[key].textures[0].tex_path
        if key==CASE:
            im=self.textures[src].copy()
            # ALBD alpha is dielectric data. The casing itself is opaque.
            im.putalpha(255)
            self.push(im,64)
        else:
            if p==5:src=LOOP
            tex=self.textures[src]
            sy=8 if p==5 else 4
            for j in range(8*sy):
                x=j%8; y=j//8
                dx,dy=tex.width//8,tex.height//sy
                tile=tex.crop((x*dx,y*dy,(x+1)*dx,(y+1)*dy))
                if p==5:
                    a=np.asarray(tile)
                    tile=Image.fromarray(a[:,:,[0,0,0,3]])
                self.push(tile,24 if p==5 else 30)
        self.sets[key,p]=(start,len(self.entries)-start)
        return self.sets[key,p]
    def layer(self,o):
        if 'TypeMesh' in o:
            key=o['TypeMesh']['meshPath'][:-5]
            p=o['TypeMesh']['startingFrameMax']
            if (key,p) not in self.sets:self.meshes(key,p)
            return self.sets[key,p]
        v=o['UVSequence']
        path,seq=v['uvsPath'],v['unkn1']
        grade=grade_for(o)
        key=(path,seq,grade)
        if key in self.sets:return self.sets[key]
        u=self.seq[path]
        pats=u.sequences[seq].patterns
        start=len(self.entries)
        for p in pats:
            src=u.textures[p.texture_index].path
            im=tint_tile(cell(self.textures[src],p),grade)
            if len(pats)==1:scale=72
            elif len(pats)<=8:scale=88
            elif 'explosion' in src:scale=36
            elif 'electrical' in src:scale=31
            elif 'smoke' in src:scale=20
            else:scale=24
            self.push(im,scale)
        self.sets[key]=(start,len(pats))
        return self.sets[key]
    def pack(self,run):
        free=free_rects(subrects(run))
        for q in range(100,30,-2):
            sizes=[tuple(max(4,round(i*q/100))for i in s)for s in self.wanted]
            locations=fit(free,sizes)
            if locations:break
        if not locations:raise ValueError('Insufficient free regions in the resident sheet')
        data=[]; area=0
        for im,(x,y,w,h) in zip(self.entries,locations,strict=True):
            tile=im.resize((w,h),Image.Resampling.LANCZOS)
            data.append(struct.pack('<4H',x,y,w,h)+tile.tobytes())
            area+=w*h
        print('it09',len(data),'UV cells,',area,'texels, fit',q)
        return b''.join(data),q

def raw(o,t):
    src=o['source']
    off,size=o['raw'][t]
    return src[off:off+size]

def floats(o,t,k,n):
    return struct.unpack_from('<'+str(n)+'f',raw(o,t),4*k)

def vector(t):
    return tuple(t[k] for k in 'XYZ')

def pair(d):
    return (d['x'],d['y'])

def mesh_texture(o,mats):
    m=o['TypeMesh']
    path=m['meshPath'][:-5];mat=mats[path]
    values={p.name:p.parameter[0] for p in mat.parameters}
    for prop in m['properties']:
        idx=prop['mdfPropertyIndex']
        if idx==-1:
            assert prop['PropertyNameUTF8Hash']==mat.textures[0].ascii_hash
            assert m['texPaths']==[LOOP]
            continue
        if idx==65535:continue
        p=mat.parameters[idx]
        if prop['PropertyNameUTF8Hash']!=p.ascii_hash:raise ValueError((p.name,prop))
        if prop['parameterType']=='Range':
            vals=struct.unpack('<4f',base64.b64decode(prop['propertyValue']))
            values[p.name]=vals[2]
    if path==CASE:return (0,1,1,1,0,0)
    assert values['PatternNum_U']==8 and values['PatternNum_V'] in (4,8)
    return (values['PatternIndex'],values['PatternSpeed'],values['EmissiveIntensity'],
            values['OpacityPower'],values['DepthBias'],values['VolumeBlend'])

def gates(o):
    # 11_it09_505 accepts exactly BinRate 0, 1/2 or 1. Decode the source
    # remap endpoints; for the two comparison idioms use discrete buckets.
    # A continuous evaluator for arbitrary Wilds expressions is not intended.
    flags=7
    if 'SpawnExpression' in o:
        expr=o['SpawnExpression']['expressions']['expressions']
        if expr:
            xs=expr[0]['components']
            if xs[0]['data'].get('parameterHash')==3800049865:
                values=[v['data']['value'] for v in xs if v['type']=='Float']
                if len(xs)==6:
                    x,y,lo,hi=values
                    flags=sum(1<<i for i,f in enumerate((0,.5,1))
                              if lo+(hi-lo)*min(1,max(0,(f-x)/(y-x)))>0)
                elif len(xs)==4 and values==[.99]:flags=4
                elif len(xs)==11 and values[:2]==[.49,.99]:flags=2
                else:raise ValueError(('Unknown BinRate expression',values))
    return flags

def events(rows):
    src={n:f.read_bytes() for n,f in FILES.items()}
    children={}
    for (n,b,a,i),r in rows.items():
        if 'PlayEmitter' in r:
            off,size=r['raw']['PlayEmitter']
            child=src[n].index(b'efxr',off,off+size)
            children[n,child]=i+1
    parent={}
    for (n,b,a,i),r in rows.items():
        if 'PtLife'in r:parent[n,r['PtLife']['actionIndex']+1]=r
    keep=[]
    for (n,b,a,i),r in sorted(rows.items()):
        if a or 'Life' not in r:continue
        if 'TypeGpuMesh' in r or 'TypeNoDraw'in r:continue
        if n==504 and i!=1:continue
        # OptionB defaults to zero. No Wp09 track supplies it.
        if n==701 and i in (8,9,16):continue
        if n==700 and b and i==0 and r['Spawn']['spawnNum']=={'x':0,'y':0}:continue
        if 'null.uvs' in r.get('UVSequence',{}).get('uvsPath',''):continue
        kind,=(k for k in r if k in KINDS)
        child=children[n,b] if b else 0
        r.update(n=n,base=b,child=child,index=i,kind=kind,source=src[n],parent=parent.get((n,child)))
        if b and not r['parent']:raise ValueError(('Orphan emitter',n,b,i))
        keep.append(r)
    return keep

def record(r,atlas,table):
    n,b,child,i,t=(r[k] for k in ('n','base','child','index','kind'))
    kind=KINDS[t]
    first,count=atlas.layer(r)
    sp=r['Spawn']; tf=r['Transform3D'];rel=r['ParentOptions'];life=r['Life']
    shape=r.get('EmitterShape3D',{})
    parent=r['parent']
    when=pair(sp['emitterdelayFrame'])
    offset=np.array(vector(tf['translation']))
    gate=gates(r)
    if parent:
        delay=pair(parent['Spawn']['emitterdelayFrame'])
        when=tuple(a+b for a,b in zip(when,delay))
        offset+=vector(parent['Transform3D']['translation'])
        gate&=gates(parent)
    uv=r.get('UVSequence')
    seq=tuple(uv[k] for k in ('startingFrame','startingFrameRandom','animationSpeed','animationSpeedRandom')) if uv else (0,1,0,0)
    fade=r.get('FadeByDepth',{})
    depth=tuple(fade.get(k,0) for k in ('nearStart','nearEnd','farStart','farEnd'))
    angles=[0]*6
    dims=[1.,0.,1.,0.,1.,0.,1.,0.]
    texture=[0,1,1,1,0,0]
    raw_type=raw(r,t)
    mesh=0
    tint=struct.unpack_from('<I',raw_type,4)[0]
    gain=floats(r,t,3,1)[0]
    if kind==10:
        mesh=r[t]['startingFrameMax']
        assert struct.unpack_from('<I',raw_type,40)[0]==mesh+1
        angles=floats(r,t,18,6)
        dims=floats(r,t,24,8)
        texture=mesh_texture(r,atlas.materials)
        tint=struct.unpack_from('<I',raw_type,12)[0]
        gain=floats(r,t,7,1)[0]
    elif kind==1:
        # MHWilds inserted an extra word at +24, compared to Sunbreak.
        angles[4:]=floats(r,t,7,2)
        dims[6:]=floats(r,t,9,2)
        dims[:4]=floats(r,t,11,4)
    elif kind==2:
        angles[4:]=floats(r,t,9,2)
        dims[6:]=floats(r,t,11,2)
        dims[:4]=floats(r,t,13,4)
    elif kind==3:
        dims[:4]=floats(r,t,8,4)
        dims[6:]=floats(r,t,17,2)
        texture[4]=floats(r,t,19,1)[0]
    elif kind==4:
        dims[:4]=floats(r,t,8,4)
    elif kind==5:
        dims[:2]=floats(r,t,10,2)
        dims[6:]=floats(r,t,13,1)+(0,)
    elif kind==6:
        dims[:4]=floats(r,t,11,4)
        dims[4:6]=floats(r,t,19,2)
        texture[:2]=floats(r,t,11,2)
        texture[4]=struct.unpack_from('<I',raw_type,17*4)[0]
    elif kind==7:
        dims[0]=floats(r,t,10,1)[0]
        dims[2]=floats(r,t,12,1)[0]
        texture[4]=struct.unpack_from('<I',raw_type,13*4)[0]
    elif kind==8:
        dims[0]=floats(r,t,15,1)[0]
        dims[2]=floats(r,t,19,1)[0]
        angles[4]=floats(r,t,9,1)[0]
    elif kind==9:
        dims[:2]=floats(r,t,11,2)
    # Fixed external values from the matching EFX parameter header and
    # data/common.lua. Wp09's default trigger leaves OptionA at zero.
    if n>=700 and t+'Expression' in r:
        expr=r[t+'Expression']['expressions']['expressions']
        if expr:
            first_expr=expr[0]['components']
            h=first_expr[0]['data'].get('parameterHash')
            if h in ARM_COLORS:tint=ARM_COLORS[h]
            elif n==701 and i==4:
                col=rgba(ARM_COLORS[1985102407])
                tint=int.from_bytes(((.2+.8*col)*255+.5).astype('uint8').tobytes(),'little')
            elif n==710 and i==9:dims[6]=1.75
            else:raise ValueError(('Unexpected bracer color or size',n,i,h))
    scale=floats(r,'ScaleAnim',0,16) if 'ScaleAnim'in r else (0,0,1,0)*4
    spin=floats(r,'RotateAnim',1,12) if 'RotateAnim'in r else (0,0)*3+(1,0)*3
    velocity=floats(r,'Velocity3D',1,10)+floats(r,'Velocity3D',20,2) if 'Velocity3D'in r else (0,)*8+(1,0,0,0)
    ranges=tuple(shape.get('Range'+ax+side,0.) for ax in 'XYZ'for side in ('Min','Max'))
    rotation=tuple(shape.get('LocalRotation'+ax,0.)for ax in 'XYZ')
    if r['name'].startswith('1_MOD_shellcase'):assert (n,mesh)==(506,0)
    g=grade_for(r)
    if g:gain*=max(1.,g[2],g[3])
    # Raw mask, sampler and event conditions are kept independent.
    flags=(int(bool(rel['ParticleUseLocal']))| (int(any(rel['RelationRot'].values()))<<1)
           | (int(bool(uv and (uv['mode']&1)))<<2) | (int(bool(uv and 'smoke_' in uv['uvsPath'] and
                 (not g or max(g[2],g[3])<=1)))<<3))
    if n==710 and i==7:flags|=8   # the non-additive black glow
    if n==506 and child==2:flags|=16
    elif n==506 and not child and i==5:flags|=32
    if kind==10 or kind==6 or i==12 and n==562:priority=0
    elif kind in (1,3,5,7,8):priority=1
    else:priority=2
    counts=pair(sp['spawnNum'])
    if n==505 and kind in (4,9) and counts[0]==0 and 'SpawnExpression' in r:
        expr=r['SpawnExpression']['expressions']['expressions']
        terms=[[x['data']['value']for x in exp['components'] if x['type']=='Float']for exp in expr[:2]]
        if terms==[[.49,.99,4],[.49,.99,8]]:counts=(4,8)
        elif terms==[[.4,1,1,1],[.4,1,3,4]]:counts=(1,4)
        else:raise ValueError(('Unknown it09 particle counts',terms))
    mode=r.get('Velocity3D',{}).get('unkn3',0)
    if mode==2:
        assert (n,child,i)==(562,1,8) and abs(r['Velocity3D']['unkn2_13']-.2)<1.e-5
    if mode not in (0,1,2):raise ValueError(mode)
    dlife=sum((pair(life[a+'FrameRange'])for a in ('Appear','Keep','Vanish')),())
    facts=(n,child,i,kind,first,count,flags,gate,tint,mesh,shape.get('ShapeType',0),
           sp['maxParticles'],sp['loopNum']['r'],priority,mode,0)
    # The C layout follows these field groups. Values are little-endian.
    values=(*when,*pair(sp['intervalFrame']),*counts,*dlife,*depth,*seq,*offset,*vector(tf['rotation']),
            *vector(tf['scale']),*angles,*dims,*texture,*ranges,*rotation,*velocity,*scale,*spin,gain)
    if not all(math.isfinite(x) and abs(x)<100000 for x in values):
        raise ValueError((n,b,i,t,values))
    table.writerow([n,b,child,i,r['name'],t,gate,*when,*pair(sp['intervalFrame']),*counts,sp['loopNum']['r'],
                    *dlife,*offset,hex(tint),round(gain,4),str(g),str(depth),r['raw'][t][0],
                    uv['uvsPath']if uv else r[t]['meshPath'],uv['unkn1']if uv else mesh,first,count])
    return struct.pack('<16I'+str(len(values))+'f',*facts,*values)

def compile_effects(run,reuse=False):
    run=check_run(run)
    out=run/'efx'/FILENAME
    if out.exists():raise FileExistsError(out)
    sources()
    rows=read_decoded(run/'asc-it09') if reuse else decode(run)
    layers=events(rows)
    atlas_data=art(layers)
    atlas=Atlas(*atlas_data[:3])
    with (run/'asc-layers.csv').open('x',encoding='utf-8-sig',newline='')as stream:
        table=csv.writer(stream)
        table.writerow('id base child index layer type bins delay0 delay1 interval0 interval1 count0 count1 loops in0 in1 keep0 keep1 out0 out1 x y z tint HDR grade fade offset asset variant first count'.split())
        records=[record(r,atlas,table)for r in layers]
    stride,=set(map(len,records))
    pixels,q=atlas.pack(run)
    meshes=atlas_data[3]
    data=(struct.pack('<4s7I',b'CBL1',WIDTH,HEIGHT,len(records),stride,len(meshes),len(atlas.entries),q)
          +b''.join(records)+b''.join(meshes)+pixels)
    if len(data)>8388608:raise ValueError('Exceeds Relink asset_read limit')
    with out.open('xb')as f:f.write(data)
    print(out,len(data),'bytes,',len(records),'layers, stride',stride)

if __name__=='__main__':
    compile_effects(Path(sys.argv[1]),sys.argv[2:]==['--reuse-decoded'])
