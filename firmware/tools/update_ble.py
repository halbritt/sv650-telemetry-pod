#!/usr/bin/env python3
"""Install a pod application over BLE and confirm its identity after reboot."""
import argparse
import asyncio
import hashlib
import hmac
import struct
from pathlib import Path

BASE='419a000{}-85d5-4dcd-aade-0b58f7918cf0'
CMD,STATE,IDENTITY=[BASE.format(n) for n in (1,2,3)]

def image_identity(image):
    if (len(image)<320 or len(image)>0x3f0000 or image[0]!=0xe9 or
        int.from_bytes(image[12:14],'little')!=9 or image[23]!=1 or
        image[32:36]!=bytes.fromhex('3254cdab') or
        image[80:112].split(b'\0')[0]!=b'sv650_pod' or
        hashlib.sha256(image[:-32]).digest()!=image[-32:]):
        raise ValueError('Expected the ESP32-S3 sv650_pod.bin application with its valid appended SHA-256')
    return image[176:208]

async def upload(client,image,key):
    await client.write_gatt_char(CMD,b'\x01',response=True)
    state=bytes(await client.read_gatt_char(STATE))
    if len(state)!=20 or state[:4]!=b'\x01\x01\x01\x01':
        raise ValueError('Pod is unavailable for update. Check wheel inactivity, supply, card, and running-image validation.')
    body=struct.pack('<I',len(image))+hashlib.sha256(image).digest()
    manifest=body+hmac.digest(key,b'SV650-BLE-OTA-v1'+state[4:]+body,'sha256')
    mtu=max(20,min(253,client.services.get_characteristic(CMD).max_write_without_response_size))
    for at in range(0,len(manifest),mtu-1):
        await client.write_gatt_char(CMD,b'\x02'+manifest[at:at+mtu-1],response=True)
    await client.write_gatt_char(CMD,b'\x03',response=True)
    for at in range(0,len(image),mtu-5):
        await client.write_gatt_char(CMD,b'\x04'+struct.pack('<I',at)+image[at:at+mtu-5],response=True)
    await client.write_gatt_char(CMD,b'\x05',response=True)
    if (await client.read_gatt_char(STATE))[1]!=3:
        raise RuntimeError('Pod did not verify the full image')

async def run(address,image,key):
    from bleak import BleakClient
    from bleak.exc import BleakError
    target=image_identity(image)
    async with BleakClient(address) as client:
        old=bytes(await client.read_gatt_char(IDENTITY))
        if old==target:
            if (await client.read_gatt_char(STATE))[2]==1:
                print('Requested application is already running and validated.');return
            raise RuntimeError('Requested application is already running but has not passed its startup check')
        await upload(client,image,key)
        try:await client.write_gatt_char(CMD,b'\x06',response=True)
        except (BleakError,EOFError,OSError):
            pass  # A reboot can close the link before the write acknowledgement arrives.
    deadline=asyncio.get_running_loop().time()+90
    last='no connection'
    while asyncio.get_running_loop().time()<deadline:
        await asyncio.sleep(2)
        try:
            async with BleakClient(address,timeout=5) as client:
                running=bytes(await client.read_gatt_char(IDENTITY))
                state=await client.read_gatt_char(STATE)
                if running==target and len(state)==20 and state[2]==1:
                    print(f'New application running and validated. ELF SHA-256 {target.hex()}');return
                last='previous image running' if running==old else 'startup validation pending or unexpected image'
        except (BleakError,EOFError,OSError,TimeoutError) as exc:last=str(exc)
    raise RuntimeError(f'Update unconfirmed after reconnect attempts ({last})')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('address',help='Pod Bluetooth address or platform device identifier')
    p.add_argument('image',type=Path);p.add_argument('--key-file',type=Path,required=True,
        help='Private file containing the 64 hex digits captured at factory provisioning')
    a=p.parse_args()
    try:
        key=bytes.fromhex(a.key_file.read_text().strip())
        if len(key)!=32:raise ValueError('Expected a 32-byte per-pod update key')
        asyncio.run(run(a.address,a.image.read_bytes(),key))
    except Exception as exc:p.exit(1,f'{exc}\n')
