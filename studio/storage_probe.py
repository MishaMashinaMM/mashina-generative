"""STUDIO storage reference model. Host only; never writes an FM1.

Candidate: 2 x 144 KiB snapshot banks inside legacy main store, one
spare sector. 4/4, 480 PPQN, 32-bar motifs. Explicit little endian.
CRC + last-written commit marker. Stream future firmware snapshots
through a sector scratch buffer; no requirement to load full bank in RAM.
"""
import struct
import zlib

SECTOR=4096
LO=0x97000
HI=0xe0000
BANK=36*SECTOR
BANKS=(LO,LO+BANK)
SPARE=LO+2*BANK
BAR=1920
MAX_TICKS=32*BAR
# Provisional 8 KiB overhead allowance per bank, NOT a fixed object quota.
BUDGET=BANK-8192
NOTE=struct.Struct("<HHBB")
REF=struct.Struct("<HH")
HEAD=struct.Struct("<4sIII")
COMMIT=b"OKAY"
MAGIC=b"STS1"

def varuint(n):
    if not 0<=n<=65535:
        raise ValueError("varuint range")
    b=bytearray()
    while n>=128:
        b.append((n&127)|128)
        n>>=7
    b.append(n)
    return bytes(b)

def readvar(data,pos):
    n=0
    for i in range(3):
        if pos>=len(data):
            raise ValueError("truncated varuint")
        b=data[pos]
        pos+=1
        n|=(b&127)<<(7*i)
        if not b&128:
            if n>65535 or (i and b==0):
                raise ValueError("noncanonical varuint")
            return n,pos
    raise ValueError("overlong varuint")

def check_note(note,end,previous):
    start,duration,pitch,vel=note
    if not (previous<=start<end and 1<=duration<=end-start
            and 0<=pitch<=127 and 1<=vel<=127):
        raise ValueError("invalid note")

def encode_notes(notes,bars):
    if not 1<=bars<=32:
        raise ValueError("bars")
    end=bars*BAR
    ordered=sorted(notes)
    fixed=bytearray()
    delta=bytearray()
    prev=0
    for note in ordered:
        check_note(note,end,prev)
        start,duration,pitch,vel=note
        fixed.extend(NOTE.pack(*note))
        delta.extend(varuint(start-prev))
        delta.extend(varuint(duration))
        delta.extend((pitch,vel))
        prev=start
    return (1,bytes(delta)) if len(delta)<len(fixed) else (0,bytes(fixed))

def decode_notes(mode,data,bars,count):
    if not 1<=bars<=32 or not 0<=count<=len(data)//4:
        raise ValueError("header")
    if mode not in (0,1):
        raise ValueError("mode")
    end=bars*BAR
    notes=[]
    prev=pos=0
    for _ in range(count):
        if mode==0:
            if pos+NOTE.size>len(data):
                raise ValueError("truncated fixed note")
            note=NOTE.unpack_from(data,pos)
            pos+=NOTE.size
        else:
            gap,pos=readvar(data,pos)
            duration,pos=readvar(data,pos)
            if pos+2>len(data):
                raise ValueError("truncated delta note")
            note=(prev+gap,duration,data[pos],data[pos+1])
            pos+=2
        check_note(note,end,prev)
        notes.append(note)
        prev=note[0]
    if pos!=len(data):
        raise ValueError("trailing data")
    return notes

def encode_track(refs,motif_bars):
    """Zero-based start bar, stable nonzero 16-bit motif ID."""
    prev_end=0
    b=bytearray()
    for start,mid in sorted(refs):
        length=motif_bars.get(mid,0)
        if not (1<=mid<=65535 and 1<=length<=32
                and prev_end<=start and start+length<=65535):
            raise ValueError("missing motif, overlap or range")
        b.extend(REF.pack(start,mid))
        prev_end=start+length
    return bytes(b)

def delete_motif(mid,motifs,songs):
    """Pure transaction candidate: no changes to original objects."""
    if mid not in motifs:
        raise ValueError("missing motif")
    return ({k:v for k,v in motifs.items() if k!=mid},
            {sid:[[(bar,m) for bar,m in track if m!=mid]
                  for track in tracks] for sid,tracks in songs.items()})

def image(payload,seq):
    if len(payload)>BANK-HEAD.size-len(COMMIT):
        raise ValueError("bank full")
    fields=struct.pack("<II",seq,len(payload))
    crc=zlib.crc32(fields+payload)
    return HEAD.pack(MAGIC,seq,len(payload),crc)+payload

def inspect(bank):
    magic,seq,n,crc=HEAD.unpack_from(bank)
    if magic!=MAGIC or n>BANK-HEAD.size-len(COMMIT):
        return None
    if bank[-4:]!=COMMIT:
        return None
    data=bytes(bank[HEAD.size:HEAD.size+n])
    if zlib.crc32(struct.pack("<II",seq,n)+data)!=crc:
        return None
    return seq,data

def recover(banks):
    valid=[(i,x) for i,b in enumerate(banks) if (x:=inspect(b)) is not None]
    if not valid:
        return None
    if len(valid)==1:
        return valid[0]
    a,b=valid
    d=(b[1][0]-a[1][0])&0xffffffff
    return b if 0<d<0x80000000 else a

def write_steps(bank,payload,seq):
    """Model erase, page-program (NOR 1->0), final commit word."""
    body=image(payload,seq)
    for off in range(0,BANK,SECTOR):
        bank[off:off+SECTOR]=b"\xff"*SECTOR
        yield
    for off in range(0,len(body),256):
        for j,v in enumerate(body[off:off+256],off):
            bank[j]&=v
        yield
    # Deliberately split commit to test incomplete marker.
    for i,v in enumerate(COMMIT,BANK-4):
        bank[i]&=v
        yield

def capacity(motifs,songs,refs,avg):
    # Planning assumptions: 32 B/motif metadata, 512 B/song metadata
    # incl. compact patches and mixer; 4 B/reference, payload avg bytes/note.
    remaining=BUDGET-32*motifs-512*songs-4*refs
    return max(0,remaining//avg)

def main():
    import random
    rng=random.Random(807)
    assert HI-LO==73*SECTOR and SPARE+SECTOR==HI
    assert MAX_TICKS==61440
    for _ in range(1000):
        bars=rng.randint(1,32)
        end=bars*BAR
        notes=[]
        for i in range(rng.randrange(200)):
            start=rng.randrange(end)
            notes.append((start,rng.randint(1,end-start),rng.randrange(128),rng.randint(1,127)))
        mode,data=encode_notes(notes,bars)
        assert len(data)<=6*len(notes)
        assert decode_notes(mode,data,bars,len(notes))==sorted(notes)
    for n in (0,1,127,128,16383,16384,61440,65535):
        b=varuint(n)
        assert readvar(b,0)==(n,len(b))
    for b in (b"\x80",b"\x80\x00",b"\xff\xff\x7f",b"\x80\x80\x80\x00"):
        try: readvar(b,0)
        except ValueError: pass
        else: raise AssertionError("invalid varuint accepted")
    dense=[(i*120,100,36+i%12,100) for i in range(64)]
    mode,b=encode_notes(dense,4)
    assert mode==1 and len(b)==256
    sparse=[(0,61440,60,100),(61439,1,64,100)]
    mode,b=encode_notes(sparse,32)
    assert mode==0 and len(b)==12
    assert len(encode_track([(0,25),(4,25),(12,3)],{25:4,3:1}))==12
    for refs in ([(0,25),(3,25)],[(0,99)],[(65535,25)]):
        try: encode_track(refs,{25:4})
        except ValueError: pass
        else: raise AssertionError("invalid arrangement accepted")
    motifs={25:4,3:1}
    songs={1:[[(0,25),(4,25),(12,3)]]+[[] for _ in range(5)],
           2:[[] for _ in range(5)]+[[(8,25)]]}
    new_m,new_s=delete_motif(25,motifs,songs)
    assert new_m=={3:1} and new_s[1][0]==[(12,3)] and new_s[2][5]==[]
    assert 25 in motifs and songs[1][0][1]==(4,25)
    # Snapshot serialization here is just a model payload, not final schema.
    old=repr((motifs,songs)).encode()
    new=repr((new_m,new_s)).encode()
    banks=[bytearray(b"\xff"*BANK) for _ in range(2)]
    for _ in write_steps(banks[0],old,0xffffffff): pass
    assert recover(banks)==(0,(0xffffffff,old))
    # Dirty inactive bank with prior valid older generation, then overwrite.
    for _ in write_steps(banks[1],b"older",0xfffffffe): pass
    steps=0
    for _ in write_steps(banks[1],new,0):
        steps+=1
        x=recover(banks)
        assert x in ((0,(0xffffffff,old)),(1,(0,new)))
        if banks[1][-4:]!=COMMIT: assert x==(0,(0xffffffff,old))
    assert recover(banks)==(1,(0,new))
    banks[1][HEAD.size]^=1
    assert recover(banks)==(0,(0xffffffff,old))
    print("STUDIO storage: 1000 note round trips, arrangement validation, reference cascade and",steps,"interrupted-write checkpoints passed")
    print("Geometry:",(HI-LO)//1024,"KiB physical;",BANK//1024,"KiB/bank;",BUDGET//1024,"KiB planning payload")
    print("Dense notes: 4 B/note; adaptive fixed fallback at most 6 B/note")
    for m,s,r in [(256,8,3072),(512,12,4608),(512,16,6144),(1000,16,6144)]:
        print(f"{m} motifs, {s} songs, {r} refs: notes capacity @4/5/6 B =",
              [capacity(m,s,r,b) for b in (4,5,6)])
if __name__=="__main__":
    main()
