"""Exercise the field updater's actual upload coroutine at minimum and negotiated ATT sizes."""
import asyncio
import hashlib
import hmac
from pathlib import Path
import struct
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from update_ble import CMD,STATE,image_identity,upload

class Link:
    def __init__(self,limit,key):
        self.services=self;self.max_write_without_response_size=limit;self.key=key
        self.nonce=bytes(range(16));self.phase=0;self.chunks=0;self.header=b'';self.data=bytearray()
    def get_characteristic(self,u):
        assert u==CMD;return self
    async def read_gatt_char(self,u):
        assert u==STATE;return bytes([1,self.phase,1,1])+self.nonce
    async def write_gatt_char(self,u,data,response):
        assert u==CMD and response and 0<len(data)<=self.max_write_without_response_size
        op=data[0];p=data[1:]
        if op==1: assert not p and self.phase==0;self.phase=1
        elif op==2: assert self.phase==1;self.header+=p
        elif op==3:
            assert self.phase==1 and not p and len(self.header)==68
            assert hmac.compare_digest(self.header[36:],hmac.digest(self.key,b'SV650-BLE-OTA-v1'+self.nonce+self.header[:36],'sha256'))
            self.phase=2
        elif op==4:
            assert self.phase==2 and int.from_bytes(p[:4],'little')==len(self.data)
            self.chunks+=1;self.data.extend(p[4:])
        elif op==5:
            assert not p and self.phase==2
            assert len(self.data)==struct.unpack('<I',self.header[:4])[0] and hashlib.sha256(self.data).digest()==self.header[4:36]
            self.phase=3
        else:raise ValueError(op)

async def main():
    data=Path(sys.argv[1]).read_bytes()
    identity=image_identity(data)
    assert len(identity)==32 and any(identity)
    key=bytes(range(32))
    for limit in (20,253):
        link=Link(limit,key);await upload(link,data,key)
        assert link.phase==3 and bytes(link.data)==data
        print(f'{len(data)} image bytes, {limit}-byte packets, {link.chunks} confirmed data writes')
    for idx in (0,12,32,80,176,-1):
        bad=bytearray(data);bad[idx]^=1
        try:image_identity(bad)
        except ValueError:pass
        else:raise AssertionError(idx)
    print('Rejected six damaged images before transport')
asyncio.run(main())
