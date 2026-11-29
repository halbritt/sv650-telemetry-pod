"""Replay the production CAN2 controller driver using a byte-level SPI peripheral fixture."""
import argparse
import csv
import ctypes as c
from collections import deque
import io
import json
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile
root=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(root/'tools'))
from read_tires import export

class Event(c.Structure):
    _fields_=[('us',c.c_uint64),('id',c.c_uint32),('flags',c.c_uint16),('kind',c.c_uint8),
              ('size',c.c_uint8),('data',c.c_uint8*16)]
class Page(c.Structure):
    _fields_=[('session',c.c_uint64),('seq',c.c_uint32),('count',c.c_uint8),('data',c.c_uint8*512)]
Byte=c.POINTER(c.c_uint8)
Exchange=c.CFUNCTYPE(c.c_bool,Byte,Byte,c.c_size_t)
Delay=c.CFUNCTYPE(None,c.c_uint)
Time=c.CFUNCTYPE(c.c_uint64)
class Bus(c.Structure):
    _fields_=[('exchange',Exchange),('delay',Delay),('time',Time)]

# Long polynomial division over the concatenated bitstream, independent of firmware CRC loop.
def crc(data):
    x=(int.from_bytes(data,'big') ^ (0xffff << (8*len(data)-16))) << 16
    while x.bit_length()>16:
        x^=0x18005 << (x.bit_length()-17)
    return x.to_bytes(2,'big')

class Chip:
    def __init__(self):
        self.mode=4
        self.now=0xffff0000
        self.err=None
        self.fail_crc=0
        self.fail_uinc=False
        self.corrupt_ram=False
        self.reset()
        self.mode=6
        self.cb=Bus(Exchange(self.spi),Delay(self.delay),Time(lambda:self.now))
    def reset(self):
        assert self.mode==4
        self.reg=bytearray(4096)
        self.reg[2]=0x98
        self.reg[0xe01]=4
        self.reg[0x1d0]=0x80
        self.ram_initialized=set()
        self.fifo=deque()
        self.cursor=0
    def delay(self,us): self.now+=us
    def push(self,ident,ctrl,ts,data):
        self.fifo.append(struct.pack('<III',ident,ctrl,ts&0xffffffff)+data)
    def spi(self,tx,rx,n):
        try:
            self.transaction(bytes(tx[:n]),rx,n)
            return True
        except Exception as exc:
            self.err=repr(exc);return False
    def transaction(self,p,rx,n):
        addr=int.from_bytes(p[:2],'big')&0xfff
        op=p[0]>>4
        self.now+=8*n+2
        if op==0:
            assert p==b'\0\0';self.reset();return
        if op==10:
            assert 0x400<=addr<0xc00 and addr%32==0 and p[2:35]==b'\x08'+bytes(32) and p[-2:]==crc(p[:-2]) and self.reg[0xe0c]==7
            self.ram_initialized.add(addr);return
        if op==12:
            assert n==5 and p[-2:]==crc(p[:3])
            v=p[2]
            if 0x1f0<=addr<0x200:
                assert not (self.reg[0x1d0+(addr-0x1f0)//8]&128)
            if addr==3:
                self.mode=v&7;self.reg[2]=(self.reg[2]&31)|(self.mode<<5)
            if addr==2:v=(self.mode<<5)|(v&31)
            if addr==0x5d and v==1:
                if self.fail_uinc:self.reg[0xe0a]=1
                else:self.fifo.popleft();self.cursor=(self.cursor+1)%32
                return
            self.reg[addr]=v;return
        assert op==11
        size=n-5
        assert p[2]==(size//4 if 0x400<=addr<0xc00 else size)
        self.reg[0x1c]=2 if self.fifo else 0
        self.reg[0x60]=1 if self.fifo else 0
        self.reg[0x64:0x68]=(20*self.cursor).to_bytes(4,'little')
        self.reg[16:20]=(self.now&0xffffffff).to_bytes(4,'little')
        if 0x400<=addr<0xc00:
            assert self.fifo and addr==0x400+20*self.cursor and size==20
            data=self.fifo[0]
            if self.corrupt_ram:self.reg[0xe10]=2
        else:data=bytes(self.reg[addr:addr+size])
        tail=bytearray(crc(p[:3]+data))
        if self.fail_crc:tail[0]^=1;self.fail_crc-=1
        for i,v in enumerate(data+tail,3):rx[i]=v

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('dbc',type=Path);ap.add_argument('example',type=Path)
    opt=ap.parse_args()
    dbc=opt.dbc.read_text('latin1')
    with tempfile.TemporaryDirectory() as td:
        lib=Path(td)/'tire.so'
        subprocess.run(['cc','-Wall','-Wextra','-Werror','-O2','-shared','-fPIC','-I'+str(root/'main'),
                        str(root/'main/tire_controller.c'),str(root/'main/log_format.c'),'-o',str(lib)],check=True)
        drv=c.CDLL(str(lib))
        run(drv,dbc,opt.example)

def run(drv,dbc,example):
    # start with a live controller in Classic normal mode, as after an MCU-only restart
    chip=Chip()
    b=c.byref(chip.cb);ev=Event()
    def configure():
        assert drv.tire_configure(b)==1,chip.err
        assert chip.mode==6 and chip.reg[0xe05]==1 and chip.reg[0xe04]==2 and chip.reg[0xe07]==0x43
        assert len(chip.ram_initialized)==64 and chip.reg[4:8]==bytes.fromhex('07071e00')
        assert chip.reg[0x5c]==0x29 and chip.reg[0x5f]==31 and chip.reg[0x14:0x18]==bytes.fromhex('13000100')
        assert chip.reg[0x1d0:0x1d2]==b'\x81\x81' and chip.reg[0x1e:0x20]==b'\x02\x09'
        assert chip.reg[0x1f0:0x200]==struct.pack('<4I',0x310,0x400007fc,0x350,0x400007fc)
    def read():return drv.tire_next(b,c.byref(ev))
    configure()
    page=Page();seq=0;db=io.BytesIO()
    def begin():drv.pod_page_begin(c.byref(page),123,seq)
    def flush():
        nonlocal seq
        drv.pod_page_seal(c.byref(page));db.write(bytes(page.data));seq+=1;begin()
    def add(e):
        if page.count==15:flush()
        assert drv.pod_page_add(c.byref(page),c.byref(e))
    begin();add(Event(us=chip.now,id=1,kind=4))
    ids=[0x310,0x311,0x312,0x313,0x350,0x351,0x352,0x353]
    for idx,ident in enumerate(ids):
        block=re.search(rf'^BO_ {ident} (\w+)_Temps_(\d): 8 \w+\s*\n((?: SG_[^\n]+\n)+)',dbc,re.M)
        assert block and block[1]==('FL' if idx<4 else 'RL') and int(block[2])==idx%4+1
        for ch in range(4):
            assert re.search(rf'Ch{4*(idx%4)+ch+1} : {7+16*ch}\|16@0- \(0.1,-200\)',block[3])
    expected=[]
    for rate in (20,64):
        base=chip.now
        for epoch in range(rate*5):
            ts=base+epoch*1000000//rate
            chip.now=max(chip.now,ts+2000)
            order=[7,0,3,6,2,5,4,1]
            for idx in order:
                temperatures=[2889 if j==0 else 1600+(idx*4+j)*17+epoch for j in range(4)]
                raw=struct.pack('>4H',*temperatures)
                chip.push(ids[idx],8,ts,raw)
                expected.append((ids[idx],ts,raw,temperatures))
            for ident,stamp,raw,temperatures in expected[-8:]:
                assert read()==1 and ev.id==ident and ev.flags==15 and ev.size==12 and ev.kind==16
                assert abs(ev.us-stamp)<=100 and bytes(ev.data[:12])==struct.pack('<I',stamp&0xffffffff)+raw
                add(ev)
            assert read()==0
    def push(ctrl=8,ident=0x310,ts=None):
        chip.push(ident,ctrl,chip.now-100 if ts is None else ts,bytes.fromhex('0640138900001388'))
    for ctrl in (7,9,0x18,0x28,0x88):
        push(ctrl);assert read()==2
    push(ident=0x312+8);assert read()==2
    push();chip.fail_crc=2;assert read()==1 and ev.flags==9;add(ev)
    push();chip.fail_crc=3;assert read()==3;configure()
    push();chip.corrupt_ram=True;assert read()==4;chip.corrupt_ram=False;configure()
    chip.reg[0x1d]=8;assert read()==5;configure()
    push(ts=chip.now-1100000);assert read()==6;configure()
    push();chip.fail_uinc=True;assert read()==3;chip.fail_uinc=False;configure()
    chip.reg[0x1d]=0x20;assert read()==9;configure()
    drv.tire_missing_groups.argtypes=[c.POINTER(c.c_uint64),c.c_uint64]
    for pattern in (0,1,0x24,0xf0,0xff):
        last=(c.c_uint64*8)(*[chip.now-(250001 if pattern&(1<<i) else 250000) for i in range(8)])
        assert drv.tire_missing_groups(last,chip.now)==pattern
    add(Event(us=chip.now,id=0xf0,flags=8,kind=17));flush()
    data=db.getvalue();example.write_bytes(data)
    decoded=io.StringIO();export(io.BytesIO(data),csv.writer(decoded))
    rows=list(csv.DictReader(io.StringIO(decoded.getvalue())))
    for row,(ident,_,_,values) in zip(rows,expected):
        assert row['wheel']==('front' if ident<0x350 else 'rear') and int(row['first_zone_1_based'])==1+4*(ident%4)
        assert [float(row[f'zone_{c}_degC']) for c in 'ABCD']==[(v-2000)/10 for v in values]
    assert len(rows)==len(expected)+2 and rows[-2]['zone_B_degC']==rows[-2]['zone_C_degC']==''
    assert rows[-1]['detail']=='0xf0' and rows[-1]['status']=='missing message groups'
    assert chip.err is None
    print(json.dumps(dict(five_seconds_at_20_Hz=800,five_seconds_at_64_Hz=2560,DBC_signal_definitions=32,
        compared_temperatures=4*len(expected),sectors=seq,timestamp_wrap=True,invalid_frames=6,
        faults=['CRC transient and persistent','ECC after RAM access','RX overflow','stale timestamp','UINC CRC','bus error'],
        source='SPI register model; no physical sensors or controller'),indent=2))
if __name__=='__main__':main()
