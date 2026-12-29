"""Declarative conversion for individual UV-based GU resources."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
from PIL import Image
from . import ROOT, load
from .gu import Bank, coverage, soft_lens
from .materials import bloom, prism
from .nodes import compile_nodes
from .detail import fleck_field
from .textures import astc_decoder


def _source(scenes, rule):
    scene = scenes[rule['scene'].lower()]
    matches = [fields for name,fields in scene.layers() if name==rule['layer']]
    if len(matches)!=1:
        raise ValueError(f"{rule['scene']}: expected a unique {rule['layer']} layer")
    return scene, matches[0]


def convert(bank, scenes, rules, decoder):
    """Attach explicit GU UIDs to source UV tiles. Do not guess gameplay triggers."""
    for r in rules:
        scene, a = _source(scenes, r)
        tiles = list(scene.patterns(a,decoder))
        image = tiles[r.get('pattern',0)]
        mode = r.get('blend','add')
        points = r.get('points',0)
        size = r.get('pixels',64 if points else 256)
        if size not in (32,64,128,256,512):
            raise ValueError('Use a square GU texture size from 32 through 512')
        material = r.get('material')
        if material is not None:
            if material=='flecks' and mode=='alpha' and not points:
                image = fleck_field(coverage(image,size,r.get('gamma',.61)).getchannel('A'),**r.get('optics',{}))
            elif material=='prism' and mode in ('alpha','add'):
                image = prism(image.resize((size,size), Image.Resampling.LANCZOS),alpha=mode=='alpha',**r.get('optics',{}))
            elif material=='bloom' and mode=='add':
                image = bloom(coverage(image,size,r.get('gamma',.72)).getchannel('A'),**r.get('optics',{}))
            else:
                raise ValueError('Use additive bloom, additive/alpha prism or an alpha fleck sprite')
        elif mode=='distort':
            if 'Distortion' not in a or image.size!=(size,size):
                raise ValueError('Distortion needs a native-size square displacement map')
            if r.get('taper', False) or 'optics' in r:
                image = soft_lens(image,**r.get('optics',{}))
        elif points:
            image = image.resize((size,size),Image.Resampling.LANCZOS)
        else:
            image = coverage(image,size,r.get('gamma',.72),additive=mode=='add')
        bank.atlas(r['atlas'],image)
        life = r.get('life')
        if life is None:
            pairs = [a['Life'][key] for key in ('AppearFrame','KeepFrame','VanishFrame')]
            if any(lo!=hi for lo,hi in pairs):
                raise ValueError('Give an explicit GU life for random source lifetimes')
            life = [round(lo/r.get('rate',1)) for lo,_ in pairs]
        if len(life)!=3 or min(life)<0 or sum(life)<=0 or len(r['rgba'])!=4:
            raise ValueError('Invalid GU lifetime or tint')
        bank.effect(r['template'],r['name'],r['uid'],r['atlas'],r['rgba'],r['gain'],r['size'],
                    life,points=points,blend=mode,replace=r.get('replace',False))


def build_recipe(recipe, base, run, dump):
    spec = json.loads(recipe.read_text(encoding='utf-8-sig'))
    run = run.resolve(strict=True)
    if run.parent!=(ROOT/'02_build/latest/runs').resolve() or not (run/'.mhgu-task').is_file():
        raise ValueError('Expected an isolated work.ps1 task')
    if base.suffix.lower()!='.arc' or not base.is_file():
        raise ValueError('Expected a private GU ARC with a compatible sprite or line template')
    output = (run/'converted').resolve()
    if output.parent!=run:
        raise ValueError('Unsafe output path')
    output.mkdir(exist_ok=True)
    out = output/base.name
    if out.exists():
        raise FileExistsError(out)
    rules, nodes = spec.get('effects', []), spec.get('nodes')
    node_rules = nodes['layers'] if nodes else []
    if nodes is not None and not node_rules:
        raise ValueError('Expected at least one node layer')
    header, manifest = output/'sunbreak_nodes.h', output/'batches.json'
    if nodes and (header.exists() or manifest.exists()):
        raise FileExistsError('Node data already exists in this task')
    scenes = load((r['scene'] for r in rules+node_rules),dump,geometry=False)
    index = {s.path:s for s in scenes}
    bank = Bank(base)
    batches = []
    with TemporaryDirectory(dir=run) as tmp, astc_decoder(run) as decoder:
        convert(bank,index,rules,decoder)
        if nodes:
            dest = Path(tmp)/header.name
            batches = compile_nodes(bank,nodes['template'],[_source(index,r) for r in node_rules],
                                    decoder,dest,nodes['prefix'],nodes['uid'],rate=nodes.get('rate',1.),
                                    counts=[r.get('particles') for r in node_rules],
                                    radius_scales=[r.get('radius_scale',1.) for r in node_rules],
                                    coverage_floors=[r.get('coverage_floor',0.) for r in node_rules],
                                    separation=[r.get('separation',0.) for r in node_rules],
                                    offsets_cm=[r.get('offset_cm',[0.,0.,0.]) for r in node_rules],
                                    width_curves=[r.get('width_curve',[1.]*4) for r in node_rules],
                                    tint_edges=[r.get('tint_edge',0.) for r in node_rules],
                                    relative_sizes=[r.get('relative_size',False) for r in node_rules],
                                    size_tracks=[r.get('size_track') for r in node_rules],
                                    afterglows=[r.get('afterglow') for r in node_rules],
                                    tail_times=[r.get('tail_time') for r in node_rules],
                                    outer_bands=[r.get('outer_band') for r in node_rules],
                                    fade_powers=[r.get('fade_power',3) for r in node_rules],
                                    fade_windows=[r.get('fade_window') for r in node_rules],
                                    pinpoints=[r.get('pinpoint',0.) for r in node_rules],
                                    width_scales=[r.get('width_scale',1.) for r in node_rules])
        payload = bank.emit()
        if nodes:
            with header.open('xb') as fp:
                fp.write(dest.read_bytes())
            rows = [dict(path=p,uid=u,delay=d,life=t) for p,u,d,t in batches]
            with manifest.open('x',encoding='utf8') as fp:
                json.dump(rows,fp,indent=2)
        with out.open('xb') as fp:
            fp.write(payload)
    print(out,len(rules),'effects,',len(batches),'world-space batches')
