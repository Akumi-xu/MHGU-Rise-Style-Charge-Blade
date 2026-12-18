"""Private GU emitters for the Sunbreak Offensive Guard activation."""
from pathlib import Path
import math
import re
import numpy as np
from gu_capacitor import _light, _taper
from rebuild_gu_vfx import NATIVE_ARC, entries, load_mask, sprite
from polish_fx import WIRE_PEL, EFX, EAN, TEX, DIR, extend, finish, put, stationary_card, glow_effect


def build_guard_fx(source, target):
    members = entries(source.read_bytes())
    flash = entries((NATIVE_ARC/'shell/pl/com.arc').read_bytes())['effect/cm/cm139_000',EFX][1]
    weapon = entries((NATIVE_ARC/'shell/pl/w14.arc').read_bytes())
    glow = load_mask(weapon, 'cm110_001_GSM')
    glint = load_mask(weapon, 'cm100_015')
    needle = _taper(load_mask(weapon, 'cm153_000', (0.,0.,.24,1.)))
    fleck = load_mask(weapon, 'cm150_000', (.25,.25,.5,.5))
    # Compact the 64 node billboards into a red spray. The runtime moves
    # the outer sparks apart while the bloom rises independently.
    rng = np.random.default_rng(110)
    def spray(n, inner, outer, length):
        points = []
        for i in range(n):
            a = (i+rng.random())*math.tau/n
            radius = rng.uniform(inner,outer)
            x,y = round(128+radius*math.sin(a)),round(128+radius*math.cos(a))
            w = int(rng.integers(3,7))
            h = int(rng.integers(5,length))
            points.append((needle if h>11 else glint, (w,h), (x,y), math.degrees(a), 1.85))
        return sprite(*points)
    # Feather the pre-existing GU centre so a flat spot never hides the
    # hunter. The same tapered strip supplies the flare's narrow rays.
    rays = [(needle, (w,h), (128,128), a, 1.85) for w,h,a in
            ((10,220,66),(9,180,-23),(6,125,28),(6,128,-69))]
    masks = {
        'CHARGE': sprite((glow,(236,236),(128,128),0,.84),(glow,(91,99),(128,128),0,1.13),
                         (glint,(68,139),(128,128),18,.9),
                         (needle,(13,173),(128,128),-28,1.7),(needle,(9,142),(128,128),62,1.5)),
        'SEEDS': spray(64,33.,106.,23),
        'FLASH': sprite((glow,(230,168),(128,128),0,.88),(glint,(170,52),(128,128),-5,1.26),
                        (glow,(80,73),(128,128),0,1.36),*rays),
        'SPARKS': spray(64,49.,121.,13),
        'CHIPS': sprite((fleck,(29,15),(52,94),33,1.7),(fleck,(26,15),(189,63),-41,1.8),
                        (fleck,(19,13),(158,196),14,1.7)),
        'GLINT': sprite((glint,(188,235),(128,128),0,1.7),(glow,(132,132),(128,128),0,1.4))
    }
    # Reuse a one-frame sprite EAN and the normal GU alpha-blend emitter.
    ean = members[DIR+'mask_gu_red',EAN]
    table=Path(__file__).with_name('guard_layers.inc').read_text(encoding='utf8')
    rows=[]
    for raw in re.findall(r'^GUARD_LAYER\((.*)\)$', table, re.M):
        kind,name,*params = (s.strip() for s in raw.split(','))
        uid,delay,keep,fade,size,alpha = (int(s,0) for s in params)
        atlas=DIR+'mask_'+name
        hot = (255,165,130) if kind=='CHARGE' else (255,201,160) if kind=='FLASH' else (255,223,193)
        texture=_light(masks.pop(kind), 8 if kind in ('FLASH','CHARGE') else 2, .72,
                       tint=(255,35,35),hot=hot)
        put(members,atlas,TEX,texture)
        members[atlas,EAN]=ean
        card=glow_effect(flash,keep,fade,(alpha<<24)|0xffffff,1.,atlas)
        rows.append((name,uid,stationary_card(card,size)))
    if masks:
        raise ValueError(f"Unbound guard layers: {list(masks)}")
    extend(members,WIRE_PEL,rows)
    finish(members,WIRE_PEL,target)
