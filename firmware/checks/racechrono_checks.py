"""Exercise the RaceChrono wire layout, calendar rollover and independent CAN PID rate limits."""
import ctypes as C
from datetime import datetime, timedelta
import json
from pathlib import Path
import struct
import subprocess
from tempfile import TemporaryDirectory
from gnss_checks import pvt

class Clock(C.Structure):
    _fields_=[('hour',C.c_uint32),('sync',C.c_uint8),('have_hour',C.c_bool)]
class Rule(C.Structure):
    _fields_=[('id',C.c_uint32),('last',C.c_uint64),('ms',C.c_uint16),('used',C.c_bool),('sent',C.c_bool)]
class Filter(C.Structure):
    _fields_=[('rules',Rule*64),('all',C.c_bool),('ms',C.c_uint16)]

def run(lib):
    lib.rc_gps.argtypes=[C.c_char_p,C.POINTER(Clock),C.c_void_p,C.c_void_p]
    lib.rc_gps.restype=C.c_bool
    lib.rc_configure.argtypes=[C.POINTER(Filter),C.c_char_p,C.c_size_t]
    lib.rc_configure.restype=C.c_bool
    lib.rc_due.argtypes=[C.POINTER(Filter),C.c_uint32,C.c_uint64]
    lib.rc_due.restype=C.POINTER(Rule)
    lib.rc_can.argtypes=[C.c_uint32,C.c_char_p,C.c_size_t,C.c_void_p]
    lib.rc_can.restype=C.c_size_t
    clock=Clock();main=C.create_string_buffer(20);time=C.create_string_buffer(3)
    payload=bytearray(pvt(10,0)[6:-2])
    def setdate(dt,ns):
        struct.pack_into('<H6B',payload,4,dt.year,dt.month,dt.day,dt.hour,dt.minute,dt.second,7)
        struct.pack_into('<i',payload,16,ns)
    def encode():return lib.rc_gps(bytes(payload),C.byref(clock),main,time)
    t=datetime(2024,2,29,23,59,59)
    for i in range(15000):
        dt=t+timedelta(milliseconds=i*40)
        setdate(dt,dt.microsecond*1000)
        assert encode()
        a=int.from_bytes(main.raw[:3],'big');b=int.from_bytes(time.raw,'big')
        target_hour=(dt.year-2000)*8928+(dt.month-1)*744+(dt.day-1)*24+dt.hour
        assert (a>>21)==(b>>21)==int(i>=25)
        assert b & 0x1fffff==target_hour
        assert a & 0x1fffff==dt.minute*30000+dt.second*500+dt.microsecond//2000
        assert struct.unpack('>iiHHHBB',main.raw[4:])==(379999990,-1219999990,4985,4770,21346,255,255)
        assert main.raw[3]==(64|14)
    for dt,ns,expected in [(datetime(2025,1,1),-1000,datetime(2024,12,31,23,59,59,999999)),
                           (datetime(2024,2,29,23,59,59),1000000000,datetime(2024,3,1))]:
        setdate(dt,ns);assert encode();a=int.from_bytes(main.raw[:3],'big')
        assert a & 0x1fffff==expected.minute*30000+expected.second*500+expected.microsecond//2000
        assert clock.hour==(expected.year-2000)*8928+(expected.month-1)*744+(expected.day-1)*24+expected.hour
    payload[10]=60;assert not encode()
    payload[10]=1;payload[11]=3;assert not encode()
    payload[11]=7;payload[21]=0;assert encode()
    assert main.raw[3]==14 and main.raw[4:]==bytes.fromhex('7fffffff7fffffffffffffffffffffff')
    payload[21]=3;payload[20]=2;assert encode() and main.raw[3]>>6==2 and main.raw[12:14]==b'\xff\xff'
    payload[20]=3
    struct.pack_into('<i',payload,36,4500000);struct.pack_into('<i',payload,60,100000);assert encode()
    assert struct.unpack('>HH',main.raw[12:16])==(32768+5000,32768+3600)
    f=Filter()
    def cmd(data):return lib.rc_configure(C.byref(f),data,len(data))
    def due(pid,t):return lib.rc_due(C.byref(f),pid,t)
    assert not due(513,0) and cmd(b'\0')
    for pid,ms in [(513,20),(769,10)]:
        assert cmd(struct.pack('>BHI',2,ms,pid))
        r=due(pid,0);assert r;r.contents.last=0;r.contents.sent=True
        assert not due(pid,ms*1000-1) and due(pid,ms*1000)
    assert not cmd(struct.pack('>BHI',2,20,0x20000000)) and not cmd(b'\x02\0')
    assert cmd(b'\x01\0\x0a')
    for pid in range(64):
        r=due(pid,0);assert r;r.contents.sent=True;r.contents.last=0
    assert not due(64,9999) and due(64,10000)
    assert cmd(b'\0') and not due(0,10000)
    packet=C.create_string_buffer(20)
    rpm=struct.pack('<H',5200)+bytes(6)
    assert lib.rc_can(0x201,rpm,8,packet)==12 and packet.raw[:12]==bytes.fromhex('010200005014000000000000')
    assert lib.rc_can(0x1abcde,rpm,2,packet)==6 and packet.raw[:6]==bytes.fromhex('debc1a005014')
    assert lib.rc_can(0x201,b'',0,packet)==0
    print(json.dumps({'gps_epochs':15000,'hour_sync_change':True,'negative_nanoseconds':True,
                      'gps_no_fix_and_invalid_time':True,'high_range_altitude_speed':True,
                      'ecu_rpm_sample':5200,'filters_and_per_pid_timing':True,'status':'passed'}))
if __name__=='__main__':
    root=Path(__file__).resolve().parents[1]
    with TemporaryDirectory() as t:
        so=Path(t)/'racechrono.so'
        subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-fPIC','-shared',
                        str(root/'main/racechrono.c'),'-o',str(so)],check=True)
        run(C.CDLL(str(so)))
