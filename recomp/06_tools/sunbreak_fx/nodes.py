"""Compile fixed world-space RE TypeNodeBillboard bursts to GU sprite batches.

Each native generator has one UV tile. Split across patterns and capacity,
never across time or camera angles. Use with particles.inc in the draw hook.
"""
from math import ceil, isfinite
import numpy as np
from PIL import Image, ImageChops
from .materials import scatter


def _c(v):
    if isinstance(v, (tuple, list)):
        return '{' + ','.join(map(_c, v)) + '}'
    if not isfinite(v):
        raise ValueError('Non-finite node value')
    return repr(float(format(v, '.9g'))) + 'f'


def _fixed(pair):
    if pair[0] != pair[1] or pair[0] < 0:
        raise ValueError('Expected a fixed non-negative interval')
    return pair[0]


def particle_tile(pattern, tint, *, coverage_floor=0., pinpoint=0., tint_edge=0.):
    """Single luminous particle. Leave space around the original mask for diffusion."""
    tile = Image.new('L', (64, 64))
    mask = ImageChops.multiply(pattern.convert('L'), pattern.getchannel('A'))
    if not mask.getbbox():
        raise ValueError('Empty particle pattern')
    # Recover faint isolated texels before the 12 px reduction.
    if not 0 <= tint_edge <= 1:
        raise ValueError('Tint edge strength must be in [0,1]')
    if not 0 <= pinpoint <= 1:
        raise ValueError('Pinpoint contrast must be in [0,1]')
    if not 0 <= coverage_floor <= 1:
        raise ValueError('Coverage floor must be in [0,1]')
    if coverage_floor:
        fill = np.asarray(mask,float).mean()/255
        lift = min(2.25,max(1.,coverage_floor/fill))
        mask = mask.point(lambda p: p*lift)
    tile.paste(mask.resize((12, 12), Image.Resampling.LANCZOS), (26, 26))
    core = np.asarray(tile, float)/255
    near, far = scatter(tile, .064, .164)
    # The core is white-hot, while the broad lobe retains the authored tint.
    # For changing hue keep the tile neutral and interpolate in the renderer.
    tint = np.asarray(tint,float)
    if tint.shape!=(3,) or not np.isfinite(tint).all() or tint.min()<0 or tint.max()<=0:
        raise ValueError('Expected a non-negative RGB tint')
    tint = tint/tint.max()
    hot = np.clip(1.35*core+.08*near, 0, 1)[..., None]
    rgb = hot + (1-hot)*tint**.47
    alpha = np.clip(1.05*core + 1.08*near + 4.6*far, 0, 1)
    if pinpoint:
        # A few sub-pixel samples must stand out against a light ground.
        # Keep the authored centre white, narrow the footprint and let the
        # outer texels carry the hue. Blend premultiplied to avoid a seam.
        narrow, rim = scatter(tile, .022, .052)
        peak = np.minimum(.94,1.42*core)[...,None]
        body = np.maximum(core, .86*narrow)
        detail = peak + (1-peak)*tint**.84*(.54+.46*peak)
        opacity = np.clip(1.56*body**.70+1.35*rim+.32*near,0,1)
        orig = (1-pinpoint)*alpha
        added = pinpoint*opacity
        alpha = orig+added
        rgb = (rgb*orig[...,None]+detail*added[...,None])/np.maximum(alpha[...,None],1e-8)
    if tint_edge:
        # Retain a small, tinted shoulder around the source cutout. Fill
        # missing coverage only. No broad pass or change to opaque cores.
        shoulder, _ = scatter(tile,.043,.052)
        edge = tint_edge*np.minimum(1.,1.95*shoulder/max(shoulder.max(),1/255))
        add = np.maximum(0.,edge-alpha)
        combined = alpha+add
        dye = tint**.72*.78
        rgb = (rgb*alpha[...,None]+dye*add[...,None])/np.maximum(combined[...,None],1e-8)
        alpha = combined
    return Image.fromarray(np.rint(np.dstack((rgb,alpha))*255).astype('uint8'))


def _size_track(rule):
    """Rows are normalized age, inner width, rim width, retained width."""
    if rule is None:
        return (0, [(0.,1.,1.,1.)])
    if not isinstance(rule,(list,tuple)) or not 2<=len(rule)<=8:
        raise ValueError('Expected 2 to 8 size_track rows')
    previous = -1.
    for row in rule:
        if (not isinstance(row,(list,tuple)) or len(row)!=4 or
                not all(type(k) in (int,float) for k in row) or
                not previous<row[0]<=1 or not all(0<k<=4 for k in row[1:])):
            raise ValueError('Expected an increasing age and three size multipliers in (0,4]')
        previous = row[0]
    if rule[0][0]!=0 or rule[-1][0]!=1:
        raise ValueError('size_track must run from birth to expiry')
    return (len(rule),rule)


def _outer_band(rule):
    """Blend the leading part of a burst by its normalized 3D launch radius."""
    if rule is None:
        return ((0.,0.), (1.,)*4, (1.,)*4)
    if not isinstance(rule,dict) or not rule.keys() <= {'range','radius','width'}:
        raise ValueError('Invalid outer_band fields')
    span = rule.get('range')
    if (not isinstance(span,(list,tuple)) or len(span)!=2 or
            not all(type(x) in (int,float) for x in span) or not 0<=span[0]<span[1]<=1.2):
        raise ValueError('Expected increasing outer_band range in [0,1.2]')
    curves = tuple(rule.get(k,(1.,)*4) for k in ('radius','width'))
    for curve in curves:
        if (not isinstance(curve,(list,tuple)) or len(curve)!=4 or
                not all(type(x) in (int,float) and 0<x<=4 for x in curve)):
            raise ValueError('Expected four positive outer_band multipliers up to 4')
    return (span,*curves)


def _afterglow(rule):
    """A second distribution of death times, never a second emission."""
    if rule is None:
        return ((0.,0.), 0., (0.,0.))
    if not isinstance(rule,dict) or set(rule)-{'height_bias'}!={'range','fraction','end'}:
        raise ValueError('Expected range, fraction and end in afterglow')
    r, f, end = (rule[key] for key in ('range','fraction','end'))
    if any(not isinstance(p,(list,tuple)) or len(p)!=2 or
           not all(type(x) in (int,float) for x in p) for p in (r,end)):
        raise ValueError('Expected pairs for afterglow range and end')
    if (not 0<=r[0]<r[1]<=1.2 or type(f) not in (int,float) or not 0<=f<=1 or
            not 0<end[0]<=end[1]<=1):
        raise ValueError('Invalid afterglow range, probability or end times')
    bias=rule.get('height_bias',0.)
    if type(bias) not in (int,float) or not -1<=bias<=1:
        raise ValueError('Expected height_bias between -1 and 1')
    return (r, f, end)


def _tail_time(rule):
    if rule is None:
        return (1.,1.)
    if (not isinstance(rule,(list,tuple)) or len(rule)!=2 or
            not all(type(x) in (int,float) for x in rule) or
            not .05<=rule[0]<=.95 or not 1<=rule[1]<=4):
        raise ValueError('Expected a tail_time start in [.05,.95] and a duration scale in [1,4]')
    return rule


def compile_nodes(bank, template, sources, decoder, header, prefix, uid, *,
                  rate=1., counts=None, radius_scales=None, coverage_floors=None,
                  separation=None, offsets_cm=None, width_scales=None, pinpoints=None, fade_windows=None, relative_sizes=None,
                  tint_edges=None, width_curves=None, fade_powers=None, outer_bands=None, tail_times=None, afterglows=None, size_tracks=None):
    """Return path/UID/delay/lifetime records in the same order as sb_batches."""
    if not 0 < rate <= 4:
        raise ValueError('Invalid playback speed')
    specs, layers, batches = [], [], []
    sources = list(sources)
    if size_tracks is None:
        size_tracks = [None]*len(sources)
    if len(size_tracks)!=len(sources):
        raise ValueError('Expected one optional size track per layer')
    tracks = [_size_track(x) for x in size_tracks]
    if afterglows is None:
        afterglows = [None]*len(sources)
    if len(afterglows)!=len(sources):
        raise ValueError('Expected one optional afterglow per layer')
    glows = [(*_afterglow(rule), (rule or {}).get('height_bias',0.)) for rule in afterglows]
    if tail_times is None:
        tail_times = [None]*len(sources)
    if len(tail_times)!=len(sources):
        raise ValueError('Expected one optional tail_time per layer')
    tails = [_tail_time(tail) for tail in tail_times]
    if outer_bands is None:
        outer_bands = [None]*len(sources)
    if len(outer_bands)!=len(sources):
        raise ValueError('Expected one optional outer_band per layer')
    bands = [_outer_band(band) for band in outer_bands]
    if fade_powers is None:
        fade_powers = [3]*len(sources)
    if len(fade_powers)!=len(sources) or any(type(k)!=int or not 1<=k<=8 for k in fade_powers):
        raise ValueError('Expected a fade exponent between 1 and 8 per layer')
    if tint_edges is None:
        tint_edges = [0.]*len(sources)
    if width_curves is None:
        width_curves = [(1.,)*4]*len(sources)
    if len(tint_edges)!=len(sources) or any(not 0 <= k <= 1 for k in tint_edges):
        raise ValueError('Expected one normalized tint edge strength per layer')
    if len(width_curves)!=len(sources) or any(
            not isinstance(v,(list,tuple)) or len(v)!=4 or not all(0<k<=4 for k in v)
            for v in width_curves):
        raise ValueError('Expected four positive width scales per curve')
    if relative_sizes is None:
        relative_sizes = [False]*len(sources)
    if len(relative_sizes)!=len(sources) or not all(isinstance(v,bool) for v in relative_sizes):
        raise ValueError('Expected one relative_size boolean per layer')
    if fade_windows is None:
        fade_windows = [None]*len(sources)
    if len(fade_windows)!=len(sources):
        raise ValueError('Expected an optional fade window per node layer')
    if pinpoints is None:
        pinpoints = [0.]*len(sources)
    if len(pinpoints)!=len(sources) or any(not 0 <= k <= 1 for k in pinpoints):
        raise ValueError('Expected one normalized pinpoint strength per layer')
    if offsets_cm is None:
        offsets_cm = [(0.,0.,0.)]*len(sources)
    if width_scales is None:
        width_scales = [1.]*len(sources)
    if len(offsets_cm)!=len(sources) or any(len(v)!=3 or not all(map(isfinite,v)) for v in offsets_cm):
        raise ValueError('Expected one finite XYZ offset per layer')
    if len(width_scales)!=len(sources) or any(not 0 < x <= 10 for x in width_scales):
        raise ValueError('Expected one positive sprite width multiplier per layer')
    if coverage_floors is None:
        coverage_floors = [0.]*len(sources)
    if separation is None:
        separation = [0.]*len(sources)
    if len(coverage_floors)!=len(sources) or len(separation)!=len(sources) or any(
            not 0 <= x <= 1 for x in separation):
        raise ValueError('Expected per-layer coverage floors and normalized separation')
    if counts is None:
        counts = [None]*len(sources)
    if radius_scales is None:
        radius_scales = [1.]*len(sources)
    radius_scales = [v if isinstance(v,(list,tuple)) else (v,)*4 for v in radius_scales]
    if len(radius_scales)!=len(sources) or any(len(v)!=4 or any(
            type(k) not in (float,int) or not 0<k<=10 for k in v) for v in radius_scales):
        raise ValueError('Expected a positive radius multiplier or four area scales per layer')
    if len(counts)!=len(sources):
        raise ValueError('Expected one optional particle count per node layer')
    total = 0
    for index, (scene, attr) in enumerate(sources):
        node, spawn, life = (attr[k] for k in ('TypeNodeBillboard', 'Spawn', 'Life'))
        count = _fixed(spawn['SpawnNum'])
        # SpawnNum and the inner node population can differ. Only override
        # with explicit visual evidence, never infer it from MaxParticles.
        if counts[index] is not None:
            if type(counts[index]) is not int:
                raise ValueError('Expected an integer node population')
            count = counts[index]
        if (not 0 < count <= 4096 or spawn['LoopNum'] != [1, 0] or
                attr['ParentOptions']['ParticleUseLocal'] or node['Type'] not in (0, 1) or
                _fixed(life['KeepHoldFrame']) or node['Speed'][0] <= abs(node['Speed'][1])):
            raise ValueError('Expected a single world-space node burst')
        delay = round(_fixed(spawn['EmitterDelayFrame']) / rate)
        times = [_fixed(life[k+'Frame']) for k in ('Appear', 'Keep', 'Vanish')]
        pivot, stretch_time = tails[index]
        duration = ceil(sum(times) * (1+(1-pivot)*(stretch_time-1)) / rate)
        if not duration:
            raise ValueError('Empty node lifetime')
        cm = lambda values: [100*v for v in values]
        keys = []
        for i in range(4):
            key = f'Area{i}'
            color = list(node[key+'Color'].to_bytes(4, 'little'))
            center=[x+y for x,y in zip(cm(node[key+'Position']), offsets_cm[index])]
            keys.append([center, [r*radius_scales[index][i] for r in cm(node[key+'Size'])], color])
        if min(node['ParticleSize'][0]-abs(node['ParticleSize'][1]), min(times)) < 0:
            raise ValueError('Invalid particle dimensions or lifetime')
        stretch = node['StretchSize'] if node['Stretch'] else [0, 0]
        if relative_sizes[index] and node['ParticleSize'][0]<=0:
            raise ValueError('Cannot preserve size ratios with a zero base size')
        window = fade_windows[index]
        if window is None:
            window = (0.,0.,0.)
        elif (not isinstance(window,(list,tuple)) or len(window)!=3 or
              not 0 < window[2] <= window[0] <= window[1] <= 1.):
            raise ValueError('Expected earliest end, latest end and fade span as lifetime fractions')
        glow = glows[index]
        if glow[1] and (not window[2] or not window[0]<=glow[2][0]<=glow[2][1]<=window[1]):
            raise ValueError('afterglow end must lie inside an explicit fade_window')
        layers.append(_c([keys, cm(node['ParticleSize']), cm(stretch), node['Speed'],
                          node['ParticleRotation'], node['Type'], sum(times), times[0], times[2], separation[index], width_scales[index], window, relative_sizes[index], width_curves[index], fade_powers[index], bands[index], tails[index], glow, tracks[index]]))
        frames = list(scene.patterns(attr, decoder))
        if not frames:
            raise ValueError('Missing node UVs')
        for j, frame in enumerate(frames):
            left = (count+len(frames)-1-j)//len(frames)
            atlas = f'{prefix}mask{index}_{j}'
            colors = [k[2][:3] for k in keys]
            tint = colors[0] if all(c==colors[0] for c in colors) else [1.]*3
            bank.atlas(atlas, particle_tile(frame, tint, coverage_floor=coverage_floors[index],
                                            pinpoint=pinpoints[index],tint_edge=tint_edges[index]))
            while left:
                n = ceil(left / ceil(left/64))
                name = f'{prefix}burst{len(batches)}'
                # particles.inc drives fade, size and tint. GU only owns lifetime.
                bank.effect(template, name, uid, atlas, (255,)*4, 1., .25,
                            (0, duration, 0), burst=n, blend='alpha')
                specs.append((name, uid, delay, duration))
                batches.append(f'{{{index},{total},{n},{delay}}}')
                uid, total, left = uid+1, total+n, left-n
    if not batches:
        raise ValueError('No bursts')
    header.write_text(f'enum {{ SB_NODE_COUNT={total}, SB_BATCH_COUNT={len(batches)} }};\n'
                      f'static const float sb_rate={_c(rate)};\n'
                      'static const struct SbNodeLayer sb_layers[]={\n    ' +
                      ',\n    '.join(layers) + '\n};\n'
                      'static const struct SbNodeBatch sb_batches[]={\n    ' +
                      ',\n    '.join(batches) + '\n};\n', encoding='ascii')
    return specs
