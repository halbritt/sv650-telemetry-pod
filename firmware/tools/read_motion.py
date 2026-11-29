#!/usr/bin/env python3
"""Export native-axis gyro and force, right lean and nose-up pitch from a verified segment."""
import argparse
import csv
import struct
import sys
from pathlib import Path
from read_log import PAGE,records

def export(f,writer):
    writer.writerow(['uptime_us','roll_rate_dps','pitch_rate_dps','yaw_rate_dps','forward_g','left_g','up_g',
                     'right_lean_deg','nose_up_pitch_deg','flags'])
    seq=0;sid=None
    while block:=f.read(PAGE):
        try:sid,batch=records(block,seq,sid)
        except ValueError as exc:raise ValueError(f'offset {seq*PAGE}: {exc}') from exc
        for us,kind,flags,_,p in batch:
            if kind==12:
                x,y,z,ax,ay,az,r,t=struct.unpack('<8h',p)
                writer.writerow([us,*[round(i*.07,5) for i in (x,y,z)],
                                 *[round(i*.000976,6) for i in (ax,ay,az)],
                                 r/100 if flags&4 else '',t/100 if flags&4 else '',flags])
        seq+=1
    if not seq:raise ValueError('empty file')
if __name__=='__main__':
    a=argparse.ArgumentParser(description=__doc__);a.add_argument('segment',type=Path)
    try:
        with a.parse_args().segment.open('rb') as f:export(f,csv.writer(sys.stdout))
    except ValueError as exc:
        print(exc,file=sys.stderr);sys.exit(2)
