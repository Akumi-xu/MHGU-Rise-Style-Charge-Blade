"""Match the local motion evidence workbook to exact PEL keys. No name-only joins."""
from collections import defaultdict
import openpyxl
from native_fx import ROOT, WEAPONS, sha

def add_calls(db):
    path=ROOT/'05_reference/动作值/MHGU武器动作、特效与音效(给ai定位用).xlsx'
    book=openpyxl.load_workbook(path,read_only=True,data_only=True)
    db.execute('insert into metadata values(?,?)',('calls_source_sha256',sha(path.read_bytes())))
    db.execute('''create table invocation(row_no integer primary key,weapon text,style_or_art text,art integer references art,
        action_group integer,action_no integer,label text,bank text,group_no integer,uid integer,method text,ref integer,
        line_or_time,attach text,code text)''')
    actions=defaultdict(set)
    for sheet in [*list(WEAPONS.values())[:14],'共通','猎猫']:
        for r in book[sheet].iter_rows(min_row=6,values_only=True):
            if len(r)>=6 and r[2] and r[2]!='待核名' and isinstance(r[4],int) and isinstance(r[5],int):
                actions[sheet,r[1],r[4],r[5]].add(r[2])
    keys=defaultdict(set)
    for name,g,uid,target,code in db.execute('''select distinct r.path,b.group_no,b.uid,b.path,coalesce(b.code,b.model_code)
             from binding b join resource r on b.bank=r.id where b.path is not null'''):
        keys[name,g,uid].add((target,code))
    arts=dict(db.execute('select id,name from art'))
    art_count=len(arts)
    for row_no,r in enumerate(book['调用证据'].iter_rows(min_row=6,values_only=True),6):
        if len(r)<7 or r[6]!='特效': continue
        _,weapon,style,art,group,action,_,key,g,uid,method,ref,t,target,attach=r[:15]
        links=list(keys[key,g,uid])
        if len(links)!=1 or links[0][0]!=target: raise ValueError((row_no,key,g,uid,target,links))
        if art is not None and art not in arts:raise ValueError((row_no,art))
        label=arts[art] if art else ' / '.join(sorted(actions[weapon,style,group,action]))
        db.execute('insert into invocation values(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)',
                   (row_no,weapon,style,art,group,action,label,key,g,uid,method,ref,t,attach,links[0][1]))
    book.close()
    db.execute('create index ic on invocation(code)')
    n,arts=db.execute('select count(*),count(distinct art) from invocation').fetchone()
    db.execute('insert into metadata values(?,?)',('calls',n))
    if arts!=art_count:raise ValueError('Art coverage changed')
    print('invocation',n,'arts',arts,flush=True)
