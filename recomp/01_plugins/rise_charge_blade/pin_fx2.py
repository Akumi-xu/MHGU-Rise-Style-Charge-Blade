"""Firing Pin material approximations for the private GU sprite and ribbon banks."""
import numpy as np
from PIL import Image
from sunbreak_fx.detail import small_peaks
from sunbreak_fx.materials import additive, scatter

from sunbreak_fx import DUMP, read_dump, unpack_effect_texture


def core_tile(frame, layer, profile):
    """Keep the six authored silhouettes. Reserve space around each for soft bloom."""
    low, high = (layer['AlphaCorrection'][k] for k in ('LowPass', 'HighPass'))
    tile = Image.new('L', (128, 128))
    tile.paste(frame.getchannel('A').resize((80, 80), Image.Resampling.LANCZOS), (24, 24))
    field = np.asarray(tile, dtype=np.float32) / 255
    cut = ((field-low)/(high-low)).clip(0, 1)
    grading = layer['ColorGrading']
    # GU lacks the source HDR pass. Compress the high grade, then bloom its highlights.
    bright = np.log1p(cut*grading['HighBrightnessIntensity']) / np.log1p(grading['HighBrightnessIntensity'])
    hot = Image.fromarray(np.rint(bright*255).astype('uint8'))
    near, far = scatter(hot,.039,.11)
    primary, secondary = [np.asarray(color[:3])/255 for color in profile]
    radiance = (bright[..., None]*(.73+.27*secondary) +
                (near*.71 + field**2*.17)[..., None]*np.sqrt(secondary) +
                far[..., None]*np.sqrt(primary)*2.22)
    # Native 128 px cutout contains tiny disconnected islands. Reducing it
    # before applying the 0.64 pass loses most of these bright fragments.
    peaks=small_peaks(frame.getchannel('A'),low,high,(80,80),radius=1.55)
    light=radiance[24:104,24:104]
    np.maximum(light,peaks[...,None]*(.63+.37*np.sqrt(secondary)),out=light)
    return additive(radiance)


def mesh_paths(mesh, layer, decoder):
    """Trace noise-modulated paths across the source sphere's full UV grid."""
    uvs = np.asarray(mesh.uv0).reshape(-1, 2)
    points = np.asarray(mesh.positions).reshape(-1, 3)
    indices = np.rint(uvs*[8, 6]).astype(int)
    if (len(np.unique(indices, axis=0)) != 63 or
            not np.allclose(indices/[8, 6], uvs, atol=.001)):
        raise ValueError('Unexpected Firing Pin mesh UV lattice')
    grid = np.empty((7, 9, 3))
    grid[indices[:, 1], indices[:, 0]] = points*100
    if not np.allclose(grid[:, 0], grid[:, -1], atol=.001):
        raise ValueError('Unexpected Firing Pin mesh seam')
    paths = [p.lower()+'.28' for p in layer['TypeMesh']['texPaths']]
    blobs = read_dump(DUMP, paths)
    masks = [np.asarray(unpack_effect_texture(blobs[p], decoder).getchannel('A'))/255 for p in paths]
    u = np.linspace(0, 1, 13)
    for i in range(16):
        # The Switch mesh material cannot be executed by a GU strip. Sample both
        # of its noise maps at distinct phases to drive latitude and fine relief.
        a, b = [m[(i*37+np.arange(13)*3) % len(m), ((u*.57+i*.29)*m.shape[1]).astype(int) % m.shape[1]]
                for m in masks]
        x = (i*.71 + u*(3.1 + .22*(i%6))) % 8
        y = (3 + (a-a.mean())*4 + (b-b.mean())*2 + (i%5-2)*.55).clip(0, 5.999)
        j, k = x.astype(int), y.astype(int)
        fx, fy = (x-j)[:, None], (y-k)[:, None]
        row = lambda v: grid[v, j]*(1-fx) + grid[v, j+1]*fx
        yield (row(k)*(1-fy)+row(k+1)*fy) * (.92+.14*b[:, None])
