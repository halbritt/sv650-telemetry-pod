import io, json, struct, sys, zlib
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from read_log import scan, PAGE
from recover_image import index, prefix, extract

def exercise(data):
    assert scan(io.BytesIO(data))['records']>15
    page0,page1=data[:512],data[512:1024]
    def result(stream):return scan(io.BytesIO(stream))
    for n in range(512):
        o=result(page0+page1[:n])
        assert o['sectors']==1 and ((o['first_bad_offset']==512) if n else o['first_bad_offset'] is None)
    for bit in range(4096):
        damaged=bytearray(page1);damaged[bit//8]^=1<<(bit%8)
        assert result(page0+damaged)['reason']=='CRC mismatch'
    for other in [page0, data[1024:1536]]:
        assert result(page0+other)['first_bad_offset']==512
    def change(offset,delta):
        raw=bytearray(page1);raw[offset]^=delta
        struct.pack_into('<I',raw,508,zlib.crc32(raw[:508]));return raw
    assert 'session' in result(page0+change(8,1))['reason']
    assert 'header' in result(page0+change(5,64))['reason']
    assert 'malformed' in result(page0+change(32,128))['reason']
    sid=struct.unpack_from('<Q',page0,8)[0]
    pages=[data[i:i+512] for i in range(0,len(data),PAGE)]
    # Physical order does not establish file order. Identical duplicates are harmless.
    image=io.BytesIO(bytes(512)+b''.join(reversed(pages))+page1)
    idx=index(image);out=io.BytesIO();extract(image,idx[sid],out);assert out.getvalue()==data
    # Two *valid*, different payloads with the same session and sequence stop recovery.
    collision=io.BytesIO(data+change(40,1));idx=index(collision)
    assert prefix(idx[sid])==1 and idx[sid][1] is None
    missing=io.BytesIO(page0+b''.join(pages[2:]));idx=index(missing);assert prefix(idx[sid])==1
    print(json.dumps(dict(truncated_lengths=512,one_bit_flips=4096,reorder=True,
                          session_change=True,invalid_header=True,invalid_record=True,
                          discontiguous_reassembly=True,conflict_stops=True,gap_stops=True)))

if __name__=='__main__':exercise(Path(sys.argv[1]).read_bytes())
