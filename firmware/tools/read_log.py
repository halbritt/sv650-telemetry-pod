#!/usr/bin/env python3
"""Read the verified prefix of a pod log or export its records to CSV."""
import argparse
import csv
import json
from pathlib import Path
import struct
import sys
import zlib

PAGE = 512
RECORD = struct.Struct('<QBBHI16s')


def records(page, index, session):
    if len(page) != PAGE:
        raise ValueError(f'incomplete sector ({len(page)} bytes)')
    if zlib.crc32(page[:508]) != struct.unpack_from('<I', page, 508)[0]:
        raise ValueError('CRC mismatch')
    magic, version, count, reserved, actual, seq, pad = struct.unpack_from('<4sBBHQII', page)
    if magic != b'SVLG' or version != 1 or reserved or pad or not 1 <= count <= 15:
        raise ValueError('invalid header')
    if seq != index or (session is not None and actual != session):
        raise ValueError('sector sequence or session mismatch')
    if any(page[24 + count * RECORD.size:508]):
        raise ValueError('nonzero sector padding')
    events = []
    for i in range(count):
        t, kind, n, flags, ident, payload = RECORD.unpack_from(page, 24 + i * RECORD.size)
        if n > 16 or any(payload[n:]):
            raise ValueError('invalid record length or padding')
        if kind == 1:
            if n != 16 or flags > 255:
                raise ValueError('invalid analog scan')
            if any(v > 4095 for v in struct.unpack('<8H', payload)):
                raise ValueError('analog code outside ADC range')
        elif kind == 2:
            dlc = (flags >> 8) & 15
            if flags & ~0x0F03 or n != (0 if flags & 2 else min(8, dlc)) or ident > (0x1fffffff if flags & 1 else 0x7ff):
                raise ValueError('invalid CAN header')
        elif kind == 6:
            if ident > 1 or n or flags:
                raise ValueError('invalid wheel edge')
        elif kind in (7, 8, 9):
            if n != 16 or ident >= 604800000 or flags > (255 if kind==9 else 1023):
                raise ValueError('invalid GNSS navigation record')
        elif kind == 10:
            if n or flags:
                raise ValueError('invalid timepulse record')
        elif kind == 11:
            if n or not 1 <= flags <= 7:
                raise ValueError('invalid GNSS status record')
        elif kind == 12:
            if n != 16 or ident or flags & ~63:
                raise ValueError('invalid IMU record')
            roll,pitch=struct.unpack_from('<hh', payload, 12)
            if flags & 4:
                if not flags & 1 or not (-18000<=roll<=18000 and -9000<=pitch<=9000):
                    raise ValueError('invalid IMU angles')
            elif (roll,pitch)!=(-32768,-32768):
                raise ValueError('missing unavailable angle marker')
        elif kind == 13:
            if n or not 1<=flags<=3 or not ident:
                raise ValueError('invalid IMU status')
        elif kind == 14:
            if n != 8 or flags != 8<<8 or ident not in (0x174,0x178,0x17c,0x300,0x301,0x302):
                raise ValueError('invalid locally generated CAN frame')
        elif kind == 15:
            if n or not 1<=flags<=4 or not ident:
                raise ValueError('invalid CAN transmitter status')
        elif kind == 16:
            if n != 12 or ident & 0x7fc not in (0x310, 0x350) or ident > 0x7ff:
                raise ValueError('invalid tire frame')
            values = struct.unpack_from('>4H', payload, 4)
            if flags != sum(1 << i for i, v in enumerate(values) if 1600 <= v <= 5000):
                raise ValueError('invalid tire temperature validity mask')
        elif kind == 17:
            if n or not 2 <= flags <= 9 or not 1 <= ident <= (255 if flags == 8 else 1):
                raise ValueError('invalid tire receiver status')
        elif kind == 18:
            if ident > 1 or n != 16 or flags not in (0,1,3,7):
                raise ValueError('invalid wheel sample header')
            _, period, age, code, rail_age = struct.unpack('<IIIhH', payload)
            if (period > 2000000 or
                (flags & 1 and (rail_age > 100 or bool(flags & 2) != (1149 <= code <= 1530))) or
                (flags & 4 and (not period or age > min(2*period,2000000)))):
                raise ValueError('invalid wheel sample timing or rail state')
        elif kind not in (3, 4, 5) or n or flags:
            raise ValueError('unknown or malformed status record')
        events.append((t, kind, flags, ident, payload[:n]))
    if index == 0 and events[0][1] != 4:
        raise ValueError('missing start record')
    return actual, events


def scan(stream, writer=None):
    session = None
    pages = count = 0
    kinds = {}
    while block := stream.read(PAGE):
        try:
            session, batch = records(block, pages, session)
        except ValueError as exc:
            return dict(session=session, sectors=pages, records=count, kinds=kinds,
                        first_bad_offset=pages * PAGE, reason=str(exc))
        for t, kind, flags, ident, payload in batch:
            kinds[kind] = kinds.get(kind, 0) + 1
            if writer:
                channels = struct.unpack('<8H', payload) if kind == 1 else ()
                writer.writerow([session, t, kind, flags, ident, payload.hex(), *[
                    '' if flags & (1 << i) else v for i, v in enumerate(channels)]])
        pages += 1
        count += len(batch)
    return dict(session=session, sectors=pages, records=count, kinds=kinds,
                first_bad_offset=None if count else 0, reason=None if count else 'empty file')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('file', type=Path)
    parser.add_argument('--csv', action='store_true', help='write verified records to stdout')
    args = parser.parse_args()
    writer = csv.writer(sys.stdout) if args.csv else None
    if writer:
        writer.writerow(['session','uptime_us','kind','flags','id','hex',*[f'adc{i}' for i in range(8)]])
    with args.file.open('rb') as stream:
        summary = scan(stream, writer)
    print(json.dumps(summary, sort_keys=True), file=sys.stderr if writer else sys.stdout)
    sys.exit(0 if summary['reason'] is None else 2)
