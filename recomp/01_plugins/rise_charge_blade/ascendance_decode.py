"""Local-only 2ad91002 donor reader. Index records by original byte spans.

This revision uses nested, length-delimited actions. The Sunbreak EFX IDs
and the serialized layout of a Wilds attribute are not interchangeable.
No game file is written. All intermediate .NET outputs stay in the run.
"""
from pathlib import Path
import csv
import json
import os
import re
import shutil
import struct
import subprocess
import sys

HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[1]
MOD=ROOT/'05_reference/参考MOD/Ascendance-Backport-2ad91002'
STM=MOD/'natives/STM'
SOURCE=STM/'Art/VFX/EffectEditor/Weapon/it09'
EPV=STM/'Art/VFX/EffectProvider/Weapon/it09'
LUA=MOD/'reframework/autorun/ascendance'
MOT=STM/'Motion/Player/Weapon/Wp09/wpEX09_00/wpEX09_00.motlist.992'
REQUESTS={0:500,1:507,10:540,20:560,30:561}
TIMES={50:((10,40,5),(20,65,66),(30,90,41)),
       51:((10,0,5),(20,4,66),(30,20,41)),
       60:((0,34,77),(10,106,6)),70:((10,50,6),),
       72:((1,0,39),),73:((1,0,31),)}
JOINTS={500:'Blade',507:'Blade',540:'Emblem',560:'VFX_Attack',561:'VFX_Attack'}
EFX=(500,504,505,506,507,540,560,561,562)
EDITOR=STM/'Art/VFX/EffectEditor'
# 700/701/710 are private keys, separate from weapon EPV request ids.
ARMS={700:'BOOSTING',701:'BOOST_REINFORCE',710:'BOOST_TRIGGER'}
FILES={**{n:SOURCE/f'11_it09_{n}.efx.5571972' for n in EFX},
       **{n:EDITOR/'Player/pl_cm/pl_gauntlet'/f'11_pl_gauntlet_{n-700:03d}.efx.5571972' for n in ARMS}}
ARM_COLORS={1985102407:4278201343,2849416548:4294901760}

def check_run(run):
    run=run.resolve(strict=True)
    mark=(run/'.mhgu-task').read_text('utf-8-sig').splitlines()
    if (run.parent!=ROOT/'02_build/latest/runs' or mark[:2]!=['mhgu-run-v1',str(run)] or
        (run/'efx').resolve()!=run/'efx'):
        raise ValueError('Expected a marked local task')
    return run

def tracks36(mot,ids=None):
    """EffectId keys for selected Wp09 EX motions. Numeric CLIP tracks use other layouts."""
    if ids is None:ids=TIMES
    d=mot.read_bytes()
    offsets=sorted({k.start()-4 for k in re.finditer(b'mot ',d)if k.start()>4})
    for j,b in enumerate(offsets):
        end=offsets[j+1] if j+1<len(offsets)else len(d)
        ns=re.search(rb'(?:w\0p\0(?:E\0X\0)?0\x009\x00_\x000\x000\x00_\x00)(?:[0-9]\0){3}',d[b:end])
        if not ns:continue
        mid=int(ns[0].decode('utf-16le')[-3:])
        if mid not in ids:continue
        for ci,m in enumerate(re.finditer(b'CLIPU\0\0\0',d[b:end])):
            o=b+m.start();table=struct.unpack_from('<14Q',d,o+40)
            for i in range(struct.unpack_from('<I',d,o+16)[0]):
                rec=b+table[1]+56*i
                key=b+table[10]+struct.unpack_from('<Q',d,rec+16)[0]
                field=d[key:key+64].split(b'\0')[0].decode(errors='replace')
                if field!='EffectId':continue
                first,n=struct.unpack_from('<QH',d,rec+32)
                for k in range(first,first+n):
                    at=b+table[5]+16*k
                    if at+16>end:raise ValueError(('EffectId outside motion',mid,ci,i,k))
                    t,flags,offset=struct.unpack_from('<fII',d,at)
                    p=b+table[11]+2*offset
                    e=next((x for x in range(p,min(p+256,end-1),2)if d[x:x+2]==b'\0\0'),None)
                    if e is None:raise ValueError(('Invalid EffectId string',mid,ci,i,k))
                    v=d[p:e].decode('utf-16le')
                    yield mid,ci,i,field,t,flags,v,at



def bracer_tracks(text):
    # Verify the actual track times alongside the private observer table.
    # Exclude entries whose motions were never imported into Lingguang.
    src=(HERE/'ascendance_scene.inc').read_text('utf8').split('asc_arm_clip[]={',1)[1].split('};',1)[0]
    observed={}
    for values in re.findall(r'\{([0-9,.-]+)\}',src):
        m,start,stop,first,last,scale=map(int,values.split(','))
        observed[m]=(start,stop,[(t,scale) for t in (first,last)if t>=0])
    if set(observed)!={40,41,44,49,50,51,60,70,71,72,73}:raise ValueError('EX bracer table')
    found={}
    for match in re.finditer(r'\n    \[(\d+)\] = \{\n      name = "(wpEX[^"]+)"',text):
        m=int(match[1])
        if m not in observed:continue
        segment=text[match.start():text.index('\n    },',match.end())]
        arm=segment[segment.index('      bracer_fx_range = {'):]
        a,b=re.search(r'from = ([\d.]+),\s+to = ([\d.]+),\s+id = "PL_GAUNTLET_BOOST_REINFORCE"',arm).groups()
        if 'keep = true' not in arm or ('option = "OptionA"'in arm)!=(m==44):
            raise ValueError(('EX range changed',m))
        fires=[]
        for t in re.finditer(r'at = ([\d.]+),\s+id = "PL_GAUNTLET_BOOST_TRIGGER"',arm):
            row=arm[t.end():arm.index('\n        },',t.end())]
            rotation='rotate = {0.0, -45.0, 0.0}' if m==41 and float(t[1])==120 else 'rotate = {0.0, 0.0, 0.0}'
            if not all(s in row for s in ('parent = "WEAPON"','joint = "root"','when = {26}','option = nil',
                                          'offset = {0.0, 0.0, 0.0}',rotation)):
                raise ValueError(('EX trigger parent',m))
            fires.append((float(t[1]),float(re.search(r'scale = ([\d.]+)',row)[1])*100))
        if 'when = {26}' not in arm.split('\n        },',1)[0]:raise ValueError(('EX boost condition',m))
        found[m]=(float(a),float(b),fires)
    if found!=observed:raise ValueError(('Original bracer tracks changed',found,observed))
    return found

def sources():
    table={m:[] for m in TIMES}
    for m,_,_,key,t,flags,e,path in tracks36(MOT,set(TIMES)):
        if key=='EffectId' and e.startswith('50-'):
            table[m].append((int(e[3:]),int(t),flags>>9))
    for m,t in TIMES.items():
        if tuple(table[m])!=t: raise ValueError(('New motion event table',m,table[m]))
    data=(EPV/'EPVR_it09.pfb.18').read_bytes()
    for key,n in REQUESTS.items():
        p=data.rfind(f'Art/VFX/EffectEditor/Weapon/it09/11_it09_{n}.efx'.encode('utf-16le'))
        # This layer is category 50 in the MOT clip. The provider's internal
        # category for this set is 31. Check the request and its actual socket.
        if p<0 or struct.unpack_from('<4I',data,p+136)!=(31,0,0,key) or wstr(data,p+172)[0]!=JOINTS[n]:
            raise ValueError(('Weapon provider changed',key,n))
    shell=(EPV/'EPVR_it09_dischargeshell.pfb.18').read_bytes()
    target=(STM/'GameDesign/Player/ActionData/Wp09/Shell/EffectParam/Wp09_BoostSuperDischargeMain_EffectParam.user.3').read_bytes()
    if not ('11_it09_562'.encode('utf-16le') in shell[9668:10064] and
            struct.unpack_from('<I',shell,10064)[0]==756348031 and
            struct.unpack_from('<II',shell,10104)==(2,1456767161) and
            all(struct.pack('<I',n) in target for n in (756348031,1456767161))):
        raise ValueError('Main shell not matched')
    text=(LUA/'data/wp09.lua').read_text('utf8')
    for key,n,external in [('BEAM',505,'BinRate'),('LV_UP',506,'SpawnRate')]:
        block=text.split('ADD_BOOST_SWORD_ENHANCE_'+key+' = {',1)[1][:320]
        if f'11_it09_{n}.efx' not in block or 'joint = ""' not in block or external not in block:
            raise ValueError((key,block))
    logic=(LUA/'wp09_sword.lua').read_text('utf8')
    if any(t not in logic for t in ('"ADD_BOOST_SWORD_ENHANCE_LV_UP", true','bins == 5 and 1.0 or bins >= 3 and 0.5','kit.in_window(flags, "ActionFlag1"')):
        raise ValueError('Unrecognized charge driver')
    bracer_tracks(text)
    common=(LUA/'data/common.lua').read_text('utf8')
    if 'kit.BOOSTED = 26' not in (LUA/'kit.lua').read_text('utf8') or 'continue_frames = 2,' not in common:
        raise ValueError('Unexpected Boost filters')
    for n,mode in ARMS.items():
        fp=FILES[n]
        block=common.split('PL_GAUNTLET_'+mode+' = {',1)[1].split('PL_GAUNTLET_',1)[0]
        if fp.name.split('.557')[0] not in block or not all('color = '+str(c) in block for c in ARM_COLORS.values()):
            raise ValueError(('Unrecognized bracer provider',fp.name))
        data=fp.read_bytes()
        names=parse36(data)[0][0]
        off=48+struct.unpack_from('<I',data,12)[0]
        keys={name:struct.unpack_from('<III',data,off+4+24*i) for i,name in enumerate(names)}
        if keys['ColorA']!=(1985102407,1,4278201343) or keys['ColorB']!=(2849416548,1,4294901760):
            raise ValueError(('Bracer colors changed',keys))
        if n==701 and (keys['OptionA']!=(281053371,3,0) or keys['OptionB']!=(1580374031,0,0) or
                       keys['IsGuard']!=(78116938,3,0)):
            raise ValueError(('Bracer conditions changed',keys))
    return table

def zstr(b,n):
    i=b.index(0,n);return b[n:i].decode(),i+1
def wstr(b,n):
    i=n
    while b[i:i+2]!=b'\0\0'and i<len(b):i+=2
    return b[n:i].decode('utf16'),i+2
def parse36(d,base=0):
    b=d[base:]
    magic,dim,ne,ls,na,nf,np_,ng,grsize,nb,nr,nc=struct.unpack_from('<4s11i',b);assert magic==b'efxr';p=48
    names=[]
    for i,n in enumerate((np_,nb,na,nf,ne,ng)):
        v=[]
        for k in range(n):
            s,p=zstr(b,p)
            if i<2:s,p=wstr(b,p)
            v.append(s)
        names.append(v)
    assert p==48+ls and not nf and not nc,(p,48+ls,nf,nc)
    p+=np_*24+nb*8+nr*2
    rows=[]
    for actions in [True,False]:
        for idx,name in enumerate(names[2 if actions else 4]):
            n=12 if actions else 16
            count=struct.unpack_from('<i',b,p+n-4)[0]
            assert 0<=count<100,(name,count,p,base,b[p:p+20])
            p+=n; attrs=[]
            for _ in range(count):
                id,size,seq=struct.unpack_from('<3i',b,p)
                assert 0<=id<=512 and 4<=size<=len(b)-p-8,(id,size,seq,p,name,base)
                attrs.append((id,size-4,p+12+base,seq))
                p+=8+size
            rows.append([name,idx,actions,attrs])
    return names,rows,base+p

def decode(run):
    run=check_run(run)
    sources()
    out=run/'asc-it09'
    out.mkdir()
    rows=[]
    for n,f in FILES.items():
        b=f.read_bytes()
        source=f.relative_to(EDITOR).as_posix()
        pending=[0]
        for base in pending:
            ns,records,end=parse36(b,base)
            for name,i,action,attrs in records:
                for k,l,p,s in attrs:
                    rows.append([source,base,int(action),i,name,k,l,p,s])
                    if k==158:
                        child=b.index(b'efxr',p,p+l)
                        if child in pending or parse36(b,child)[2]>p+l:
                            raise ValueError(('Nested range',n,p,l))
                        pending.append(child)
    with (out/'efxrows.tsv').open('x',encoding='utf-8',newline='') as file:
        csv.writer(file,delimiter='\t',lineterminator='\n').writerows(rows)
    build=out/'decoder'
    shutil.copytree(HERE/'ascendance',build,ignore=shutil.ignore_patterns('bin','obj'))
    tools=ROOT/'.tools/re-engine'
    dot=tools/'dotnet-10.0.404/dotnet.exe'
    packages=tools/'nuget'
    env=dict(os.environ,DOTNET_ROOT=str(dot.parent),DOTNET_CLI_HOME=str(out),
        DOTNET_SKIP_FIRST_TIME_EXPERIENCE='1',DOTNET_CLI_TELEMETRY_OPTOUT='1',DOTNET_NOLOGO='1',
        DOTNET_CLI_WORKLOAD_UPDATE_NOTIFY_DISABLE='true',NUGET_PACKAGES=str(packages))
    subprocess.run([dot,'build',build/'ReadIt09.csproj','-c','Release','--source',packages,
        '-p:ReTools='+str(tools),'-v:q','--disable-build-servers'],env=env,cwd=build,check=True)
    subprocess.run([dot,build/'bin/Release/net10.0/ReadIt09.dll',EDITOR,out],env=env,cwd=out,check=True)
    return read_decoded(out)

def read_decoded(out):
    result={}
    lookup={p.relative_to(EDITOR).as_posix():n for n,p in FILES.items()}
    with (out/'attributes.jsonl').open(encoding='utf-8') as props, (out/'efxrows.tsv').open(encoding='utf-8',newline='') as items:
        for row,line in zip(csv.reader(items,delimiter='\t'),props,strict=True):
            f,base,act,i,name,k,l,p,s=row
            a=json.loads(line)
            n=lookup[f]
            if a['pos']!=int(p) or a['key']!=f:
                raise ValueError(('Mismatched offsets',n,name))
            entry=result.setdefault((n,int(base),int(act),int(i)),dict(name=name,raw={}))
            entry[a['typeName']]=a['obj']
            entry['raw'][a['typeName']]=(int(p),int(l))
    return result

if __name__=='__main__':
    print('Ascendance records',len(decode(Path(sys.argv[1]))))
