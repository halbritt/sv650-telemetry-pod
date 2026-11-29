"""Replace legacy wheel edges in the mixed-load replay with measured 100 Hz fixture records."""
import sys
from collections import Counter
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from read_log import PAGE, RECORD, records
mixed,stress,out=map(Path,sys.argv[1:])
events=[e for e in RECORD.iter_unpack(mixed.read_bytes()) if e[1]!=6]
assert len(events)==1961
sid=None
first=None
with stress.open('rb') as stream:
    for page in range(100000):
        buf=stream.read(PAGE)
        if not buf:break
        sid,batch=records(buf,page,sid)
        for t,k,flags,i,p in batch:
            if k==4:first=t
            if k==18 and t-first>=1000000:
                assert flags==7
                events.append((t-first-1000000,k,len(p),flags,i,p))
assert len(events)==2161
assert Counter(e[4] for e in events if e[1]==18)=={0:100,1:100}
out.write_bytes(b''.join(RECORD.pack(*e) for e in sorted(events,key=lambda e:e[0])))
