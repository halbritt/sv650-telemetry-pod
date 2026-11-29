"""Boot a disposable flash image in Espressif's ESP32-S3 QEMU with the release app staged at 8 MiB."""
import argparse
import ast
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import time

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('qemu',type=Path);p.add_argument('fixture_build',type=Path)
p.add_argument('idf',type=Path,help='ESP-IDF checkout for the target-specific simulated eFuse defaults');p.add_argument('release_image',type=Path);p.add_argument('log',type=Path)
a=p.parse_args()
with tempfile.TemporaryDirectory(dir=a.log.resolve().parent) as tmp:
    flash=Path(tmp)/'flash.bin'
    with flash.open('wb') as f:
        f.write(b'\xff'*(16*1024*1024))
        mapping=json.loads((a.fixture_build/'flasher_args.json').read_bytes())['flash_files']
        for offset,name in mapping.items():
            f.seek(int(offset,16));f.write((a.fixture_build/name).read_bytes())
        for offset,image in [(0x800000,a.release_image),(0xc00000,a.fixture_build/'sv650_pod.bin')]:
            data=image.read_bytes();f.seek(offset);f.write(data)
            f.seek(offset+0x3f0000-4);f.write(struct.pack('<I',len(data)))
    source=a.idf/'tools/idf_py_actions/qemu_ext.py'
    target=next(v for v in ast.walk(ast.parse(source.read_text())) if isinstance(v,ast.Call)
                and isinstance(v.func,ast.Name) and v.func.id=='QemuTarget' and v.args[0].value=='esp32s3')
    efuse=Path(tmp)/'efuse.bin'
    efuse.write_bytes(bytes.fromhex(ast.literal_eval(target.args[4].args[0])))
    exe=a.qemu.resolve()
    uart=Path(tmp)/'uart.log';uart.touch()
    cmd=[str(exe),'-L',str(exe.parent.parent/'share/qemu'),'-machine','esp32s3','-m','32M',
         '-drive',f'file={flash},if=mtd,format=raw','-drive',f'file={efuse},if=none,format=raw,id=efuse',
         '-global','driver=nvram.esp32s3.efuse,property=drive,value=efuse',
         '-global','driver=timer.esp32s3.timg,property=wdt_disable,value=true','-nographic','-monitor','none','-serial',f'file:{uart}','-nic','none']
    proc=subprocess.Popen(cmd,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,bufsize=0)
    passed=False
    try:
        reader=uart.open("rb")
        partial=b'';deadline=time.monotonic()+240
        with a.log.open('w',encoding='utf-8') as log:
            while time.monotonic()<deadline and not passed:
                chunk=reader.read(65536)
                if not chunk:
                    if proc.poll() is not None:break
                    time.sleep(.05);continue
                partial+=chunk
                if len(partial)>262144 and b'\n' not in partial:
                    raise RuntimeError("Emulated UART produced over 256 KB without a complete line")
                lines=partial.split(b'\n');partial=lines.pop()
                for line in lines:
                    t=re.sub(r'\x1b\[[;\d]*m','',line.decode(errors='replace')).strip()
                    if 'key:' in t or 'provisioning:' in t:continue
                    log.write(t+'\n');log.flush()
                    if 'FIXTURE FAILED' in t or 'Guru Meditation Error' in t:raise RuntimeError(t)
                    if 'FIXTURE PASS ' in t:passed=True;break
            if not passed:raise RuntimeError(f'Emulator did not reach success, see {a.log}')
    finally:
        proc.terminate()
        try:proc.wait(timeout=5)
        except subprocess.TimeoutExpired:proc.kill();proc.wait()
