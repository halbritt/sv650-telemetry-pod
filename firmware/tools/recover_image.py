#!/usr/bin/env python3
"""Locate self-checking pod sectors in a read-only card image, including orphaned file data."""
import argparse
import json
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
from read_log import PAGE, records

def index(stream):
    found = {}
    offset = 0
    while chunk := stream.read(1024 * 1024):
        start = 0
        while (at := chunk.find(b'SVLG', start)) != -1:
            start = at + 4
            if at % PAGE:
                continue
            page = chunk[at:at+PAGE]
            if len(page) != PAGE:
                continue
            session, seq = struct.unpack_from('<QI', page, 8)
            try:
                records(page, seq, session)
            except ValueError:
                continue
            locations = found.setdefault(session, {})
            previous = locations.setdefault(seq, offset + at)
            if previous is None or previous == offset + at:
                continue
            resume = stream.tell()
            stream.seek(previous)
            if stream.read(PAGE) != page:
                locations[seq] = None
            stream.seek(resume)
        offset += len(chunk)
    return found

def prefix(pages):
    i = 0
    while pages.get(i) is not None:
        i += 1
    return i

def extract(stream, pages, output):
    length = prefix(pages)
    if not length:
        raise ValueError('no unambiguous start sector')
    for seq in range(length):
        stream.seek(pages[seq])
        page = stream.read(PAGE)
        if seq == 0:
            session = struct.unpack_from('<Q', page, 8)[0]
        records(page, seq, session)
        output.write(page)

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('image',type=Path)
    p.add_argument('--session',type=lambda s:int(s,16),help='extract this hex session ID')
    p.add_argument('--output',type=Path,help='new recovered .BIN file')
    opt=p.parse_args()
    if (opt.session is None) != (opt.output is None):
        p.error('--session and --output are used together')
    with opt.image.open('rb') as stream:
        found=index(stream)
        if opt.session is None:
            for sid,pages in sorted(found.items()):
                length=prefix(pages)
                print(json.dumps(dict(session=f'{sid:016x}',validated_prefix_sectors=length,
                                      other_valid_sequences=len(pages)-length,
                                      conflicting_sequences=sorted(k for k,v in pages.items() if v is None))))
            return
        pages=found.get(opt.session,{})
        if not prefix(pages):
            p.error('requested session has no unambiguous start sector')
        # Validate the complete prefix in scratch before installing an exclusive new output.
        with TemporaryDirectory(dir=opt.output.parent) as temp:
            scratch=Path(temp)/'verified.bin'
            with scratch.open('wb') as out:extract(stream,pages,out)
            import os
            os.link(scratch,opt.output)

if __name__=='__main__':main()
