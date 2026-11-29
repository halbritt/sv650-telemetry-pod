#!/usr/bin/env python3
"""Export GNSS epochs from one segment. An empty value denotes missing or invalid data."""
import argparse
import csv
import json
from pathlib import Path
import struct
import sys
from read_log import PAGE, records

COLUMNS = ('uptime_us tow_ms complete fix_type fix_ok invalid_llh longitude_deg latitude_deg '
           'altitude_msl_m horizontal_accuracy_m speed_m_s course_deg speed_accuracy_m_s '
           'course_accuracy_deg satellites utc_fields utc_fraction_ns utc_accuracy_ns utc_validity').split()

def epoch(key, parts):
    row = dict(uptime_us=key[0], tow_ms=key[1], complete=int(len(parts)==3))
    if 7 in parts:
        quality, data = parts[7]
        fix, ok, invalid = quality & 255, bool(quality & 256), bool(quality & 512)
        row.update(fix_type=fix, fix_ok=int(ok), invalid_llh=int(invalid))
        lon,lat,msl,acc = struct.unpack('<iiiI',data)
        if ok and not invalid and fix in (2,3,4):
            row.update(longitude_deg=lon/1e7,latitude_deg=lat/1e7,horizontal_accuracy_m=acc/1000)
            if fix in (3,4):
                row['altitude_msl_m']=msl/1000
    if 8 in parts:
        quality,data = parts[8]
        fix=quality & 255
        speed,course,sacc,cacc = struct.unpack('<iiII',data)
        if (quality & 256) and fix in (2,3,4):
            row.update(speed_m_s=speed/1000,course_deg=course/1e5,
                       speed_accuracy_m_s=sacc/1000,course_accuracy_deg=cacc/1e5)
    if 9 in parts:
        satellites,data = parts[9]
        year,month,day,hour,minute,second,valid,accuracy,frac=struct.unpack('<H6BIi',data)
        row.update(satellites=satellites,utc_validity=valid)
        if valid & 7 == 7:
            row.update(utc_fields=f'{year:04}-{month:02}-{day:02}T{hour:02}:{minute:02}:{second:02}Z',
                       utc_fraction_ns=frac,utc_accuracy_ns=accuracy)
    return row

def export(stream, writer):
    key=None
    parts={}
    sector=0
    session=None
    error=None
    while block:=stream.read(PAGE):
        try:
            session,events=records(block,sector,session)
        except ValueError as exc:
            error=str(exc)
            break
        for t,kind,flags,tow,data in events:
            if kind not in (7,8,9):continue
            if parts and key!=(t,tow):
                writer.writerow(epoch(key,parts))
                parts={}
            key=(t,tow)
            if kind in parts:
                raise ValueError('duplicate GNSS record for one epoch')
            parts[kind]=(flags,data)
        sector+=1
    if parts:
        writer.writerow(epoch(key,parts))
    if not sector or error:
        raise ValueError(f'offset {sector*PAGE}: {error or "empty file"}')

if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('segment',type=Path)
    args=parser.parse_args()
    writer=csv.DictWriter(sys.stdout,fieldnames=COLUMNS)
    writer.writeheader()
    try:
        with args.segment.open('rb') as stream: export(stream,writer)
    except ValueError as exc:
        print(json.dumps({'error':str(exc)}),file=sys.stderr)
        sys.exit(2)
