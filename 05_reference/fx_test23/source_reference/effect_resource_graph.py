"""Typed effect dependency closure and conservative XFS16 shell slicing.

Paths are keyed together with their native resource type. The shell keeps
the original array length and variant77 data; its unused entries become null.
"""
import copy, re, struct, zlib

def resource_type(name):return (~zlib.crc32(name.encode()))&0x7fffffff

class XFS16:
 FMT={3:'B',4:'B',5:'H',6:'I',7:'Q',8:'b',9:'h',10:'i',11:'q',12:'f',13:'d',
  15:'4B',16:'2i',17:'2i',18:'4i',19:'16f',20:'4f',21:'4f',22:'4f',34:'2f',35:'3f',36:'4f'}
 def __init__(self,data):
  self.data=bytes(data);self.nodes=[]
  magic,major,minor,self.capacity,count,start=struct.unpack_from('<4sHHQII',data)
  assert(magic,major,minor)==(b'XFS\0',16,1)
  self.pos=24;offsets=self.take(str(count)+'I');self.layouts=[]
  for off in offsets:
   self.pos=24+off;class_hash,n=self.take('II');fields=[]
   for _ in range(n):
    name,kind,flags,size=self.take('IBBH');self.pos+=32
    fields.append(dict(name=self.string(24+name),type=kind,flags=flags,size=size))
   self.layouts.append(dict(hash=f'{class_hash:08x}',fields=fields))
  self.root_offset=24+start;self.pos=self.root_offset;self.root=self.object()
  assert self.pos==len(data),(self.pos,len(data))
 def take(self,fmt):
  size=struct.calcsize('<'+fmt);assert 0<=self.pos<=len(self.data)-size
  result=struct.unpack_from('<'+fmt,self.data,self.pos);self.pos+=size;return result
 def string(self,at=None):
  at=self.pos if at is None else at;end=self.data.index(b'\0',at)
  result=self.data[at:end].decode('shift_jis')
  if at==self.pos:self.pos=end+1
  return result
 def object(self):
  at=self.pos;meta,=self.take('I');self.nodes.append((at,meta))
  if not meta&1:
   # GU82FE1C uses layout index 0x7fff as null. Zero instead aliases
   # identity0 (the root object), which is unsafe inside a shell array.
   assert meta==0xfffe,'non-null XFS object aliases require explicit handling'
   return None
  assert meta>>16<self.capacity
  layout=self.layouts[(meta>>1)&0x7fff];size_at=self.pos;size,=self.take('I')
  node=dict(_class_hash=layout['hash'],_offset=at)
  for f in layout['fields']:
   count,=self.take('I');values=[self.value(f['type'])for _ in range(count)]
   node[f['name']]=values[0]if count==1 else values
  assert self.pos==size_at+size
  return node
 def value(self,kind):
  if kind in [1,2]:return self.object()
  if kind in [14,32]:return self.string()
  if kind==128:
   assert self.take('B')==(2,)
   return dict(type=self.string(),path=self.string())
  values=self.take(self.FMT[kind]);return values[0]if len(values)==1 else list(values)
 def encode(self,root):
  count=0
  def value(kind,item):
   if kind in [1,2]:return node(item)
   if kind in [14,32]:return item.encode('shift_jis')+b'\0'
   if kind==128:return b'\2'+item['type'].encode()+b'\0'+item['path'].encode()+b'\0'
   return struct.pack('<'+self.FMT[kind],*(item if isinstance(item,list)else[item]))
  def node(item):
   nonlocal count
   if item is None:return struct.pack('<I',0xfffe)
   index=next(i for i,x in enumerate(self.layouts)if x['hash']==item['_class_hash'])
   identity=count;count+=1;payload=bytearray()
   for f in self.layouts[index]['fields']:
    vals=item[f['name']]
    vals=vals if f['flags']&0x20 else[vals]
    payload+=struct.pack('<I',len(vals))+b''.join(value(f['type'],v)for v in vals)
   return struct.pack('<II',(identity<<16)|(index<<1)|1,len(payload)+4)+payload
  body=node(root);result=bytearray(self.data[:self.root_offset])+body
  struct.pack_into('<Q',result,8,count)
  parsed=XFS16(result)
  assert strip_meta(parsed.root)==strip_meta(root)
  assert[meta>>16 for _,meta in parsed.nodes if meta&1]==list(range(count))
  return bytes(result)

def strip_meta(value):
 if isinstance(value,dict):return{k:strip_meta(v)for k,v in value.items()if not k.startswith('_')}
 if isinstance(value,list):return[strip_meta(x)for x in value]
 return value

def slice_shell(data,pel_path):
 x=XFS16(data)
 assert x.encode(x.root)==data,'serializer must preserve unmodified native shell byte-for-byte'
 r=copy.deepcopy(x.root);array=r['ShellInfoList']['mpArray'];assert len(array)>77
 variant=copy.deepcopy(array[77]);r['ShellInfoList']['mpArray']=[variant if i==77 else None for i in range(len(array))]
 null=dict(type='null',path='')
 r['EffectLists']=[dict(type='rProofEffectList',path=pel_path.replace('/','\\'))]+[null.copy()for _ in r['EffectLists'][1:]]
 r['PelTiedSeList']=[r['PelTiedSeList'][0]]+[null.copy()for _ in r['PelTiedSeList'][1:]]
 # Retain hit tables/common parameters as native bytes. This private shell
 # supplies FX scale/FUP/SE only; weapon damage still uses the LS hit tables.
 return x.encode(r)

def typed_refs(data):
 if data[:8]!=b'XFS\0\x10\0\1\0':return []
 result=[]
 def walk(v):
  if isinstance(v,dict):
   if set(v)=={'type','path'}:
    if v['type']!='null'and v['path']:result.append((v['path'].replace('\\','/'),resource_type(v['type'])))
   else:
    for value in v.values():walk(value)
  elif isinstance(v,list):
   for value in v:walk(value)
 walk(XFS16(data).root);return result

def dependencies(key,catalog,pel_groups):
 data=catalog[key][1];typed=typed_refs(data)
 if data[:8]==b'XFS\0\x10\0\1\0':return set(typed)
 if data[:4]==b'PEL\0':
  refs=set()
  for group in pel_groups(data):
   for row in group:
    n=row['raw'][0];name=row['raw'][1:1+n].decode().replace('\\','/').rstrip('\0')
    if name:refs.add((name,0x6d5ae854))
  return refs
 refs=set()
 # Native material/model/effect files also refer to same-path resources of
 # different types. Keep every matching typed entry, never one path-only map.
 lower=data.lower()
 for candidate in catalog:
  path=candidate[0]
  for token in [path.replace('/','\\').encode(),path.encode()]:
   if token.lower()+b'\0'in lower:refs.add(candidate);break
 return refs

def dependency_closure(catalog,roots,pel_groups):
 selected=set();edges={};external=set();pending=list(roots)
 while pending:
  key=pending.pop()
  if key in selected:continue
  assert key in catalog,key
  selected.add(key);refs=dependencies(key,catalog,pel_groups);edges[key]=refs
  for ref in refs:
   if ref in catalog:pending.append(ref)
   else:external.add(ref)
 return selected,edges,external
