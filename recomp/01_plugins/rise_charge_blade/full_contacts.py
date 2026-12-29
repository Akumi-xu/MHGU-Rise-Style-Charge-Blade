"""Build EX50/51 contacts from the previous local player bank and stock shell."""
from pathlib import Path
import struct
import sys
import zlib


def blade_sizes(src):
    if len(src)!=0x5a8 or struct.unpack_from('<4sII',src)!=(b'HTS\0',0x20131015,17):
        raise ValueError('Expected the v2.0.11 player groups')
    dst=bytearray(src[:152]+bytes(16)+src[152:])
    struct.pack_into('<I',dst,8,19)
    for i in range(17):
        count,off=struct.unpack_from('<II',src,16+i*8)
        if off<152 or off+48*count>len(src):
            raise ValueError('Invalid player HTS')
        struct.pack_into('<I',dst,20+i*8,off+16)
    axe=struct.unpack_from('<I',src,36)[0]
    template=src[axe:axe+48]
    if struct.unpack_from('<3H',template)!=(8,0,3):
        raise ValueError('Expected GU weapon joint 8')
    # RCOL request 910 group 8, then 908/909 group 0. A zero-length
    # capsule on the weapon joint represents the spherical head.
    for index,shapes in enumerate((((100,220,220),(60,60,200)),((55,23,190),)),17):
        struct.pack_into('<II',dst,16+index*8,len(shapes),len(dst))
        for radius,start,end in shapes:
            shape=bytearray(template)
            struct.pack_into('<8f',shape,12,radius,0,0,start,0,0,0,end)
            dst.extend(shape)
    assert len(dst)==0x648
    return dst


def stage(run, player):
    import build_phials as ph
    from build_phials import arc_pack
    run=run.resolve()
    if run.parent!=ph.ROOT/'02_build/latest/runs' or not (run/'.mhgu-task').is_file():
        raise ValueError(run)
    romfs=run/'ship/romfs'
    ver,entries=arc_pack.parse(player)
    assert ver==17 and len(entries)==2
    size,=(e for e in entries if e['name']==r'player\hit\pl_we14_hitsize')
    data=blade_sizes(zlib.decompress(size['blob']))
    size.update(blob=zlib.compress(data,9),dsize=len(data))
    arc_pack.write(romfs/'nativeNX/arc/player/quest/w14.arc',ver,entries)
    ph.build(ph.ROOT/'04_assets/MHGU_romfs/romfs',run/'stock')
    ver,entries=arc_pack.parse(run/'stock'/ph.ARC)
    changes=[e for e in entries if e['name'] in (ph.AREA+'_hitdata',ph.AREA+'_hitsize',ph.ATTACHED+'_hitdata')]
    assert ver==17 and len(changes)==3
    arc_pack.write(romfs/ph.ARC,ver,changes)


if __name__=='__main__':
    stage(Path(sys.argv[1]),Path(sys.argv[2]))
