"""Read native MHGU effects by archive and ordinal. No writes to the ROM or atlas."""
from __future__ import annotations
import hashlib
from pathlib import Path
import sqlite3
from struct import unpack_from, pack_into, pack
import zlib

ROOT = Path(__file__).resolve().parents[2]
ROM = ROOT/'04_assets/MHGU_romfs/romfs'
ATLAS = ROOT/'05_reference/MHGU数据图鉴'
LIB = ATLAS/'原生特效素材库'
STAGE = ROOT/'02_build/latest/ls-vfx12'
LAB = STAGE.with_name(STAGE.name+'-lab')
PEL,EFL,MOD,MRL,TEX,EAN = 0x5a525c16,0x6d5ae854,0x58a15856,0x2749c8a8,0x241f5deb,0x4e397417
KINDS = {MOD:'MOD',MRL:'MRL',TEX:'TEX',EAN:'EAN',EFL:'EFL',PEL:'PEL',
         552441680:'PEP',625150409:'PSL',1875671764:'PEC'}
TYPES = dict(rModel=MOD,rEffectList=EFL,rTexture=TEX,rEffectAnim=EAN)
WEAPONS=dict(zip('w00 w01 w02 w03 w04 w06 w07 w08 w09 w10 w11 w12 w13 w14 com'.split(),
                 '大剑 片手剑 大锤 长枪 重弩 轻弩 太刀 斩斧 铳枪 弓 双刀 狩猎笛 操虫棍 盾斧 共用'.split()))

def ro(path):
    return sqlite3.connect(path.resolve().as_uri()+'?mode=ro',uri=True)

def stock_entry(path, ordinal, stream):
    stream.seek(12+80*ordinal)
    name,kind,n,flags,offset=unpack_from('<64s4I',stream.read(80))
    if name.split(b'\0')[0].decode().replace('\\','/')!=path:
        raise ValueError(f'Member changed at {stream.name} #{ordinal}')
    stream.seek(offset)
    return kind,flags,stream.read(n)

def sha(data):
    return hashlib.sha256(data).hexdigest()

def norm(name):
    return name.replace('\\','/')

def arc_record(data):
    return (0x40000000|len(data),bytes(data))

def bind(path,uid,scale=1.,mask=0xffffffff,material=0xffffffff,joint=-1,offset=(0,0,0),angles=(0,0,0)):
    """A free-standing group-2 request. Keep native sound/state scripts out of the new bank."""
    if not 0<len(path)<64 or not 0<=uid<65535: raise ValueError((path,uid))
    payload=bytearray(160)
    if isinstance(scale,(int,float)): scale=(scale,)*3
    pack_into('<3f',payload,0,*offset)
    pack_into('<3f',payload,16,*angles)
    pack_into('<3f',payload,32,*scale)
    pack_into('<HhIII',payload,48,uid,joint,0x04010001,0,0x60003)
    pack_into('<II',payload,72,mask,material)
    pack_into('<f',payload,88,900.)
    pack_into('<I',payload,96,0xff000000)
    pack_into('<f',payload,104,.5)
    pack_into('<Iff',payload,116,0xff000000,1.,1.)
    pack_into('<If',payload,140,16,0.)
    pack_into('<f',payload,156,1.)
    return bytes([len(path)])+path.encode()+b'\x01\0'+payload

def bank(records):
    return pack('<4sIIII',b'PEL\0',15,0,0,len(records))+b''.join(records)

class Library:
    """Resource IDs refer to a specific member and dependency graph, including MRL textures."""
    def __init__(self,folder=LIB):
        self.db=ro(folder/'effects.sqlite')
        self.files=dict(self.db.execute('select id,path from archive'))
        self.info={i:(f,n,k,name,digest) for i,f,n,k,name,digest in self.db.execute(
            'select id,archive,ordinal,kind,path,sha256 from resource')}
        self.refs={}
        for source,at,target in self.db.execute('select source,offset,target from link order by source,offset'):
            self.refs.setdefault(source,[]).append((at,target))
        self.fx=dict(self.db.execute('select code,resource from effect order by code'))

    def raw(self,i):
        f,n,k,name,digest=self.info[i]
        with (ROM/self.files[f]).open('rb') as stream:
            kind,flags,buf=stock_entry(name,n,stream)
        raw=zlib.decompress(buf)
        if kind!=k or len(raw)!=flags&0x1fffffff or sha(raw)!=digest:
            raise ValueError(f'Stale input {self.files[f]} #{n}')
        return raw

    def closure(self,root):
        pending=[root];seen=set()
        while pending:
            i=pending.pop()
            if i not in seen:
                seen.add(i)
                pending.extend(t for _,t in self.refs.get(i,()))
        return seen

    def lookup(self,name,archive=None):
        if name in self.fx:return self.fx[name]
        result=self.db.execute('''select distinct effect.code,effect.resource from effect
           join origin o on o.code=effect.code join resource r on r.id=o.resource join archive a on a.id=r.archive
           where (r.path=? or substr(r.path,-length(?)-1)='/'||?) and (? is null or a.path=?)''',
           (name,name,name,archive,archive)).fetchall()
        if len(result)!=1:raise ValueError(f'Expected a unique variant for {name}: {result}')
        return result[0][1]

    def renamed(self,i,names):
        buf=bytearray(self.raw(i))
        for at,dest in dict.fromkeys(self.refs.get(i,())):
            if at<0:continue  # MOD → same-path MRL
            old=buf[at:at+64].split(b'\0')[0].decode()
            # The private ARC writer and runtime hash the literal names, including separators.
            key=names[dest].encode()
            if norm(old)!=self.info[dest][3] or len(key)>63 or at+64>len(buf):
                raise ValueError((i,at,old,self.info[dest]))
            buf[at:at+64]=key.ljust(64,b'\0')
        return bytes(buf)

    def private(self,roots,prefix,*,keep=None):
        """Return complete typed ARC entries. Identical names never alias different bytes."""
        if not prefix.startswith('effect/') or '..' in prefix or len(prefix)>38:raise ValueError(prefix)
        ids=set()
        for i in roots:ids.update(self.closure(i))
        groups={}
        for i in ids:
            key=self.info[i][:1]+self.info[i][3:4]
            groups.setdefault(key,[]).append(i)
        names={}
        # Names resolve by path and resource type. Keep MOD/MRL together, even
        # when one half of a pair is binary identical to a different model.
        remap={}
        for (file,name),family in sorted(groups.items()):
            short=name.split('/')[-1]
            rep=tuple(sorted((self.info[i][2],self.info[i][-1]) for i in family))
            unique=remap.setdefault((short,rep),len(remap))
            for i in family:
                names[i]=f'{prefix}/{unique:04x}'
                if keep and i in keep:names[i]=keep[i]
        data={}
        for i in sorted(ids):
            key=(names[i],self.info[i][2])
            resource=arc_record(self.renamed(i,names))
            if data.setdefault(key,resource)!=resource:raise ValueError(f'Divergent dependencies {key}')
        return data,names
