"""Prepare Switch GPU resources for the native player. EFX is copied verbatim.
The atlas only contains dependencies, no baked emitter values or motion curves.
"""
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0,str(Path(__file__).resolve().parents[1]))
from sunbreak_fx import DUMP, load, read_dump
from sunbreak_fx.textures import astc_decoder, unpack_effect_texture
from sunbreak_fx.materials import prism

# Relink v17 caps each asset_read independently (including our metadata).
MAX_FILE_BYTES=8*1024*1024

def key(path):
    raw=path.lower().encode("ascii")
    if len(raw)>=96 or b"\0" in raw:
        raise ValueError(path)
    return raw

def rgba(alpha, rgb=None):
    if rgb is None:
        rgb=np.ones(alpha.shape+(3,),np.float32)
    return Image.fromarray(np.rint(np.clip(np.dstack([rgb,alpha]),0,1)*255).astype("uint8"))

def blur(mask,r):
    return np.asarray(Image.fromarray(np.rint(mask*255).astype("uint8")).filter(
        ImageFilter.GaussianBlur(r)),dtype=np.float32)/255

def chromatic_cutout(image,attrs):
    """Filter straight-alpha bands as premultiplied light. The source
    contains saturated RGB in fully transparent texels. Those texels must
    never leak a magenta seam into the centre of the lens.
    """
    cfg=attrs.get('ShaderSettings',{})
    sat=float(np.clip(.52+cfg.get('Saturation',0),0,1))
    base=np.asarray(prism(image,saturation=sat,gain=1.,alpha=True),np.float32)/255
    a=base[:,:,3]
    rgb=base[:,:,:3]
    y,x=np.indices(a.shape)
    r=np.hypot((x+.5)*2/image.width-1,(y+.5)*2/image.height-1)
    # The original red shoulder sits over the light at the centre. Limit
    # its opacity against an already bright field in the SDR render pass.
    hot=np.maximum(0,rgb[:,:,0]-rgb[:,:,1])
    edge=np.clip((1.-r)/.168,0,1)
    # In SDR the purple outside edge otherwise clips against bright
    # fields. Soften only the outermost part of the original aperture.
    outside=np.clip((r-.83)/.17,0,1)
    weight=a*edge*edge*(3.-2.*edge)*(1.-.67*hot)*(1.-.32*outside*outside)
    radius=max(.5,.014*min(image.size))
    soft=blur(weight,radius)
    out=.4*weight+.6*soft
    light=np.stack([.4*weight*rgb[:,:,i]+.6*blur(weight*rgb[:,:,i],radius) for i in range(3)],axis=2)
    return rgba(out,light/np.maximum(out[:,:,None],1/255))

# An optional second sampling profile for the same UV frame. A shared
# texture can be used by both tiny points and long, very bright streaks.
STREAK_SEQUENCE=1<<31
CORONA_SEQUENCE=1<<30

def corona_cutout(ribbon):
    """Revolve the transverse profile of the emissive strip about its axis.
    Strip UV scrolling stays on the two narrow passes. The broad pass uses
    the whole length so the diffuse edge is continuous around a tight bend.
    """
    mask=np.asarray(ribbon.getchannel("A"),np.float32)/255
    profile=mask.mean(axis=0)
    profile=.5*(profile+profile[::-1])
    y,x=np.indices((32,32),dtype=np.float32)
    r=np.hypot(x-15.5,y-15.5)/15.5
    # Pad the outside with transparent texels even for a nonzero rim.
    radius=np.linspace(-1,1,len(profile))
    if not profile.max():return rgba(np.zeros_like(r))
    fade=np.clip((1-r)*5,0,1)
    return rgba(np.interp(r,radius,profile/profile.max())*fade*fade*(3-2*fade))

def streak_cutout(image):
    """Keep the original aperture, fading both sides into transparent texels.
    The bright front and the trail gradient still come from the 3-D quad.
    """
    a=np.asarray(image.getchannel("A"),np.float32)/255
    y,x=np.indices(a.shape,dtype=np.float32)
    x=(2*x+1)/image.width-1
    y=(2*y+1)/image.height-1
    r2=x*x+y*y
    fade=np.clip((1-r2)*1.68,0,1)
    mask=.38*a+.62*blur(a,max(.65,min(a.shape)*.082))
    return rgba(mask**.8*np.exp(-1.68*r2)*fade**2*(3-2*fade))

def material(image,attrs):
    """LDR equivalents for source masks. Keep each UV pattern independent."""
    m=np.asarray(image,dtype=np.float32)/255
    a=m[:,:,3]
    if "TypeNodeBillboard" in attrs:
        # The source sizes are subpixel in GU's lower-resolution renderer.
        # Keep a soft shoulder for sampling when a point crosses pixel edges.
        return rgba(np.maximum(a**.78,blur(a,1.55)*.87))
    if "TypeLightning3D" in attrs:
        # The hot filament and its corona share a moving UV. Avoid
        # turning the highest texels into a solid white strip.
        weight=.86*a**.82+.31*blur(a,2.1)+.19*blur(a,4.3)
        return rgba(-np.expm1(-1.68*weight)*1.075)
    if "TypeRibbonLightweight" in attrs:
        return rgba(a**.75)
    if "ColorGrading" in attrs and "AlphaCorrection" in attrs:
        # The host has a fixed shader. Compress the brightness range in the
        # texture, keeping tint and lifetime in the native EFX interpreter.
        low,high=(attrs["AlphaCorrection"][k] for k in ("LowPass","HighPass"))
        # Some effects set the high-pass edge below the low-pass limit.
        # Keep a monotone coverage ramp in the LDR material approximation.
        low,high=sorted((low,high))
        if not 0 <= low < high <= 1:
            raise ValueError("Unsupported alpha thresholds")
        gain=attrs["ColorGrading"]["HighBrightnessIntensity"]
        t=np.clip((a-low)/(high-low),0,1)
        if gain>0:t=np.log1p(t*gain)/np.log1p(gain)
        return rgba(np.clip(t+blur(t,2.5)*.72+blur(t,8)*.88+a*a*.15,0,1))
    if 'ColorGrading' in attrs and attrs['ColorGrading']['HighBrightnessIntensity']>32:
        # A bright flame sheet carries detail in luminance as well as
        # opacity. Compress the exposed colour ramp for additive SDR.
        grade=attrs['ColorGrading']
        lum=m[:,:,:3].mean(axis=2)
        low,high=(np.array([(grade[k]>>n)&255 for n in (0,8,16)],np.float32)/255
                  for k in ('LowBrightnessColor','HighBrightnessColor'))
        rgb=low+(high-low)*np.sqrt(lum[:,:,None])
        return rgba(a**.85*(.24+.76*np.sqrt(lum)),.38+.62*rgb)
    if 'AlphaCorrection' in attrs:
        # Unlit fine dust should stay discrete. Boosting the entire alpha
        # channel blows out a broad moving patch above the impact point.
        low,high=sorted(attrs["AlphaCorrection"][k] for k in ("LowPass","HighPass"))
        if 0<=low<high<=1:
            t=np.clip((a-low)/(high-low),0,1)
            if (attrs.get('Velocity3D',{}).get('VelocityType')==2 and
                    attrs['AlphaCorrection']['LowPass']>attrs['AlphaCorrection']['HighPass']
                    and 0<low<high<1):
                # Keep the individual bright fragments of the original
                # sheet. A wide soft pass across this map merges them into
                # opaque patches as the emitter expands.
                ridge=np.clip((a-blur(a,1.14))/.36,0,1)
                # Keep local maxima close to the upper cut. The low-level
                # grains otherwise merge during additive double detonations.
                # Prefilter the sparse highlights before minification.
                band=image.getchannel("A")
                distinct=np.asarray(band.filter(ImageFilter.MaxFilter(5)))==np.asarray(band)
                # A plateau in a flat mask is not a cluster of sparks.
                near=np.pad(distinct,1,mode="edge")
                neighbours=sum(near[i:i+a.shape[0],j:j+a.shape[1]].astype(np.uint8)
                               for i in range(3) for j in range(3))
                distinct &= neighbours<4
                u=np.clip((a-high+.066*(high-low))/((high-low)*.148),0,1)
                core=u*u*(3-2*u)*ridge*distinct
                return rgba(core+blur(core,.76)*4.75+blur(core,1.6)*2.9)
            return rgba(t*t*(3-2*t))
    if np.max(np.ptp(m[:,:,:3],axis=2))>.2 and 'Distortion' not in attrs:
        if np.std(m[:,:,0]-m[:,:,1])>.15 and (attrs.get('TypeBillboard3D',{}).get('Flags',0)&4):
            return chromatic_cutout(image,attrs)
        return rgba(blur(a,5)*.68)
    if (attrs.get('TypeBillboard3D',{}).get('ColorRate',0)>100 and
            attrs.get('Velocity3D',{}).get('VelocityType')==0 and
            'AlphaCorrection' not in attrs and min(a.shape)>=256):
        # Several high-frequency sheets cross the same subpixels. Filter
        # in opacity space while retaining the brightest specks on each.
        energy=a**.68
        # A single bilinear sample at the projected sheet size covers a
        # fraction of a source texel group. Preintegrate the footprint so
        # that distant subpixel flecks do not turn into full-pixel flashes.
        support=min(a.shape)
        # A soft footprint plus a small lobe for surviving grains preserves
        # low-frequency coverage during minification and rotation.
        return rgba(.043*blur(energy,.004*support)+.972*blur(energy,.0137*support))
    return rgba(a**.68)

# Read the dependency slots in the supplied Switch MDF2.23. The mesh
# property records remain in EFX and are evaluated by the native player.
def surface_slots(blob):
    if (len(blob)<96 or blob[:4]!=b'MDF\0' or struct.unpack_from('<H',blob,6)[0]!=1):
        raise ValueError('Expected a single material in MDF2.23')
    def string(pos):
        if not 0<pos<len(blob)-1 or pos%2:
            raise ValueError('Invalid material string offset')
        for end in range(pos,min(len(blob)-1,pos+384),2):
            if blob[end:end+2]==b'\0\0':
                return blob[pos:end].decode('utf-16le')
        raise ValueError('Truncated material name')
    def names(addr,stride,n):
        if addr<96 or n>64 or addr+n*stride>len(blob):
            raise ValueError('Invalid material table')
        return [string(struct.unpack_from('<Q',blob,addr+i*stride)[0]) for i in range(n)]
    cb,count,nt=struct.unpack_from('<III',blob,28)
    props,textures=struct.unpack_from('<QQ',blob,56)
    maps=names(textures,32,nt)
    keys=names(props,24,count)
    required={1:'VertexAnim_UV_Speed_Scale',4:'UV_Speed_Scale',6:'VertexAnim_Rate',
              7:'VertexAnim_U_Offset',8:'VertexAnim_V_Offset',9:'use_VertexAnim',
              11:'BaseMapPow',12:'EmissiveIntensity',14:'AlphaPow',15:'useVertexAlpha',
              16:'VertexAlphaRate_Min',17:'VertexAlphaRate_Max',20:'U_Offset',21:'V_Offset'}
    if (cb!=176 or count!=24 or any(keys[i]!=k for i,k in required.items())
            or maps!=['BaseAlphaMap','VertexAnimMap']):
        raise ValueError('Unrecognised electric mesh layout in MDF2.23')
    return maps

def surface_light(light):
    """Low-frequency shoulder for a highly emissive, repeating mesh map.
    Filter a wrapped period before storing it. Repeating an edge-clamped
    blur would produce straight seams when a UV crosses the period.
    """
    src=np.asarray(light.getchannel('A'),np.float32)/255
    sigma=.028*min(src.shape)
    pad=max(2,int(np.ceil(4*sigma)))
    wrap=np.pad(src,pad,mode="wrap")
    broad=blur(wrap,sigma)[pad:-pad,pad:-pad]
    fine=blur(wrap,.42*sigma)[pad:-pad,pad:-pad]
    shoulder=-np.expm1(-2.42*(.71*broad+.29*fine))
    small=rgba(shoulder).resize((32,32),Image.Resampling.LANCZOS)
    return Image.fromarray(np.tile(np.asarray(small),(3,5,1)))

def mesh_maps(layer,decoder,dump,cache):
    """Keep colour, vertex animation and diffuse emission in distinct
    mesh-only slots. None of these depend on a billboard UV sequence."""
    data=layer['TypeMesh']
    paths=[k.lower()+'.28' for k in data['texPaths']]
    if len(paths)!=2:raise ValueError('Expected two mesh maps')
    mat=data['MaterialPath'].lower()
    surface=mat.endswith('_0010_00.mdf2')
    dependencies=paths+([mat+'.23'] if surface else [])
    missing=sorted(set(dependencies)-set(cache))
    if missing:cache.update(read_dump(dump,missing))
    if mat.endswith('_0010_01.mdf2'):
        img=unpack_effect_texture(cache[paths[0]],decoder)
        mask=np.asarray(img.getchannel('A'),np.float32)/255
        core=np.clip(mask/.9,0,1)
        # Only filter across the strip, keeping the moving V cutout intact.
        w=np.arange(-15,16,dtype=np.float32)
        kernel=np.exp(-.5*(w/4.2)**2)
        soft=np.apply_along_axis(lambda a:np.convolve(a,kernel/kernel.sum(),'same'),1,mask)
        rgb=np.stack([.24+.76*core**1.4,.82+.18*core,np.ones_like(core)],axis=2)
        return [rgba(np.maximum(mask**.8,soft*.83),rgb)]
    if not surface:
        raise ValueError("Unsupported mesh material "+mat)
    slots=surface_slots(cache[mat+'.23'])
    maps={name:unpack_effect_texture(cache[k],decoder) for name,k in zip(slots,paths,strict=True)}
    # The base texture itself contains the discharges. Preserve these lines
    # at subpixel scale. One additional repeat on each axis lets a triangle
    # straddle a random UV offset without accessing the next atlas tile.
    base=np.asarray(maps['BaseAlphaMap'],np.float32)/255
    opacity=base[:,:,3]
    bright=np.clip((opacity-.14)/.39,0,1)**1.46
    ridge=np.clip((opacity-blur(opacity,2.46))/.16,0,1)
    detail=bright*(.285+.715*ridge)
    light=np.clip(detail*1.17+blur(detail,1.03)*.42,0,1)
    light=rgba(light).resize((144,144),Image.Resampling.LANCZOS)
    tiled=Image.fromarray(np.tile(np.asarray(light),(3,5,1)))
    deform=maps['VertexAnimMap'].convert('RGBA').resize((96,96),Image.Resampling.LANCZOS)
    return [tiled,deform,surface_light(light)]

def atlas_layout(tiles):
    # Try a few shelf widths before giving up on a single host asset.
    # The 8 MiB cap includes the table and geometry as well as the pixels.
    ranked=sorted(tiles.items(),key=lambda x:(-x[1].height,-x[1].width))
    best=None
    for width in range(1024,2049,64):
        shelves=[]
        placed=[]
        height=0
        for tag,img in ranked:
            w,h=img.width+4,img.height+4
            if w>width:break
            for shelf in shelves:
                if shelf[0]+w<=width and h<=shelf[2]:break
            else:
                shelf=[0,height,h]
                shelves.append(shelf)
                height+=h
            if height>2048:break
            placed.append((tag,img,shelf[0]+2,shelf[1]+2))
            shelf[0]+=w
        else:
            if best is None or width*height<best[0]*best[1]:
                best=width,height,placed
    if not best:raise ValueError('Atlas full')
    return best

def atlas_with_corona(tiles,coronas,meshes):
    if tiles.keys() & coronas.keys():raise ValueError("Corona sequence collision")
    # Extra corona profiles are optional. If they do not fit, preserve the
    # original atlas with the ordinary moving UV on the broad stroke.
    if coronas and len(tiles)+len(coronas)<=96:
        extended=tiles|coronas
        try:
            w,h,places=atlas_layout(extended)
        except ValueError:
            pass
        else:
            if 20+120*len(extended)+sum(map(len,meshes.values()))+4*w*h<=MAX_FILE_BYTES:
                return w,h,places
    return atlas_layout(tiles)

def prepare(dest,files,*,dump=DUMP,skip_lens=True):
    dest=Path(dest)
    if not files or len({path.lower() for path in files.values()})!=len(files):
        raise ValueError('Expected distinct EFX sources')
    dest.mkdir(parents=True,exist_ok=False)
    scenes=load(files.values(),dump)
    tiles={}
    streaks={}
    coronas={}
    meshes={}
    bindings={}
    with astc_decoder(dest) as decoder:
        for filename,scene in zip(files,scenes,strict=True):
            if Path(filename).name!=filename or not filename.endswith('.efx.2818730'):
                raise ValueError(filename)
            if not 0<len(scene.blobs[scene.path])<=MAX_FILE_BYTES:
                raise ValueError(f'EFX size outside asset_read limit: {filename}')
            (dest/filename).write_bytes(scene.blobs[scene.path])
            for name,a in scene.layers():
                if 'TypeMesh' in a:
                    path=a['TypeMesh']['MeshPath'].lower()
                    binding=(a['TypeMesh']['MaterialPath'].lower(),
                             tuple(t.lower() for t in a['TypeMesh']['texPaths']))
                    if path in meshes:
                        if bindings[path]!=binding:raise ValueError('Conflicting mesh maps for '+path)
                        continue
                    bindings[path]=binding
                    mesh=scene.mesh(a)
                    xyz=np.asarray(mesh.positions).reshape(-1,3)
                    uv=np.asarray(mesh.uv0).reshape(-1,2)
                    color=np.asarray(mesh.colors,dtype='uint8').reshape(-1,4)
                    faces=np.asarray(mesh.faces,dtype='<u2')
                    if not (0<len(xyz)<=512 and 0<len(faces)<=2048 and len(faces)%3==0 and
                            len(uv)==len(color)==len(xyz) and faces.max()<len(xyz)):
                        raise ValueError(path)
                    vertices=b''.join(struct.pack('<5f4B',*p,*t,*c) for p,t,c in zip(xyz,uv,color))
                    meshes[path]=struct.pack('<96sII',key(path),len(xyz),len(faces))+vertices+faces.tobytes()
                    for slot,img in enumerate(mesh_maps(a,decoder,dump,scene.blobs)):
                        tiles[path,0,slot]=img
                if not a.get('UVSequence',{}).get('UVSPath'):continue
                if skip_lens and 'Distortion' in a:continue
                seq=a['UVSequence']
                path=seq['UVSPath'].lower()
                for i,img in enumerate(scene.patterns(a,decoder),seq['PatternNo'][0]):
                    tag=(path,seq['SequenceNo'][0],i)
                    if tag not in tiles:
                        tiles[tag]=material(img,a)
                    if "TypeLightning3D" in a and 0<=tag[1]<CORONA_SEQUENCE:
                        variant=(path,tag[1]|CORONA_SEQUENCE,i)
                        if variant not in coronas:
                            # Use the filaments' own mask even when a different
                            # material referenced this UV frame first.
                            coronas[variant]=corona_cutout(material(img,a))
                    node=a.get("TypeNodeBillboard")
                    if (node and node["Stretch"] and not (node["Flags"]&2)
                            and 0<=tag[1]<STREAK_SEQUENCE):
                        variant=(path,tag[1]|STREAK_SEQUENCE,i)
                        if variant not in streaks:streaks[variant]=streak_cutout(img)
    if tiles.keys() & streaks.keys():raise ValueError("UV sequence collision")
    tiles.update(streaks)
    width,height,placement=atlas_with_corona(tiles,coronas,meshes)
    atlas=Image.new('RGBA',(width,height))
    rows=[]
    for (name,seq,index),img,x,y in placement:
        atlas.paste(img,(x,y))
        rows.append(struct.pack('<96s6I',key(name),seq,index,x,y,img.width,img.height))
    if not rows or len(rows)>96 or len(meshes)>8: raise ValueError('Too many dependencies')
    size=20+sum(map(len,rows))+sum(map(len,meshes.values()))+4*width*height
    if size>MAX_FILE_BYTES:
        raise ValueError(f'Atlas including mesh records needs {size} bytes, asset_read allows {MAX_FILE_BYTES}')
    with (dest/'textures.rxa').open('xb') as f:
        f.write(struct.pack('<4s4I',b'RXA1',width,height,len(rows),len(meshes)))
        f.write(b''.join(rows))
        f.write(b''.join(meshes.values()))
        f.write(atlas.tobytes())
    print('Switch EFX',len(scenes),'atlas',atlas.size,'UV tiles',len(rows),'meshes',len(meshes))
    return scenes

def main():
    import argparse
    parser=argparse.ArgumentParser(description="Prepare Switch Sunbreak EFX dependencies for the native player")
    parser.add_argument("run",type=Path,help="Fresh project work.ps1 directory")
    parser.add_argument("sources",nargs="+",metavar="NAME=VFX_PATH")
    parser.add_argument("--dump",type=Path,default=DUMP)
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[2]
    run=args.run.resolve(strict=True)
    if run.parent!=root/'02_build/latest/runs' or Path((run/'.mhgu-task').read_text('utf-8-sig').splitlines()[1])!=run:
        parser.error('Use a project work.ps1 directory')
    files={}
    for pair in args.sources:
        alias,sep,source=pair.partition('=')
        if not sep or not alias.isascii() or not alias.isidentifier() or not source.lower().endswith('.efx.2818730'):
            parser.error('Use an ASCII identifier and a source path with .efx.2818730 suffix')
        filename=alias.lower()+'.efx.2818730'
        if filename in files:parser.error('Duplicate alias '+alias)
        files[filename]=source
    prepare(run/'efx',files,dump=args.dump.resolve(strict=True))

if __name__=='__main__':
    main()
