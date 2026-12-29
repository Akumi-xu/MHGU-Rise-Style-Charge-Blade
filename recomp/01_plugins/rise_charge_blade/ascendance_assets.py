"""Read only the it09 dependencies from the owner's local Wilds Demo.
The three donors are SFC mesh groups 2 (vortex), 5 (ring), and the
streamed 02 case. Build LODs on the original UV edges, never a new ring.
"""
from pathlib import Path
import contextlib
import io
import os
import re
import struct
import sys
import numpy as np
from PIL import Image
from ascendance_decode import ROOT, SOURCE, check_run

sys.path[:0]=[str(ROOT/'.tools/reasy-8c35b7c/source'),str(ROOT/'.tools/reasy-8c35b7c/python')]
from file_handlers.pak.reader import CachedPakReader
from file_handlers.uvs.uvs_file import UvsFile
from file_handlers.mesh.mesh_file import MeshFile
from file_handlers.tex import tex_file
from file_handlers.mdf.mdf_file import MdfFile

DEMO=Path(os.environ.get('CB_WILDS_DEMO','MonsterHunterWildsDemo'))
SFC='Art/VFX/Mesh/PL/SFC/11_sfc_000'
CASE='Art/VFX/Mesh/Common/Shell/shellcase/11_shellcase_02'
LOOP='Art/VFX/Texture/Common/Sequence/11_loopflame_001_ALBA.tex'
BANKS=[(1088,1908,67),(976,130,10),(960,1999,90)]
WIDTH,HEIGHT=2048,2038

def acquire(names):
    def key(path):
        if path.startswith('natives/'):return path
        versions={'uvs':8,'tex':241106027,'mesh':241111606,'mdf2':45}
        return 'natives/stm/'+path.lower()+'.'+str(versions[path.rsplit('.',1)[1]])
    r=CachedPakReader.from_paks([str(DEMO/'re_chunk_000.pak'),str(DEMO/'re_chunk_000.pak.sub_000.pak')])
    with contextlib.redirect_stdout(io.StringIO()):
        r.prepare([key(n) for n in names])
    result={}
    for n in names:
        if not r.contains_cached(key(n)):raise FileNotFoundError(n)
        result[n]=r.get_file(key(n)).getvalue()
    return result

def textures(names):
    # This local REasy install has the packed mip reader. Use the accompanying
    # RE Mesh Editor's decoder for GDeflate and restore the reader afterwards.
    gd=ROOT/'.tools/mhrs_pc/blender_profile/scripts/addons/RE-Mesh-Editor/modules/gdeflate'
    sys.path.insert(0,str(gd))
    from gdeflate import GDeflate
    wrapper=GDeflate(gd/'GDeflateWrapper.dll')
    def unpack(chunk,expected):
        buf=wrapper.decompress(bytes(chunk))
        if len(buf)<expected:raise ValueError('Incomplete mip')
        return buf
    old=tex_file.decompress_gdeflate
    tex_file.decompress_gdeflate=unpack
    images={}
    try:
        for n,buf in acquire(sorted(names)).items():
            tex=tex_file.TexFile()
            if not tex.read(buf,241106027) or tex.header.format!=99:
                raise ValueError(('Expected BC7 sRGB',n))
            mip=tex.get_mip_map_data(0)
            images[n]=Image.frombytes('RGBA',(mip.width,mip.height),bytes(mip.data),'bcn',(7,'BC7'))
    finally:
        tex_file.decompress_gdeflate=old
        sys.path.pop(0)
    return images

def mesh_part(mesh,which):
    groups=mesh.meshes[0].lods[0].mesh_groups
    group=next(g for g in groups if g.group_id==which)
    part,=group.submeshes
    src=mesh.mesh_buffer.buffer_payloads[part.buffer_index]
    first=part.verts_index_offset
    def read(data,count):
        return np.array(data).reshape(-1,count)[first:first+part.vert_count]
    coords=read(src.positions,3)
    normals=read(src.normals,3)
    uv=read(src.uv0,2)
    colors=read(src.colors,4)
    faceoff=part.faces_index_offset
    indices=np.array(src.faces,dtype=np.uint16)[faceoff:faceoff+part.indices_count].reshape(-1,3)
    if (len(coords),indices.size)!={0:(325,1068),2:(261,1344),5:(264,1152)}[which]:
        raise ValueError('New it09 geometry')
    if uv.min()<0 or uv.max()>1 or indices.max()>=len(coords):
        raise ValueError('Texture/vertex bounds')
    return coords,normals,uv,colors,indices

def grid_lod(uv,indices,group,level):
    # 561 uses a 9x29 strip. 562 has two independent 4x33 charts
    # (two different seams). Preserve the authored zero-alpha borders.
    links=[set() for _ in uv]
    for face in indices:
        for i in face:links[i].update(face)
    unseen=set(range(len(uv)))
    tris=[]
    width,height,step=(9,29,4) if group==2 else (4,33,2**level)
    while unseen:
        chart=set()
        active=[min(unseen)]
        while active:
            node=active.pop()
            if node not in unseen:continue
            chart.add(node)
            unseen.remove(node)
            active.extend(links[node])
        assert len(chart)==width*height
        block=np.array(sorted(chart,key=lambda j:(round(float(uv[j,0]),3),uv[j,1]))).reshape(width,height)
        assert np.all(np.diff(uv[block,1],axis=1)>0)
        if group==2:block=block[[0,1,4,7,8]]
        # Reconstruct only triangles whose adjacent source samples share
        # an edge in this component. The material is double sided.
        for u in range(len(block)-1):
            for v in range(0,height-1,step):
                a,b=block[u,[v,v+step]]
                c,d=block[u+1,[v,v+step]]
                tris.extend(((a,b,c),(b,d,c)))
    return np.array(tris,dtype=np.uint16)

def mesh_data(donors,mesh,which):
    points,normals,uv,colors,faces=mesh_part(mesh,which)
    for level in range({0:1,2:2,5:3}[which]):
        idx=faces if not level else grid_lod(uv,faces,which,level)
        keep,remap=np.unique(idx.reshape(-1),return_inverse=True)
        vertices=b''.join(struct.pack('<8f4B',*points[i],*uv[i],*normals[i],*colors[i]) for i in keep)
        donors.append(struct.pack('<4I',which,level,len(keep),idx.size)+vertices+remap.astype('<u2').tobytes())

def art(layers):
    uvs={a['UVSequence']['uvsPath'] for a in layers if 'UVSequence' in a}
    streaming='natives/stm/streaming/'+CASE.lower()+'.mesh.241111606'
    files=acquire(sorted(uvs|{streaming,CASE+'.mdf2',CASE+'.mesh',SFC+'.mdf2',SFC+'.mesh'}))
    seq={}
    donors=[]
    paths={LOOP}
    for key in sorted(uvs):
        u=UvsFile()
        u.read(files[key],8)
        seq[key]=u
    for layer in layers:
        if 'UVSequence' not in layer:continue
        v=layer['UVSequence']
        u=seq[v['uvsPath']]
        if v['unkn2']!=v['unkn1']+1:raise ValueError(v)
        for p in u.sequences[v['unkn1']].patterns:
            paths.add(u.textures[p.texture_index].path)
    materials={}
    for path,parts in [(CASE,(0,)),(SFC,(2,5))]:
        mesh=MeshFile()
        mesh.read(files[path+'.mesh'],file_version=241111606,streaming_data=files[streaming] if path==CASE else None)
        for which in parts:mesh_data(donors,mesh,which)
        doc=MdfFile()
        doc.read(files[path+'.mdf2'],path+'.mdf2.45')
        material,=doc.materials
        materials[path]=material
        paths.add(material.textures[0].tex_path)
    return seq,textures(paths),materials,donors

def subrects(run):
    # Reserve *every* preceding material, including CBE aliases and P7.
    banks=[]
    taken=set()
    for path in ('textures.rxa','weapon.cbe'):
        buf=(run/'efx'/path).read_bytes()
        if path=='weapon.cbe' and not buf.startswith(b'CBE5'):
            raise ValueError('Unmatched supplemental bank')
        for m in re.finditer(b'RXA1',buf):
            w,h,count,_=struct.unpack_from('<4I',buf,m.start()+4)
            banks.append((w,h,count))
            dx,dy=(1088 if w==960 else 0),(1908 if w==976 else 0)
            for j in range(count):
                x,y,a,b=struct.unpack_from('<4I',buf,m.start()+20+120*j+104)
                if not (a and b and x+a<=w and y+b<=h):raise ValueError(path)
                taken.add((x+dx,y+dy,a,b))
    if banks!=BANKS: raise ValueError(('New atlas layout',banks))
    return sorted(taken)

def subtract(rect,cut):
    x,y,w,h=rect
    left,top,cw,ch=cut
    right,bottom=left+cw,top+ch
    if x+w<=left or y+h<=top or x>=right or y>=bottom:
        yield rect
        return
    if x<left:yield x,y,left-x,h
    if x+w>right:yield right,y,x+w-right,h
    x2=max(x,left)
    span=min(x+w,right)-x2
    if y<top:yield x2,y,span,top-y
    if y+h>bottom:yield x2,bottom,span,y+h-bottom

def free_rects(taken):
    avail=[(0,0,WIDTH,HEIGHT)]
    for box in taken:
        avail=[r for rect in avail for r in subtract(rect,box)]
    return [r for r in avail if min(r[2:])>=4]

def fit(avail,sizes):
    # Best short-side fit. Split the longer strip last. UV sampling uses
    # texel centres so an adjacent owner cannot bleed into the filtered tile.
    result=[None]*len(sizes)
    avail=avail.copy()
    for i in sorted(range(len(sizes)),key=lambda i:(-max(sizes[i]),-min(sizes[i]),i)):
        w,h=sizes[i]
        found=min(((min(rw-w,rh-h),max(rw-w,rh-h),j)
            for j,(_,_,rw,rh) in enumerate(avail) if rw>=w and rh>=h),default=None)
        if found is None:return None
        x,y,rw,rh=avail.pop(found[2])
        result[i]=(x,y,w,h)
        a,b=rw-w,rh-h
        if a>=4:avail.append((x+w,y,a,rh if a>b else h))
        if b>=4:avail.append((x,y+h,w if a>b else rw,b))
    return result
