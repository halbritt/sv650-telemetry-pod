"""Exercise the production ESP wheel ISR, snapshot task, ADC transactions and CSV reader."""
import csv
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
fw=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(fw/'tools'))
from read_wheels import export
from read_log import PAGE, records, RECORD
out=Path(sys.argv[1]);out.mkdir(exist_ok=True,parents=True)
with tempfile.TemporaryDirectory(dir=out) as tmp:
    tmp=Path(tmp)
    for name in ['freertos/FreeRTOS.h','freertos/queue.h','freertos/task.h','esp_err.h','esp_timer.h','esp_check.h','driver/i2c_master.h']:
        h=tmp/name;h.parent.mkdir(exist_ok=True,parents=True);h.write_text('#include "sdk.h"\n')
    fixture=fw/'checks/wheel_fixture'
    exe=tmp/'sim'
    subprocess.run(['cc','-std=c11','-O2','-Wall','-Wextra','-Werror','-fsanitize=undefined','-fno-sanitize-recover=all',
                    '-I'+str(tmp),'-I'+str(fixture),'-I'+str(fw/'main'),str(fixture/'sim.c'),
                    str(fw/'main/wheel_capture.c'),str(fw/'main/log_format.c'),'-o',str(exe)],check=True)
    results=[]
    for freqs in [(1000,500),(15000,11000)]:
        f=out/('wheel-example.bin' if freqs[0]==1000 else 'wheel-stress.bin')
        cmd=subprocess.run([str(exe),str(f),*map(str,freqs)],capture_output=True,text=True)
        if cmd.returncode:raise RuntimeError(cmd.stderr)
        s=io.StringIO()
        with f.open('rb') as src: export(src,csv.writer(s),[(30,2000),(24,1900)])
        rows=list(csv.DictReader(io.StringIO(s.getvalue())))
        assert len(rows)==400
        max_error=0
        for r in rows[4:]:
            i=('front','rear').index(r['wheel']);expected=freqs[i]*[2.0,1.9][i]*3.6/[30,24][i]
            max_error=max(max_error,abs(float(r['speed_km_h'])/expected-1))
        assert max_error<0.0002, max_error
        results.append(dict(hertz=freqs,observed=cmd.stdout.strip(),max_relative_speed_error=max_error))
    print(json.dumps(results,indent=2))
