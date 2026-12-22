"""Build the read-only GU effects catalogue from the local ROM and atlas.sqlite."""
from collections import defaultdict
from contextlib import closing
from evidence import add_calls
from fields import TABLES, add_fields
import json
import os
from pathlib import Path
import re
import sqlite3
from struct import unpack_from
import zlib
from native_fx import ATLAS, LIB, ROM, EFL, MOD, MRL, TEX, PEL, TYPES, WEAPONS, norm, ro, sha, stock_entry

SCHEMA="""
create table archive(id integer primary key,path text unique,subject text,category text);
create table resource(id integer primary key,archive integer references archive,ordinal integer,kind integer,path text,
 size integer,compressed integer,sha256 text,unique (archive,ordinal));
create table link(source integer references resource,offset integer,target integer references resource,slot integer);
create table effect(code text primary key,resource integer references resource,identity_sha256 text unique,fps real,
 layers integer,joints integer,move_type integer,dependencies integer,bytes integer);
create table origin(code text references effect,resource integer primary key references resource);
create table binding(bank integer references resource,group_no integer,slot integer,uid integer,offset integer,joint integer,
 mask integer,material integer,sx real,sy real,sz real,target_class text,path text,script text,code text references effect);
create table art(id integer primary key,name text,aliases text,weapon text,action_group integer,action_no integer);
create table cue(art integer references art,report_row integer,sample text,bank text,group_no integer,uid integer,
 code text references effect,primary key(art,report_row,bank,group_no,uid));
create table layer(code text references effect,slot integer,emitter integer,primitive integer,aux integer,
 kind integer,aux_kind integer,group_mask integer,material_mask integer,primary key(code,slot)) without rowid;
create table sequence(owner text,source text,slot integer,channel integer,selector integer,uid integer,
 bank text,code text references effect,observed integer);
create table sound(bank text,group_no integer,uid integer,request_id integer,event_type integer,loop_frame integer,source integer);
create table metadata(key text primary key,value text);
"""
def classify(path,monsters):
    if '/enemy/' in path:
        monster=monsters.get(path)
        return ((' · '.join(str(x) for x in monster if x) if monster else Path(path).stem),'怪物')
    if '/stage/' in path or '/ev/' in path:return (Path(path).stem,'场景与演出')
    w=Path(path).stem
    if w in WEAPONS:return (WEAPONS[w],'猎人' if w!='com' else '共用')
    if '/npc/' in path or '/village/' in path:return (w,'村庄与 NPC')
    if '/otomo/' in path or w=='w15':return (w,'猎猫与随从')
    if '/shell/' in path:return (w,'飞行物')
    if w in ('wbc','quest','resident'):return (w,'共用')
    return w,'其他'

def build(source,dest):
    db=dest
    db.executescript('pragma foreign_keys=on;pragma journal_mode=memory;'+SCHEMA)
    monsters={a:(b,c) for a,b,c in source.execute('select gu_archive,name_cn,name_en from atlas_monsters')}
    rows=list(source.execute("""select m.file_id,f.path,m.ordinal,m.type_id,m.path,m.size,m.compressed_size
      from members m join files f on m.file_id=f.id
      where m.path glob 'effect/*' or m.type_id=? order by m.file_id,m.ordinal""",(PEL,)))
    files={r[0]:r[1] for r in rows}
    db.executemany('insert into archive values(?,?,?,?)',[(i,path,*classify(path,monsters))for i,path in files.items()])
    ids={};names={};cached={};payloads={};info={};last=None
    for i,(f,path,n,kind,name,size,length) in enumerate(rows,1):
        if f!=last:
            if last is not None:stream.close()
            stream=(ROM/path).open('rb')
            if stream.read(6)!=b'ARC\0\x11\0':raise ValueError(path)
            last=f
        k,flags,buf=stock_entry(name,n,stream)
        if k!=kind or (flags&0x1fffffff)!=size or len(buf)!=length:raise ValueError((f,n,path))
        sig=sha(buf)
        if sig not in cached:
            data=zlib.decompress(buf)
            if len(data)!=size:raise ValueError((path,name))
            cached[sig]=sha(data)
            if kind in (EFL,MRL,PEL):payloads[cached[sig]]=data
        digest=cached[sig]
        info[i]=(f,n,kind,name,size,digest)
        ids[f,n]=i
        if (f,kind,name) in names:raise ValueError((f,kind,name))
        names[f,kind,name]=i
        db.execute('insert into resource values(?,?,?,?,?,?,?,?)',(i,f,n,kind,name,size,length,digest))
    stream.close()
    print(len(ids),'members',len(cached),'compressed inputs',len(files),'archives',flush=True)
    links=defaultdict(list)
    def connect(i,at,target,slot):
        if info[i][0]!=info[target][0]:raise ValueError((i,target))
        if at>=0:
            buf=payloads[info[i][-1]]
            if norm(buf[at:at+64].split(b'\0')[0].decode())!=info[target][3]:raise ValueError((i,at,target))
        links[i].append((at,target,slot))
    for f,n,slot,at,typ,path in source.execute('select * from effect_list_refs'):
        connect(ids[f,n],at,names[f,TYPES[typ],norm(path)],slot)
    for i,(f,n,k,path,*_) in info.items():
        if k==MOD:connect(i,-1,names[f,MRL,path],-1)
    for f,n,slot,at,path in source.execute("select * from material_textures where texture_path glob 'effect/*'"):
        if (f,n) in ids:connect(ids[f,n],at,names[f,TEX,path],slot)
    db.executemany('insert into link values(?,?,?,?)',[(i,*row)for i in links for row in links[i]])
    def closure(root):
        pending=[root];seen=set()
        while pending:
            i=pending.pop()
            if i not in seen:
                seen.add(i)
                pending.extend(t for _,t,_ in links[i])
        return seen
    headers={(f,n):(fps,layers,joints,movement) for f,n,fps,layers,joints,movement in source.execute(
        'select file_id,ordinal,base_fps,list_count,joint_count,move_type from effect_list_headers')}
    family=defaultdict(list)
    for (f,n),head in headers.items():
        i=ids[f,n]
        # Include paths and typed dependencies, not just the EFL descriptor.
        descriptor=sorted((info[k][2],info[k][3],info[k][5])for k in closure(i))
        family[info[i][3],sha(json.dumps(descriptor,separators=(',',':')).encode())].append(i)
    ordered=sorted(family)
    codes={};roots={}
    for idx,(path,digest) in enumerate(ordered,1):
        instances=family[path,digest]
        i=min(instances,key=lambda v:('/player/quest/' not in files[info[v][0]],v))
        f,n=info[i][:2];depend=closure(i)
        code='G%04d'%idx
        db.execute('insert into effect values(?,?,?,?,?,?,?,?,?)',
                   (code,i,digest,*headers[f,n],len(depend)-1,sum(info[k][4]for k in depend)))
        roots[f,n]=code
        for v in instances:
            codes[v]=code
            db.execute('insert into origin values(?,?)',(code,v))
    print('EFL paths',len({k[0] for k in family}),'with dependency variants',len(family),flush=True)
    db.executemany('insert into layer values(?,?,?,?,?,?,?,?,?)',
         ((roots[f,n],slot,em,pr,aux,k,ak,g,m) for f,n,slot,em,pr,aux,k,ak,g,m in source.execute("""
          select file_id,ordinal,slot,emitter_offset,primitive_offset,aux_offset,primitive_kind,aux_kind,group_mask,material_mask
          from effect_list_slots join effect_list_emitter_masks using(file_id,ordinal,slot)""")if(f,n)in roots))
    spec=defaultdict(set)
    for f,n,g,slot,uid,at,joint,kind,path,script in source.execute("""
        select b.file_id,b.ordinal,b.group_no,b.slot,b.uid,b.record_offset,j.joint_s16,p.target_class,p.path,s.path
        from effect_bindings b join effect_binding_joints j using(file_id,ordinal,group_no,slot)
        left join effect_binding_paths p using(file_id,ordinal,group_no,slot)
        left join effect_binding_paths s on b.file_id=s.file_id and b.ordinal=s.ordinal and b.group_no=s.group_no
        and b.slot=s.slot and s.path_kind='parameter_script' where p.path_kind='primary' or p.path_kind is null"""):
        i=ids[f,n];blob=payloads[info[i][-1]]
        pos=at+1+blob[at];pos+=1+blob[pos]
        if unpack_from('<Hh',blob,pos+48)!=(uid,joint):raise ValueError((i,slot,uid,joint))
        mask,mat=unpack_from('<II',blob,pos+72)
        scale=unpack_from('<3f',blob,pos+32)
        code=codes.get(names.get((f,EFL,path))) if kind=='rEffectList' else None
        db.execute('insert into binding values(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)',
           (i,g,slot,uid,at,joint,mask,mat,*scale,kind,path,script,code))
        if code:spec[info[i][3].split('/')[-1],g,uid].add(code)
    db.execute('create table direct_model(code text primary key,resource integer references resource,path text unique)')
    db.execute('alter table binding add column model_code text references direct_model')
    for j,(name,) in enumerate(db.execute("select distinct path from binding where target_class='rModel' order by path"),1):
        targets={names[f,MOD,name] for f, in db.execute("select distinct r.archive from binding b join resource r on r.id=b.bank where b.path=? and b.target_class='rModel'",(name,))}
        if len({tuple(sorted(info[k][2:4]+(info[k][-1],) for k in closure(i))) for i in targets})!=1:
            raise ValueError('Multiple model variants: '+name)
        code='M%03d'%j
        db.execute('insert into direct_model values(?,?,?)',(code,min(targets),name))
        db.execute("update binding set model_code=? where target_class='rModel' and path=?",(code,name))
    arts={}
    for row in source.execute('select art_id,name,aliases,weapon_code,act_st,act_no from hunter_art_action_entries'):
        db.execute('insert into art values(?,?,?,?,?,?)',row)
        arts[row[1]]=row[0]
    for row_no,raw in source.execute("""select row_no,cells_json from replay_report_rows
        where report='狩技实测表' and section_no=2"""):
        sample,name,_,result=json.loads(raw)
        if name not in arts:continue
        for bank,g,u in sorted(set(re.findall(r'(\w+_\d+) ([012])/(\d+)',result,re.ASCII))):
            variants=spec[bank,int(g),int(u)]
            code=next(iter(variants)) if len(variants)==1 else None
            db.execute('insert into cue values(?,?,?,?,?,?,?)',(arts[name],row_no,sample,bank,int(g),int(u),code))
    for owner,ownercol in [('player','weapon_code'),('monster','class_name')]:
        q=f'''select distinct {ownercol},psl_member,slot,channel,selector,uid,pel_member,efl_path,
              pel_archive,observed_resource_binding from effect_sequence_{owner}_channel_targets'''
        bypath={v:k for k,v in files.items()}
        result=set()
        for actor,psl,slot,ch,sel,uid,bank,efl,arc,obs in source.execute(q):
            code=codes.get(names.get((bypath.get(arc),EFL,efl)))
            if code:
                label='w%02d'%actor if owner=='player' else actor
                result.add((label,psl,slot,ch,sel,uid,bank,code,obs))
        db.executemany('insert into sequence values(?,?,?,?,?,?,?,?,?)',sorted(result))
    # A sound link is only a candidate when its sibling bank, group and UID all agree.
    db.executemany('insert into sound values(?,?,?,?,?,?,?)',[(norm(name).replace('sound/pts/','effect/pel/'),g,u,k,e,l,f)
       for name,g,u,k,e,l,f in source.execute('''select path,effect_type,uid,request_id,event_type,loop_frame,file_id
       from effect_sound_links join members using(file_id,ordinal)''')])
    db.executescript('''create index br on binding(code); create index bu on binding(bank,group_no,uid);
        create index sc on sequence(code);create index cc on cue(code);create index ls on link(source);
        create index rp on resource(path);create index oc on origin(code);create index sn on sound(source,bank,group_no,uid);''')
    add_fields(db,source,ids,roots,info,payloads)
    add_calls(db)
    for tab in ('archive','effect','resource','origin','link','layer','binding','cue','sequence','sound','art','direct_model',
                'slot_candidate','active_window',*TABLES):
        count=db.execute('select count(*) from '+tab).fetchone()[0]
        print(tab,count)
        db.execute('insert into metadata values(?,?)',(tab,count))
    checks=[
        ('origin','effect_list_headers'),('binding','effect_bindings'),('art','hunter_art_action_entries'),
        ('sound','effect_sound_links')]
    for a,b in checks:
        if db.execute('select count(*) from '+a).fetchone()!=source.execute('select count(*) from '+b).fetchone():
            raise ValueError(f'Coverage mismatch for {a}')
    assert not db.execute('pragma foreign_key_check').fetchall()
    assert not db.execute('select code from effect e where e.layers<>(select count(*) from layer where code=e.code)').fetchall()
    db.commit()
    assert db.execute('pragma integrity_check').fetchall()==[('ok',)]

def main():
    LIB.mkdir(exist_ok=True)
    new=LIB/'effects.building'
    if new.exists():raise FileExistsError(new)
    try:
        with closing(ro(ATLAS/'atlas.sqlite')) as source,closing(sqlite3.connect(new)) as db:
            build(source,db)
        os.replace(new,LIB/'effects.sqlite')
    finally:
        if new.is_file():new.unlink()
if __name__=='__main__':main()
