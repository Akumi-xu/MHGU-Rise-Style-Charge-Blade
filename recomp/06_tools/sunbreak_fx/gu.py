"""GU private ARC backend. Clone only compatible single-generator GU effects."""
import struct
import sys

import numpy as np
from PIL import Image, ImageChops, ImageOps
from . import ROOT

sys.path.insert(0, str(ROOT / '05_reference/fx_test23/source_reference'))
sys.path.insert(0, str(ROOT / '06_tools/appearance_studio/vendor'))
from build_effect_assets import entries, pack, pel_groups
from texwrite import encode_tex

TEX, EAN, EFX, PEL = 0x241F5DEB, 0x4E397417, 0x6D5AE854, 0x5A525C16


def coverage(frame, size=256, gamma=.72, *, additive=False):
    """Fit one UV tile without stretching. GU additive lines also sample RGB."""
    fit = ImageOps.contain(frame, (size, size), Image.Resampling.LANCZOS)
    luminance = ImageChops.multiply(fit.convert('L'), fit.getchannel('A'))
    mask = Image.new('L', (size, size))
    mask.paste(luminance, ((size-fit.width)//2, (size-fit.height)//2))
    if not mask.getbbox():
        raise ValueError('Empty UV tile')
    mask = mask.point([round(255*(i/255)**gamma) for i in range(256)])
    white = Image.new('L', mask.size, 255)
    return Image.merge('RGBA', [mask if additive else white]*3 + [mask])


def soft_lens(frame, *, strength=1., taper=.34):
    """Taper the packed radial displacement to neutral at the mask boundary."""
    if frame.mode!='RGBA' or not 0 < strength <= 4 or not 0 < taper <= 1:
        raise ValueError('Expected a packed RGBA lens, strength in (0,4] and taper in (0,1]')
    rgba = np.asarray(frame, dtype=np.float32).copy()
    y, x = np.indices(rgba.shape[:2])
    r = np.hypot((x+.5)*2/frame.width-1, (y+.5)*2/frame.height-1)
    t = ((1-r)/taper).clip(0, 1)
    weight = t*t*(3-2*t)
    rgba[..., :2] = (128 + (rgba[..., :2]-128)*strength*weight[..., None]).clip(0,255)
    rgba[..., 3] *= weight
    return Image.fromarray(np.rint(rgba).astype('uint8'))


def _member(data):
    return 0x40000000 | len(data), bytes(data)


class Bank:
    def __init__(self, path):
        self.members = entries(path.read_bytes())
        self.pel, = (k for k in self.members if k[1] == PEL)
        self.groups = pel_groups(self.members[self.pel][1])
        self.additions = {}
        self.atlases = {}

    def atlas(self, name, image):
        w,h = image.size
        dims = w | (h << 16)
        payload = struct.pack('<10I4f', 32,1,w//2,h//2,0,0,0x10001,dims,0,dims,0,0,1,1)
        ean = struct.pack('<4s3I', b'EAN\0', 0x20120224,len(payload),0x01000001) + payload
        # Recomp's GU particle sampler consumes 0x07 in RGBA byte order.
        # texwrite targets BGRA. Restore red/blue even for packed vector masks.
        red, green, blue, alpha = image.split()
        image = Image.merge('RGBA',(blue,green,red,alpha))
        self.encoded(name, (w,h), encode_tex(image, fmt='RGBA8', mip_count=1), ean)

    def encoded(self, name, size, tex, ean):
        if len(name.encode('ascii')) >= 64 or name in self.atlases or (name,TEX) in self.members:
            raise ValueError(f'Invalid or occupied atlas {name}')
        self.atlases[name] = size
        self.additions[name,TEX] = _member(tex)
        self.additions[name,EAN] = _member(ean)

    def effect(self, template, name, uid, atlas, rgba, gain, size, life, *, points=0, burst=1, replace=False, blend="add"):
        """Size is quad multiplier for sprites and GU world width for line strips."""
        key = name,EFX
        if not 0 <= uid <= 65535:
            raise ValueError('Invalid GU UID')
        if (key in self.members) != replace or len(name.encode('ascii')) >= 64:
            raise ValueError(f'Unexpected GU path {name}')
        original = self.members[template, EFX][1]
        data = bytearray(original)
        unit,clock = (48+(i>>8) for i in struct.unpack_from('<2I', data,52))
        if (len(data),unit,clock) != ((1168,272,848) if points else (1056,272,736)):
            raise ValueError(f'Unsupported GU emitter {template}')
        if type(burst) is not int or not 1 <= burst <= 64 or (points and burst != 1):
            raise ValueError('Invalid GU sprite burst')
        if burst > 1:
            emitter = 48+(struct.unpack_from('<I', data, 48)[0] >> 8)
            if emitter != 80:
                raise ValueError('Unexpected GU emitter offset')
            struct.pack_into('<H', data, emitter+12, burst)
            struct.pack_into('<4I', data, emitter+72, burst, 1, 1, 0)
        for offset in (unit+0x70,unit+0x130):
            data[offset:offset+64] = atlas.encode('ascii').ljust(64,b'\0')
        struct.pack_into('<II',data,unit+96,*self.atlases[atlas])
        struct.pack_into('<f',data,unit+32,gain)
        struct.pack_into('<8s',data,unit+72,bytes(rgba)*2)
        struct.pack_into('<4I',data,clock,*life,0)
        if blend not in ('add', 'alpha', 'distort') or (points and blend=='distort'):
            raise ValueError(f'Unsupported blend {blend}')
        data[unit+3] = int(blend!='add')
        if blend=='distort':
            # GU cm139_000 textured scene sampler (route 12).
            struct.pack_into('<I',data,unit+4,0x10000000)
            struct.pack_into('<I',data,unit+12,0xFFFFFF6A)
            struct.pack_into('<H',data,unit+22,10)
        if points:
            data[unit+0x171] = points
            struct.pack_into('<8sf',data,unit+0x178,bytes(rgba)*2,size)
        else:
            struct.pack_into('<f',data,unit+40,size)
        rows = self.groups[2]
        indexed = {row['uid']:row for row in rows}
        def path(row):
            return row['raw'][1:1+row['raw'][0]].decode().replace('\\','/')
        if replace:
            if path(indexed[uid]) != name:
                raise ValueError(f'Mismatched PEL {name} {uid}')
        else:
            if uid in indexed:
                raise ValueError(f'Occupied group 2 UID {uid}')
            source, = (r for r in rows if path(r)==template)
            payload = bytearray(source['raw'][source['payload']:])
            struct.pack_into('<H',payload,48,uid)
            raw = bytes([len(name)]) + name.encode('ascii') + b'\x01\0' + payload
            rows.append(dict(raw=raw,payload=len(raw)-len(payload),uid=uid))
        self.members[key] = _member(data)

    def emit(self):
        pel = self.members[self.pel][1][:8] + b''.join(
            struct.pack('<I',len(group)) + b''.join(r['raw'] for r in group)
            for group in self.groups)
        return pack({**self.additions, **{k:v for k,v in self.members.items() if k!=self.pel},
                     self.pel:_member(pel)})
