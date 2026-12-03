"""Build the dependency-pruned private GU Shoryu/Slicing/Sakura ARC."""
from pathlib import Path
import struct,zlib,json,hashlib
ROOT=Path(__file__).resolve().parent
SHA=lambda b:hashlib.sha256(b).hexdigest()
UID=0x3f40;SAKURA_UID=0x3f41;PEL_PATH='effect/pel/pl/w07_f40'
GUN_PEL_PATH='effect/pel/pl/w04_f40'
GUN_SHELL_PATH='shell/pl/pl_w04_f40/pl_w04_f40'
def entries(raw):
 assert raw[:6]==b'ARC\0\x11\0';result={}
 for i in range(struct.unpack_from('<H',raw,6)[0]):
  a=12+80*i;name=raw[a:a+64].split(b'\0')[0].decode().replace('\\','/');kind,n,flags,at=struct.unpack_from('<4I',raw,a+64)
  data=zlib.decompress(raw[at:at+n]);assert len(data)==flags&0x1fffffff
  key=(name,kind);assert key not in result;result[key]=(flags,data)
 return result
def pel_groups(raw):
 assert raw[:8]==b'PEL\0\x0f\0\0\0';p=8;groups=[]
 for g in range(3):
  count=struct.unpack_from('<I',raw,p)[0];p+=4;rows=[]
  for _ in range(count):
   a=p;p+=1+raw[p];p+=1+raw[p];payload=p;p+=160;row=raw[a:p]
   rows.append(dict(raw=row,payload=payload-a,uid=struct.unpack_from('<H',row,payload-a+48)[0]))
  groups.append(rows)
 assert p==len(raw);return groups
def pack(data):
 b=bytearray(struct.pack('<4sHHI',b'ARC\0',17,len(data),0))+bytearray(80*len(data))
 for i,((name,kind),(flags,raw))in enumerate(data.items()):
  b.extend(bytes(-len(b)%16));p=len(b);compressed=zlib.compress(raw,9);b.extend(compressed)
  at=12+80*i;n=name.encode();assert len(n)<64;b[at:at+len(n)]=n;struct.pack_into('<4I',b,at+64,kind,len(compressed),flags,p)
 return bytes(b)
def build():
 from reference_assets import test13_effect_payload
 from effect_resource_graph import slice_shell,dependency_closure
 previous=test13_effect_payload();catalog=entries(previous);native_order=list(catalog);native=set(catalog)
 pel_flags,original_pel=catalog['effect/pel/pl/w04_000',0x5a525c16]
 slicing=next(row for row in pel_groups(original_pel)[2]if row['uid']==30)
 private_pel=original_pel[:8]+struct.pack('<III',0,0,1)+slicing['raw']
 assert [len(g)for g in pel_groups(private_pel)]==[0,0,1]
 shell_flags,native_shell=catalog['shell/pl/pl_w04_000/pl_w04_000',0x4aa69872]
 private_shell=slice_shell(native_shell,GUN_PEL_PATH)
 catalog[GUN_PEL_PATH,0x5a525c16]=((pel_flags&0xe0000000)|len(private_pel),private_pel)
 catalog[GUN_SHELL_PATH,0x4aa69872]=((shell_flags&0xe0000000)|len(private_shell),private_shell)
 roots=[(PEL_PATH,0x5a525c16),(GUN_PEL_PATH,0x5a525c16),(GUN_SHELL_PATH,0x4aa69872)]
 selected,edges,external=dependency_closure(catalog,roots,pel_groups)
 assert not external,('dependency absent from authoritative TEST13 catalog',external)
 # Preserve the working native archive's relative load order. Resource
 # jobs can run asynchronously while ARC members are being registered.
 # Private parent resources follow their retained native dependencies.
 ordered={key:catalog[key]for key in native_order if key in selected}
 for key in [(GUN_PEL_PATH,0x5a525c16),(GUN_SHELL_PATH,0x4aa69872)]:ordered[key]=catalog[key]
 assert set(ordered)==selected
 assert ('effect/pel/pl/w04_000',0x5a525c16)not in ordered
 assert ('shell/pl/pl_w04_000/pl_w04_000',0x4aa69872)not in ordered
 payload=pack(ordered);rt=ROOT/'runtime'
 (rt/'f40_effect_resources.arcbin').write_bytes(payload)
 (rt/'f40_effect_assets.S').write_text('.section .rodata.f40_effects,"a"\n.balign 16\n.global f40_effect_arc\n.hidden f40_effect_arc\nf40_effect_arc:\n.incbin "'+str(rt/'f40_effect_resources.arcbin')+'"\n.section .note.GNU-stack,"",%progbits\n')
 (rt/'f40_effect_assets.h').write_text('#pragma once\nextern const unsigned char f40_effect_arc[];\n#define F40_EFFECT_ARC_SIZE '+str(len(payload))+'u\n#define F40_EFFECT_GOLD_UID 0x3f40u\n#define F40_EFFECT_SAKURA_UID 0x3f41u\n#define F40_EFFECT_PEL_PATH "'+PEL_PATH+'"\n#define F40_EFFECT_GUN_PEL_PATH "'+GUN_PEL_PATH+'"\n#define F40_EFFECT_GUN_SHELL_PATH "'+GUN_SHELL_PATH+'"\n')
 out=dict(status='GU_native_effect_dependency_payload_built',ARC_sha256=SHA(payload),ARC_bytes=len(payload),typed_resources=len(ordered),
  baseline_ARC_sha256=SHA(previous),baseline_ARC_bytes=len(previous),baseline_typed_resources=len(native),
  removed_native_entries=len(native-selected),retained_native_entries=len(native&selected),private_new_entries=2,
  compressed_reduction_percent=round(100*(1-len(payload)/len(previous)),3),
  gold_source_PEL='effect/pel/pl/w01_800',gold_source_uid=833,private_uid=UID,
  sakura_source_PEL='effect/pel/pl/w07_800',sakura_source_uid=802,sakura_private_uid=SAKURA_UID,sakura_source_effect='effect/cm/cm121_070',
  gold_PSL_bank=2,source_PSL_bank=5,private_PEL=PEL_PATH,private_gun_PEL=GUN_PEL_PATH,private_gun_shell=GUN_SHELL_PATH,
  slicing_source_UID=30,slicing_variant=77,source_records_unchanged=True,native_relative_load_order_preserved=True,private_native_load_flags_preserved=True,external_dependencies=[],
  resources=[dict(path=n,type=hex(t),size=len(d),sha256=SHA(d))for(n,t),(flags,d)in ordered.items()],
  roots=[dict(path=n,type=hex(t))for n,t in roots],
  dependency_edges=[dict(path=n,type=hex(t),references=[dict(path=a,type=hex(b))for a,b in sorted(edges[n,t])])for n,t in sorted(edges)],
  removed_resources=[dict(path=n,type=hex(t))for n,t in sorted(native-selected)],
  native_runtime_verified=False,hardware_rendering_verified=False)
 (ROOT/'build/effect_assets.json').write_text(json.dumps(out,indent=2));print({k:v for k,v in out.items()if k not in ['resources','dependency_edges','removed_resources']});return out
if __name__=='__main__':build()
