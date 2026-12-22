"""Validated layer layout and links to the stock per-resource motion and animation records."""
from struct import unpack_from
from math import isfinite

def index_windows(db):
    # The same named sequence can occur in more than one ARC. Collapse only
    # as long as each path still has a single content hash.
    if db.execute('''select path from resource where kind=625150409
        group by path having count(distinct sha256)>1''').fetchone():
        raise ValueError('Ambiguous PSL paths')
    db.executescript("""
    create view psl_source as
        select path,min(id) as resource from resource where kind=625150409 group by path;
    create view active_window as
        select s.code,s.owner,s.source,s.slot,s.channel,s.selector,s.uid,s.bank,
               w.span_no,w.start_frame,w.end_frame_exclusive,s.observed
        from sequence s join psl_source p on s.source=p.path join sequence_windows w
          on w.resource=p.resource and w.slot=s.slot and w.channel_mask&(1<<s.channel);
    create view slot_candidate as
        select b.bank,b.group_no,b.uid,b.code,l.slot,l.kind,b.joint,b.material,b.mask
        from binding b join layer l using(code) where (b.mask&l.group_mask) and (b.material&l.material_mask);
    """)
    expected=db.execute('select count(*) from sequence').fetchone()[0]
    matched=db.execute('''select count(*) from sequence s join psl_source p on s.source=p.path
        join sequence_channels c on c.resource=p.resource and c.slot=s.slot and c.channel=s.channel
        and c.uid=s.uid and c.selector=s.selector''').fetchone()[0]
    if matched!=expected:raise ValueError((matched,expected))
    if db.execute('select 1 from active_window where end_frame_exclusive<start_frame limit 1').fetchone():
        raise ValueError('Negative sequence window')
BY_LAYER=('list_sprite_fields','sprite_draw_fields','primitive_fresnel','sprite_frame_curves','sprite_frame_curve_keys',
          'model_ean_fields','ean_node_fields','ean_node_size_points','ean_infinite_size_fields','ean_infinite_pattern_fields')
BY_MEMBER=('color_rows','pep_values','script_commands','anim_headers','anim_tracks','anim_frames',
           'sequences','sequence_windows','sequence_channels')
RULES=('pep_rules','sprite_blend_modes')
TABLES=('primitive','joint','child',*BY_LAYER,*BY_MEMBER,*RULES)

def add_fields(db,source,ids,roots,info,payloads):
    db.executescript("""
    create table joint(code text references effect, joint integer,offset integer,flags integer,
        sx real,sy real,sz real,x real,y real,z real, primary key(code,joint)) without rowid;
    create table primitive(code text,slot integer,joint integer,raw_20 real,rgba_48 integer,rgba_4c integer,
        primary key(code,slot), foreign key(code,slot) references layer,foreign key(code,joint) references joint) without rowid;
    create table child(parent text references effect,child text references effect,block_offset integer,block_flags integer,
        policy integer,descriptor integer,context_40 integer,context_44 integer,placement integer,trigger integer,
        ticks integer,selector integer,primary key(parent,child,descriptor)) without rowid;
    """)
    for (f,n),code in roots.items():
        i=ids[f,n]
        raw=payloads[info[i][-1]]
        count,joints=unpack_from('<HH',raw,16)
        for j in range(joints):
            at=48+unpack_from('<I',raw,48+16*count+4*j)[0]
            if raw[at]!=j:raise ValueError((code,j,at))
            sx,_,sy,_,sz=unpack_from('<5f',raw,at+8)
            xyz=unpack_from('<3f',raw,at+32)
            if not all(map(isfinite,[sx,sy,sz,*xyz])):raise ValueError((code,j,xyz))
            db.execute('insert into joint values(?,?,?,?,?,?,?,?,?,?)',(code,j,at,unpack_from('<I',raw,at)[0],sx,sy,sz,*xyz))
        for slot,em,pr,kind in db.execute('select slot,emitter,primitive,kind from layer where code=?',(code,)):
            a,b=unpack_from('<II',raw,48+16*slot)
            if (em,pr,kind)!=(48+(a>>8),48+(b>>8),b&255):raise ValueError((code,slot))
            # Store the common fields at their literal offsets, without
            # inferring that every kind uses the same blend or tint path.
            scalar=unpack_from('<f',raw,pr+32)[0]
            colors=unpack_from('<II',raw,pr+72)
            if not isfinite(scalar):raise ValueError((code,slot,scalar))
            db.execute('insert into primitive values(?,?,?,?,?,?)',(code,slot,a&255,scalar,*colors))

    for f,n,*record in source.execute('select * from effect_list_root_children'):
        if (f,n) not in roots:continue
        [(target,)]=db.execute('''select o.code from link l join origin o on l.target=o.resource
            where l.source=? and l.offset=? and l.slot=-1''',(ids[f,n],record[3]))
        db.execute('insert into child values(?,?,?,?,?,?,?,?,?,?,?,?)',(roots[f,n],target,*record))
    db.execute('create index cp on child(child)')
    for table in (*BY_LAYER,*BY_MEMBER,*RULES):
        # Keep the names and types of atlas fields. file_id + ordinal become one
        # checked key. The representative archive also owns the EAN/MOD ordinals.
        stock='effect_'+table
        cols=list(source.execute('pragma table_info('+stock+')'))
        head=0 if table in RULES else 2
        if head and [c[1]for c in cols[:2]]!=['file_id','ordinal']:raise ValueError(table)
        defs=[]
        primary=[]
        if head:
            key='code' if table in BY_LAYER else 'resource'
            defs.append('code text' if key=='code' else 'resource integer references resource')
            primary.append(key)
        for _,name,dtype,_,_,pk in cols[head:]:
            defs.append('"'+name+'" '+dtype)
            if pk:primary.append('"'+name+'"')
        defs.append('primary key('+','.join(primary)+')')
        if table in BY_LAYER:defs.append('foreign key(code,slot) references layer')
        db.execute('create table '+table+'('+','.join(defs)+') without rowid')
        ins='insert into '+table+' values('+','.join('?'*(len(cols)-head+int(bool(head))))+')'
        rows=source.execute('select * from '+stock)
        if not head:db.executemany(ins,rows)
        elif table in BY_LAYER:
            db.executemany(ins,((roots[f,n],*row)for f,n,*row in rows if(f,n)in roots))
        else:
            db.executemany(ins,((ids[f,n],*row)for f,n,*row in rows))
    if db.execute('''select count(*) from list_sprite_fields s join primitive p using(code,slot)
         where s.vertex_param_20<>p.raw_20 or s.color_0<>p.rgba_48 or s.color_1<>p.rgba_4c''').fetchone()[0]:
        raise ValueError('Sprite parameters changed')
    index_windows(db)
