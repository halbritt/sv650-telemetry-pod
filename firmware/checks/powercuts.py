"""Exercise card-full and torn writes on disposable FAT images, never a device."""
import argparse
import hashlib
import io
import json
import subprocess
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from read_log import scan

def run(args, expect=0):
    p=subprocess.run(args,capture_output=True)
    if p.returncode!=expect:
        raise RuntimeError((list(map(str,args)),p.returncode,p.stdout[:180],p.stderr[:180]))
    return p.stdout

def image(p,size,bits):
    with p.open('xb') as f:f.truncate(size)
    run(['mkfs.fat','-F',str(bits),p])

def clone(src,dst):
    run(['cp','--reflink=auto',src,dst])

def digest(b):
    return hashlib.sha256(b).hexdigest()

def check(x,root,bits):
    src=root/'base.img';test=root/'cut.img'
    image(src,(32 if bits==16 else 64)*1024**2,bits);run([x,src,'record','1','120'])
    original=run([x,src,'dump','1'])
    clone(src,test)
    baseline=run([x,test,'record','2','300']).decode().split()
    total=int(baseline[-1]);complete=run([x,test,'dump','2'])
    assert scan(io.BytesIO(complete))['records']==301
    counts={'missing_or_empty':0,'shorter_clean_prefix':0,'torn_tail':0,'complete':0}
    smallest=None;largest=0;reboot_reopen=0;cases=0
    for sector in range(1,total+1):
        for n in (0,1,31,127,255,479,511,512):
            clone(src,test)
            run([x,test,'record','2','300',str(sector),str(n)],77)
            prior=run([x,test,'dump','1'])
            assert prior==original,('previous session changed',sector,n)
            raw=run([x,test,'dump','2']);valid=scan(io.BytesIO(raw))
            end=valid['sectors']*512
            assert raw[:end]==complete[:end],(sector,n,'prefix changed')
            if not raw:category='missing_or_empty'
            elif valid['reason']:category='torn_tail'
            elif raw==complete:category='complete'
            else:category='shorter_clean_prefix'
            counts[category]+=1;cases+=1
            smallest=valid['records'] if smallest is None else min(smallest,valid['records'])
            largest=max(largest,valid['records'])
            # New session must be creatable without overwriting either recovered prefix.
            run([x,test,'record','3','40'])
            assert run([x,test,'dump','1'])==prior and run([x,test,'dump','2'])==raw
            reboot_reopen+=1
    clone(src,test);p=run([x,test,'power-low','2','300']);assert p.startswith(b'latched ')
    prev=run([x,test,'dump','1']);assert prev==original
    # A 32 MiB FAT16 image genuinely exhausts free data clusters under this workload.
    clone(src,test)
    full=run([x,test,'record','2','3000000'],4).decode().strip()
    prefix=run([x,test,'prefix','2']).decode().strip()
    assert run([x,test,'dump','1'])==original
    assert int(prefix.split()[1])>0
    return dict(fat=f'FAT{bits}',workload_records=300,prior_session_records=121,physical_sector_writes=total,
                cuts=cases,bytes_written_in_interrupted_sector=[0,1,31,127,255,479,511,512],
                outcomes=counts,verified_records_range=[smallest,largest],prior_file_intact=cases,
                fresh_file_after_reboot=reboot_reopen,full_media=full,full_media_recovered=prefix,
                alarm_test=p.decode().strip(),previous_file_sha256=digest(original))
if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('exe',type=Path);ap.add_argument('scratch',type=Path);ap.add_argument('--fat',type=int,choices=(16,32),default=32);args=ap.parse_args()
    with TemporaryDirectory(dir=args.scratch) as t:print(json.dumps(check(args.exe.resolve(),Path(t),args.fat),indent=2))
