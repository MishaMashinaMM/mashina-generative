"""Host-only sector copy-on-write candidate; no device writes.

2 metadata sectors, 71 interchangeable data sectors; 64 logical sectors,
7 spare. The selected root is the only authoritative generation.
A pending motif deletion in the root is a logical transaction barrier:
references hidden immediately, physical cleanup in bounded batches.
This models block transactions, not a finished packed-object allocator.
"""
import struct
import zlib
import random
from storage_probe import SECTOR, LO, HI

N=73
LOGICAL=64
ROOTS=2
RESERVE=N-ROOTS-LOGICAL
EMPTY=b"\xff"*SECTOR
MARK=b"COW!"
HDR=struct.Struct("<4sIH")
ENTRY=struct.Struct("<BI")
NONE=255
BUDGET=LOGICAL*SECTOR-8192

def crc(b): return zlib.crc32(b)

def root_body(seq,pending,mapping):
    body=HDR.pack(b"STC1",seq,pending)
    body+=b"".join(ENTRY.pack(*x) for x in mapping)
    return body+struct.pack("<I",crc(body))

def read_root(flash,idx):
    b=flash[idx]
    size=HDR.size+LOGICAL*ENTRY.size
    if b[-4:]!=MARK or crc(b[:size])!=struct.unpack_from("<I",b,size)[0]:
        return None
    magic,seq,pending=HDR.unpack_from(b)
    if magic!=b"STC1": return None
    mapping=[ENTRY.unpack_from(b,HDR.size+i*ENTRY.size) for i in range(LOGICAL)]
    used=set()
    for p,c in mapping:
        if p==NONE:
            if c!=0: return None
            continue
        if not ROOTS<=p<N or p in used or crc(flash[p])!=c: return None
        used.add(p)
    return seq,pending,mapping

def recover(flash):
    valid=[(i,r) for i in range(ROOTS) if (r:=read_root(flash,i)) is not None]
    if not valid: return None
    if len(valid)==1: return valid[0]
    a,b=valid
    d=(b[1][0]-a[1][0])&0xffffffff
    return b if 0<d<0x80000000 else a

def view(flash):
    _,(_,pending,m)=recover(flash)
    return pending,tuple(bytes(flash[p]) if p!=NONE else EMPTY for p,c in m)

def program(flash,p,off,b):
    assert len(b)<=256 and off//256==(off+len(b)-1)//256
    for i,v in enumerate(b,off):
        assert flash[p][i]&v==v
        flash[p][i]&=v

def erase_steps(flash,p):
    # Partial-erase checkpoints: deterministic chunks, not electrical model.
    for off in range(0,SECTOR,1024):
        flash[p][off:off+1024]=b"\xff"*1024
        yield

def root_steps(flash,idx,seq,pending,mapping):
    body=root_body(seq,pending,mapping)
    yield from erase_steps(flash,idx)
    for off in range(0,len(body),256):
        program(flash,idx,off,body[off:off+256])
        yield
    assert flash[idx][:len(body)]==body
    for i,v in enumerate(MARK,SECTOR-4):
        program(flash,idx,i,bytes([v]))
        yield

def fresh(seq=0):
    f=[bytearray(EMPTY) for _ in range(N)]
    for _ in root_steps(f,0,seq,0,[(NONE,0)]*LOGICAL): pass
    return f

def transaction(flash,changes,pending=None):
    idx,(seq,old_pending,mapping)=recover(flash)
    if pending is None: pending=old_pending
    if not 0<=pending<=65535: raise ValueError("pending ID")
    if old_pending and pending not in (0,old_pending):
        raise ValueError("finish pending cleanup first")
    if any(not 0<=k<LOGICAL or (v is not None and len(v)!=SECTOR)
           for k,v in changes.items()):
        raise ValueError("bad logical sector")
    used={p for p,c in mapping if p!=NONE}
    free=[p for p in range(ROOTS,N) if p not in used]
    # Rotate allocation starting point to avoid always preferring low sectors.
    free.sort(key=lambda p:(p-ROOTS-seq)%(N-ROOTS))
    need=sum(v is not None for v in changes.values())
    if need>len(free): raise ValueError("transaction too large")
    nextmap=list(mapping)
    for k,v in sorted(changes.items()):
        if v is None:
            nextmap[k]=(NONE,0)
            continue
        p=free.pop(0)
        yield from erase_steps(flash,p)
        for off in range(0,SECTOR,256):
            program(flash,p,off,v[off:off+256])
            yield
        if bytes(flash[p])!=v: raise ValueError("verify failure")
        nextmap[k]=(p,crc(v))
    yield from root_steps(flash,1-idx,(seq+1)&0xffffffff,pending,nextmap)

def run(f,changes,pending=None):
    for _ in transaction(f,changes,pending): pass

def checked(f,changes,pending=None):
    old=view(f)
    end=list(old[1])
    for k,v in changes.items(): end[k]=EMPTY if v is None else v
    expected=(old[0] if pending is None else pending,tuple(end))
    n=0
    for _ in transaction(f,changes,pending):
        n+=1
        assert view(f) in (old,expected)
    assert view(f)==expected
    return n

# Illustrative logical sector content: track fragments of 4-byte references.
# Actual motif/song record packing and directory are a later implementation.
def pack_refs(refs):
    b=struct.pack("<H",len(refs))+b"".join(struct.pack("<HH",*r) for r in refs)
    assert len(b)<=SECTOR
    return b.ljust(SECTOR,b"\xff")

def refs_from(page):
    n=struct.unpack_from("<H",page)[0]
    if n==65535: return []
    assert n<=(SECTOR-2)//4
    return [struct.unpack_from("<HH",page,2+4*i) for i in range(n)]

def logical_refs(f):
    pending,pages=view(f)
    return [[r for r in refs_from(p) if r[1]!=pending] for p in pages]

def main():
    assert HI-LO==N*SECTOR and RESERVE==7
    rng=random.Random(922)
    f=fresh(0xfffffffe)
    # Full 64-sector logical allocation, generation wrap and reuse of spare.
    for i in range(0,LOGICAL,7):
        run(f,{j:rng.randbytes(SECTOR) for j in range(i,min(i+7,LOGICAL))})
    assert all(p!=NONE for p,c in recover(f)[1][2])
    steps=checked(f,{0:rng.randbytes(SECTOR),63:rng.randbytes(SECTOR)})
    steps+=checked(f,{i:rng.randbytes(SECTOR) for i in range(7)})
    old=view(f)
    try: run(f,{i:rng.randbytes(SECTOR) for i in range(8)})
    except ValueError: pass
    else: raise AssertionError("oversize transaction accepted")
    assert view(f)==old
    # Test restart and retry at sampled boundaries, including partially
    # written metadata and uncommitted orphan pages.
    base=[bytearray(b) for b in f]
    patch={0:rng.randbytes(SECTOR),7:rng.randbytes(SECTOR)}
    for stop in (1,4,5,19,20,21,40,41,44,45,46,47,48,49,50):
        trial=[bytearray(b) for b in base]
        before=view(trial)
        gen=transaction(trial,patch)
        for _ in range(stop):
            try: next(gen)
            except StopIteration: break
        gen.close()
        recovered=view(trial)
        assert recovered[1][0] in (before[1][0],patch[0])
        run(trial,patch)
        assert view(trial)[1][0]==patch[0] and view(trial)[1][7]==patch[7]
    for _ in range(100):
        keys=rng.sample(range(LOGICAL),rng.randint(1,7))
        steps+=checked(f,{k:rng.randbytes(SECTOR) for k in keys})
    # Cascading delete across all 64 pages, beyond a 7-sector transaction.
    f=fresh()
    for i in range(0,LOGICAL,7):
        run(f,{j:pack_refs([(0,25),(4,3),(8,25)]) for j in range(i,min(i+7,LOGICAL))})
    before=logical_refs(f)
    steps+=checked(f,{},pending=25)
    after=logical_refs(f)
    assert before!=after and all(r==[(4,3)] for r in after)
    for i in range(0,LOGICAL,7):
        steps+=checked(f,{j:pack_refs(after[j]) for j in range(i,min(i+7,LOGICAL))})
        assert logical_refs(f)==after and view(f)[0]==25
    assert all(r[1]!=25 for p in view(f)[1] for r in refs_from(p))
    steps+=checked(f,{},pending=0)
    assert logical_refs(f)==after
    # New ID may only be reused once full cleanup verified and root cleared.
    steps+=checked(f,{0:pack_refs([(0,25),(4,3)])})
    assert logical_refs(f)[0]==[(0,25),(4,3)] and logical_refs(f)[1]==[(4,3)]
    # Corrupt newly committed root, old one intact until next save.
    idx,_=recover(f)
    f[idx][0]^=1
    assert recover(f) is not None and logical_refs(f)==after
    print("COW:",steps,"interrupted-operation checkpoints; full pool, wrap, retry, oversize rejection and cascade passed")
    print("Physical 292 KiB; metadata 8 KiB; data 256 KiB; rolling reserve 28 KiB; planning payload",BUDGET//1024,"KiB")
    for m,s,r in [(512,12,4608),(1000,16,6144),(1000,24,9216)]:
        left=BUDGET-32*m-512*s-4*r
        print(m,"motifs,",s,"songs,",r,"refs: notes @4/5/6 B",[left//b for b in (4,5,6)])
if __name__=="__main__":
    main()
