"""Prepare native playback data in a new, marked work directory only."""
import argparse
from pathlib import Path
import struct
import sys
from build_counter_bursts import ROOT,EFFECT
from build_pin_fx import PIN_EFX,source_epv_rows
from build_sunbreak_fx import colors
from re_efx.assets import prepare
from sunbreak_fx.detail import color_binding

def prepare_cb(run):
    run=run.resolve(strict=True)
    if run.parent!=ROOT/'02_build/latest/runs' or Path((run/'.mhgu-task').read_text('utf-8-sig').splitlines()[1])!=run:
        raise ValueError('Use a project work.ps1 task')
    folder=run/'efx'
    files={'charge.efx.2818730': PIN_EFX.replace('20_0051','40_0002'),
           'flash.efx.2818730': EFFECT.replace('9102','9130'),
           'pin.efx.2818730': PIN_EFX,
           'guard.efx.2818730': EFFECT,
           'tether.efx.2818730': EFFECT.replace('9102','9100'),
           'burst.efx.2818730': PIN_EFX.replace('20_0051','20_0020'),
           'element.efx.2818730': PIN_EFX.replace('20_0051','20_0050')}
    charge,flash,pin,guard,tether,burst,element=prepare(folder,files)
    if charge.document['groups'][0]['name']!='カウンターチャージ':
        raise ValueError('Expected counter charge, not shield buff')
    kinds=('TypeLightning3D','TypeBillboard3D','TypeMesh')
    def linked(t):return next(a for _,a in pin.layers(t) if t+'Expression' in a)
    bindings=[color_binding(pin,linked(t),t+'Expression','color1' if t=='TypeMesh' else 'color') for t in kinds]
    if bindings!=['Color','Color0','Color']:raise ValueError(bindings)
    # Preserve the two exposed parameter keys. Native code reads the links
    # in each expression record, including the one in the child EFX.
    keys=[linked(t)[t+'Expression']['expressions']['expressions'][0]['parameters'][0]['parameterNameHash'] for t in kinds[:2]]
    with (folder/'pin.epvcolors').open('xb') as f:
        f.write(struct.pack('<2I',*keys))
        for profile in colors():
            for rgba in profile:f.write(bytes(rgba))
    # GU exposes fire, water, thunder, dragon, ice in that order. The last
    # two slots in the provider are ice and dragon. Resolve each by name.
    groups=[g['name'] for g in element.document['groups']]
    params=source_epv_rows()
    with (folder/'burst.epvcolors').open('xb') as f:
        for eid,group in ((510,None),(511,'火'),(512,'水'),(513,'雷'),(515,'龍'),(514,'氷')):
            source=element if group else burst
            entry,=(e for e in params.values() if e.get('ID')==eid and
                    e.get('v0')==[source.path.removesuffix('.2818730')])
            color,=(params[k]['Color'] for k in entry['ExternParameters'] if params[k]['Name']=='Color')
            index=groups.index('強属性'+group) if group else 0xffffffff
            f.write(struct.pack('<I4B',index,*(color[k] for k in 'rgba')))
        # The dry-land player has no water-surface pass. This emitter
        # shares the fire group but has its own material and velocity.
        surface,=(i for i,(name,_) in enumerate(element.layers()) if name=='属性_火_水面用')
        f.write(struct.pack('<I',surface))
    print('EFX dependencies ready in',folder)

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('run',type=Path)
    prepare_cb(p.parse_args().run)
