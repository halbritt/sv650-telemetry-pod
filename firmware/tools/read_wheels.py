#!/usr/bin/env python3
"""Export a downloaded wheel log using the measured pulses/revolution and loaded rollout."""
import argparse
import csv
import math
from pathlib import Path
import struct
import sys

from read_log import PAGE, records

COLUMNS = ('uptime_us','wheel','count','last_period_us','last_edge_age_us','board_supply_V',
           'supply_age_ms','pulse_Hz','wheel_rpm','speed_km_h','status')


def export(source, writer, calibration):
    for teeth, mm in calibration:
        if not isinstance(teeth,int) or teeth < 1 or not math.isfinite(mm) or mm <= 0:
            raise ValueError('Each wheel needs a positive pulse count per revolution and a positive finite rollout in mm')
    writer.writerow(COLUMNS)
    session = None
    last = [None,None]
    counts = [0,0]
    for page in range(1 << 32):
        block = source.read(PAGE)
        if not block:
            if page==0:
                raise ValueError('empty segment')
            return
        session, batch = records(block, page, session)
        for us, kind, flags, index, payload in batch:
            if kind == 3:
                last = [None,None]
                writer.writerow([us,'both','','','','','','','','','recorder dropped events'])
                continue
            if kind not in (6,18):
                continue
            prev = last[index]
            hz = None
            volts = rail_age = ''
            if kind == 6:
                counts[index] += 1
                count, age = counts[index], 0
                period = us-prev[0] if prev is not None and prev[1]==6 else 0
                if 0 < period <= 2000000:
                    hz = 1e6 / period
                status = 'legacy edge; supply unmeasured'
                last[index] = (us,6)
            else:
                count,period,age,code,ms = struct.unpack('<IIIhH',payload)
                if ms != 65535:
                    rail_age, volts = ms, f'{code*0.004703125:.4f}'
                if flags == 7:
                    hz = 1e6 / period
                    # Average across observed edges within adjacent valid snapshots.
                    if prev is not None and prev[1]==18 and 0 < us-prev[0] <= 20000:
                        delta = (count-prev[2]) & 0xffffffff
                        elapsed = (us-age)-prev[3]
                        if delta >= 2 and elapsed > 0:
                            hz = 1e6 * delta / elapsed
                    status = 'ok'
                    last[index] = (us,18,count,us-age)
                else:
                    last[index] = None
                    if not flags & 1:
                        status = 'supply unavailable or stale'
                    elif not flags & 2:
                        status = 'supply outside window'
                    else:
                        status = 'waiting for fresh edges'
            teeth, rollout_mm = calibration[index]
            rpm = '' if hz is None else f'{hz*60/teeth:.4f}'
            speed = '' if hz is None else f'{hz*rollout_mm*0.0036/teeth:.4f}'
            writer.writerow([us,('front','rear')[index],count,period or '',
                             '' if age==0xffffffff else age,volts,rail_age,
                             '' if hz is None else f'{hz:.5f}',rpm,speed,status])


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('segment',type=Path)
    for wheel in ('front','rear'):
        parser.add_argument(f'--{wheel}-ppr',type=int,required=True)
        parser.add_argument(f'--{wheel}-rollout-mm',type=float,required=True)
    args=parser.parse_args()
    try:
        with args.segment.open('rb') as src:
            export(src,csv.writer(sys.stdout),[(args.front_ppr,args.front_rollout_mm),
                                               (args.rear_ppr,args.rear_rollout_mm)])
    except (OSError,ValueError) as exc:
        sys.exit(str(exc))
