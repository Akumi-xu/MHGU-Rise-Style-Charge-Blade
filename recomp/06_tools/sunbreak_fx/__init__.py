"""Sunbreak Switch EFX extraction for weapon-specific GU backends."""
from dataclasses import dataclass
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
DUMP = ROOT / '04_assets/MHRS_dump/0100559011740000/romfs'
for sub in ('06_tools','01_plugins/sharpness_hud','.tools/reasy-8c35b7c/source','.tools/reasy-8c35b7c/python'):
    if str(ROOT/sub) not in sys.path:
        sys.path.insert(0,str(ROOT/sub))
from rise_hud_inputs import read_dump
from file_handlers.efx.format_registry import read_efx
from file_handlers.efx.inspection import document_data
from file_handlers.uvs.uvs_file import UvsFile
from file_handlers.mesh.mesh_file import MeshFile
from .textures import crop, unpack_effect_texture

MESH_VERSION=2109148288

@dataclass
class Scene:
    path: str
    document: dict
    blobs: dict
    sequences: dict

    def layers(self, kind=None):
        for e in self.document['entries']:
            fields={a['type']:a['fields'] for a in e['attributes']}
            if kind is None or kind in fields:
                yield e['name'],fields

    def mesh(self, fields):
        m=MeshFile()
        m.read(self.blobs[fields['TypeMesh']['MeshPath'].lower()+'.'+str(MESH_VERSION)],file_version=MESH_VERSION)
        return m.mesh_buffer

    def patterns(self, fields, decoder):
        uv=fields['UVSequence']
        seq=self.sequences[uv['UVSPath'].lower()+'.7']
        start,count=uv['PatternNo']
        patterns=seq.sequences[uv['SequenceNo'][0]].patterns
        textures={}
        for i in range(start,start+count):
            pat=patterns[i]
            path=seq.textures[pat.texture_index].path.lower()+'.28'
            if path not in textures:
                textures[path]=unpack_effect_texture(self.blobs[path],decoder)
            yield crop(textures[path],pat)

    def timeline(self):
        for name, f in self.layers():
            yield dict(name=name, types=[k for k in f if k.startswith('Type')],
                       **{k:f[k] for k in ('ParentOptions','Spawn','Life','Transform3D','UVSequence','ScaleAnim','RotateAnim','Blink','Distortion','EmitterShape3D','Velocity3D',
                                          'TypeNodeBillboard','TypeLightning3D','TypeBillboard3D') if k in f})


def load(paths, dump=DUMP, *, geometry=True, textures=True):
    """Read highest patch first. Only request referenced paths, without extracting the PAK."""
    paths=list(dict.fromkeys(p.lower() for p in paths))
    if not paths or any(not p.endswith('.efx.2818730') for p in paths):
        raise ValueError('Expected Switch Sunbreak EFX.2818730 paths')
    blobs=read_dump(dump,paths)
    sequences={}
    scenes=[Scene(p,document_data(read_efx(blobs[p],p)),blobs,sequences) for p in paths]
    dependencies=set()
    for scene in scenes:
        for _,a in scene.layers():
            if geometry and 'TypeMesh' in a and a['TypeMesh']['MeshPath']:
                dependencies.add(a['TypeMesh']['MeshPath'].lower()+'.'+str(MESH_VERSION))
            if textures and 'UVSequence' in a and a['UVSequence']['UVSPath']:
                dependencies.add(a['UVSequence']['UVSPath'].lower()+'.7')
    if dependencies:
        blobs.update(read_dump(dump,sorted(dependencies)))
    tex=set()
    for path in sorted(dependencies):
        if not path.endswith('.uvs.7'):continue
        seq=UvsFile()
        seq.read(blobs[path],7)
        sequences[path]=seq
        tex.update(t.path.lower()+'.28' for t in seq.textures if t.path)
    if tex:
        blobs.update(read_dump(dump,sorted(tex)))
    return scenes
