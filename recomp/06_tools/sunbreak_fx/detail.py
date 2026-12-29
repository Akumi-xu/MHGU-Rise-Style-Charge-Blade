"""Source-driven details for RE sprites and 3D lightning strips."""
import numpy as np
from PIL import Image, ImageFilter


def fleck_field(mask, *, radius=.035, fill=.68):
    """Straight-alpha glints with local coverage from the authored speckle map.

    For dense small details, retain highlights and integrate the surrounding
    texel coverage over a small neighbourhood. Preserve transparent borders.
    """
    if mask.mode!='L' or not 0<radius<.2 or not 0<=fill<=1:
        raise ValueError('Expected an L mask, local radius and normalized fill')
    broad=np.asarray(mask.filter(ImageFilter.GaussianBlur(min(mask.size)*radius)),float)
    peak=np.percentile(broad,99.5)
    if not peak>0:
        raise ValueError('Empty or too sparse for a fleck field')
    detail=np.asarray(mask,float)/255
    alpha=np.maximum(detail,np.minimum(1.,broad/peak)*fill)
    white=Image.new('L',mask.size,255)
    return Image.merge('RGBA',[white]*3+[Image.fromarray(np.rint(alpha*255).astype('uint8'))])


def small_peaks(channel, low, high, size, *, max_pixels=36, radius=1.25):
    """Keep small, isolated alpha islands visible after the texture is reduced.

    Test the authored cutout before resampling. Represent each sufficiently
    small connected component by a coverage-weighted splat. Never fill gaps
    by connecting disconnected shapes. Output is a separate light mask.
    """
    if (channel.mode!='L' or not 0<=low<high<=1 or not 0<radius<=8 or
            not 1<=max_pixels<=1024 or min(size)<1):
        raise ValueError('Invalid source channel or peak settings')
    a = np.asarray(channel, float)/255
    active = a>low
    out = np.zeros(size[::-1], float)
    # Map texel centres, including the half-texel offset, to the target.
    for y,x in zip(*np.nonzero(active)):
        if not active[y,x]:
            continue
        todo=[(y,x)]
        active[y,x]=False
        island=[]
        while todo:
            j,i=todo.pop()
            island.append((j,i))
            for v in range(max(0,j-1),min(j+2,channel.height)):
                for u in range(max(0,i-1),min(i+2,channel.width)):
                    if active[v,u]:
                        active[v,u]=False
                        todo.append((v,u))
        if len(island)>max_pixels:
            continue
        yy,xx=np.transpose(island)
        weights=(a[yy,xx]-low)/(high-low)
        gain=np.sqrt(min(1.,weights.sum()))
        cx=(np.average(xx,weights=weights)+.5)*size[0]/channel.width-.5
        cy=(np.average(yy,weights=weights)+.5)*size[1]/channel.height-.5
        r=radius*(.76+.24*np.sqrt(len(island)/max_pixels))
        box=np.s_[max(0,int(cy-3*r)):int(cy+3*r)+2,max(0,int(cx-3*r)):int(cx+3*r)+2]
        gy,gx=np.mgrid[box]
        out[box]=np.maximum(out[box],gain*np.exp(-.5*((gx-cx)**2+(gy-cy)**2)/r**2))
    return out


def strip_profile(image, samples=64):
    """Sample V rows as (signed centre-line offset, relative coverage)."""
    if image.mode!='RGBA' or not 2<=samples<=512:
        raise ValueError('Expected a lightning UV and a finite sample count')
    a=np.asarray(image.getchannel('A').resize((image.width,samples),Image.Resampling.BOX),float)
    total=a.sum(axis=1)
    if not total.max():
        raise ValueError('Empty lightning texture')
    center=(a @ ((np.arange(image.width)+.5)*2/image.width-1))/np.maximum(total,1.)
    return np.column_stack((center,total/total.max()))


def color_binding(scene, fields, attr, name):
    """Resolve the one direct colour expression used by this emitter."""
    expr=fields[attr]
    if expr[name]!=4 or expr['expressionBits']!=[1]:
        raise ValueError('Expected a single direct color binding')
    item,=expr['expressions']['expressions']
    parameter,=item['parameters']
    component,=item['components']
    key=parameter['parameterNameHash']
    if component['type']!=4 or component['data']['parameterHash']!=key:
        raise ValueError('Unsupported color expression')
    found,=(p['name'] for p in scene.document['expression_parameters'] if p['utf8Hash']==key)
    return found
