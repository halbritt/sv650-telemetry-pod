"""Boundary cases for the wheel CSV and verified sector reader."""
import csv
import io
from pathlib import Path
import struct
import sys
import zlib
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from read_log import RECORD
from read_wheels import export

cal=[(30,2000),(24,1900)]
def event(t,kind,index=0,flags=0,payload=b''):
    return RECORD.pack(t,kind,len(payload),flags,index,payload)
def sector(*events):
    buf=bytearray(512)
    struct.pack_into('<4sBBHQII',buf,0,b'SVLG',1,len(events),0,7,0,0)
    for i,e in enumerate(events):buf[24+32*i:56+32*i]=e
    struct.pack_into('<I',buf,508,zlib.crc32(buf[:508]));return buf
def rows(raw,calibration=cal):
    dst=io.StringIO();export(io.BytesIO(raw),csv.writer(dst),calibration)
    return list(csv.DictReader(io.StringIO(dst.getvalue())))
def snap(t,flags,count,period,age,code=1340,ms=1):
    return event(t,18,0,flags,struct.pack('<IIIhH',count,period,age,code,ms))
start=event(0,4)
legacy=sector(start,event(1000,6),event(2000,6),event(2000,6,1),
              event(2200,3,2),event(2500,6),event(4500,6))
r=rows(legacy)
assert [v['speed_km_h'] for v in r]==['','240.0000','','','','120.0000']
assert r[1]['status']=='legacy edge; supply unmeasured' and r[1]['board_supply_V']==''
data=sector(start,snap(10000,7,0xfffffffd,1000,0),snap(20000,7,7,1000,0),
            snap(30000,1,7,1000,10000,10),snap(40000,0,7,1000,20000,0,65535),
            snap(50000,3,8,0,0))
r=rows(data)
assert r[1]['count']=='7' and r[1]['speed_km_h']=='240.0000'
assert [v['status'] for v in r[2:]]==['supply outside window','supply unavailable or stale','waiting for fresh edges']
assert all(not v['speed_km_h'] for v in r[2:])
for raw in [data[:-1],data+data,sector(start,snap(20000,7,3,1000,5000)), sector(start,snap(20000,3,3,1000,0,50))]:
    try:rows(raw)
    except ValueError:pass
    else:raise AssertionError('accepted invalid input')
for bad in [[(0,2000),cal[1]], [cal[0],(24,float('nan'))]]:
    try:rows(data,bad)
    except ValueError:pass
    else:raise AssertionError('accepted invalid calibration')
print('Verified count rollover, legacy edges, queue loss, independent calibration, bad sectors and withheld speeds.')
