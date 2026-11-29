"""Compile the exact IDF FatFs core as a single-threaded disk-image checker."""
from pathlib import Path
import shutil
import subprocess
import sys
idf, target_headers, out = map(Path, sys.argv[1:])
fw = Path(__file__).resolve().parents[1]
out.mkdir(exist_ok=True, parents=True)
for n in ('ff.c','ffunicode.c','ff.h','version.h','diskio.h'):
    f = idf / 'components/fatfs/src' / n
    if f.exists():
        shutil.copy2(f, out / n)
conf = (idf/'components/fatfs/src/ffconf.h').read_text()
conf = conf.replace('#include "freertos/FreeRTOS.h"', '#include <stddef.h>').replace('#include "freertos/semphr.h"', '')
(out/'ffconf.h').write_text(conf.replace('#define FF_FS_REENTRANT\t1', '#define FF_FS_REENTRANT 0'))
subprocess.run(['cc','-std=gnu11','-O2','-Wall','-I'+str(out),'-I'+str(target_headers),
                '-I'+str(fw/'main'),str(out/'ff.c'),str(out/'ffunicode.c'),str(fw/'checks/fat_host.c'),
                str(fw/'main/ubx.c'),str(fw/'main/log_format.c'),str(fw/'main/log_writer.c'),'-lz','-o',str(out/'fat-host')],check=True)
