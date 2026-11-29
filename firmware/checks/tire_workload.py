"""Add one measured second of 20 Hz, two-wheel fixture output to the previous mixed-load input."""
from pathlib import Path
import sys
import struct
from collections import Counter
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from read_log import records, PAGE, RECORD
base,example,out=map(Path,sys.argv[1:])
events=list(RECORD.iter_unpack(base.read_bytes()))
assert len(events)==2001
frames=Counter();session=None
with example.open('rb') as f:
    for page in range(12):
        session,batch=records(f.read(PAGE),page,session)
        for us,k,flags,ident,p in batch:
            if k!=16 or frames[ident]>=20:continue
            if not frames:origin=us
            events.append((us-origin,k,len(p),flags,ident,p))
            frames[ident]+=1
assert len(frames)==8 and set(frames.values())=={20}
out.write_bytes(b''.join(RECORD.pack(*e) for e in sorted(events,key=lambda e:e[0])))
