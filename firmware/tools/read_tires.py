#!/usr/bin/env python3
"""Export individual ALS Tire Wired exposures from a verified SVLG segment to CSV."""
import argparse
import csv
import sys
import struct
from pathlib import Path
from read_log import PAGE, records

REASONS = {2:'invalid frame', 3:'SPI transfer or CRC', 4:'message RAM ECC',
           5:'receive overflow', 6:'timestamp unavailable', 7:'controller configuration',
           8:'missing message groups', 9:'CAN bus error'}

def export(source, writer):
    writer.writerow(['uptime_us','controller_us_mod_2_32','wheel','can_id','first_zone_1_based',
                     'zone_A_degC','zone_B_degC','zone_C_degC','zone_D_degC','status','detail'])
    session = None
    for page in range(1 << 32):
        block = source.read(PAGE)
        if not block:
            if not page:
                raise ValueError('empty segment')
            return
        session, batch = records(block, page, session)
        for us, kind, flags, ident, payload in batch:
            if kind == 17:
                writer.writerow([us,'','','','','','','','',REASONS[flags],hex(ident)])
            if kind == 16:
                temps = struct.unpack_from('>4H',payload,4)
                writer.writerow([us,int.from_bytes(payload[:4],'little'),'front' if ident < 0x350 else 'rear',
                                 hex(ident),1+4*(ident & 3),
                                 *[f'{(v-2000)/10:.1f}' if flags & (1<<i) else '' for i,v in enumerate(temps)],
                                 'ok' if flags==15 else 'out of range',hex(flags)])
if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('segment',type=Path)
    try:
        with p.parse_args().segment.open('rb') as source:
            export(source,csv.writer(sys.stdout))
    except (ValueError,OSError) as exc:
        sys.exit(str(exc))
