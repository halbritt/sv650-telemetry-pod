"""Replay binary UART and PPS inputs through the production GNSS task, writer, and Python decoders."""
import argparse
import csv
import io
import json
import random
from pathlib import Path
import struct
import subprocess
import sys
from tempfile import TemporaryDirectory
fw=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(fw/'tools'))
from read_log import records, scan
from read_gnss import COLUMNS, export

WEEK=604800000
def frame(cls, ident, payload):
    body=struct.pack('<BBH',cls,ident,len(payload))+payload
    a=b=0
    for x in body:
        a=(a+x)%256
        b=(a+b)%256
    return b'\xb5\x62'+body+bytes((a,b))

def pvt(i, tow):
    data=bytearray(92)
    struct.pack_into('<IH6BIi',data,0,tow,2024,12,31,23,59,60,0 if i==2 else 7,45,-678)
    fix,ok,invalid=(3,1,0)
    if i==0:fix,ok=0,0
    if i==1:fix=2
    if i==3:invalid=1
    data[20:24]=bytes([fix,ok,0,14])
    struct.pack_into('<iii iII',data,24,-1220000000+i,380000000-i,12700,-1500,125,350)
    struct.pack_into('<iiII',data,60,13250,21345678,210,134500)
    data[78]=invalid
    return frame(1,7,data)

def build(temp):
    headers=['freertos/FreeRTOS.h','freertos/queue.h','freertos/task.h','esp_err.h','esp_timer.h',
             'driver/gpio.h','driver/uart.h','esp_check.h']
    for name in headers:
        p=temp/name
        p.parent.mkdir(exist_ok=True,parents=True)
        p.write_text('#include "sdk.h"\n')
    fixture=fw/'checks/gnss_fixture'
    exe=temp/'gnss-check'
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror','-O2','-fsanitize=undefined',
                    '-fno-sanitize-recover=all','-I'+str(temp),'-I'+str(fw/'main'),'-I'+str(fixture),
                    *[str(fw/'main'/f) for f in ('gnss.c','ubx.c','log_writer.c','log_format.c')],
                    str(fixture/'sim.c'),'-o',str(exe)],check=True)
    return exe

def replay(exe,temp,example):
    rng=random.Random(71311)
    wire=io.BytesIO()
    def send(t,b=b''):
        if isinstance(b,int):wire.write(struct.pack('<qi',t,b));return
        wire.write(struct.pack('<qi',t,len(b))+b)
    # A valid NAK to the first configuration attempt, followed by silence and a retry.
    send(1000,b'$GNRMC,,,,*00\r\n'+frame(5,0,b'\x06\x8a'))
    send(5000010);send(5001000,frame(5,1,b'\x06\x8a'))
    checks={}; last=0
    for i in range(15000):
        t=5100000+i*40000
        tow=(WEEK-40000+i*40)%WEEK
        if i%25==0:send(t,-1)
        pkt=pvt(i,tow)
        if i==820:
            changed=bytearray(pkt);changed[-1]^=1
            send(t,bytes(changed));continue
        if i==821:send(t,b'\xb5\x62\x01\x07\xff\xff\xb5')
        if i==880:send(t,frame(1,7,b'\0'*91))
        if i==1000:send(t,pvt(i,WEEK+1))
        if i==1050:send(t,frame(1,0x12,b'irrelevant'))
        if i==1100:send(t,-2)
        cut=rng.randrange(1,100)
        send(t,pkt[:cut]);send(t+100,pkt[cut:])
        checks[tow]=i;last=t
    # Receiver lost power: first retry occurs after silence; resumes after ACK.
    send(last+3000000);send(last+3001000,frame(5,1,b'\x06\x8a'))
    target=temp/'session.bin'
    commands=subprocess.run([exe,target],input=wire.getvalue(),stdout=subprocess.PIPE,check=True).stdout.splitlines()
    config=bytes((0,1,0,0))
    for key,width,value in [(0x10740001,1,1),(0x10740002,1,0),(0x20910007,1,1),(0x30210001,2,40),(0x30210002,2,1)]:
        config+=struct.pack('<I',key)+value.to_bytes(width,'little')
    assert len(commands)==3,commands
    assert all(bytes.fromhex(cmd.split()[1].decode())==frame(6,0x8a,config) for cmd in commands)
    raw=target.read_bytes()
    report=scan(io.BytesIO(raw))
    assert report['reason'] is None
    assert all(report['kinds'][k]==len(checks) for k in (7,8,9))
    assert report['kinds'][10]==600
    stats=[];sid=None
    for i in range(len(raw)//512):
        sid,batch=records(raw[i*512:(i+1)*512],i,sid)
        stats.extend((flags,detail) for t,kind,flags,detail,payload in batch if kind==11)
    assert (4,80) in stats and stats.count((4,80))==1 and sum(f==4 for f,_ in stats)==1
    assert all(any(f==expected for f,_ in stats) for expected in (1,2,3,4,5,6,7))
    buf=io.StringIO();out=csv.DictWriter(buf,fieldnames=COLUMNS);out.writeheader();export(io.BytesIO(raw),out)
    rows=list(csv.DictReader(io.StringIO(buf.getvalue())))
    assert len(rows)==len(checks)
    for row in rows:
        i=checks[int(row['tow_ms'])]
        assert row['complete']=='1' and int(row['uptime_us'])==5100100+i*40000
        assert row['satellites']=='14'
        if i in (0,3):assert row['latitude_deg']==row['longitude_deg']==''
        else:
            assert abs(float(row['longitude_deg'])-(-1220000000+i)/1e7)<1e-10
            assert abs(float(row['latitude_deg'])-(380000000-i)/1e7)<1e-10
        assert row['altitude_msl_m']==('' if i in (0,1,3) else '-1.5')
        assert row['speed_m_s']==('' if i==0 else '13.25')
        assert row['course_deg']==('' if i==0 else '213.45678')
        assert row['utc_fields']==('' if i==2 else '2024-12-31T23:59:60Z')
        assert row['utc_fraction_ns']==('' if i==2 else '-678')
    if example:example.write_bytes(raw[:512*20])
    print(json.dumps({'duration_virtual_s':600,'input_epochs':15000,'valid_epochs':len(rows),
                      'pps_edges':600,'configuration_attempts':3,'epoch_gap_ms':[d for f,d in stats if f==4],
                      'diagnostics_seen':sorted(set(f for f,d in stats)),'status':'passed'}))
if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--example',type=Path)
    args=ap.parse_args()
    with TemporaryDirectory() as tmp:
        t=Path(tmp);replay(build(t),t,args.example)
