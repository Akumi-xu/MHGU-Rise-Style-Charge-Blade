"""Private slices of native effects. Preserve stock curves, joint indices and animation timing."""
from struct import unpack_from, pack_into
from native_fx import EFL, arc_record, norm

def slices(lib, prefix, variants):
    """variants maps private EFL paths to (code, slots, RGBA per slot).
    Trim the slot table, including moving the joint pointer table. Keep the byte
    offsets of all units stable. Unused resource references must never be loaded.
    Only self-contained primitives with audited colour fields can be tinted.
    """
    jobs=[]
    dependencies=set()
    for path,(code,slots,tints) in variants.items():
        if not path.startswith('effect/') or len(path)>63:raise ValueError(path)
        root=lib.lookup(code)
        raw=lib.raw(root)
        if raw[:8]!=b'EFL\0\x06\x03\x12\x20': raise ValueError(code)
        n,joints=unpack_from('<HH',raw,16)
        if not slots or list(slots)!=sorted(set(slots)) or not set(slots)<=set(range(n)) or set(tints)-set(slots):
            raise ValueError((code,slots))
        refs={}
        for at,to,slot in lib.db.execute('select offset,target,slot from link where source=?',(root,)):
            if at<0 or lib.info[to][2]==EFL:raise ValueError(f'Nested references in {code}')
            if slot in slots:
                if refs.setdefault(at,to)!=to:raise ValueError((code,at))
                dependencies.add(to)
        jobs.append((path,root,raw,n,joints,slots,tints,refs))
    parts,names=lib.private(sorted(dependencies),prefix)
    for path,root,raw,n,joints,slots,tints,refs in jobs:
        b=bytearray(raw)
        old=48+16*n
        end=old+4*joints
        new=48+16*len(slots)
        b[48:end]=bytes(end-48)
        pack_into('<H',b,16,len(slots))
        b[new:new+4*joints]=raw[old:end]
        writes={}
        for j,slot in enumerate(slots):
            k=48+16*slot
            b[48+16*j:64+16*j]=raw[k:k+16]
            em,pr=unpack_from('<II',raw,k)
            assert (em&255)<joints and 48+(em>>8)>=end
            offset=48+(pr>>8)+72
            if slot in tints:
                # Only sprite and model colour pairs have been checked. Other
                # kinds can still be reused with their native parameters intact.
                if pr&255 not in (0,5):raise ValueError((path,pr&255))
                rgba=bytes(tints[slot])
                if len(rgba)!=4 or writes.setdefault(offset,rgba)!=rgba:raise ValueError(path)
                b[offset:offset+8]=rgba*2
        for at,to in lib.refs[root]:
            if norm(raw[at:at+64].split(b'\0')[0].decode())!=lib.info[to][3]:raise ValueError(at)
            b[at:at+64]=(names[to].encode() if at in refs else b'').ljust(64,b'\0')
        if (path,EFL) in parts or len(b)!=len(raw):raise ValueError(path)
        parts[path,EFL]=arc_record(b)
    return parts
