"""Bake sub-pixel glints and local diffusion for GU's LDR effect passes."""
import numpy as np
from PIL import Image, ImageFilter


def _rgba(rgb, alpha):
    return Image.fromarray(np.rint(255*np.dstack((rgb, alpha)).clip(0, 1)).astype('uint8'))


def scatter(mask, near, wide):
    """Two normalized convolution lobes, measured as fractions of the tile."""
    if mask.mode != 'L' or not 0 < near < wide < .5:
        raise ValueError('Expected a coverage channel and two increasing radii')
    return tuple(np.asarray(mask.filter(ImageFilter.GaussianBlur(mask.width*r)),float)/255
                 for r in (near, wide))


def additive(light):
    """Split emitted radiance between RGB and A so GU preserves the faint tail."""
    light = np.asarray(light, float)
    if light.ndim==2:
        light = np.repeat(light[..., None], 3, axis=2)
    if light.ndim!=3 or light.shape[2]!=3 or not np.isfinite(light).all():
        raise ValueError('Expected a finite radiance image')
    alpha = np.sqrt(light.max(axis=2).clip(0, 1))
    return _rgba(light/np.maximum(alpha[..., None], 1/255), alpha)


def bloom(mask, *, exposure=1., near=.035, wide=.098, strengths=(.7, .6)):
    if not 0 < exposure <= 8 or len(strengths)!=2 or not all(0 <= k <= 8 for k in strengths):
        raise ValueError('Invalid bloom exposure or strengths')
    a,b = scatter(mask,near,wide)
    return additive(exposure*(np.asarray(mask,float)/255 + strengths[0]*a + strengths[1]*b))


def prism(uv, *, saturation=.78, gain=1., alpha=False, angle=0.):
    """Retain the authored hue sequence. Convolve premultiplied colour at the rim."""
    if not 0 <= saturation <= 1 or not 0 < gain <= 8:
        raise ValueError('Invalid prism saturation or gain')
    if not np.isfinite(angle):
        raise ValueError('Invalid prism angle in radians')
    if angle:
        uv = uv.rotate(np.degrees(angle), Image.Resampling.BICUBIC)
    data = np.asarray(uv, float)/255
    linear = data[..., :3]**2.2
    luma = linear @ [.2126, .7152, .0722]
    tone = saturation*linear + (1-saturation)*luma[..., None]
    color = tone**(1/2.2) * data[..., 3:]
    lit = Image.fromarray(np.rint(color*255).astype('uint8'))
    diffused = np.asarray(lit.filter(ImageFilter.GaussianBlur(uv.width*.021)),float)/255
    light = gain*(.78*color+.38*diffused)
    if alpha:
        # Straight alpha preserves coloured bands over bright terrain.
        peak = light.max(axis=2)
        return _rgba(light/np.maximum(peak[..., None],1/255), peak*1.65)
    return additive(light)
