"""Assemble one second of the declared SD load from verified motion records and synthetic background traffic."""
import argparse
from collections import Counter
from pathlib import Path
import struct
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from read_log import PAGE, RECORD, records
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('motion_log',type=Path);ap.add_argument('output',type=Path);args=ap.parse_args()
events=[];sid=None;page=0
with args.motion_log.open('rb') as f:
    while raw:=f.read(PAGE):
        sid,batch=records(raw,page,sid);page+=1
        for t,k,flags,i,p in batch:
            if 4000000<=t<5000000 and k in (12,14):
                events.append((t-4000000,k,len(p),flags,i,p))
for ms in range(1000):
    t=ms*1000
    if ms%5==0:
        events.append((t,1,16,0,0,struct.pack('<8H',*[(ms+ch*17)&4095 for ch in range(8)])))
    else:
        events.append((t,2,8,8<<8,0x200+(ms-ms//5-1)%8,bytes((ms+i)%256 for i in range(8))))
    if ms%5==0:events.append((t,6,0,0,(ms//5)%2,b''))
    if ms==0:events.append((t,10,0,0,1,b''))
    if ms%40==0:
        events.extend([(t,7,16,259,ms,struct.pack('<iiiI',-1220000000,380000000,12500,225)),
                       (t,8,16,259,ms,struct.pack('<iiII',0,0,20,18000000)),
                       (t,9,16,12,ms,struct.pack('<H6BIi',2026,11,24,8,0,0,7,45,ms*1000000))])
counts=Counter(e[1] for e in events)
assert counts=={1:200,2:800,6:200,7:25,8:25,9:25,10:1,12:100,14:625}, counts
with args.output.open('wb') as f:
    for e in sorted(events,key=lambda r:r[0]):f.write(RECORD.pack(*e))
print(counts)
