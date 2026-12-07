#!/usr/bin/env python3
"""Make a single RP2040 BOOTSEL UF2 from two independently linked binaries."""
import argparse
import struct
from pathlib import Path
FLASH, APP2, END = 0x10000000, 0x10140000, 0x10200000
PAGE, SECTOR, FAMILY = 256, 4096, 0xE48BFF56
M0, M1, ME = 0x0A324655, 0x9E5D5157, 0x0AB16F30

def require(ok, message):
    if not ok:
        raise ValueError(message)

def vectors(data, base, vector_offset, limit, label):
    require(vector_offset+8 <= len(data) <= limit-base, f'{label}: invalid binary size')
    sp, reset = struct.unpack_from('<II',data,vector_offset)
    require(0x20000000 < sp <= 0x20042000 and sp % 4 == 0, f'{label}: bad stack pointer {sp:#x}')
    require(reset & 1 and base+vector_offset <= (reset & ~1) < base+len(data), f'{label}: bad reset address {reset:#x}')
    print(f'{label}: {len(data)} bytes, vectors={base+vector_offset:#010x}, reset={reset:#010x}')

def merge(app1,app2,output):
    require(output.resolve() not in (app1.resolve(),app2.resolve()),'Output must not overwrite binaries')
    a,b=app1.read_bytes(),app2.read_bytes()
    vectors(a,FLASH,256,APP2,'Application 1')
    vectors(b,APP2,0,END,'Application 2')
    require(b'DATA CAPTURE' in b and b'SAVED TO SD' in b and b'LOGOUT' in b,
            'Application 2 is not the new acquisition firmware; refusing to merge')
    pages={}
    for base,data in ((FLASH,a),(APP2,b)):
        # Fill entire touched 4 KiB sectors, including last partially used sector.
        padded=data.ljust((len(data)+SECTOR-1)//SECTOR*SECTOR,b'\xff')
        for i in range(0,len(padded),PAGE):
            addr=base+i
            require(addr not in pages,'Overlapping firmware pages')
            pages[addr]=padded[i:i+PAGE]
    result=bytearray()
    for index,(addr,payload) in enumerate(sorted(pages.items())):
        result += struct.pack('<8I',M0,M1,0x2000,addr,PAGE,index,len(pages),FAMILY)
        result += payload + bytes(476-PAGE) + struct.pack('<I',ME)
    # Independently reconstruct both inputs from the newly assembled UF2.
    decoded={}
    for off in range(0,len(result),512):
        m0,m1,flags,addr,size,index,total,family=struct.unpack_from('<8I',result,off)
        require((m0,m1,flags,size,index,total,family)==(M0,M1,0x2000,PAGE,off//512,len(pages),FAMILY),'Bad UF2 header')
        require(struct.unpack_from('<I',result,off+508)[0]==ME,'Bad UF2 trailer')
        decoded[addr]=bytes(result[off+32:off+32+size])
    for base,data in ((FLASH,a),(APP2,b)):
        rebuilt=b''.join(decoded[base+i] for i in range(0,len(data),PAGE))[:len(data)]
        require(rebuilt==data,'UF2 payload verification failed')
    output.parent.mkdir(parents=True,exist_ok=True)
    tmp=output.with_suffix('.uf2.tmp')
    tmp.write_bytes(result); tmp.replace(output)
    print(f'Created and verified {output} ({len(result)} bytes, {len(pages)} blocks).')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('app1',type=Path);p.add_argument('app2',type=Path);p.add_argument('output',type=Path)
    args=p.parse_args()
    try: merge(args.app1,args.app2,args.output)
    except (ValueError,OSError) as exc: raise SystemExit(f'ERROR: {exc}')
